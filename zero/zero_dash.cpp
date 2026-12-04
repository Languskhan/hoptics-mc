// Hoptics Zero: the HDMI dashboard. MIT licence, see LICENSE.
#include "zero_dash.h"
#include "zero_model.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <unistd.h>

namespace hz
{

namespace
{
// Hoptics Midnight
const lv_color_t BG = lv_color_hex(0x0A0F14), BAR = lv_color_hex(0x0E151C), CARD = lv_color_hex(0x131B24),
                 LINE = lv_color_hex(0x243141), TEXT = lv_color_hex(0xE6EDF3), MUTED = lv_color_hex(0x8695A5),
                 DIM = lv_color_hex(0x55636F), CYAN = lv_color_hex(0x22D3EE), GREEN = lv_color_hex(0x34D399),
                 AMBER = lv_color_hex(0xFBBF24), RED = lv_color_hex(0xF87171);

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
    if (strcmp(lv_label_get_text(l), t) != 0)
        lv_label_set_text(l, t);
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
} // namespace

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
    lv_obj_set_style_radius(c, px(14), 0);
    lv_obj_set_style_border_width(c, px(1) < 1 ? 1 : px(1), 0);
    lv_obj_set_style_border_color(c, lv_color_mix(accent, LINE, 110), 0);
    lv_obj_set_style_border_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(c, px(10), 0);
    lv_obj_set_style_clip_corner(c, true, 0);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *stripe = lv_obj_create(c);
    lv_obj_remove_style_all(stripe);
    lv_obj_set_size(stripe, px(w) - 2 * px(10) - 2 * px(14), px(2) < 2 ? 2 : px(2));
    lv_obj_set_pos(stripe, px(14), -px(10));
    lv_obj_set_style_bg_color(stripe, accent, 0);
    lv_obj_set_style_bg_opa(stripe, LV_OPA_70, 0);
    lv_obj_set_style_radius(stripe, px(1), 0);
    if (title) {
        lv_obj_t *t = label(c, fSmall, MUTED, title);
        lv_obj_set_pos(t, 0, px(2));
        lv_obj_set_style_text_letter_space(t, 1, 0);
    }
    return c;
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

void Dashboard::begin(lv_display_t *d, const std::string &dataDir)
{
    disp = d;
    W = lv_display_get_horizontal_resolution(d);
    H = lv_display_get_vertical_resolution(d);
    // fonts for this size: 1080p gets the big ones (crisp, nothing scaled up)
    const bool big = H >= 900, mid = H >= 700;
    fSmall = big ? &lv_font_montserrat_18 : mid ? &lv_font_montserrat_14 : &lv_font_montserrat_12;
    fBody = big ? &lv_font_montserrat_24 : mid ? &lv_font_montserrat_18 : &lv_font_montserrat_14;
    fHead = big ? &lv_font_montserrat_32 : mid ? &lv_font_montserrat_24 : &lv_font_montserrat_20;
    fValue = big ? &lv_font_montserrat_48 : mid ? &lv_font_montserrat_40 : &lv_font_montserrat_28;

    lv_display_t *prev = lv_display_get_default();
    lv_display_set_default(disp);
    scr = lv_obj_create(nullptr);
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_color(scr, BG, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    // the aurora: dark navy, a cyan glow low on the left and a violet one high on the right, dithered so the
    // 16-bit screen shows no bands. Made once, here
    {
        bgPixels.assign((size_t)W * H * 2, 0);
        uint16_t *pxl = (uint16_t *)bgPixels.data();
        static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                const float u = (float)x / W, v = (float)y / H;
                const float c1 = std::max(0.f, 1.f - ((u - .18f) * (u - .18f) * 3.f + (v - .95f) * (v - .95f) * 4.f));
                const float c2 = std::max(0.f, 1.f - ((u - .85f) * (u - .85f) * 3.5f + (v - .05f) * (v - .05f) * 5.f));
                float r = 10 + 34 * c2 * c2 + 6 * c1, g = 15 + 60 * c1 * c1 + 10 * c2, b = 20 + 70 * c1 * c1 + 80 * c2 * c2;
                const float t = bayer[y & 3][x & 3] / 16.f;
                const int R = std::min(31, (int)(r / 8.f + t)), G = std::min(63, (int)(g / 4.f + t)),
                          B = std::min(31, (int)(b / 8.f + t));
                pxl[(size_t)y * W + x] = (uint16_t)(R << 11 | G << 5 | B);
            }
        bgImg.header.magic = LV_IMAGE_HEADER_MAGIC;
        bgImg.header.cf = LV_COLOR_FORMAT_RGB565;
        bgImg.header.w = (uint32_t)W;
        bgImg.header.h = (uint32_t)H;
        bgImg.header.stride = (uint32_t)W * 2;
        bgImg.data = bgPixels.data();
        bgImg.data_size = (uint32_t)bgPixels.size();
        lv_obj_set_style_bg_image_src(scr, &bgImg, 0);
    }

    // header: a glass bar
    lv_obj_t *hdr = lv_obj_create(scr);
    lv_obj_remove_style_all(hdr);
    lv_obj_set_size(hdr, W, px(44));
    lv_obj_set_style_bg_color(hdr, BAR, 0);
    lv_obj_set_style_bg_opa(hdr, LV_OPA_70, 0);
    lv_obj_set_style_border_side(hdr, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(hdr, 1, 0);
    lv_obj_set_style_border_color(hdr, lv_color_mix(CYAN, LINE, 90), 0);
    lv_obj_t *dot = lv_obj_create(hdr);
    lv_obj_remove_style_all(dot);
    lv_obj_set_size(dot, px(10), px(10));
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, CYAN, 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_align(dot, LV_ALIGN_LEFT_MID, px(16), 0);
    lv_obj_t *t = label(hdr, fHead, CYAN, "HOPTICS ZERO");
    lv_obj_align(t, LV_ALIGN_LEFT_MID, px(34), 0);
    hdrLinks = label(hdr, fSmall, MUTED, "");
    lv_obj_align(hdrLinks, LV_ALIGN_LEFT_MID, px(230), px(1));
    hdrRight = label(hdr, fBody, TEXT, "");
    lv_obj_align(hdrRight, LV_ALIGN_RIGHT_MID, -px(16), 0);

    // five tiles, each with its own accent
    static const char *tiles[5] = {"PACKETS 24H", "NODES HEARD 24H", "NOISE FLOOR", "LAST SIGNAL", "TX AIRTIME"};
    const lv_color_t tileAcc[5] = {CYAN, GREEN, AMBER, lv_color_hex(0x60A5FA), lv_color_hex(0xA78BFA)};
    const int tw = (960 - 12 * 6) / 5;
    for (int i = 0; i < 5; i++) {
        lv_obj_t *c = card(scr, 12 + i * (tw + 12), 56, tw, 88, tiles[i], tileAcc[i]);
        tileVal[i] = label(c, fValue, i == 2 ? AMBER : i == 1 ? GREEN : i == 4 ? lv_color_hex(0xC4B5FD) : CYAN, "-");
        lv_obj_set_pos(tileVal[i], 0, px(18));
        tileSub[i] = label(c, fSmall, DIM, "");
        lv_obj_align(tileSub[i], LV_ALIGN_BOTTOM_LEFT, 0, px(2));
    }

    // charts: traffic per minute (MeshCore cyan, Meshtastic green) and the noise floor
    const int cw = (960 - 36) / 2;
    lv_obj_t *c1 = card(scr, 12, 156, cw, 168, "PACKETS PER MINUTE, LAST HOUR   MeshCore / Meshtastic", CYAN);
    chartRate = lv_chart_create(c1);
    lv_obj_set_pos(chartRate, 0, px(24));
    lv_obj_set_size(chartRate, px(cw - 20), px(122));
    lv_chart_set_type(chartRate, LV_CHART_TYPE_STACKED); // MeshCore and Meshtastic in one bar
    lv_chart_set_point_count(chartRate, 60);
    lv_obj_set_style_bg_opa(chartRate, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(chartRate, 0, 0);
    lv_obj_set_style_line_color(chartRate, LINE, LV_PART_MAIN);
    lv_obj_set_style_line_opa(chartRate, LV_OPA_60, LV_PART_MAIN);
    lv_obj_set_style_pad_column(chartRate, px(2), 0);
    lv_obj_set_style_radius(chartRate, px(2), LV_PART_ITEMS);
    lv_obj_set_style_pad_all(chartRate, 0, 0);
    lv_chart_set_div_line_count(chartRate, 3, 0);
    serMc = lv_chart_add_series(chartRate, CYAN, LV_CHART_AXIS_PRIMARY_Y);
    serMt = lv_chart_add_series(chartRate, GREEN, LV_CHART_AXIS_PRIMARY_Y);

    lv_obj_t *c2 = card(scr, 24 + cw, 156, cw, 168, "NOISE FLOOR, LAST 24 HOURS (dBm)", AMBER);
    chartNoise = lv_chart_create(c2);
    lv_obj_set_pos(chartNoise, 0, px(24));
    lv_obj_set_size(chartNoise, px(cw - 20), px(122));
    lv_chart_set_type(chartNoise, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(chartNoise, 288);
    lv_chart_set_range(chartNoise, LV_CHART_AXIS_PRIMARY_Y, -125, -60);
    lv_obj_set_style_bg_opa(chartNoise, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(chartNoise, 0, 0);
    lv_obj_set_style_line_color(chartNoise, LINE, LV_PART_MAIN);
    lv_obj_set_style_line_opa(chartNoise, LV_OPA_60, LV_PART_MAIN);
    lv_obj_set_style_size(chartNoise, 0, 0, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(chartNoise, px(2), LV_PART_ITEMS);
    lv_obj_set_style_pad_all(chartNoise, 0, 0);
    lv_chart_set_div_line_count(chartNoise, 3, 0);
    serNoise = lv_chart_add_series(chartNoise, AMBER, LV_CHART_AXIS_PRIMARY_Y);
    noiseNote = label(c2, fSmall, DIM, "");
    lv_obj_align(noiseNote, LV_ALIGN_TOP_RIGHT, 0, px(2));

    // three lists
    const int lw3 = (960 - 48) / 3;
    lv_obj_t *c3 = card(scr, 12, 336, lw3 + 60, 192, "MOST HEARD, 24H", GREEN);
    lv_obj_t *c4 = card(scr, 24 + lw3 + 60, 336, lw3 - 60, 192, "HEARD THROUGH (LAST HOP)", lv_color_hex(0x60A5FA));
    lv_obj_t *c5 = card(scr, 36 + 2 * lw3, 336, lw3, 192, "LIVE", lv_color_hex(0xA78BFA));
    nodesBox = c3;
    hopsBox = c4;
    recentBox = c5;
    const int rowH = 19;
    for (int i = 0; i < 8; i++) {
        lv_obj_t *r = label(c3, fBody, TEXT, "");
        lv_obj_set_pos(r, 0, px(22 + i * rowH));
        lv_obj_set_width(r, px(lw3 + 40));
        lv_label_set_long_mode(r, LV_LABEL_LONG_CLIP);
        nodeRows.push_back(r);
        lv_obj_t *h = label(c4, fBody, TEXT, "");
        lv_obj_set_pos(h, 0, px(22 + i * rowH));
        lv_obj_set_width(h, px(lw3 - 80));
        lv_label_set_long_mode(h, LV_LABEL_LONG_CLIP);
        hopRows.push_back(h);
        lv_obj_t *e = label(c5, fBody, TEXT, "");
        lv_obj_set_pos(e, 0, px(22 + i * rowH));
        lv_obj_set_width(e, px(lw3 - 20));
        lv_label_set_long_mode(e, LV_LABEL_LONG_CLIP);
        recentRows.push_back(e);
    }
    lv_screen_load(scr);
    lv_display_set_default(prev);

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
    dirty = true;
}

bool Dashboard::logLine(const char *line, size_t n, uint32_t since)
{
    double t = 0, hops = 0, rssi = 0, snr = 0;
    std::string type, via, name, path;
    if (!jsonNum(line, n, "t", t) || t < since || t > 4e9 || !jsonStr(line, n, "type", type))
        return false;
    jsonStr(line, n, "via", via);
    jsonStr(line, n, "name", name);
    jsonStr(line, n, "path", path);
    jsonNum(line, n, "hops", hops);
    jsonNum(line, n, "rssi", rssi);
    jsonNum(line, n, "snr", snr);
    double hs = 1;
    jsonNum(line, n, "hs", hs);
    std::string last;
    const size_t hb = (size_t)std::max(1.0, std::min(3.0, hs)) * 2; // hex characters per hop hash
    if (path.size() >= hb && path.size() % hb == 0)
        last = path.substr(path.size() - hb);
    add((uint32_t)t, type, name, via, (int)hops, (int)rssi, (int)(snr * 4), last, false);
    return true;
}

void Dashboard::add(uint32_t t, const std::string &type, const std::string &from, const std::string &via, int hops,
                    int rssi, int snr4, const std::string &lastHop, bool live)
{
    const bool mt = from.rfind("MT ", 0) == 0;
    const uint32_t hour = t / 3600;
    const int hi = (int)(hour % 24);
    if (hourIdx[hi] != hour) {
        hourIdx[hi] = hour;
        hourCount[hi] = hourAdv[hi] = hourMsg[hi] = 0;
    }
    hourCount[hi]++;
    if (type == "ADVERT")
        hourAdv[hi]++;
    if (type == "TEXT" || type == "GROUP_TEXT")
        hourMsg[hi]++;
    { // the last hour, per minute (the log's lines too, in any order)
        const uint32_t minute = t / 60, nowMin = (uint32_t)time(nullptr) / 60;
        if (minute + 60 > nowMin && minute <= nowMin + 1) {
            auto &m = perMin[minute];
            (mt ? m.second : m.first)++;
            while (!perMin.empty() && perMin.begin()->first + 60 <= nowMin)
                perMin.erase(perMin.begin());
        }
    }
    if (live) {
        Row r{t, type, from, via, hops, rssi, snr4};
        recent.push_front(r);
        if (recent.size() > 8)
            recent.pop_back();
    }
    // names: adverts and Meshtastic senders (the MeshCore "MT x 2h" label loses its hop count here)
    if (!from.empty()) {
        std::string key = from;
        if (mt) {
            const size_t sp = key.rfind(' ');
            if (sp > 3 && sp + 3 >= key.size() && key.back() == 'h')
                key = key.substr(0, sp);
        }
        if (nodes.size() < 2000 || nodes.count(key)) {
            Node &nd = nodes[key];
            nd.name = key;
            nd.via = via;
            nd.count++;
            nd.last = std::max(nd.last, t);
            nd.bestSnr4 = std::max(nd.bestSnr4, snr4);
        }
    }
    if (!lastHop.empty() && !mt && (lastHops.size() < 500 || lastHops.count(lastHop)))
        lastHops[lastHop]++;
    dirty = true;
}

void Dashboard::onPacket(const hx::Packet &p, const char *via)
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
    add(p.time ? p.time : (uint32_t)time(nullptr), ti < 14 ? n[ti] : "OTHER", p.from, via ? via : "", p.pathLen, p.rssi,
        p.snr4, last, true);
}

void Dashboard::tick(uint32_t ms)
{
    if (!scr || (int32_t)(ms - renderAt) < 1000)
        return;
    renderAt = ms;
    render(); // every second: the clock, and the bars slide on through quiet minutes
}

void Dashboard::render()
{
    const uint32_t now = (uint32_t)time(nullptr), hour = now / 3600;
    char b[160];
    // header: node, links, battery and clock
    setText(hdrLinks, model.linkSummary());
    tm lt;
    const time_t tt = now;
    localtime_r(&tt, &lt);
    const int bat = model.batteryPercent();
    char clock[16];
    strftime(clock, sizeof(clock), "%H:%M:%S", &lt);
    if (bat > 100)
        snprintf(b, sizeof(b), "%s   charging   %s", model.nodeName(), clock);
    else if (bat >= 0)
        snprintf(b, sizeof(b), "%s   %d%%   %s", model.nodeName(), bat, clock);
    else
        snprintf(b, sizeof(b), "%s   %s", model.nodeName(), clock);
    setText(hdrRight, b);

    // tiles
    uint32_t tot = 0, adv = 0, msg = 0, busy = 0, busyHour = 0;
    for (int i = 0; i < 24; i++)
        if (hourIdx[i] + 24 > hour && hourIdx[i] <= hour) {
            tot += hourCount[i];
            adv += hourAdv[i];
            msg += hourMsg[i];
            if (hourCount[i] > busy)
                busy = hourCount[i], busyHour = hourIdx[i];
        }
    snprintf(b, sizeof(b), "%u", (unsigned)tot);
    setText(tileVal[0], b);
    if (busy) {
        const time_t bh = (time_t)busyHour * 3600;
        tm g;
        localtime_r(&bh, &g);
        snprintf(b, sizeof(b), "%u adv  peak %02d:00", (unsigned)adv, g.tm_hour);
    } else {
        snprintf(b, sizeof(b), "%u adv  %u msg", (unsigned)adv, (unsigned)msg);
    }
    setText(tileSub[0], b);
    unsigned heard = 0, mtN = 0;
    for (auto &kv : nodes)
        if (kv.second.last + 86400 > now) {
            heard++;
            mtN += kv.first.rfind("MT ", 0) == 0;
        }
    snprintf(b, sizeof(b), "%u", heard);
    setText(tileVal[1], b);
    snprintf(b, sizeof(b), "%u MeshCore  %u Meshtastic", heard - mtN, mtN);
    setText(tileSub[1], b);
    const hx::Stats st = model.stats();
    if (st.noiseFloor)
        snprintf(b, sizeof(b), "%d dBm", st.noiseFloor);
    else
        snprintf(b, sizeof(b), "-");
    setText(tileVal[2], b);
    lv_obj_set_style_text_color(tileVal[2], st.noiseFloor > -95 ? RED : st.noiseFloor > -105 ? AMBER : GREEN, 0);
    setText(tileSub[2], st.noiseFloor > -95 ? "high: interference nearby" : st.noiseFloor ? "the cap's receiver" : "waiting");
    if (st.lastRssi)
        snprintf(b, sizeof(b), "%d dBm", st.lastRssi);
    else
        snprintf(b, sizeof(b), "-");
    setText(tileVal[3], b);
    snprintf(b, sizeof(b), "SNR %+.1f dB   rx %u  tx %u", st.lastSnr4 / 4.0, (unsigned)st.rx, (unsigned)st.tx);
    setText(tileSub[3], b);
    if (st.airtimeTxMs != 0xFFFFFFFFu)
        snprintf(b, sizeof(b), "%u s", (unsigned)(st.airtimeTxMs / 1000));
    else
        snprintf(b, sizeof(b), "-");
    setText(tileVal[4], b);
    if (st.uptimeS)
        snprintf(b, sizeof(b), "radio up %uh %02um", (unsigned)(st.uptimeS / 3600), (unsigned)(st.uptimeS / 60 % 60));
    else
        b[0] = 0;
    setText(tileSub[4], b);

    // per-minute bars (the newest minute last), scaled to the busiest
    {
        const uint32_t nowMin = now / 60;
        while (!perMin.empty() && perMin.begin()->first + 60 <= nowMin)
            perMin.erase(perMin.begin());
        uint32_t mx = 4;
        for (auto &kv : perMin)
            mx = std::max(mx, kv.second.first + kv.second.second);
        lv_chart_set_range(chartRate, LV_CHART_AXIS_PRIMARY_Y, 0, (int32_t)mx);
        for (int i = 0; i < 60; i++) {
            auto it = perMin.find(nowMin - 59 + (uint32_t)i);
            lv_chart_set_value_by_id(chartRate, serMc, (uint32_t)i, it == perMin.end() ? 0 : (int32_t)it->second.first);
            lv_chart_set_value_by_id(chartRate, serMt, (uint32_t)i, it == perMin.end() ? 0 : (int32_t)it->second.second);
        }
        lv_chart_refresh(chartRate);
    }
    // noise: the model keeps a reading every 5 minutes
    {
        int16_t nh[288];
        const int n = model.noiseHistory(nh, 288);
        for (int i = 0; i < 288; i++) {
            const int src = i - (288 - n);
            lv_chart_set_value_by_id(chartNoise, serNoise, (uint32_t)i, src >= 0 ? nh[src] : LV_CHART_POINT_NONE);
        }
        lv_chart_refresh(chartNoise);
        if (n > 1) {
            int lo = 0, hi = -200;
            for (int i = 0; i < n; i++)
                lo = std::min<int>(lo, nh[i]), hi = std::max<int>(hi, nh[i]);
            snprintf(b, sizeof(b), "%d to %d", lo, hi);
        } else {
            snprintf(b, sizeof(b), "a reading every 5 min");
        }
        setText(noiseNote, b);
    }
    // most heard
    {
        std::vector<const Node *> v;
        char selfName[16] = "";
        if (model.meshtasticSelf()) // the attached Meshtastic node talks about itself: not a node it heard
            snprintf(selfName, sizeof(selfName), "MT !%08x", (unsigned)model.meshtasticSelf());
        for (auto &kv : nodes)
            if (kv.second.last + 86400 > now && kv.first != selfName)
                v.push_back(&kv.second);
        std::sort(v.begin(), v.end(), [](const Node *a, const Node *c) { return a->count > c->count; });
        for (size_t i = 0; i < nodeRows.size(); i++) {
            if (i < v.size()) {
                snprintf(b, sizeof(b), "%-4u %.26s   %s  %s", (unsigned)v[i]->count, v[i]->name.c_str(),
                         v[i]->bestSnr4 > -128 ? (std::to_string(v[i]->bestSnr4 / 4) + " dB").c_str() : "",
                         ago(now, v[i]->last).c_str());
                lv_obj_set_style_text_color(nodeRows[i], v[i]->name.rfind("MT ", 0) == 0 ? GREEN : TEXT, 0);
            } else if (i == 0) {
                snprintf(b, sizeof(b), "nothing heard yet");
            } else {
                b[0] = 0;
            }
            setText(nodeRows[i], b);
        }
    }
    // heard through: the last hop's hash, named when a known repeater's key starts with it
    {
        std::vector<std::pair<std::string, uint32_t>> v(lastHops.begin(), lastHops.end());
        std::sort(v.begin(), v.end(), [](auto &a, auto &c) { return a.second > c.second; });
        for (size_t i = 0; i < hopRows.size(); i++) {
            if (i < v.size()) {
                std::string who;
                uint8_t pre[3] = {};
                const size_t hb = std::min<size_t>(3, v[i].first.size() / 2);
                for (size_t k = 0; k < hb; k++)
                    pre[k] = (uint8_t)strtoul(v[i].first.substr(2 * k, 2).c_str(), nullptr, 16);
                hx::Contact c;
                for (size_t k = 0; k < model.contactCount() && who.empty(); k++)
                    if (model.contactAt(k, c) && c.type == hx::NodeType::Repeater && !memcmp(c.key, pre, hb))
                        who = c.name;
                snprintf(b, sizeof(b), "%-5u %s  %.20s", (unsigned)v[i].second, v[i].first.c_str(), who.c_str());
            } else if (i == 0) {
                snprintf(b, sizeof(b), "no flood packets yet");
            } else {
                b[0] = 0;
            }
            setText(hopRows[i], b);
        }
    }
    // live
    for (size_t i = 0; i < recentRows.size(); i++) {
        if (i < recent.size()) {
            const Row &r = recent[i];
            tm g;
            const time_t rt = r.t;
            localtime_r(&rt, &g);
            const std::string ty = r.type == "GROUP_TEXT" ? "GROUP" : r.type == "GROUP_DATA" ? "GDATA" : r.type == "ANON_REQ" ? "ANON"
                                   : r.type == "MULTIPART" ? "MULTI" : r.type == "CONTROL" ? "CTRL" : r.type;
            char sig[16] = "";
            if (r.rssi)
                snprintf(sig, sizeof(sig), "  %d dBm", r.rssi);
            snprintf(b, sizeof(b), "%02d:%02d:%02d %-6.6s %.18s%s", g.tm_hour, g.tm_min, g.tm_sec, ty.c_str(), r.from.c_str(), sig);
            lv_obj_set_style_text_color(recentRows[i], r.from.rfind("MT ", 0) == 0 ? GREEN : TEXT, 0);
        } else {
            b[0] = 0;
        }
        setText(recentRows[i], b);
    }
    dirty = false;
}

} // namespace hz
