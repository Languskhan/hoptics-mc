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
    int scale = 1; // px per design unit: a 1920x1080 TV is 2 (the dashboard's px())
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
    int rssi = 0;     // dBm (its average); 0: unknown, not drawn
    int snr4 = 0;     // SNR in quarter dB (as MeshCore reports it)
    uint32_t packets = 0;
    int hops = -1;    // 0 direct, 1, 2, 3+; -1 unknown
    bool repeater = false;
};
constexpr int kQPoints = 40;

class FlowChart
{
  public:
    FlowChart() = default;
    ~FlowChart(); // detaches from its object (zero_insights.cpp), so a chart gone before its object is never drawn
    FlowChart(const FlowChart &) = delete; // its object points at this one: never copied
    FlowChart &operator=(const FlowChart &) = delete;
    lv_obj_t *create(lv_obj_t *parent, int w, int h, const Style &s); // the chart's object, w x h px
    void set(const Flow &f);
    lv_obj_t *obj() const { return o; }

  private:
    static void onDraw(lv_event_t *e);
    void draw(lv_layer_t *layer, const lv_area_t &a);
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
    lv_obj_t *obj() const { return o; }

  private:
    static void onDraw(lv_event_t *e);
    void draw(lv_layer_t *layer, const lv_area_t &a);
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
    lv_obj_t *obj() const { return o; }

  private:
    static void onDraw(lv_event_t *e);
    void draw(lv_layer_t *layer, const lv_area_t &a);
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
bool same(const Flow &a, const Flow &b);
bool same(const Heat &a, const Heat &b);
bool same(const std::vector<QPoint> &a, const std::vector<QPoint> &b);

} // namespace ins
} // namespace hz
