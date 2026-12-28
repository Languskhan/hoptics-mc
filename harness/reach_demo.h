// A made-up CoreScope server for the screens' Reach pages, on a PC and in the website's demo: answers in a moment, as
// the role does (hx_reachnet.h). Every node here is made up.
#pragma once
#include "hx_model.h"
#include "lvgl.h"
#include <cstdio>
#include <cstring>

struct ReachDemo {
    hxr::Result r;
    uint32_t due = 0, traceAt = 0;
    int traceN = 0;
    static hxr::Place at(const char *n, double la, double lo)
    {
        hxr::Place p;
        snprintf(p.name, sizeof(p.name), "%s", n);
        p.lat = (float)la, p.lon = (float)lo, p.placed = true;
        return p;
    }
    bool ask(hxr::Result::Kind k, const uint8_t *hash)
    {
        if (r.state == hxr::Result::BUSY)
            return false;
        r.kind = k;
        r.state = hxr::Result::BUSY;
        r.err[0] = 0;
        r.pk = hxr::Packet();
        if (hash)
            memcpy(r.pk.hash, hash, 8);
        r.seq++;
        due = lv_tick_get() + 900;
        return true;
    }
    void hop(uint8_t a, uint8_t b, std::initializer_list<hxr::Place> who)
    {
        hxr::Hop &h = r.pk.hop[r.pk.nh++];
        h.code[0] = a, h.code[1] = b, h.size = 2;
        for (auto &p : who)
            h.at[h.n++] = p;
        h.sure = h.n == 1;
    }
    void report(const char *key, const hxr::Place &p, double snr, std::initializer_list<int> path)
    {
        hxr::Report &x = r.pk.report[r.pk.nr++];
        snprintf(x.key, sizeof(x.key), "%s", key);
        x.who = p, x.hasSnr = true, x.snr4 = (int8_t)(snr * 4);
        for (int i : path)
            x.path[x.n++] = (uint8_t)i;
    }
    const hxr::Result *get()
    {
        if (r.state != hxr::Result::BUSY || (int32_t)(lv_tick_get() - due) < 0)
            return &r;
        r.state = hxr::Result::DONE;
        r.seq++;
        if (r.kind == hxr::Result::PACKET) {
            r.pk.known = r.pk.flood = true;
            r.pk.type = 5;
            hop(0xA4, 0x10, {at("Folsom Ridge Rptr", 38.70, -121.13)});
            hop(0x3E, 0x7B, {at("Rocklin Hill", 38.79, -121.24)});
            hop(0x8B, 0x06, {at("Auburn Gap", 38.90, -121.07), at("Bayview", 37.7, -122.3)});
            hop(0xC0, 0x9D, {at("Elk Grove South", 38.42, -121.37)});
            hop(0x51, 0xF2, {at("Arden Tower", 38.60, -121.38)});
            report("010101010101", at("Colfax Lookout", 39.10, -120.95), -6.5, {0, 2});
            report("020202020202", at("Lincoln Base", 38.89, -121.29), 3.25, {1});
            report("030303030303", at("Lodi Tower", 38.13, -121.27), -9, {4, 3});
            report("040404040404", at("Sunrise Observer", 38.65, -121.27), 8.5, {});
        } else {
            hxr::Links &l = r.links;
            l = hxr::Links();
            l.days = 3;
            const struct { const char *n; double la, lo; uint32_t we, they; } d[] = {{"Folsom Ridge Rptr", 38.70, -121.13, 412, 388}, {"Arden Tower", 38.60, -121.38, 301, 276}, {"Rocklin Hill", 38.79, -121.24, 240, 251},
                                                                                     {"Auburn Gap", 38.90, -121.07, 166, 0}, {"Elk Grove South", 38.42, -121.37, 92, 71}, {"Lincoln Base", 38.89, -121.29, 0, 44}};
            for (auto &x : d) {
                hxr::Link &k = l.link[l.n++];
                k.who = at(x.n, x.la, x.lo), k.we = x.we, k.they = x.they;
            }
        }
        return &r;
    }
    void drop()
    {
        if (r.state == hxr::Result::BUSY)
            r.state = hxr::Result::IDLE, r.seq++;
    }
    hx::Model::Trace trace() const
    {
        hx::Model::Trace t;
        t.busy = traceN && lv_tick_get() - traceAt < 1800;
        t.done = traceN && !t.busy;
        t.n = (uint8_t)traceN;
        static const int8_t S[6] = {34, -14, 9, 21, -30, 12};
        for (int i = 0; i < traceN; i++)
            t.snr4[i] = S[i % 6];
        t.back4 = 26;
        return t;
    }
};
