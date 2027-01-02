// Hoptics Zero: the TV's Insights page, three charts drawn from what the dashboard already tracks.
//   FlowChart     who reaches you, and which repeater carries them (a Sankey: senders -> carriers -> you)
//   HeatChart     packets an hour from the busiest nodes, the last 24 hours (a heat map)
//   QualityChart  every node by RSSI and SNR, bubble size = packets (a scatter)
// Each chart is one plain LVGL object that draws itself in its LV_EVENT_DRAW_MAIN handler with lv_draw_* calls:
// no canvas buffer, nothing allocated while drawing. set() keeps a copy of the data and invalidates the object only
// when the data changed, so a chart redraws when its data moves (the dashboard hands new data at most every few
// seconds), never every frame.
//
// The data is outside input (names come over the air, counts from the radio): every chart draws any data safely.
// Names are cut on whole UTF-8 characters to fit, and control characters never reach the screen. Counts can be 0 or
// huge (uint32_t), lists empty or long (charts draw at most their k* limits), values out of range are clamped.
// Nothing divides by zero, nothing indexes past an array, nothing overflows an int.
#pragma once

#include "lvgl.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace hz
{
namespace ins
{

// the look (the dashboard's palette and fonts, handed in so the charts stay free of the dashboard)
struct Style {
    const lv_font_t *small = nullptr, *body = nullptr, *head = nullptr; // never null once handed in
    lv_color_t bg, card, line, text, muted;
    lv_color_t cyan, green, blue, violet, amber, red;
    lv_color_t ramp[8]; // the heat map's, quiet to busy: a theme's own, once ramped
    bool ramped = false;
    int scale = 1; // px per design unit: a 1920x1080 TV is 2 (the dashboard's px())
};

// ---- what a click lands on (each chart's pick()) ----
// A chart notes where its parts are as it draws (fixed arrays: nothing allocated while drawing), so pick() can say
// which one a point on the screen is over. Before the first draw, or over empty space, it says NONE
struct Pick {
    enum Kind { NONE, SENDER, CARRIER, YOU, ROW, CELL, NODE, HOUR, SLICE } kind = NONE;
    int index = -1;  // SENDER, CARRIER: into the Flow's senders or carriers; ROW, CELL: the heat row; SLICE: the slice
    int hour = -1;   // CELL, HOUR: the column, 0-23 ([23] = this hour)
    int layer = -1;  // HOUR (traffic): 0 direct, 1 one repeater, 2 two or more; -1 the whole hour
    std::string key; // ROW, CELL, NODE: the node's key as handed in; SLICE: the slice's name
};
// a chart's clickable boxes, relative to its object's top left, searched last drawn first (what's on top)
template <size_t N> struct HitMap {
    struct Box {
        lv_area_t a;
        int index, part;
    };
    std::array<Box, N> b{};
    size_t n = 0;
    void clear() { n = 0; }
    void add(const lv_area_t &obj, const lv_area_t &box, int index, int part = 0)
    {
        if (n < N && box.x2 >= box.x1 && box.y2 >= box.y1)
            b[n++] = {{box.x1 - obj.x1, box.y1 - obj.y1, box.x2 - obj.x1, box.y2 - obj.y1}, index, part};
    }
    const Box *at(int x, int y) const // x, y relative to the object
    {
        for (size_t i = n; i-- > 0;)
            if (x >= b[i].a.x1 && x <= b[i].a.x2 && y >= b[i].a.y1 && y <= b[i].a.y2)
                return &b[i];
        return nullptr;
    }
};

// ---- relay flow ----
struct FlowLink {
    int from = 0, to = 0; // indexes into senders and carriers (out-of-range links are skipped)
    uint32_t packets = 0;
};
struct Flow {
    std::vector<std::string> senders;  // the busiest senders first
    std::vector<std::string> carriers; // the repeaters that carried them last, then "Direct" (heard straight)
    std::vector<FlowLink> links;
};
constexpr int kFlowSenders = 10, kFlowCarriers = 5; // drawn at most; the rest are left out (the builder merges them)

// ---- activity heat map ----
struct HeatRow {
    std::string name;
    std::string key; // what pick() hands back (the dashboard's key for the node); not shown
    std::array<uint32_t, 24> hours{}; // [23] = this hour, [0] = 23 hours ago
};
struct Heat {
    std::vector<HeatRow> rows; // the busiest first
    int nowHour = 0;           // the clock hour of hours[23] (0-23), for the axis labels
};
constexpr int kHeatRows = 12;

// ---- link quality ----
struct QPoint {
    std::string name;
    std::string key; // what pick() hands back; not shown
    int rssi = 0;     // dBm (its average); 0: unknown, not drawn
    int snr4 = 0;     // SNR in quarter dB (as MeshCore reports it)
    uint32_t packets = 0;
    int hops = -1;    // 0 direct, 1, 2, 3+; -1 unknown
    bool repeater = false;
};
constexpr int kQPoints = 40;

// ---- radar (the second Insights view) ----
struct RadarNode {
    std::string name;
    std::string key; // what pick() hands back; not shown
    int32_t lat = 0, lon = 0; // degrees * 1e6, from its advert; 0,0 = no position (not drawn)
    int snr4 = 0;             // its last SNR heard direct, quarter dB (0 with hops != 0: unknown)
    int hops = -1;            // as QPoint: 0 direct, 1, 2, 3+, -1 unknown
    bool repeater = false;
    uint32_t packets = 0;     // heard in 24 h (the busiest win when there are too many)
};
struct Radar {
    bool haveSelf = false;    // our own position (the radio's, or GPS); without it nothing can be placed
    int32_t lat = 0, lon = 0;
    std::vector<RadarNode> nodes;
    uint32_t extraNotShown = 0; // nodes the builder left out before handing these over (no position, past its cap):
                                // added to the chart's "N not shown"
};
constexpr int kRadarNodes = 40;
constexpr int kRadarMaxKm = 300; // a position farther than this is taken as wrong (a typo'd advert), counted, not drawn

// ---- packet mix and the radio's limits ----
struct MixSlice {
    std::string name; // "Adverts", "Text", "Acks", ...
    uint32_t packets = 0;
};
struct Gauge {             // a bullet graph: the value against its range, with a reference mark
    std::string label;     // "Channel busy"
    std::string unit;      // "%", " dBm"
    int value10 = 0;       // tenths (18.5 % = 185)
    int lo10 = 0, hi10 = 0;
    int mark10 = 0;        // the reference line (a limit, or the usual)
    bool haveMark = true;  // false: no reference yet (no line drawn; markLabel says why, e.g. "usual: after 30 min")
    std::string markLabel; // "busy above 25%", "your usual -112"
    std::string note;      // one plain line under it
    bool have = false;     // false: drawn as "not known yet"
};
struct Mix {
    std::vector<MixSlice> slices; // the busiest first
    uint64_t windowS = 0;         // the time the counts cover (for the centre label)
    std::vector<Gauge> gauges;    // up to kGauges
};
constexpr int kMixSlices = 7, kGauges = 3;

// ---- traffic, 24 h ----
struct Traffic {
    std::array<uint32_t, 24> direct{}, one{}, more{}; // packets an hour by how they reached us; [23] = this hour
    std::array<int16_t, 24> noise{};                  // noise floor dBm for that hour; 0 = no reading
    int nowHour = 0;                                  // the clock hour of [23], as Heat
};

class RadarChart
{
  public:
    RadarChart() = default;
    ~RadarChart();
    RadarChart(const RadarChart &) = delete;
    RadarChart &operator=(const RadarChart &) = delete;
    lv_obj_t *create(lv_obj_t *parent, int w, int h, const Style &s);
    void set(const Radar &r);
    Pick pick(int x, int y) const; // x, y on the screen
    lv_obj_t *obj() const { return o; }

  private:
    static void onDraw(lv_event_t *e);
    void draw(lv_layer_t *layer, const lv_area_t &a);
    HitMap<2 * kRadarNodes> hits; // marks (part 0) and their labels (1), index into data.nodes
    lv_obj_t *o = nullptr;
    Style st;
    Radar data;             // the nodes it draws (no position, too far or past kRadarNodes: left out)
    uint32_t notShown = 0;  // how many set() left out, for the "N not shown" note (part of the change check)
};

class MixChart
{
  public:
    MixChart() = default;
    ~MixChart();
    MixChart(const MixChart &) = delete;
    MixChart &operator=(const MixChart &) = delete;
    lv_obj_t *create(lv_obj_t *parent, int w, int h, const Style &s);
    void set(const Mix &m);
    const Mix &shown() const { return data; } // what it draws (set() may merge the quietest into Other)
    Pick pick(int x, int y) const; // x, y on the screen
    lv_obj_t *obj() const { return o; }

  private:
    static void onDraw(lv_event_t *e);
    void draw(lv_layer_t *layer, const lv_area_t &a);
    HitMap<kMixSlices> rows;      // the legend rows, index into data.slices
    int dCx = 0, dCy = 0, dR = 0, dRing = 0, dN = 0; // the donut, relative to the object (dR 0: none drawn)
    std::array<int, kMixSlices> dStart{}, dSweep{};   // each slice's arc, degrees clockwise from 3 o'clock
    lv_obj_t *o = nullptr;
    Style st;
    Mix data;
};

class TrafficChart
{
  public:
    TrafficChart() = default;
    ~TrafficChart();
    TrafficChart(const TrafficChart &) = delete;
    TrafficChart &operator=(const TrafficChart &) = delete;
    lv_obj_t *create(lv_obj_t *parent, int w, int h, const Style &s);
    void set(const Traffic &t);
    Pick pick(int x, int y) const; // x, y on the screen
    lv_obj_t *obj() const { return o; }

  private:
    static void onDraw(lv_event_t *e);
    void draw(lv_layer_t *layer, const lv_area_t &a);
    int gX1 = 0, gW = 0, gY1 = 0, gY2 = 0;     // the plot, relative to the object (gW 0: not drawn)
    std::array<std::array<int, 24>, 3> gTop{};  // each layer's top edge per hour (relative y)
    lv_obj_t *o = nullptr;
    Style st;
    Traffic data;
};

class FlowChart
{
  public:
    FlowChart() = default;
    ~FlowChart(); // detaches from its object (zero_insights.cpp), so a chart gone before its object is never drawn
    FlowChart(const FlowChart &) = delete; // its object points at this one: never copied
    FlowChart &operator=(const FlowChart &) = delete;
    lv_obj_t *create(lv_obj_t *parent, int w, int h, const Style &s); // the chart's object, w x h px
    void set(const Flow &f);
    Pick pick(int x, int y) const; // x, y on the screen
    lv_obj_t *obj() const { return o; }

  private:
    static void onDraw(lv_event_t *e);
    void draw(lv_layer_t *layer, const lv_area_t &a);
    HitMap<kFlowSenders + kFlowCarriers + 1> hits; // senders (part 0, index into data.senders), carriers (1), you (2)
    lv_obj_t *o = nullptr;
    Style st;
    Flow data;
};

class HeatChart
{
  public:
    HeatChart() = default;
    ~HeatChart(); // detaches from its object (zero_insights.cpp), so a chart gone before its object is never drawn
    HeatChart(const HeatChart &) = delete; // its object points at this one: never copied
    HeatChart &operator=(const HeatChart &) = delete;
    lv_obj_t *create(lv_obj_t *parent, int w, int h, const Style &s);
    void set(const Heat &h);
    Pick pick(int x, int y) const; // x, y on the screen
    lv_obj_t *obj() const { return o; }

  private:
    static void onDraw(lv_event_t *e);
    void draw(lv_layer_t *layer, const lv_area_t &a);
    int gX1 = 0, gX = 0, gW = 0, gY = 0, gPitch = 0, gRows = 0, gX2 = 0; // the grid, relative (gRows 0: none)
    lv_obj_t *o = nullptr;
    Style st;
    Heat data;
};

class QualityChart
{
  public:
    QualityChart() = default;
    ~QualityChart(); // detaches from its object (zero_insights.cpp), so a chart gone before its object is never drawn
    QualityChart(const QualityChart &) = delete; // its object points at this one: never copied
    QualityChart &operator=(const QualityChart &) = delete;
    lv_obj_t *create(lv_obj_t *parent, int w, int h, const Style &s);
    void set(const std::vector<QPoint> &pts);
    // the radio's spreading factor: the decode limit line and the "at the edge" zone sit at Semtech's SNR floor for
    // it (SF5 -2.5 dB ... SF12 -20 dB, 2.5 dB a step). Out-of-range values are clamped; redraws only on a change
    void setSf(int sf);
    Pick pick(int x, int y) const; // x, y on the screen
    lv_obj_t *obj() const { return o; }

  private:
    static void onDraw(lv_event_t *e);
    void draw(lv_layer_t *layer, const lv_area_t &a);
    HitMap<2 * kQPoints> hits; // bubbles (part 0) and their labels (1), index into data
    lv_obj_t *o = nullptr;
    Style st;
    std::vector<QPoint> data;
    int sf = 7;
};

// Each create() must also catch LV_EVENT_DELETE on its object and set o = nullptr, so set() and the destructor
// never touch a deleted object; the destructor removes the chart's callbacks from an object that's still alive.
//
// shared helpers (zero_insights.cpp): a name fit for the screen (well-formed UTF-8 only: control characters dropped,
// a broken, overlong or surrogate sequence made '?'; cut on a whole character to at most maxBytes, "..." added when
// cut), and the equality set() uses to skip unchanged data
std::string screenName(const std::string &s, size_t maxBytes);
// the name with every character the font (and its fallbacks) has no glyph for left out, so a name never shows a hollow
// box; spaces at either end trimmed and runs of them made one. Meant for screenName's output (well-formed UTF-8);
// a broken sequence is dropped
std::string fontSafe(const std::string &s, const lv_font_t *font);
// text for a label in that font: each character it can't draw becomes its plain look-alike (fancy letters to plain
// ones, accents dropped, curly quotes and dashes to ASCII, a middle dot to the bullet) or is left out, so nothing shows
// a hollow box; spaces and newlines are kept. Plain ASCII comes back as it is. A broken UTF-8 sequence is dropped
std::string tvText(const char *s, const lv_font_t *font);
bool same(const Flow &a, const Flow &b);
bool same(const Heat &a, const Heat &b);
bool same(const std::vector<QPoint> &a, const std::vector<QPoint> &b);
bool same(const Radar &a, const Radar &b);
bool same(const Mix &a, const Mix &b);
bool same(const Traffic &a, const Traffic &b);

} // namespace ins
} // namespace hz
