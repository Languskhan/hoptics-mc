// Hoptics Zero: the HDMI dashboard. MIT licence, see LICENSE.
#include "zero_dash.h"
#include "zero_model.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <unistd.h>

// emoji in names (Noto Emoji), falling back to Montserrat for everything else: 12-16 px from the main UI, 18 and 24 px
// for the dashboard (zero/fonts)
LV_FONT_DECLARE(hx_emoji_12)
LV_FONT_DECLARE(hx_emoji_14)
LV_FONT_DECLARE(hx_emoji_18)
LV_FONT_DECLARE(hx_emoji_24)

namespace hz
{

namespace
{
// Hoptics Midnight / Glass
const lv_color_t BG = lv_color_hex(0x0A0F14), BAR = lv_color_hex(0x0E151C), CARD = lv_color_hex(0x131B24),
                 LINE = lv_color_hex(0x243141), TEXT = lv_color_hex(0xE6EDF3), MUTED = lv_color_hex(0x8695A5),
                 CYAN = lv_color_hex(0x22D3EE), GREEN = lv_color_hex(0x34D399),
                 AMBER = lv_color_hex(0xFBBF24), RED = lv_color_hex(0xF87171), BLUE = lv_color_hex(0x60A5FA),
                 VIOLET = lv_color_hex(0xA78BFA), MINT = lv_color_hex(0x6EE7B7);

lv_obj_t *label(lv_obj_t *parent, const lv_font_t *f, lv_color_t c, const char *t)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_text(l, t);
    return l;
}

void setText(lv_obj_t *l, const char *t) // only when it changed: no redraw for nothing
{
    if (!l)
        return;
    // what the label's font can't draw becomes a plain look-alike or is left out: never a hollow box
    const std::string v = ins::tvText(t, lv_obj_get_style_text_font(l, LV_PART_MAIN));
    if (strcmp(lv_label_get_text(l), v.c_str()) != 0)
        lv_label_set_text(l, v.c_str());
}

// the first of these that fits the label's width (else the last one)
void setFit(lv_obj_t *l, std::initializer_list<std::string> v)
{
    if (!l)
        return;
    const lv_font_t *f = lv_obj_get_style_text_font(l, LV_PART_MAIN);
    const int32_t room = lv_obj_get_style_width(l, LV_PART_MAIN);
    for (const std::string &s : v) {
        lv_point_t sz;
        lv_text_get_size(&sz, ins::tvText(s.c_str(), f).c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (sz.x <= room || &s == v.end() - 1)
            return setText(l, s.c_str());
    }
}

std::string ago(uint32_t now, uint32_t t)
{
    if (!t || !now || t > now)
        return "now";
    const uint32_t d = now - t;
    char b[16];
    if (d < 60)
        snprintf(b, sizeof(b), "%us", (unsigned)d);
    else if (d < 3600)
        snprintf(b, sizeof(b), "%um", (unsigned)(d / 60));
    else
        snprintf(b, sizeof(b), "%uh", (unsigned)(d / 3600));
    return b;
}

std::string readSmall(const char *path)
{
    char b[512] = {};
    if (FILE *f = fopen(path, "re")) {
        size_t n = fread(b, 1, sizeof(b) - 1, f);
        b[n] = 0;
        fclose(f);
    }
    return b;
}

// our own packet log: "key":value, value a number or a "string"; false when the key isn't there
bool jsonStr(const char *line, size_t n, const char *key, std::string &out)
{
    char k[24];
    snprintf(k, sizeof(k), "\"%s\":\"", key);
    const char *p = (const char *)memmem(line, n, k, strlen(k));
    if (!p)
        return false;
    p += strlen(k);
    out.clear();
    for (const char *e = line + n; p < e && *p != '"' && out.size() < 64; p++) {
        if (*p == '\\' && p + 1 < e)
            p++;
        if ((unsigned char)*p >= 0x20)
            out += *p;
    }
    return true;
}
bool jsonNum(const char *line, size_t n, const char *key, double &out)
{
    char k[24];
    snprintf(k, sizeof(k), "\"%s\":", key);
    const char *p = (const char *)memmem(line, n, k, strlen(k));
    if (!p)
        return false;
    p += strlen(k);
    char b[24];
    size_t i = 0;
    for (const char *e = line + n; p < e && i < sizeof(b) - 1 && (isdigit((unsigned char)*p) || *p == '-' || *p == '.'); p++)
        b[i++] = *p;
    b[i] = 0;
    if (!i)
        return false;
    out = strtod(b, nullptr);
    return true;
}

// "ab12" -> bytes (at most cap); false on anything but an even run of hex digits that fits
bool unhexTo(const std::string &s, uint8_t *out, size_t cap, size_t &n)
{
    n = 0;
    if (s.size() % 2 || s.size() / 2 > cap)
        return false;
    for (size_t i = 0; i < s.size(); i += 2) {
        int v = 0;
        for (size_t k = 0; k < 2; k++) {
            const char c = s[i + k];
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) {
                n = 0;
                return false;
            }
            v = v * 16 + d;
        }
        out[n++] = (uint8_t)v;
    }
    return true;
}

const char *shortType(const std::string &t)
{
    return t == "ADVERT" ? "ADV" : t == "GROUP_TEXT" ? "GROUP" : t == "GROUP_DATA" ? "GDATA" : t == "ANON_REQ" ? "ANON" : t == "MULTIPART" ? "MULTI"
           : t == "CONTROL" ? "CTRL" : t == "TELEMETRY" ? "TELEM" : t == "POSITION" ? "POS" : t == "NODEINFO" ? "NODE"
           : t == "TRACEROUTE" ? "TRACE" : t == "NEIGHBORINFO" ? "NEIGH" : t == "ENCRYPTED" ? "CRYPT" : t.c_str();
}
} // namespace

// ---- widgets ----
lv_obj_t *Dashboard::card(lv_obj_t *parent, int x, int y, int w, int h, const char *title, lv_color_t accent)
{
    // Hoptics Glass: a dark card the background shows through a little, a rounder corner, a thin rim in the card's
    // accent, and a slim accent stripe along the top
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_remove_style_all(c);
    lv_obj_set_pos(c, px(x), px(y));
    lv_obj_set_size(c, px(w), px(h));
    lv_obj_set_style_bg_color(c, CARD, 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_80, 0);
    lv_obj_set_style_radius(c, px(12), 0);
    lv_obj_set_style_border_width(c, px(1) < 1 ? 1 : px(1), 0);
    lv_obj_set_style_border_color(c, lv_color_mix(accent, LINE, 110), 0);
    lv_obj_set_style_pad_all(c, px(8), 0);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *stripe = lv_obj_create(c);
    lv_obj_remove_style_all(stripe);
    lv_obj_set_size(stripe, px(w) - 2 * px(8) - 2 * px(12), px(2) < 2 ? 2 : px(2));
    lv_obj_set_pos(stripe, px(12), -px(8));
    lv_obj_set_style_bg_color(stripe, accent, 0);
    lv_obj_set_style_bg_opa(stripe, LV_OPA_70, 0);
    if (title) {
        lv_obj_t *t = label(c, fSmall, MUTED, title);
        lv_obj_set_pos(t, 0, px(1));
        lv_obj_set_style_text_letter_space(t, 1, 0);
    }
    return c;
}

Dashboard::Tile Dashboard::tile(lv_obj_t *parent, int x, int y, int w, int h, const char *title, lv_color_t accent,
                                lv_color_t valColor)
{
    lv_obj_t *c = card(parent, x, y, w, h, title, accent);
    Tile t;
    t.val = label(c, h >= 80 ? fValue : fValueS, valColor, "-");
    lv_obj_set_pos(t.val, 0, px(16));
    t.sub = label(c, fSmall, MUTED, "");
    lv_obj_set_width(t.sub, px(w - 16));
    lv_label_set_long_mode(t.sub, LV_LABEL_LONG_CLIP);
    lv_obj_align(t.sub, LV_ALIGN_BOTTOM_LEFT, 0, px(2));
    return t;
}

Dashboard::Rows Dashboard::list(lv_obj_t *parent, int x, int y, int w, int h, const char *title, lv_color_t accent, int rows)
{
    lv_obj_t *c = card(parent, x, y, w, h, title, accent);
    Rows r;
    const int rowH = (h - 34) / rows;
    for (int i = 0; i < rows; i++) {
        lv_obj_t *l = label(c, fList, TEXT, "");
        lv_obj_set_pos(l, -px(3), px(19 + i * rowH));
        lv_obj_set_width(l, px(w - 10));
        lv_obj_set_style_pad_hor(l, px(3), 0);
        lv_obj_set_style_pad_ver(l, 1, 0);
        lv_obj_set_style_radius(l, px(4), 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
        r.r.push_back(l);
    }
    return r;
}

lv_obj_t *Dashboard::chart(lv_obj_t *c, int w, int h, lv_chart_type_t type)
{
    lv_obj_t *ch = lv_chart_create(c);
    lv_obj_set_pos(ch, 0, px(22));
    lv_obj_set_size(ch, px(w - 16), px(h - 34));
    lv_chart_set_type(ch, type);
    lv_obj_set_style_bg_opa(ch, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ch, 0, 0);
    lv_obj_set_style_line_color(ch, LINE, LV_PART_MAIN);
    lv_obj_set_style_line_opa(ch, LV_OPA_60, LV_PART_MAIN);
    lv_obj_set_style_pad_all(ch, 0, 0);
    lv_chart_set_div_line_count(ch, 3, 0);
    return ch;
}

// the scale round a chart: its top and bottom values on the left, its time under it. The chart makes room
Dashboard::Axes Dashboard::axes(lv_obj_t *ch, int left, int right, const char *hi, const char *lo, const char *from)
{
    lv_obj_t *c = lv_obj_get_parent(ch);
    const int x = px(left), y = px(22), gap = px(3), w = (int)lv_obj_get_style_width(ch, LV_PART_MAIN) - x - px(right),
              h = (int)lv_obj_get_style_height(ch, LV_PART_MAIN) - px(12) - gap, lh = lv_font_get_line_height(fSmall);
    lv_obj_set_pos(ch, x, y);
    lv_obj_set_size(ch, w, h);
    lv_obj_set_style_outline_pad(ch, 0, LV_STATE_FOCUSED); // the highlight close round it, clear of the scale and the times
    auto put = [&](const char *t, int lx, int ly, int lw, lv_text_align_t al) {
        lv_obj_t *l = label(c, fSmall, MUTED, t);
        lv_obj_set_pos(l, lx, ly);
        lv_obj_set_size(l, lw, lh);
        lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_align(l, al, 0);
        return l;
    };
    Axes a;
    a.hi = put(hi, 0, y - px(1), x - px(4), LV_TEXT_ALIGN_RIGHT);
    a.lo = put(lo, 0, y + h - lh + px(1), x - px(4), LV_TEXT_ALIGN_RIGHT);
    a.from = put(from, x, y + h + gap, w / 2, LV_TEXT_ALIGN_LEFT);
    put("now", x + w / 2, y + h + gap, w - w / 2, LV_TEXT_ALIGN_RIGHT);
    return a;
}

void Dashboard::sizeFor(int w, int h, int &dw, int &dh)
{
    dw = w > 1920 ? 1920 : w;
    dh = h > 1080 ? 1080 : h;
    if (dw * 9 > dh * 16) // keep 16:9 (the layout's shape), centred
        dw = dh * 16 / 9;
    else
        dh = dw * 9 / 16;
}

// ---- the two layouts ----
void Dashboard::build(bool split)
{
    lv_display_t *prev = lv_display_get_default();
    lv_display_set_default(disp);
    lv_obj_t *old = scr;
    msgKeep(); // a half-written message outlives the layout
    oldActions.swap(actions); // the old screen's controls keep theirs until it is deleted, below
    actions.clear();
    for (auto &f : focusable)
        f.clear();
    focused = nullptr;
    scr = lv_obj_create(nullptr);
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_color(scr, BG, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_image_src(scr, &bgImg, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    ui = Ui();
    ui.split = split;
    wf.forget(); // its canvas goes with the old screen
    fList = split ? fSmall : fBody;

    buildHeader();
    for (int p = 0; p < P_COUNT; p++) { // the pages, one shown at a time under the header
        lv_obj_t *o = lv_obj_create(scr);
        lv_obj_remove_style_all(o);
        lv_obj_set_size(o, W, H);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_move_to_index(o, 0); // under the header
        pageObj[p] = o;
    }
    lv_obj_t *pg = pageObj[P_DECK];

    if (!split) { // MeshCore across the whole screen
        const int tw = (960 - 12 * 6) / 5;
        section(12, 44, 936, "MESHCORE", CYAN, MC);
        ui.mcPackets = tile(pg, 12, 66, tw, 80, "PACKETS 24H", CYAN, CYAN);
        ui.mcNodes = tile(pg, 24 + tw, 66, tw, 80, "NODES HEARD 24H", GREEN, GREEN);
        ui.mcNoise = tile(pg, 36 + 2 * tw, 66, tw, 80, "NOISE FLOOR", AMBER, AMBER);
        ui.mcSignal = tile(pg, 48 + 3 * tw, 66, tw, 80, "LAST SIGNAL", BLUE, CYAN);
        ui.mcAir = tile(pg, 60 + 4 * tw, 66, tw, 80, "TX AIRTIME", VIOLET, lv_color_hex(0xC4B5FD));
        const int cw = (960 - 36) / 2;
        lv_obj_t *c1 = card(pg, 12, 156, cw, 168, "PACKETS PER MINUTE, LAST HOUR", CYAN);
        ui.mcRate = chart(c1, cw, 168, LV_CHART_TYPE_BAR);
        if (sdrOn) {
            waterfallCard(24 + cw, 156, cw, 168);
        } else {
            lv_obj_t *c2 = card(pg, 24 + cw, 156, cw, 168, "NOISE FLOOR, LAST 24 HOURS (dBm)", AMBER);
            ui.noiseChart = chart(c2, cw, 168, LV_CHART_TYPE_LINE);
            ui.noiseNote = label(c2, fSmall, MUTED, "");
            lv_obj_align(ui.noiseNote, LV_ALIGN_TOP_RIGHT, 0, px(1));
        }
        const int lw = (960 - 48) / 3;
        ui.mcMost = list(pg, 12, 336, lw + 60, 192, "MOST HEARD, 24H", GREEN, 8);
        ui.mcHops = list(pg, 24 + lw + 60, 336, lw - 60, 192, "HEARD THROUGH, SINCE START", BLUE, 8);
        ui.mcLive = list(pg, 36 + 2 * lw, 336, lw, 192, "LIVE", VIOLET, 8);
    } else { // MeshCore on the left, Meshtastic on the right
        const int colW = (960 - 36) / 2, x0 = 12, x1 = 24 + colW;
        const int tw = (colW - 16) / 3;
        section(x0, 44, colW, "MESHCORE", CYAN, MC);
        section(x1, 44, colW, "MESHTASTIC", GREEN, MT);
        // tiles, two rows of three
        ui.mcPackets = tile(pg, x0, 68, tw, 70, "PACKETS 24H", CYAN, CYAN);
        ui.mcNodes = tile(pg, x0 + tw + 8, 68, tw, 70, "NODES 24H", CYAN, CYAN);
        ui.mcNoise = tile(pg, x0 + 2 * (tw + 8), 68, tw, 70, "NOISE FLOOR", AMBER, AMBER);
        ui.mcSignal = tile(pg, x0, 144, tw, 70, "LAST SIGNAL", BLUE, CYAN);
        ui.mcAir = tile(pg, x0 + tw + 8, 144, tw, 70, "TX AIRTIME", VIOLET, lv_color_hex(0xC4B5FD));
        ui.mcContacts = tile(pg, x0 + 2 * (tw + 8), 144, tw, 70, "CONTACTS", CYAN, TEXT);
        ui.mtPackets = tile(pg, x1, 68, tw, 70, "PACKETS 24H", GREEN, GREEN);
        ui.mtNodes = tile(pg, x1 + tw + 8, 68, tw, 70, "NODES 24H", GREEN, GREEN);
        ui.mtUtil = tile(pg, x1 + 2 * (tw + 8), 68, tw, 70, "CHANNEL USE", AMBER, AMBER);
        ui.mtNoise = tile(pg, x1, 144, tw, 70, "RADIO NOISE", AMBER, MINT);
        ui.mtBattery = tile(pg, x1 + tw + 8, 144, tw, 70, "NODE BATTERY", BLUE, MINT);
        ui.mtRelay = tile(pg, x1 + 2 * (tw + 8), 144, tw, 70, "RELAYED", VIOLET, lv_color_hex(0xC4B5FD));
        // charts
        const int rw = colW * 2 / 3 - 4, nw = colW - rw - 8;
        if (sdrOn) {
            waterfallCard(x0, 222, colW, 112);
        } else {
            lv_obj_t *c1 = card(pg, x0, 222, rw, 112, "PER MINUTE, LAST HOUR", CYAN);
            ui.mcRate = chart(c1, rw, 112, LV_CHART_TYPE_BAR);
            lv_obj_t *c2 = card(pg, x0 + rw + 8, 222, nw, 112, "NOISE 24H, dBm", AMBER);
            ui.noiseChart = chart(c2, nw, 112, LV_CHART_TYPE_LINE);
        }
        lv_obj_t *c3 = card(pg, x1, 222, colW, 112, "PER MINUTE, LAST HOUR", GREEN);
        ui.mtRate = chart(c3, colW, 112, LV_CHART_TYPE_BAR);
        // lists, three each
        const int lw = (colW - 16) / 3;
        ui.mcMost = list(pg, x0, 342, lw + 20, 186, "MOST HEARD", CYAN, 8);
        ui.mcHops = list(pg, x0 + lw + 28, 342, lw - 30, 186, "VIA, SINCE START", BLUE, 8);
        ui.mcLive = list(pg, x0 + 2 * lw + 6, 342, lw + 10, 186, "LIVE", VIOLET, 8);
        ui.mtMost = list(pg, x1, 342, lw + 20, 186, "MOST HEARD", GREEN, 8);
        ui.mtTypes = list(pg, x1 + lw + 28, 342, lw - 30, 186, "TYPES 24H", AMBER, 8);
        ui.mtLive = list(pg, x1 + 2 * lw + 6, 342, lw + 10, 186, "LIVE", MINT, 8);
    }
    // chart styling shared by both layouts
    for (lv_obj_t *ch : {ui.mcRate, ui.mtRate}) {
        if (!ch)
            continue;
        lv_chart_set_point_count(ch, 60);
        lv_obj_set_style_pad_column(ch, px(2), 0);
        lv_obj_set_style_radius(ch, px(2), LV_PART_ITEMS);
    }
    lv_obj_t *rates[2] = {ui.mcRate, ui.mtRate};
    for (int w = 0; w < 2; w++)
        if (rates[w])
            ui.rateAx[w] = axes(rates[w], 26, 0, "", "0", "");
    if (ui.mcRate)
        ui.serMc = lv_chart_add_series(ui.mcRate, CYAN, LV_CHART_AXIS_PRIMARY_Y);
    if (ui.mtRate)
        ui.serMt = lv_chart_add_series(ui.mtRate, GREEN, LV_CHART_AXIS_PRIMARY_Y);
    if (ui.noiseChart) {
        lv_chart_set_point_count(ui.noiseChart, 288);
        lv_chart_set_range(ui.noiseChart, LV_CHART_AXIS_PRIMARY_Y, -125, -60);
        axes(ui.noiseChart, 26, 0, "-60", "-125", "24 h ago");
        lv_obj_set_style_size(ui.noiseChart, 0, 0, LV_PART_INDICATOR);
        lv_obj_set_style_line_width(ui.noiseChart, px(2), LV_PART_ITEMS);
        ui.serNoise = lv_chart_add_series(ui.noiseChart, AMBER, LV_CHART_AXIS_PRIMARY_Y);
    }

    deckControls();
    buildNodes();
    buildNode();
    buildMsgs();
    buildInsights();
    buildPackets();
    buildTeam();
    buildReach();
    buildNodeMap();
    lv_screen_load(scr);
    if (old)
        lv_obj_delete(old);
    oldActions.clear();
    lv_display_set_default(prev);
    renderAt = 0;
    rateSig = noiseSig = nodeSig = 0;
    mSig.clear();
    nodesShownVer = ~0u;
    show(page, false);
}

// the waterfall card: the picture, and under it the frequencies at its edges and centre
void Dashboard::waterfallCard(int x, int y, int w, int h)
{
    char t[64];
    snprintf(t, sizeof(t), "WATERFALL  %.3f MHz  %d kHz WIDE", sdrCenter, sdrRate / 1000);
    lv_obj_t *c = card(pageObj[P_DECK], x, y, w, h, t, MINT);
    ui.wfNote = label(c, fSmall, MUTED, "RTL-SDR");
    lv_obj_align(ui.wfNote, LV_ALIGN_TOP_RIGHT, 0, px(1));
    const int top = px(22), axis = px(14), cw = px(w) - 2 * px(8), ch = px(h) - 2 * px(8) - top - axis;
    wf.create(c, cw, ch);
    wf.setMinRedraw(200); // 5 a second: smooth to the eye, and the pointer keeps moving freely
    lv_obj_set_pos(wf.obj(), 0, top);
    const double half = sdrRate / 2e6;
    const double fs[3] = {sdrCenter - half, sdrCenter, sdrCenter + half};
    const lv_align_t al[3] = {LV_ALIGN_BOTTOM_LEFT, LV_ALIGN_BOTTOM_MID, LV_ALIGN_BOTTOM_RIGHT};
    for (int i = 0; i < 3; i++) {
        snprintf(t, sizeof(t), "%.3f", fs[i]);
        lv_obj_t *l = label(c, fSmall, i == 1 ? MINT : MUTED, t);
        lv_obj_align(l, al[i], 0, px(4));
    }
}

void Dashboard::setSdr(bool on, double centerMHz, int rate)
{
    if (on == sdrOn && (!on || (centerMHz == sdrCenter && rate == sdrRate)))
        return;
    sdrOn = on;
    sdrCenter = centerMHz;
    sdrRate = rate;
    if (scr)
        build(ui.split);
}

void Dashboard::sdrLine(const float *db, int n, float floor)
{
    if (!scr || !sdrOn)
        return;
    wf.line(db, n, floor, sdrMark);
    sdrMark = 0;
}

void Dashboard::begin(lv_display_t *d, const std::string &dataDir)
{
    disp = d;
    W = lv_display_get_horizontal_resolution(d);
    H = lv_display_get_vertical_resolution(d);
    // fonts for this size: 1080p gets the big ones (crisp, nothing scaled up)
    const bool big = H >= 900, mid = H >= 700;
    // (names and packet text use these two, so they carry emoji)
    fSmall = big ? &hx_emoji_18 : mid ? &hx_emoji_14 : &hx_emoji_12;
    fBody = big ? &hx_emoji_24 : mid ? &hx_emoji_18 : &hx_emoji_14;
    fHead = big ? &lv_font_montserrat_32 : mid ? &lv_font_montserrat_24 : &lv_font_montserrat_20;
    fValue = big ? &lv_font_montserrat_48 : mid ? &lv_font_montserrat_40 : &lv_font_montserrat_28;
    fValueS = big ? &lv_font_montserrat_40 : mid ? &lv_font_montserrat_32 : &lv_font_montserrat_24;

    // the aurora: dark navy, a cyan glow low on the left and a violet one high on the right, dithered so the
    // 16-bit screen shows no bands. Made once, here
    bgPixels.assign((size_t)W * H * 2, 0);
    uint16_t *pxl = (uint16_t *)bgPixels.data();
    static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const float u = (float)x / W, v = (float)y / H;
            const float c1 = std::max(0.f, 1.f - ((u - .18f) * (u - .18f) * 3.f + (v - .95f) * (v - .95f) * 4.f));
            const float c2 = std::max(0.f, 1.f - ((u - .85f) * (u - .85f) * 3.5f + (v - .05f) * (v - .05f) * 5.f));
            const float r = 10 + 34 * c2 * c2 + 6 * c1, g = 15 + 60 * c1 * c1 + 10 * c2, b = 20 + 70 * c1 * c1 + 80 * c2 * c2;
            const float t = bayer[y & 3][x & 3] / 16.f;
            const int R = std::min(31, (int)(r / 8.f + t)), G = std::min(63, (int)(g / 4.f + t)), B = std::min(31, (int)(b / 8.f + t));
            pxl[(size_t)y * W + x] = (uint16_t)(R << 11 | G << 5 | B);
        }
    bgImg.header.magic = LV_IMAGE_HEADER_MAGIC;
    bgImg.header.cf = LV_COLOR_FORMAT_RGB565;
    bgImg.header.w = (uint32_t)W;
    bgImg.header.h = (uint32_t)H;
    bgImg.header.stride = (uint32_t)W * 2;
    bgImg.data = bgPixels.data();
    bgImg.data_size = (uint32_t)bgPixels.size();

    initDashStyles(px(2) < 2 ? 2 : px(2));
    // the pointer: a mouse moves it (mouseMove), shown only while the mouse is in use
    {
        const int cw = std::max(14, px(13)), chh = std::max(21, px(20)); // 26x40 on 1080p: easy to find across a room
        cursorPx.assign((size_t)cw * chh * 4, 0);
        for (int y = 0; y < chh; y++)
            for (int x = 0; x < cw; x++) {
                // an arrow: the left edge straight down, the right edge on a slope, a dark rim round white
                const int edge = y * cw / chh; // the slope's x on this row
                const bool in = x <= edge && y < chh - std::max(0, x - edge);
                if (!in)
                    continue;
                const bool rim = x == 0 || x >= edge - 1 || y >= chh - 2;
                uint8_t *p = &cursorPx[((size_t)y * cw + x) * 4];
                const uint8_t v = rim ? 0x10 : 0xF2;
                p[0] = p[1] = p[2] = v; // BGRA
                p[3] = 0xFF;
            }
        cursorImg.header.magic = LV_IMAGE_HEADER_MAGIC;
        cursorImg.header.cf = LV_COLOR_FORMAT_ARGB8888;
        cursorImg.header.w = (uint32_t)cw;
        cursorImg.header.h = (uint32_t)chh;
        cursorImg.header.stride = (uint32_t)cw * 4;
        cursorImg.data = cursorPx.data();
        cursorImg.data_size = (uint32_t)cursorPx.size();
        ptX = W / 2, ptY = H / 2;
        ptr = lv_indev_create();
        lv_indev_set_type(ptr, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(ptr, readPointer);
        lv_indev_set_user_data(ptr, this);
        lv_indev_set_display(ptr, d);
        // LVGL 9.6 looks for what a released pointer is over on the default display, not on the pointer's own. So the TV
        // is the default while its mouse is read; what a click then does (act()) has the Zero's screen as default again
        lv_timer_set_cb(lv_indev_get_read_timer(ptr), [](lv_timer_t *t) {
            lv_indev_t *in = (lv_indev_t *)lv_timer_get_user_data(t);
            Dashboard *self = (Dashboard *)lv_indev_get_user_data(in);
            self->homeDisp = lv_display_get_default();
            lv_display_set_default(self->disp);
            lv_indev_read(in);
            lv_display_set_default(self->homeDisp);
            self->homeDisp = nullptr;
        });
        cursor = lv_image_create(lv_display_get_layer_sys(d));
        lv_image_set_src(cursor, &cursorImg);
        lv_obj_remove_flag(cursor, LV_OBJ_FLAG_CLICKABLE);
        lv_indev_set_cursor(ptr, cursor);
        lv_obj_add_flag(cursor, LV_OBJ_FLAG_HIDDEN);
    }

    wantSplit = model.meshtasticUp();
    build(wantSplit);

    // the last 24 hours, read back from the packet log (today's file and yesterday's)
    const uint32_t now = (uint32_t)time(nullptr), since = now > 86400 ? now - 86400 : 0;
    for (int back = 1; back >= 0; back--) {
        const time_t day = (time_t)now - back * 86400;
        tm g;
        gmtime_r(&day, &g);
        char name[32];
        strftime(name, sizeof(name), "%Y-%m-%d.jsonl", &g);
        const std::string path = dataDir + "/packets/" + name;
        int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0)
            continue;
        FILE *f = fdopen(fd, "r");
        if (!f) {
            close(fd);
            continue;
        }
        char line[1024];
        for (int n = 0; n < 400000 && fgets(line, sizeof(line), f); n++)
            logLine(line, strnlen(line, sizeof(line)), since);
        fclose(f);
    }
}

// ---- history ----
bool Dashboard::logLine(const char *line, size_t n, uint32_t since)
{
    double t = 0, rssi = 0, snr = 0, hs = 1, hops = -1, len = 0, lat = 0, lon = 0;
    std::string type, name, path, route, via, hash, key;
    if (!jsonNum(line, n, "t", t) || t < since || t > 4e9 || !jsonStr(line, n, "type", type) || type.empty())
        return false;
    jsonStr(line, n, "name", name);
    jsonStr(line, n, "path", path);
    jsonNum(line, n, "rssi", rssi);
    jsonNum(line, n, "snr", snr);
    jsonNum(line, n, "hs", hs);
    jsonNum(line, n, "hops", hops);
    jsonStr(line, n, "route", route);
    jsonStr(line, n, "via", via);
    jsonStr(line, n, "hash", hash);
    jsonStr(line, n, "key", key);
    jsonNum(line, n, "len", len);
    const bool hasPos = jsonNum(line, n, "lat", lat) && jsonNum(line, n, "lon", lon);
    const bool mt = name.rfind("MT ", 0) == 0;
    // a routed MeshCore packet's "hops" is its route's length, not how many repeaters it came through: as live
    // (onPacket), it counts as not known
    if (route == "direct" && !mt)
        hops = -1;
    std::string last;
    const size_t hb = (size_t)std::max(1.0, std::min(3.0, hs)) * 2; // hex characters per hop hash
    if (path.size() >= hb && path.size() % hb == 0)
        last = path.substr(path.size() - hb);
    // the log is ours, but a damaged line must not reach a cast with an out-of-range number
    rssi = std::max(-200.0, std::min(50.0, rssi));
    snr = std::max(-40.0, std::min(40.0, snr));
    hops = std::max(-1.0, std::min(64.0, hops));
    add((uint32_t)t, type, name, (int)rssi, (int)(snr * 4), last, (int)hops, false);
    { // kept whole for the Packets page (no bytes: the log keeps the fields)
        Pk k;
        // as add() has them (the same key finds the same node); cleaned where they're shown
        k.t = (uint32_t)t, k.type = type, k.from = name, k.mt = mt;
        int mtHops = -1;
        k.key = nodeKey(k.from, &mtHops);
        k.hops = mt ? mtHops : (int)hops;
        k.via = via;
        k.rssi = (int)rssi, k.snr4 = (int)(snr * 4), k.direct = route == "direct";
        k.hs = (uint8_t)std::max(1.0, std::min(3.0, hs));
        size_t pb = 0;
        uint8_t pbuf[64];
        if (unhexTo(path, pbuf, sizeof pbuf, pb)) {
            k.pathLen = (uint8_t)std::min<size_t>(63, pb / k.hs);
            memcpy(k.path.data(), pbuf, std::min(pb, k.path.size()));
        }
        k.lastHop = type == "TRACE" || mt ? std::string() : last;
        k.len = (uint16_t)std::max(0.0, std::min(65535.0, len));
        size_t hn = 0;
        k.hasHash = unhexTo(hash, k.hash.data(), k.hash.size(), hn) && hn == k.hash.size();
        k.hasKey = unhexTo(key, k.fromKey.data(), k.fromKey.size(), hn) && hn == k.fromKey.size();
        if (hasPos && lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180 && (lat || lon)) {
            k.hasPos = true;
            k.lat = (int32_t)std::lround(lat * 1e6), k.lon = (int32_t)std::lround(lon * 1e6);
        }
        remember(std::move(k));
    }
    return true;
}

void Dashboard::add(uint32_t t, const std::string &type, const std::string &from, int rssi, int snr4,
                    const std::string &lastHop_, int hops, bool live)
{
    // a TRACE's path holds the SNR each hop measured, not their hashes: there's no last repeater to name in it
    const std::string lastHop = type == "TRACE" ? std::string() : lastHop_;
    const int pr = from.rfind("MT ", 0) == 0 ? MT : MC;
    const uint32_t hour = t / 3600;
    const int hi = (int)(hour % 24);
    // a packet older than the hour its slot holds (a day or more old: a log line out of order) is left out of the
    // hourly counts rather than wiping the newer hour. One dated more than an hour ahead of the clock (a damaged log
    // line, or one written while the clock was set wrong) is left out too: kept, it would hold its slot for days and
    // turn away every real packet of that hour. A slot already holding such an hour (the clock since put back) is
    // stale, and the next packet takes it
    const uint32_t nowH = (uint32_t)time(nullptr) / 3600;
    const bool ahead = hour > nowH + 1;
    if (!ahead && (hourIdx[hi] < hour || hourIdx[hi] > nowH + 1)) { // a new hour in this slot: what it held is old
        hourIdx[hi] = hour;
        for (int p = 0; p < 2; p++) {
            hourCount[p][hi] = 0;
            for (auto &kv : types[p])
                kv.second[hi] = 0;
        }
        for (auto &h : hopCount)
            h[hi] = 0;
    }
    if (!ahead && hourIdx[hi] == hour) {
        hourCount[pr][hi]++;
        // how it reached us, for the Radio view's traffic chart. MeshCore: a flood's path is the repeaters it came
        // through (0: heard straight from the sender); a direct-routed packet (hops -1) follows a route whose length
        // this packet doesn't say, so it isn't counted. Meshtastic: the hop count its label carries (none: direct)
        int how = hops;
        if (pr == MT)
            nodeKey(from, &how);
        if (how >= 0)
            hopCount[(size_t)std::min(how, 2)][hi]++;
        if (types[pr].size() < 40 || types[pr].count(type))
            types[pr][type][hi]++;
    }
    { // the last hour, per minute (the log's lines too, in any order)
        const uint32_t minute = t / 60, nowMin = (uint32_t)time(nullptr) / 60;
        if (minute + 60 > nowMin && minute <= nowMin + 1) {
            auto &m = perMin[minute];
            (pr == MT ? m.second : m.first)++;
            while (!perMin.empty() && perMin.begin()->first + 60 <= nowMin)
                perMin.erase(perMin.begin());
        }
    }
    // the newest few for Live (read back from the log too, so it isn't empty after a restart)
    if (live || t + 3600 > (uint32_t)time(nullptr)) {
        recent[pr].push_front({t, type, from, rssi, pr == MC && hops > 0 ? lastHop : std::string()});
        if (recent[pr].size() > 8)
            recent[pr].pop_back();
    }
    if (!from.empty()) { // names: adverts and Meshtastic senders (without the Meshtastic label's hop count)
        int mtHops = -1;
        const std::string key = nodeKey(from, &mtHops);
        if (pr == MT)
            hops = mtHops;
        if (!key.empty() && (nodes.size() < kNodes || nodes.count(key))) {
            Node &nd = nodes[key];
            const bool newest = t >= nd.last;
            nd.name = key;
            nd.count++;
            nd.hourAdd(t, false);
            nd.first = nd.first ? std::min(nd.first, t) : t;
            nd.last = std::max(nd.last, t);
            if (newest) {
                nd.lastType = type;
                if (hops >= 0)
                    nd.hops = hops;
            }
            // the signal is the last transmitter's: the sender's own only when it was heard direct. A relayed
            // packet's signal belongs to the repeater that sent it on (below)
            if (hops == 0)
                signal(nd, t, rssi, snr4);
            // how it reached us
            if (pr == MT) {
                if (hops >= 0)
                    nd.hopHist[std::min(hops, 3)]++;
            } else if (hops == 0) {
                nd.direct++;
            } else if (!lastHop.empty()) {
                auto it = std::find_if(nd.via.begin(), nd.via.end(), [&](auto &v) { return v.first == lastHop; });
                if (it != nd.via.end())
                    it->second++;
                else if (nd.via.size() < 8)
                    nd.via.push_back({lastHop, 1});
                else { // full: the new one takes the quietest one's place and count, so a hop that is busy now always shows
                    auto lo = std::min_element(nd.via.begin(), nd.via.end(), [](auto &a, auto &b) { return a.second < b.second; });
                    lo->first = lastHop;
                    lo->second++;
                }
            }
            nodesVer++;
        }
    }
    if (pr == MC && !lastHop.empty() && (lastHops.size() < kHops || lastHops.count(lastHop))) {
        LastHop &h = lastHops[lastHop];
        h.n++, h.last = std::max(h.last, t);
    }
    // a flood: what we heard was the last repeater sending it on, so that repeater was heard, with this signal
    if (pr == MC && hops > 0 && !lastHop.empty()) {
        auto hn = hopName.find(lastHop);
        if (hn != hopName.end()) {
            auto it = nodes.find(hn->second);
            if (it != nodes.end() || nodes.size() < kNodes) {
                Node &rp = nodes[hn->second];
                rp.name = hn->second;
                relay(rp, t, rssi, snr4);
            }
        } else if (hopRaw.size() < kHops || hopRaw.count(lastHop)) {
            relay(hopRaw[lastHop], t, rssi, snr4);
        }
        nodesVer++;
    }
}

void Dashboard::Node::hourAdd(uint32_t t, bool relay)
{
    const uint32_t hour = t / 3600;
    const size_t i = hour % 24;
    if (hHour[i] != hour) {
        if (hHour[i] > hour) // older than what the slot holds: outside the last 24 h of what was heard
            return;
        hHour[i] = hour, hOwn[i] = 0, hRelay[i] = 0;
    }
    uint16_t &c = relay ? hRelay[i] : hOwn[i];
    if (c < 0xFFFF)
        c++;
}

uint32_t Dashboard::Node::own24(uint32_t now) const
{
    uint32_t s = 0;
    for (size_t i = 0; i < 24; i++)
        if (hHour[i] + 24 > now / 3600 && hHour[i] <= now / 3600)
            s += hOwn[i];
    return s;
}

uint32_t Dashboard::Node::relay24(uint32_t now) const
{
    uint32_t s = 0;
    for (size_t i = 0; i < 24; i++)
        if (hHour[i] + 24 > now / 3600 && hHour[i] <= now / 3600)
            s += hRelay[i];
    return s;
}

int Dashboard::newRing()
{
    if (!freeRings.empty()) {
        const int r = freeRings.back();
        freeRings.pop_back();
        rings[(size_t)r] = SigRing();
        return r;
    }
    if (rings.size() >= kRings)
        return -1;
    rings.emplace_back();
    return (int)rings.size() - 1;
}

void Dashboard::dropQuiet(uint32_t now)
{
    auto sweep = [&](std::map<std::string, Node> &m) {
        for (auto it = m.begin(); it != m.end();) {
            if ((it->second.last + 86400 > now && it->second.last < now + 86400) || it->first == nodeShown) { // (ahead: a clock set wrong)
                ++it;
                continue;
            }
            if (it->second.ring >= 0)
                freeRings.push_back(it->second.ring);
            it = m.erase(it);
            nodesVer++;
        }
    };
    sweep(nodes);
    sweep(hopRaw);
    for (auto it = lastHops.begin(); lastHops.size() >= kHops && it != lastHops.end();) // counts since the start: only to make room
        it = it->second.last + 86400 <= now ? lastHops.erase(it) : std::next(it);
}

void Dashboard::signal(Node &nd, uint32_t t, int rssi, int snr4)
{
    if (!rssi)
        return;
    if (t >= nd.sigAt)
        nd.lastRssi = rssi, nd.lastSnr4 = snr4, nd.sigAt = t;
    nd.bestSnr4 = std::max(nd.bestSnr4, snr4);
    nd.rssiSum += rssi;
    nd.rssiN++;
    // 24 h of signal, in 15-minute slots
    if (nd.ring < 0)
        nd.ring = newRing();
    if (nd.ring >= 0) {
        SigSlot &sl = rings[(size_t)nd.ring][(t / 900) % 96];
        if (sl.slot != t / 900) {
            if (sl.slot > t / 900)
                return; // older than what the slot holds
            sl = SigSlot{t / 900, 0, 0, 0};
        }
        if (sl.n < 0xFFFF) {
            sl.n++;
            sl.rssiSum += rssi;
            sl.snr4Sum += snr4;
        }
    }
}

void Dashboard::relay(Node &nd, uint32_t t, int rssi, int snr4)
{
    nd.relayed++;
    nd.hourAdd(t, true);
    nd.first = nd.first ? std::min(nd.first, t) : t;
    nd.last = std::max(nd.last, t);
    signal(nd, t, rssi, snr4);
}

// the one repeater whose key starts with this hash (hex). sure: the hash has two or more bytes (one byte is
// shared too often to put what it relayed on that repeater for good; it's still shown, as a likely name)
// the contact list's repeaters, by key and by name, made again when the list changes size or a minute passes (it's
// asked for every Last hop row and node every second: looking through every contact each time is too slow on the Zero)
void Dashboard::repeaterIndex() const
{
    const uint32_t t = lv_tick_get();
    if (repIndexAt && repIndexCount == model.contactCount() && (int32_t)(t - repIndexAt) < 60000)
        return;
    repIndexAt = t | 1;
    repIndexCount = model.contactCount();
    repKeys.clear();
    repNames.clear();
    hashNames.clear();
    nameTypes.clear();
    hx::Contact c;
    for (size_t k = 0; k < model.contactCount(); k++) {
        if (!model.contactAt(k, c))
            continue;
        nameTypes.emplace(c.name, c.type); // the first contact of a name, as contactFor finds it
        if (c.type == hx::NodeType::Repeater) {
            repKeys.push_back({{c.key[0], c.key[1], c.key[2]}, c.name});
            repNames.insert(c.name);
        }
    }
}

bool Dashboard::typeOf(const std::string &name, hx::NodeType &t) const
{
    repeaterIndex();
    auto it = nameTypes.find(name);
    if (it == nameTypes.end())
        return false;
    t = it->second;
    return true;
}

std::string Dashboard::repeaterName(const std::string &hash, bool *sure) const
{
    if (sure)
        *sure = false;
    repeaterIndex();
    if (auto it = hashNames.find(hash); it != hashNames.end()) {
        if (sure)
            *sure = !it->second.empty() && hash.size() >= 4;
        return it->second;
    }
    const std::string who = repeaterLookup(hash);
    if (hashNames.size() < 2000)
        hashNames[hash] = who;
    if (sure)
        *sure = !who.empty() && hash.size() >= 4;
    return who;
}

std::string Dashboard::repeaterLookup(const std::string &hash) const
{
    const size_t n = std::min<size_t>(3, hash.size() / 2);
    if (!n || hash.size() != 2 * n)
        return "";
    uint8_t pre[3] = {};
    for (size_t k = 0; k < n; k++) {
        if (!isxdigit((unsigned char)hash[2 * k]) || !isxdigit((unsigned char)hash[2 * k + 1]))
            return ""; // hex only (no sign, no spaces)
        const char h[3] = {hash[2 * k], hash[2 * k + 1], 0};
        pre[k] = (uint8_t)strtoul(h, nullptr, 16);
    }
    std::string who;
    for (auto &rk : repKeys)
        if (!memcmp(rk.first.data(), pre, n)) {
            if (!who.empty())
                return ""; // two repeaters share it
            who = rk.second;
        }
    return who;
}

bool Dashboard::isRepeater(const std::string &name) const
{
    repeaterIndex();
    return repNames.count(name) != 0;
}

// relays heard by a hash nobody was known for yet: once a contact list names its repeater (two or more bytes,
// one repeater only), what it relayed goes on that repeater's page and row, signal history included
void Dashboard::mergeHops()
{
    if (hopRaw.empty() || model.contactCount() == hopContacts)
        return;
    hopContacts = model.contactCount();
    for (auto it = hopRaw.begin(); it != hopRaw.end();) {
        bool sure = false;
        const std::string who = repeaterName(it->first, &sure);
        if (!sure || (nodes.size() >= kNodes && !nodes.count(who))) {
            ++it;
            continue;
        }
        Node &rp = nodes[who];
        const Node &h = it->second;
        rp.name = who;
        rp.relayed += h.relayed;
        rp.first = rp.first ? std::min(rp.first, h.first) : h.first;
        rp.last = std::max(rp.last, h.last);
        for (size_t i = 0; i < 24; i++) {
            if (h.hHour[i] > rp.hHour[i])
                rp.hHour[i] = h.hHour[i], rp.hOwn[i] = 0, rp.hRelay[i] = 0;
            if (h.hHour[i] == rp.hHour[i])
                rp.hRelay[i] = (uint16_t)std::min<uint32_t>(0xFFFF, (uint32_t)rp.hRelay[i] + h.hRelay[i]);
        }
        if (h.sigAt >= rp.sigAt && h.lastRssi)
            rp.lastRssi = h.lastRssi, rp.lastSnr4 = h.lastSnr4, rp.sigAt = h.sigAt;
        rp.bestSnr4 = std::max(rp.bestSnr4, h.bestSnr4);
        rp.rssiSum += h.rssiSum;
        rp.rssiN += h.rssiN;
        if (h.ring >= 0) {
            if (rp.ring < 0) {
                rp.ring = h.ring; // its history moves over whole
            } else {
                SigRing &dst = rings[(size_t)rp.ring];
                const SigRing &src = rings[(size_t)h.ring];
                for (size_t i = 0; i < 96; i++) {
                    if (!src[i].n)
                        continue;
                    if (src[i].slot > dst[i].slot)
                        dst[i] = src[i];
                    else if (src[i].slot == dst[i].slot && (uint32_t)dst[i].n + src[i].n <= 0xFFFF)
                        dst[i].n = (uint16_t)(dst[i].n + src[i].n), dst[i].rssiSum += src[i].rssiSum, dst[i].snr4Sum += src[i].snr4Sum;
                }
                freeRings.push_back(h.ring);
            }
        }
        hopName[it->first] = who;
        it = hopRaw.erase(it);
        nodesVer++;
    }
}

void Dashboard::onPacket(const hx::Packet &p, const char *via, const char *kind, const uint8_t *raw, size_t rawLen)
{
    static const char *n[] = {"REQ", "RESP", "TEXT", "ACK", "ADVERT", "GROUP_TEXT", "GROUP_DATA", "ANON_REQ", "PATH",
                              "TRACE", "MULTIPART", "CONTROL", "RAW", "OTHER"};
    const unsigned ti = (unsigned)p.type;
    std::string last;
    if (p.pathLen && !p.direct) { // the last hash on the path: the repeater it reached us through
        const int hs = p.hashSize ? p.hashSize : 1;
        const int at = (p.pathLen - 1) * hs;
        if (at >= 0 && at + hs <= (int)sizeof(p.path)) {
            char b[8];
            for (int i = 0; i < hs; i++)
                snprintf(b + 2 * i, 3, "%02x", p.path[at + i]);
            last = b;
        }
    }
    const char *type = kind && *kind ? kind : ti < 14 ? n[ti] : "OTHER";
    // MeshCore: a flood's path is the hops it took so far (0: heard direct); a direct-routed packet's is its route
    const uint32_t t = p.time ? p.time : (uint32_t)time(nullptr);
    const int hops = p.direct ? -1 : (int)p.pathLen;
    add(t, type, p.from, p.rssi, p.snr4, last, hops, true);
    { // kept whole for the Packets page
        Pk k;
        k.t = t, k.type = type, k.from = std::string(p.from, strnlen(p.from, sizeof(p.from)));
        k.mt = k.from.rfind("MT ", 0) == 0;
        int mtHops = -1;
        k.key = nodeKey(k.from, &mtHops);
        k.hops = k.mt ? mtHops : hops;
        k.via = via ? std::string(via, strnlen(via, 64)) : std::string();
        k.rssi = p.rssi, k.snr4 = p.snr4, k.direct = p.direct;
        k.hs = p.hashSize ? p.hashSize : 1, k.pathLen = p.pathLen;
        memcpy(k.path.data(), p.path, std::min(sizeof(p.path), k.path.size()));
        k.lastHop = type == std::string("TRACE") || k.mt ? std::string() : last;
        k.len = p.len;
        k.hasHash = p.hasHash, k.hasKey = p.hasFromKey, k.hasPos = p.hasPos;
        memcpy(k.hash.data(), p.hash, std::min(sizeof(p.hash), k.hash.size()));
        memcpy(k.fromKey.data(), p.fromKey, std::min(sizeof(p.fromKey), k.fromKey.size()));
        k.lat = p.lat, k.lon = p.lon;
        if (raw && rawLen && !k.mt)
            k.raw.assign(raw, raw + std::min<size_t>(rawLen, 256));
        remember(std::move(k));
    }
    // MeshCore decoded a packet on the waterfall's frequency: tick it, and say what it was
    if (sdrOn && strncmp(p.from, "MT ", 3) != 0) {
        sdrMark = 0x22D3EE;
        if (ui.wfNote) {
            char b[96];
            snprintf(b, sizeof(b), "last: %s %s  %d dBm", type, utf8Cut(p.from, 20).c_str(), p.rssi);
            setText(ui.wfNote, b);
        }
    }
}

uint32_t Dashboard::sum24(const std::array<uint32_t, 24> &a, uint32_t hour) const
{
    uint32_t s = 0;
    for (int i = 0; i < 24; i++)
        if (hourIdx[i] + 24 > hour && hourIdx[i] <= hour)
            s += a[i];
    return s;
}

// ---- drawing ----
void Dashboard::tick(uint32_t ms)
{
    if (cursor && ptMovedAt && (int32_t)(lv_tick_get() - ptMovedAt) > 30000 && !ptDown) { // the mouse rests: the pointer hides
        ptMovedAt = 0;
        lv_obj_add_flag(cursor, LV_OBJ_FLAG_HIDDEN);
    }
    if (scr)
        teamTick(ms), reachTick(ms), nodeMapTick();
    if (!scr || (int32_t)(ms - renderAt) < 1000)
        return;
    renderAt = ms;
    // a Meshtastic radio came or went: the layout follows after a few steady seconds (no flicker on a reconnect)
    const bool want = model.meshtasticUp();
    if (want != wantSplit) {
        wantSplit = want;
        splitSince = ms | 1;
    }
    if (splitSince && (int32_t)(ms - splitSince) > 4000) {
        splitSince = 0;
        if (wantSplit != ui.split)
            build(wantSplit);
    }
    render(); // every second: the clock, and the bars slide on through quiet minutes
}

void Dashboard::fillList(Rows &rows, const std::vector<std::string> &lines, const std::vector<lv_color_t> &colors,
                         const std::vector<std::string> &to)
{
    rows.to.resize(rows.r.size());
    for (size_t i = 0; i < rows.r.size(); i++) {
        setText(rows.r[i], i < lines.size() ? lines[i].c_str() : "");
        if (i < colors.size())
            lv_obj_set_style_text_color(rows.r[i], colors[i], 0);
        // a row that opens a node takes clicks and the highlight; an empty or informational one doesn't
        rows.to[i] = i < to.size() ? to[i] : std::string();
        const bool live = !rows.to[i].empty();
        if (live != lv_obj_has_flag(rows.r[i], LV_OBJ_FLAG_CLICKABLE)) {
            if (live)
                lv_obj_add_flag(rows.r[i], LV_OBJ_FLAG_CLICKABLE);
            else
                lv_obj_remove_flag(rows.r[i], LV_OBJ_FLAG_CLICKABLE);
        }
        if (!live && focused == rows.r[i])
            focus(nullptr);
    }
}

// a rounded notice in the header: tinted glass with a coloured rim, hidden until it has something to say
lv_obj_t *Dashboard::pill(lv_obj_t *parent, lv_color_t c)
{
    lv_obj_t *p = lv_label_create(parent);
    lv_obj_set_style_text_font(p, fSmall, 0);
    lv_obj_set_style_text_color(p, c, 0);
    lv_obj_set_style_bg_color(p, c, 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_20, 0);
    lv_obj_set_style_border_color(p, c, 0);
    lv_obj_set_style_border_opa(p, LV_OPA_70, 0);
    lv_obj_set_style_border_width(p, 1, 0);
    lv_obj_set_style_radius(p, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(p, px(10), 0);
    lv_obj_set_style_pad_ver(p, px(3), 0);
    lv_label_set_text(p, "");
    lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
    return p;
}

// a section's title, followed by its notices: unread messages, nodes new this hour, a radio that dropped out
void Dashboard::section(int x, int y, int w, const char *title, lv_color_t c, int pr)
{
    lv_obj_t *row = lv_obj_create(pageObj[P_DECK]);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, px(w), px(22)); // anything that doesn't fit is cut off, never over the next section
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, px(8), 0);
    lv_obj_set_pos(row, px(x + 2), px(y));
    label(row, fBody, c, title);
    ui.mail[pr] = pill(row, c);
    ui.fresh[pr] = pill(row, AMBER);
    ui.down[pr] = pill(row, lv_color_hex(0xF87171));
}

namespace
{
void showPill(lv_obj_t *p, const std::string &text)
{
    if (!p)
        return;
    if (text.empty()) {
        lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    setText(p, text.c_str());
    lv_obj_remove_flag(p, LV_OBJ_FLAG_HIDDEN);
}
// "4 unread, last KJ6WEG" (who; a click shows them on the Messages page)
std::string mailText(const Dashboard::Unread &u)
{
    const unsigned n = u.n;
    if (!n)
        return "";
    char b[96];
    snprintf(b, sizeof(b), LV_SYMBOL_ENVELOPE " %u unread%s%s", n, u.from.empty() ? "" : ", last ",
             utf8Cut(u.from.c_str(), 18).c_str());
    return b;
}
} // namespace

void Dashboard::notices(uint32_t now)
{
    for (int pr = MC; pr <= MT; pr++) {
        if (!ui.mail[pr])
            continue; // not in this layout
        showPill(ui.mail[pr], unread ? mailText(unread(pr == MT)) : std::string());
        // nodes first heard in the last hour (the dashboard reads back the last 24 hours at start)
        unsigned fresh = 0;
        for (auto &kv : nodes)
            if (kv.second.first + 3600 > now && (kv.first.compare(0, 3, "MT ") == 0) == (pr == MT))
                fresh++;
        char b[64] = "";
        if (fresh)
            snprintf(b, sizeof(b), LV_SYMBOL_BELL " %u new node%s", fresh, fresh == 1 ? "" : "s");
        showPill(ui.fresh[pr], b);
        // a radio that dropped out: red. One set up but never connected since start (a USB radio left unplugged)
        // isn't an alarm: the header's link line says so quietly
        std::string dn = model.linksDown(pr == MT, true);
        if (!ui.split) { // one section: a Meshtastic radio that dropped out shows here too
            const std::string mt = model.linksDown(true, true);
            dn += (dn.empty() || mt.empty() ? "" : ", ") + mt;
        }
        showPill(ui.down[pr], dn.empty() ? std::string() : LV_SYMBOL_WARNING " offline " + utf8Cut(dn.c_str(), 24));
    }
}

std::string Dashboard::systemLine()
{
    std::string s = model.linkSummary();
    char b[96];
    const long temp = atol(readSmall("/sys/class/thermal/thermal_zone0/temp").c_str());
    if (temp > 0 && temp < 150000) {
        snprintf(b, sizeof(b), "   CPU %ld\xC2\xB0" "C", temp / 1000);
        s += b;
    }
    const std::string la = readSmall("/proc/loadavg");
    if (!la.empty()) {
        snprintf(b, sizeof(b), "  load %.4s", la.c_str());
        s += b;
    }
    const std::string mi = readSmall("/proc/meminfo");
    const char *tot = strstr(mi.c_str(), "MemTotal:"), *av = strstr(mi.c_str(), "MemAvailable:");
    if (tot && av) {
        const double t = atof(tot + 9), a = atof(av + 13);
        if (t > 0) {
            snprintf(b, sizeof(b), "  RAM %d%%", (int)((t - a) * 100 / t));
            s += b;
        }
    }
    bool on = false, fix = false;
    const int sats = model.gpsSatellites(on, fix);
    if (sats >= 0 && on) {
        snprintf(b, sizeof(b), "  GPS %s%d", fix ? "" : "no fix ", sats);
        s += b;
    }
    const std::string wl = readSmall("/proc/net/wireless"); // "wlan0: 0000 60. -50. ..."
    if (const char *w = strstr(wl.c_str(), "wlan0:")) {
        int st = 0;
        float q = 0, lvl = 0;
        if (sscanf(w + 6, "%x %f %f", &st, &q, &lvl) == 3 && lvl < 0 && lvl > -120) {
            snprintf(b, sizeof(b), "  Wi-Fi %d dBm", (int)lvl);
            s += b;
        }
    }
    return s;
}

void Dashboard::render()
{
    const uint32_t now = (uint32_t)time(nullptr);
    char b[160];
    mergeHops();
    if (quietHour != now / 3600)
        quietHour = now / 3600, dropQuiet(now);
    setText(hdrLinks, systemLine().c_str());
    tm lt;
    const time_t tt = now;
    localtime_r(&tt, &lt);
    const int bat = model.batteryPercent();
    char clock[16];
    strftime(clock, sizeof(clock), "%H:%M:%S", &lt);
    const std::string nm = utf8Cut(model.nodeName(), 24); // whole characters: an emoji is never cut in half
    if (hdrName) { // as wide as it needs up to its cap: a long one ends in "...", the clock stays whole
        setText(hdrName, nm.c_str());
        lv_point_t sz;
        lv_text_get_size(&sz, lv_label_get_text(hdrName), fBody, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        lv_obj_set_width(hdrName, std::min<int32_t>(sz.x + 2, px(150)));
    }
    if (bat > 100)
        snprintf(b, sizeof(b), "charging   %s", clock);
    else if (bat >= 0)
        snprintf(b, sizeof(b), "%d%%   %s", bat, clock);
    else
        snprintf(b, sizeof(b), "%s", clock);
    setText(hdrRight, b);
    notices(now);
    // the Radio view's transmit-time gauge (kept once a minute). The counter comes in the same stats frame as the noise
    // floor, so a noise reading says the counter is real (before the first frame it reads 0, which isn't a reading)
    if (const hx::Stats rs = model.stats(); rs.noiseFloor && rs.airtimeTxMs != 0xFFFFFFFFu)
        insightsAirSample(now, rs.airtimeTxMs, model.rxAirtimeMs());

    // the rate charts: the last hour per minute, or 24 hours per hour (the newest last), scaled to the busiest
    {
        const uint32_t nowMin = now / 60, nowHour = now / 3600;
        while (!perMin.empty() && perMin.begin()->first + 60 <= nowMin)
            perMin.erase(perMin.begin());
        const int n = rateRange ? 24 : 60;
        rateData.assign((size_t)n, {0, 0});
        rateT0 = rateRange ? (nowHour - 23) * 3600 : (nowMin - 59) * 60;
        for (int i = 0; i < n; i++) {
            if (rateRange) {
                const uint32_t h = nowHour - 23 + (uint32_t)i;
                const int slot = (int)(h % 24);
                if (hourIdx[slot] == h)
                    rateData[(size_t)i] = {hourCount[MC][slot], hourCount[MT][slot]};
            } else if (auto it = perMin.find(nowMin - 59 + (uint32_t)i); it != perMin.end()) {
                rateData[(size_t)i] = {it->second.first, it->second.second};
            }
        }
        uint32_t sig = 2166136261u ^ (uint32_t)(rateRange * 2 + rateStyle) ^ (ui.split ? 0x100 : 0);
        for (auto &d : rateData)
            sig = (sig ^ d[0]) * 16777619u, sig = (sig ^ d[1]) * 16777619u;
        if (sig != rateSig) { // only when something changed: a chart redraws whole
            rateSig = sig;
            uint32_t mxMc = 4, mxMt = 4;
            for (auto &d : rateData)
                mxMc = std::max(mxMc, d[0] + (ui.split ? 0 : d[1])), mxMt = std::max(mxMt, d[1]);
            if (ui.mcRate)
                lv_chart_set_range(ui.mcRate, LV_CHART_AXIS_PRIMARY_Y, 0, (int32_t)mxMc);
            if (ui.mtRate)
                lv_chart_set_range(ui.mtRate, LV_CHART_AXIS_PRIMARY_Y, 0, (int32_t)mxMt);
            for (int w = 0; w < 2; w++) {
                const uint32_t mx = w ? mxMt : mxMc;
                snprintf(b, sizeof(b), mx < 10000 ? "%u" : "%uk", (unsigned)(mx < 10000 ? mx : mx / 1000));
                setText(ui.rateAx[w].hi, b);
            }
            for (int i = 0; i < n; i++) {
                const auto &d = rateData[(size_t)i];
                if (ui.mcRate)
                    lv_chart_set_value_by_id(ui.mcRate, ui.serMc, (uint32_t)i, (int32_t)(ui.split ? d[0] : d[0] + d[1]));
                if (ui.mtRate)
                    lv_chart_set_value_by_id(ui.mtRate, ui.serMt, (uint32_t)i, (int32_t)d[1]);
            }
            if (ui.mcRate)
                lv_chart_refresh(ui.mcRate);
            if (ui.mtRate)
                lv_chart_refresh(ui.mtRate);
            chartNote(0);
            chartNote(1);
        }
    }
    // noise: the model keeps a reading every 5 minutes
    if (ui.noiseChart) {
        int16_t nh[288];
        const int n = model.noiseTimeline(nh, 288); // the time it was off shows as a gap
        uint32_t sig = 2166136261u ^ (uint32_t)n;
        for (int i = 0; i < n; i++)
            sig = (sig ^ (uint16_t)nh[i]) * 16777619u;
        if (sig != noiseSig) { // only when a reading came in
            noiseSig = sig;
            for (int i = 0; i < 288; i++) {
                const int src = i - (288 - n);
                lv_chart_set_value_by_id(ui.noiseChart, ui.serNoise, (uint32_t)i, src >= 0 && nh[src] ? nh[src] : LV_CHART_POINT_NONE);
            }
            lv_chart_refresh(ui.noiseChart);
            if (ui.noiseNote) {
                int lo = 0, hi = -200, got = 0;
                for (int i = 0; i < n; i++)
                    if (nh[i])
                        lo = std::min<int>(lo, nh[i]), hi = std::max<int>(hi, nh[i]), got++;
                if (got > 1) {
                    snprintf(b, sizeof(b), "%d to %d", lo, hi);
                } else {
                    snprintf(b, sizeof(b), "a reading every 5 min");
                }
                setText(ui.noiseNote, b);
            }
        }
    }
    if (page == P_DECK)
        fillDeck(now);
    else if (page == P_NODES)
        renderNodes(now);
    else if (page == P_NODE)
        renderNode(now);
    else if (page == P_MSGS)
        renderMsgs(false);
    else if (page == P_INSIGHTS)
        renderInsights(false);
    else if (page == P_PKTS)
        pkCheck();
}

void Dashboard::fillDeck(uint32_t now)
{
    fillMc(now);
    if (ui.split)
        fillMt(now);
}

void Dashboard::fillMc(uint32_t now)
{
    const uint32_t hour = now / 3600;
    char b[160];
    auto typeSum = [&](int pr, const char *t) {
        auto it = types[pr].find(t);
        return it == types[pr].end() ? 0u : sum24(it->second, hour);
    };
    // packets: this protocol's, or (one wide layout) everything
    uint32_t tot = sum24(hourCount[MC], hour) + (ui.split ? 0 : sum24(hourCount[MT], hour));
    snprintf(b, sizeof(b), "%u", (unsigned)tot);
    setText(ui.mcPackets.val, b);
    snprintf(b, sizeof(b), "%u adv  %u msg", typeSum(MC, "ADVERT"), typeSum(MC, "TEXT") + typeSum(MC, "GROUP_TEXT"));
    setFit(ui.mcPackets.sub, {std::string(b) + "  " + std::to_string(typeSum(MC, "ACK")) + " ack", b});
    // nodes heard (and repeaters among them)
    unsigned heard = 0, mtN = 0, rep = 0;
    char selfName[16] = "";
    if (model.meshtasticSelf())
        snprintf(selfName, sizeof(selfName), "MT !%08x", (unsigned)model.meshtasticSelf());
    std::vector<const Node *> mc, mt;
    hx::Contact c;
    for (auto &kv : nodes) {
        if (kv.second.last + 86400 <= now || kv.first == selfName)
            continue;
        const bool isMt = kv.first.rfind("MT ", 0) == 0;
        (isMt ? mt : mc).push_back(&kv.second);
        heard++;
        mtN += isMt;
    }
    for (const Node *n : mc) // repeaters among them: heard by their adverts or by what they relayed
        rep += isRepeater(n->name);
    snprintf(b, sizeof(b), "%u", ui.split ? heard - mtN : heard);
    setText(ui.mcNodes.val, b);
    if (ui.split) {
        setFit(ui.mcNodes.sub, {std::to_string(rep) + " repeaters heard", std::to_string(rep) + " repeaters"});
    } else {
        const std::string m = std::to_string(heard - mtN), t = std::to_string(mtN), r = std::to_string(rep);
        setFit(ui.mcNodes.sub, {m + " MeshCore  " + t + " Meshtastic  " + r + " rptrs", m + " MC  " + t + " MT  " + r + " repeaters", m + " MC  " + t + " MT"});
    }
    // radio
    const hx::Stats st = model.stats();
    snprintf(b, sizeof(b), st.noiseFloor ? "%d dBm" : "-", st.noiseFloor);
    setText(ui.mcNoise.val, b);
    // 0: no reading yet, not a very loud one
    lv_obj_set_style_text_color(ui.mcNoise.val, !st.noiseFloor ? MUTED : st.noiseFloor > -95 ? RED : st.noiseFloor > -105 ? AMBER : GREEN, 0);
    setFit(ui.mcNoise.sub, {!st.noiseFloor ? "waiting for the radio" : st.noiseFloor > -95 ? "high: interference nearby" : "the cap's receiver",
                            !st.noiseFloor ? "waiting" : st.noiseFloor > -95 ? "high: interference" : "the cap"});
    snprintf(b, sizeof(b), st.lastRssi ? "%d dBm" : "-", st.lastRssi);
    setText(ui.mcSignal.val, b);
    if (st.lastRssi)
        snprintf(b, sizeof(b), "SNR %+.1f dB", st.lastSnr4 / 4.0);
    else
        snprintf(b, sizeof(b), "nothing heard yet");
    const std::string tx = "  tx " + std::to_string(st.tx);
    setFit(ui.mcSignal.sub, {b + (st.lastRssi ? "  rx " + std::to_string(st.rx) : "") + tx, b + tx, b});
    if (st.airtimeTxMs != 0xFFFFFFFFu)
        snprintf(b, sizeof(b), "%u s", (unsigned)(st.airtimeTxMs / 1000));
    else
        snprintf(b, sizeof(b), "-");
    setText(ui.mcAir.val, b);
    if (st.uptimeS)
        snprintf(b, sizeof(b), "radio up %uh %02um", (unsigned)(st.uptimeS / 3600), (unsigned)(st.uptimeS / 60 % 60));
    else
        b[0] = 0;
    setText(ui.mcAir.sub, b);
    if (ui.mcContacts.val) {
        snprintf(b, sizeof(b), "%u", (unsigned)(model.contactCount() - model.meshtasticNodes()));
        setText(ui.mcContacts.val, b);
        int ch = 0;
        hx::Channel chn;
        for (size_t k = 0; k < model.channelCount() && k < 40; k++) // MeshCore's slots, not the Meshtastic chat (kMtChan)
            ch += model.channelAt(k, chn);
        snprintf(b, sizeof(b), "%d channels", ch);
        setText(ui.mcContacts.sub, b);
    }
    // most heard (MeshCore only, when split)
    {
        auto &v = ui.split ? mc : mc;
        if (!ui.split)
            v.insert(v.end(), mt.begin(), mt.end());
        std::sort(v.begin(), v.end(), [now](const Node *a, const Node *d) { return a->heard24(now) > d->heard24(now); });
        std::vector<std::string> lines, to;
        std::vector<lv_color_t> cols;
        for (size_t i = 0; i < v.size() && i < 8; i++) {
            snprintf(b, sizeof(b), "%-4u %s  %s", (unsigned)v[i]->heard24(now), utf8Cut(v[i]->name.c_str(), 24).c_str(), ago(now, v[i]->last).c_str());
            lines.push_back(b);
            cols.push_back(v[i]->name.rfind("MT ", 0) == 0 ? GREEN : TEXT);
            to.push_back(v[i]->name);
        }
        if (lines.empty())
            lines.push_back("nothing heard yet");
        fillList(ui.mcMost, lines, cols, to);
    }
    // heard through: the repeater each flood came through last, by its hash. Hashes of one repeater (one byte
    // from some senders, two from others) count together under its name; a hash two known repeaters share stays
    // a hash
    {
        struct Via {
            std::string who, hashes;
            uint32_t n = 0;
        };
        std::vector<Via> v;
        for (auto &kv : lastHops) {
            const std::string who = repeaterName(kv.first);
            auto it = who.empty() ? v.end() : std::find_if(v.begin(), v.end(), [&](const Via &x) { return x.who == who; });
            if (it == v.end()) {
                v.push_back({who, kv.first, kv.second.n});
            } else {
                it->n += kv.second.n;
                if (it->hashes.size() < 12)
                    it->hashes += " " + kv.first;
            }
        }
        std::sort(v.begin(), v.end(), [](const Via &a, const Via &d) { return a.n > d.n; });
        std::vector<std::string> lines, to;
        std::vector<lv_color_t> cols;
        for (size_t i = 0; i < v.size() && i < 8; i++) {
            // its count, its hash (the first one seen) and its name: the row is narrow, the name matters most
            const std::string h1 = v[i].hashes.substr(0, v[i].hashes.find(' '));
            snprintf(b, sizeof(b), "%-5u %-4s %s", (unsigned)v[i].n, h1.c_str(),
                     v[i].who.empty() ? "unknown" : utf8Cut(v[i].who.c_str(), 22).c_str());
            lines.push_back(b);
            cols.push_back(v[i].who.empty() ? MUTED : TEXT);
            to.push_back(v[i].who);
        }
        if (lines.empty())
            lines.push_back("no flood packets yet");
        fillList(ui.mcHops, lines, cols, to);
    }
    // live: MeshCore (and Meshtastic too in the one wide layout), newest first
    {
        std::vector<Row> rs(recent[MC].begin(), recent[MC].end());
        if (!ui.split) {
            rs.insert(rs.end(), recent[MT].begin(), recent[MT].end());
            std::sort(rs.begin(), rs.end(), [](const Row &a, const Row &d) { return a.t > d.t; });
        }
        std::vector<std::string> lines, to;
        std::vector<lv_color_t> cols;
        for (size_t i = 0; i < rs.size() && i < 8; i++) {
            tm g;
            const time_t rt = rs[i].t;
            localtime_r(&rt, &g);
            char sig[16] = "";
            if (rs[i].rssi)
                snprintf(sig, sizeof(sig), "  %d dBm", rs[i].rssi);
            snprintf(b, sizeof(b), "%02d:%02d:%02d %-5.5s %s%s", g.tm_hour, g.tm_min, g.tm_sec, shortType(rs[i].type),
                     utf8Cut(rs[i].from.c_str(), 16).c_str(), sig);
            lines.push_back(b);
            cols.push_back(rs[i].from.rfind("MT ", 0) == 0 ? GREEN : TEXT);
            to.push_back(nodeKey(rs[i].from));
        }
        fillList(ui.mcLive, lines, cols, to);
    }
}

void Dashboard::fillMt(uint32_t now)
{
    const uint32_t hour = now / 3600;
    char b[160];
    const MtStats &s = model.meshtasticStats();
    auto typeSum = [&](const char *t) {
        auto it = types[MT].find(t);
        return it == types[MT].end() ? 0u : sum24(it->second, hour);
    };
    snprintf(b, sizeof(b), "%u", (unsigned)sum24(hourCount[MT], hour));
    setText(ui.mtPackets.val, b);
    snprintf(b, sizeof(b), "%u text  %u pos", typeSum("TEXT"), typeSum("POSITION"));
    setFit(ui.mtPackets.sub, {std::string(b) + "  " + std::to_string(typeSum("TELEMETRY")) + " telem", b});
    char selfName[16] = "";
    if (model.meshtasticSelf())
        snprintf(selfName, sizeof(selfName), "MT !%08x", (unsigned)model.meshtasticSelf());
    std::vector<const Node *> v;
    for (auto &kv : nodes)
        if (kv.second.last + 86400 > now && kv.first.rfind("MT ", 0) == 0 && kv.first != selfName)
            v.push_back(&kv.second);
    snprintf(b, sizeof(b), "%u", (unsigned)v.size());
    setText(ui.mtNodes.val, b);
    if (s.local)
        snprintf(b, sizeof(b), "%u online  %u known", (unsigned)s.online, (unsigned)s.total);
    else
        snprintf(b, sizeof(b), "%u in its node list", (unsigned)model.meshtasticNodes());
    setText(ui.mtNodes.sub, b);
    if (s.chUtil >= 0)
        snprintf(b, sizeof(b), "%.1f%%", s.chUtil);
    else
        snprintf(b, sizeof(b), "-");
    setText(ui.mtUtil.val, b);
    lv_obj_set_style_text_color(ui.mtUtil.val, s.chUtil > 40 ? RED : s.chUtil > 25 ? AMBER : GREEN, 0);
    snprintf(b, sizeof(b), "its own TX %.1f%%", s.airTx);
    if (s.airTx >= 0)
        setFit(ui.mtUtil.sub, {std::string(b) + " of airtime", b});
    else
        setFit(ui.mtUtil.sub, {"from the node's telemetry", "from its telemetry"});
    snprintf(b, sizeof(b), s.noise ? "%d dBm" : "-", s.noise);
    setText(ui.mtNoise.val, b);
    if (s.local)
        snprintf(b, sizeof(b), "rx %u  bad %u", (unsigned)s.pktRx, (unsigned)s.pktRxBad);
    else
        snprintf(b, sizeof(b), "waiting for its stats");
    setFit(ui.mtNoise.sub, {b + (s.local ? "  dupes " + std::to_string(s.rxDupe) : ""), b});
    if (s.battery > 100)
        snprintf(b, sizeof(b), "USB");
    else if (s.battery >= 0)
        snprintf(b, sizeof(b), "%d%%", s.battery);
    else
        snprintf(b, sizeof(b), "-");
    setText(ui.mtBattery.val, b);
    if (s.voltage > 0)
        snprintf(b, sizeof(b), "%.2f V  up %uh", s.voltage, (unsigned)(s.uptime / 3600));
    else
        b[0] = 0;
    setText(ui.mtBattery.sub, b);
    snprintf(b, sizeof(b), s.local ? "%u" : "-", (unsigned)s.txRelay);
    setText(ui.mtRelay.val, b);
    if (s.local)
        snprintf(b, sizeof(b), "tx %u total", (unsigned)s.pktTx);
    else
        b[0] = 0;
    setText(ui.mtRelay.sub, b);

    std::sort(v.begin(), v.end(), [now](const Node *a, const Node *d) { return a->heard24(now) > d->heard24(now); });
    std::vector<std::string> lines, to;
    for (size_t i = 0; i < v.size() && i < 8; i++) {
        snprintf(b, sizeof(b), "%-4u %s  %s", (unsigned)v[i]->heard24(now), utf8Cut(v[i]->name.c_str() + 3, 24).c_str(), ago(now, v[i]->last).c_str());
        lines.push_back(b);
        to.push_back(v[i]->name);
    }
    if (lines.empty())
        lines.push_back("nothing heard yet");
    fillList(ui.mtMost, lines, {}, to);
    // packet types over 24 h, busiest first
    std::vector<std::pair<std::string, uint32_t>> ty;
    for (auto &kv : types[MT]) {
        const uint32_t n = sum24(kv.second, hour);
        if (n)
            ty.push_back({kv.first, n});
    }
    std::sort(ty.begin(), ty.end(), [](auto &a, auto &d) { return a.second > d.second; });
    lines.clear();
    for (size_t i = 0; i < ty.size() && i < 8; i++) {
        snprintf(b, sizeof(b), "%-6u %s", (unsigned)ty[i].second, ty[i].first.c_str());
        lines.push_back(b);
    }
    fillList(ui.mtTypes, lines, {});
    lines.clear();
    to.clear();
    for (size_t i = 0; i < recent[MT].size() && i < 8; i++) {
        const Row &r = recent[MT][i];
        tm g;
        const time_t rt = r.t;
        localtime_r(&rt, &g);
        char sig[16] = "";
        if (r.rssi)
            snprintf(sig, sizeof(sig), "  %d", r.rssi);
        snprintf(b, sizeof(b), "%02d:%02d:%02d %-5.5s %s%s", g.tm_hour, g.tm_min, g.tm_sec, shortType(r.type),
                 utf8Cut(r.from.c_str() + 3, 14).c_str(), sig);
        lines.push_back(b);
        to.push_back(nodeKey(r.from));
    }
    fillList(ui.mtLive, lines, {}, to);
}

} // namespace hz
