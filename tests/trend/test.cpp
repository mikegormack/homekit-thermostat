// The trend recorder (main/TrendLog.cpp): what it stores, what it makes of that, and what is left after a power cut.
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>
#include "TrendLog.h"
#include "flash.h"
#undef time

static int64_t g_now = 1000, g_us = 5000000;
time_t  host_time(time_t *) { return (time_t)g_now; }
int64_t esp_timer_get_time() { return g_us; }

static int n_pass, n_fail;
static void ck(const std::string &name, bool ok, const std::string &info = "")
{
    ok ? n_pass++ : n_fail++;
    if (!ok) printf("FAIL trend: %s %s\n", name.c_str(), info.substr(0, 300).c_str());
}

static const int64_t T0 = 1764547200;  // 2025-12-01 00:00 UTC, a multiple of 2 hours
static std::unique_ptr<TrendLog> L;
static ThermostatControl::Status st;

static void boot() { L.reset(new TrendLog); L->load(); }
static void fresh(int sectors = SECTORS, uint8_t fill = 0xFF) { g_flash.make(sectors, fill); g_flash.power = -1; g_flash.writes = 0; boot(); }
static void set(float a, float f, float h, bool heat)
{
    st.reading[0] = {!std::isnan(a), a}; st.reading[1] = {!std::isnan(f), f};
    st.humidity = h; st.th.heating = heat; st.th.time_valid = true;
}
static void now(float a, float f, float h, bool heat) { set(a, f, h, heat); L->update(st); }
static void go(int s, int by = 5)  // time passes, with an update every so many seconds
{
    for (; s > 0; s -= by) { g_now += by; g_us += by * 1000000LL; L->update(st); }
}
static void start(int64_t t) { g_now = t; L->update(st); }
static std::string get(int hours = 24)
{
    size_t n = 12345; char *p = L->json(hours, &n);
    if (!p) return "none";
    std::string s(p, n); bool ends = p[n] == 0; free(p);
    return ends ? s : "not terminated " + s;
}
struct Row { bool ok = false; std::string s; };
struct Data { long start = -1, step = -1, heating = -1; bool storage = false; std::vector<Row> rows; std::string text; };
static Data parse(int hours = 24)
{
    Data d; d.text = get(hours); char b[8] = ""; int at = 0;
    if (sscanf(d.text.c_str(), "{\"storage\":%5[a-z],\"start\":%ld,\"step\":%ld,\"heating\":%ld,\"rows\":[%n", b, &d.start, &d.step, &d.heating, &at) != 4 || !at) return d;
    d.storage = !strcmp(b, "true");
    const char *p = d.text.c_str() + at;
    while (*p && *p != ']') {
        Row r; const char *e;
        if (*p == 'n') e = p + 4; else { e = strchr(p, ']'); if (!e) break; r.ok = true; r.s.assign(p + 1, e); e++; }
        d.rows.push_back(r); p = *e == ',' ? e + 1 : e;
    }
    if (std::string(p) != "]}") d.rows.clear();
    return d;
}
static std::string at(int64_t t, int hours = 24)
{
    Data d = parse(hours); long i = (long)((t - d.start) / d.step);
    if (t < d.start || i >= (long)d.rows.size()) return "outside";
    return d.rows[i].ok ? d.rows[i].s : "null";
}
static int filled(int hours = 24) { int n = 0; for (auto &r : parse(hours).rows) n += r.ok; return n; }
static void is(const std::string &name, const std::string &got, const std::string &want) { ck(name, got == want, got + ", not " + want); }
static void is(const std::string &name, long got, long want) { is(name, std::to_string(got), std::to_string(want)); }
static std::string S(long v) { return std::to_string(v); }

// One value every 5 minutes, without all the updates in between
static void quick(int n) { for (int i = 0; i < n; i++) { g_now += 300; g_us += 300000000LL; L->update(st); } }

static void ranges()
{
    fresh(); g_now = T0 + 3600 + 100; set(20, 22, 50, false);
    for (int h : {24, 168, 720}) {
        Data d = parse(h); int n = h == 24 ? 288 : h == 168 ? 336 : 360;
        ck("range " + S(h) + ": rows", (int)d.rows.size() == n && d.step * n == h * 3600 && d.storage && d.heating == 0, d.text);
        ck("range " + S(h) + ": ends with the present step", d.start % d.step == 0 && d.start + d.step * n > g_now && d.start + d.step * (n - 1) <= g_now, S(d.start));
        ck("range " + S(h) + ": valid", TrendLog::valid_range(h)); is("range " + S(h) + ": empty at first", filled(h), 0);
    }
    g_now = T0; ck("at the very start of a step: it is the last one", parse(168).start + 335 * 1800 == T0 && parse().start + 287 * 300 == T0);
    for (int h : {0, 1, 23, 25, 48, 721, -24}) { ck("no range of " + S(h), !TrendLog::valid_range(h)); is("nothing for " + S(h), get(h), "none"); }
}

static void measuring()
{
    fresh(); set(20, 22, 50, false); start(T0); go(295); is("nothing before the interval is over", filled(), 0);
    go(5); is("then one value", filled(), 1); is("the values", at(T0), "20.0,22.0,50,0"); is("it belongs to its start", at(T0 + 300), "null"); is("written once, with the header", g_flash.writes, 2);
    now(21, 23, 60, false); go(145); now(22, 24, 63, true); go(155);
    { Data d = parse(); float a = 0, f = 0; int hu = 0, he = 0; std::string r = at(T0 + 300); int n = sscanf(r.c_str(), "%f,%f,%d,%d", &a, &f, &hu, &he);
      ck("means", n == 4 && std::fabs(a - 21.5) < .11 && std::fabs(f - 23.5) < .11 && (hu == 61 || hu == 62), r); ck("heating: the part of the time", n == 4 && he >= 50 && he <= 53, r);
      ck("heating: in seconds", d.heating >= 150 && d.heating <= 159, S(d.heating)); }
    fresh(); set(20, 20, 50, true); start(T0); go(60); now(20, 20, 50, false); go(240); is("heating: until it stops, not longer", at(T0), "20.0,20.0,50,20");
    fresh(); set(20, 20, 50, false); start(T0); go(240); now(20, 20, 50, true); go(60); is("heating: from when it starts", at(T0), "20.0,20.0,50,20"); go(300); is("heating: goes on in the next interval", at(T0 + 300), "20.0,20.0,50,100");
    fresh(); set(20, 20, 50, true); start(T0); go(100); for (int i = 0; i < 500; i++) L->update(st); now(20, 20, 50, false); go(200);
    is("heating: many updates at once do not count more", at(T0), "20.0,20.0,50,33"); now(20, 20, 50, true); go(300); now(20, 20, 50, false); go(300); now(20, 20, 50, true); go(300); is("heating: total", parse().heating, 99 + 300 + 300);
    fresh(); set(20, 20, 50, false); start(T0); go(145); set(20, 20, 50, true); go(155); is("heating: the time before an update belongs to the old state", at(T0), "20.0,20.0,50,50");
    fresh(); set(20, 20, 50, true); start(T0); go(5); now(20, 20, 50, false); go(295); is("heating: rounded up", at(T0), "20.0,20.0,50,2"); now(20, 20, 50, true); go(1, 1); now(20, 20, 50, false); go(299, 1); is("heating: rounded down", at(T0 + 300), "20.0,20.0,50,0");
    fresh(); set(20.04f, -5.26f, 49.6f, false); start(T0); go(300); is("rounding, below zero", at(T0), "20.0,-5.3,50,0");
    fresh(); set(-19.96f, 59.96f, 100, true); start(T0); go(300); is("extremes", at(T0), "-20.0,60.0,100,100");
    fresh(); set(20, 20, 0, false); start(T0); go(300); is("no humidity at all", at(T0), "20.0,20.0,0,0");
    // sensors without a reading
    fresh(); set(NAN, 22, 50, false); start(T0); go(300); is("no ambient sensor: no humidity either", at(T0), "null,22.0,null,0");
    fresh(); set(20, NAN, 50, true); start(T0); go(300); is("no floor sensor", at(T0), "20.0,null,50,100");
    set(NAN, NAN, 50, false); fresh(); start(T0); go(300); is("no sensor at all", at(T0), "null,null,null,0");
    fresh(); set(20, 20, 50, false); start(T0); go(150); set(NAN, 22, 99, false); st.reading[0].temperature = 99; go(150); is("a sensor that fails: its last good values", at(T0).substr(0, 5) + at(T0).substr(9), "20.0,,50,0");
    fresh(); set(20, 20, 50, false); start(T0); go(150); set(NAN, 22, 99, false); go(145); is("the values of an interval are not in the next one", (go(5), now(25, 25, 70, false), go(300), at(T0 + 300)), "25.0,25.0,70,0");
}

static void clock_changes()
{
    fresh(); set(20, 20, 50, true); st.th.time_valid = false; g_now = 100; go(900); is("not set: nothing written", g_flash.writes, 0); is("not set: no rows", get(), "{\"storage\":true,\"start\":0,\"step\":300,\"heating\":0,\"rows\":[]}");
    st.th.time_valid = true; go(900); is("not set although the thermostat thinks so", g_flash.writes, 0); g_now = T0; st.th.time_valid = false; go(900); is("the thermostat has none", g_flash.writes, 0);
    st.th.time_valid = true; start(T0 + 1200); go(300); is("recorded from then on", filled(), 1); is("the time before that does not count", at(T0 + 1200), "20.0,20.0,50,100");
    go(100); st.th.time_valid = false; go(1000); now(20, 20, 50, false); go(600); is("interrupted: what was before is kept", at(T0 + 1500), "20.0,20.0,50,100"); is("interrupted: the gap is empty", at(T0 + 2100), "null");
    { int n = 0; for (int i = 0; i < 20; i++) n += at(T0 + i * 300).substr(0, 4) == "20.0" && at(T0 + i * 300) != "20.0,20.0,50,0"; is("interrupted: the gap was not heated", n, 2); }
    fresh(); set(20, 20, 50, true); start(T0); go(50); now(20, 20, 50, false); go(50); { int w = g_flash.writes; st.th.time_valid = false; go(1000); is("interrupted: written once", g_flash.writes - w, 2); } st.th.time_valid = true; go(600); is("interrupted: only the time until then", at(T0), "20.0,20.0,50,48");
    fresh(); set(20, 20, 50, true); start(T0); go(300); go(300); g_now = T0 + 299; is("the next interval is in the future", parse().heating, 300);
    fresh(); set(20, 20, 50, false); start(T0 + 200); go(100); is("joined in the middle", at(T0), "20.0,20.0,50,0");
    g_now = T0 + 7200; L->update(st); go(300); is("put forward", at(T0 + 7200), "20.0,20.0,50,0"); is("put forward: no more than that", filled(), 3); g_now = T0 + 3600; L->update(st); go(300); is("put back", at(T0 + 3600), "20.0,20.0,50,0"); is("values from the future are not shown", filled(), 3);
    g_now = T0 - 86400; is("only what is in the range", filled(), 0); g_now = T0 + 86400 + 7800; is("24 hours later: it is over", filled(), 0); ck("but it is in the 7 days", filled(168) >= 3); g_now = T0 + 8 * 86400; is("not for longer", filled(168), 0); ck("and in the 30 days", filled(720) > 0); g_now = T0 + 40 * 86400; is("not for longer either", filled(720), 0);
    fresh(); set(20, 20, 50, false); start(T0); go(300); g_now = T0 + 86400 - 1; is("the oldest one that is shown", at(T0), "20.0,20.0,50,0"); g_now++; is("a second later it is not", filled(), 0);
}

static void longer_ranges()
{
    fresh(); set(20, 22, 50, false); start(T0); quick(3); now(21, 23, 60, true); quick(3); is("7 days: mean of 30 minutes", at(T0, 168), "20.4,22.4,54,50"); quick(18);
    is("30 days: mean of 2 hours", at(T0, 720), "20.9,22.9,59,88"); is("30 days: one row", filled(720), 1); is("30 days: heating", parse(720).heating, 21 * 300); is("7 days: heating", parse(168).heating, 21 * 300); is("7 days: rows", filled(168), 4);
    fresh(); set(20, NAN, 50, false); start(T0); quick(3); set(NAN, 24, 50, false); quick(3); { std::string r = at(T0, 168); is("means: only of what there is", r.substr(0, 10), "20.0,24.0,"); }
    fresh(); set(NAN, 22, 50, false); start(T0); quick(6); is("means: nothing at all", at(T0, 168), "null,22.0,null,0");
}

static void flash_use()
{
    fresh(); set(20.5, 22, 50, true); start(T0); quick(100); std::string before = get(); boot(); is("the same after a restart", get(), before); start(g_now); quick(5); is("and it goes on", filled(), 105); is("in the same sector", g_flash.erases[0] + g_flash.erases[1], 1);
    fresh(); start(T0); quick(340); is("a sector is used completely", g_flash.erases[0] * 10 + g_flash.erases[1], 10); boot(); start(g_now); quick(1); is("the next one is taken after a restart too", g_flash.erases[0] * 10 + g_flash.erases[1], 11);
    quick(339); is("and is used completely", g_flash.erases[1] * 10 + g_flash.erases[2], 10); quick(1); is("then the third", g_flash.erases[2], 1); is("a write never needs an erased bit", g_flash.set_bits, 0); is("stays inside its partition", g_flash.outside, 0);
    // round and round
    fresh(); set(20, 22, 50, true); start(T0); bool all = true, most = true;
    for (int d = 1; d <= 100; d++) {
        quick(288); if (d % 7 == 0) { boot(); L->update(st); }
        all = all && filled(24) >= 287 && filled(168) >= (d < 7 ? d * 48 : 335); most = most && filled(720) >= (d < 30 ? d * 12 : 359);
    }
    ck("100 days: the last 24 hours and 7 days are always there", all, S(filled()) + " " + S(filled(168))); ck("100 days: the last 30 days too", most, S(filled(720)));
    { int lo = 1 << 30, hi = 0; for (int e : g_flash.erases) { lo = std::min(lo, e); hi = std::max(hi, e); } ck("all sectors wear alike", hi - lo <= 1 && hi <= 100 * 288 / 340 / SECTORS + 2, S(lo) + " to " + S(hi)); }
    { Data d = parse(720); ck("30 days of heating", d.heating >= 359 * 7200 && d.heating <= 720 * 3600, S(d.heating)); } is("100 days: no bit set by a write", g_flash.set_bits, 0); is("100 days: inside the partition", g_flash.outside, 0);
    set(-19.96f, -19.96f, 100, true); quick(288 * 31); for (int h : {24, 168, 720}) { std::string s = get(h); Data d = parse(h); ck("the longest answer fits (" + S(h) + ")", d.rows.size() >= 288 && s.size() > 5000 && s.substr(s.size() - 2) == "]}", S(s.size())); }
}

static void clearing()
{
    { fresh(); set(20, 22, 50, true); start(T0); quick(800); std::vector<int> e = g_flash.erases; L->clear(); is("nothing left", filled() + filled(720) + parse().heating, 0); ck("does not erase, which takes long", e == g_flash.erases); is("sets no bits", g_flash.set_bits, 0); boot(); is("after a restart too", filled(720), 0); }
    start(g_now - g_now % 300); go(300); is("recording goes on after that", filled(720), 1); boot(); is("and stays", filled(720), 1);
    fresh(); set(20, 20, 50, false); start(T0); go(295); L->clear(); go(5); go(300); is("the interval that was being measured is forgotten too", filled(), 1);
    fresh(); set(20, 20, 50, false); start(T0); quick(400); L->clear(); quick(3); is("then written", filled(), 2); boot(); is("the new ones are found after a restart", filled(), 2); L->clear(); L->clear(); is("twice", filled(), 0);
    fresh(); set(20, 20, 50, false); start(T0); for (int i = 0; i < 3; i++) { quick(2); L->clear(); L->update(st); } is("sectors are used in turn all the same", g_flash.erases[0] * 100 + g_flash.erases[1] * 10 + g_flash.erases[2], 111);
    fresh(); L->clear(); is("nothing to clear: nothing written", g_flash.writes, 0);
    fresh(); set(20, 20, 50, false); start(T0); quick(345); L->clear(); start(g_now); quick(2); boot(); start(g_now); quick(345); boot(); is("the order is right again", filled(), 287);
    fresh(); set(20, 20, 50, false); start(T0); quick(345); L->clear(); boot(); start(g_now); quick(30); boot(); start(g_now); quick(345); boot(); is("the order is right again, with a restart", filled(), 287);
}

static void contents()
{
    // whatever was in that part of the flash before
    for (int fill : {0x00, 0xA5, 0x5A, 0xFE}) { fresh(SECTORS, (uint8_t)fill); g_now = T0; is("old contents " + S(fill) + ": ignored", filled(720), 0); set(20, 22, 50, true); start(T0); quick(3); is("old contents " + S(fill) + ": recorded", filled(), 3); boot(); is("old contents " + S(fill) + ": after a restart", filled(), 3); }
    srand(7); g_flash.make(SECTORS); for (auto &b : g_flash.data) b = (uint8_t)rand(); g_flash.set_bits = 0; boot(); start(T0); quick(1000); is("random contents", filled(), 287); is("random contents: erased first", g_flash.set_bits, 0);
    // a damaged record is left out
    fresh(); set(20, 22, 50, false); start(T0); quick(10); int hidden = 0; for (int i = 0; i < 12; i++) { uint8_t &b = g_flash.data[16 + 3 * 12 + i]; uint8_t v = b; b ^= 0x10; hidden += filled(720) == 1 && filled() == 9; b = v; } is("any damaged byte hides that record only", hidden, 12); is("and nothing else", filled(), 10);
    for (int i : {0, 5, 9}) { uint8_t &b = g_flash.data[i]; uint8_t v = b; b ^= 4; is("a damaged header hides its sector", filled(), 0); b = v; }
    g_flash.data[5] ^= 4; boot(); start(g_now); quick(2); is("a damaged header: goes on in another one", filled(), 2);
    fresh(); start(T0); quick(400); g_flash.fail_read = 1; { int n = filled(); ck("a sector that cannot be read: the others are shown", n > 30 && n < 100, S(n)); } boot(); g_flash.fail_read = 0; L->update(st); quick(1); is("cannot be read at the start: goes on in the newest one", g_flash.erases[1] * 10 + g_flash.erases[2], 10);
    fresh(); set(20, 20, 50, true); start(T0); quick(400); g_flash.fail_data = 1; { int n = filled(); ck("records that cannot be read are not used", n > 30 && n < 100, S(n)); } g_flash.fail_data = 0; g_flash.fail_read = 2; { int n = filled(); ck("nor are those of a sector whose header cannot be read", n > 200 && n < 240, S(n)); } boot(); g_flash.fail_read = 0; { int e = g_flash.erases[1]; L->update(st); quick(1); is("the newest one cannot be read at the start: it is replaced", g_flash.erases[1], e + 1); }
    fresh(); start(T0); quick(5); g_flash.make(SECTORS + 1, 0x5A); g_flash.fail_read = 1; boot(); g_flash.fail_read = 0; start(g_now); quick(2); is("nothing can be read: starts anew", filled(), 2); g_flash.set_bits = 0;
}

static void power_cuts()
{
    int lost = 0, wrong = 0, stuck = 0; g_flash.set_bits = 0;
    for (int cut = 0; cut < 12; cut++) { fresh(); set(20, 22, 50, true); start(T0); quick(20); g_flash.power = cut; quick(1); g_flash.power = -1; boot(); if (filled() != 20) lost++; start(g_now); quick(5); if (filled() != 25 && filled() != 26) stuck++; boot(); start(g_now); quick(5); if (filled() < 30) stuck++; if (g_flash.set_bits) wrong++; }
    is("while writing a record: nothing else is lost", lost, 0); is("while writing a record: goes on behind it", wrong * 100 + stuck, 0);
    lost = wrong = stuck = 0;
    for (int cut : {0, 1, 2, 3, 4, 5, 8, 11, 12, 15, 16, 17, 100, 2000, 4095, 4096, 4097, 4100, 4101, 4104, 4107, 4108, 4111, 4112, 4113, 4118, 4123}) {
        fresh(3); set(20, 22, 50, true); start(T0); quick(340 * 5); int n = filled(168);  // now the next sector is needed
        g_flash.set_bits = 0; g_flash.power = cut; quick(1); g_flash.power = -1; boot(); int m = filled(168); if (m < n - 340 / 6 - 2 || filled() < 286) lost++;
        start(g_now); quick(400); if (filled() != 287) stuck++; boot(); if (filled() != 287) stuck++; if (g_flash.set_bits) wrong++;
    }
    is("while changing to the next sector: only the oldest are lost", lost, 0); is("while changing to the next sector: goes on", stuck, 0); is("while changing to the next sector: erased again", wrong, 0); is("inside the partition", g_flash.outside, 0);
}

static void failures()
{
    fresh(); set(20, 22, 50, true); start(T0); quick(5); g_flash.fail_write = 1; quick(1); quick(3); is("a write fails: only that one is missing", filled(), 8); boot(); is("a write fails: after a restart", filled(), 8);
    fresh(); start(T0); g_flash.fail_erase = 1; quick(1); quick(3); is("a sector cannot be erased: the next one", filled() * 100 + g_flash.erases[0] * 10 + g_flash.erases[1], 301);
    fresh(); start(T0); g_flash.fail_write = 1; quick(1); quick(3); is("a header cannot be written: the next one", filled() * 10 + g_flash.erases[1], 31); boot(); is("and after a restart", filled(), 3);
    fresh(); start(T0); quick(345); g_flash.fail_erase = 1; quick(400); ck("later on too", filled() >= 286, S(filled()));
    fresh(); start(T0); quick(400); g_flash.fail_write = 1; L->clear(); is("one sector cannot be cleared: the others are", filled(720) > 0 && filled() < 288, 1); g_flash.fail_write = 0;
    // no partition, or one that is too small
    g_flash.there = false; g_flash.writes = 0; boot(); start(T0); go(900); L->clear(); is("no partition: writes nothing", g_flash.writes, 0); ck("no partition: says so", get().find("{\"storage\":false,") == 0 && parse().rows.size() == 288, get()); is("no partition: no values", filled(720), 0); g_flash.there = true;
    fresh(1); start(T0); go(900); ck("only one sector: not used", !parse().storage && !g_flash.writes); fresh(2); start(T0); quick(1000); ck("two sectors are enough to work", filled() >= 286, S(filled()));
    TrendLog x; size_t n; char *p = x.json(24, &n); ck("asked before the start", p && strstr(p, "false")); free(p); x.update(st); x.clear();
    ck("the partition is large enough for 30 days", (SECTORS - 1) * 340 >= 30 * 288);
}

static std::string csv(int hours = 24, size_t *pieces = nullptr, size_t *largest = nullptr)
{
    std::string s; size_t n = 0, big = 0;
    bool ok = L->csv(hours, [&](const char *p, size_t k) { s.append(p, k); n++; big = std::max(big, k); return true; });
    if (pieces) *pieces = n;
    if (largest) *largest = big;
    return ok ? s : "failed";
}
static std::vector<std::string> lines(const std::string &s)
{
    std::vector<std::string> l; size_t at = 0, e;
    while ((e = s.find("\r\n", at)) != std::string::npos) { l.push_back(s.substr(at, e - at)); at = e + 2; }
    if (at != s.size()) l.push_back("unfinished: " + s.substr(at));
    return l;
}
static void csv_export()
{
    const std::string head = "Time,Unix time,Ambient (C),Floor (C),Humidity (%),Heating active (%)\r\n";
    fresh(); g_now = T0; is("csv: nothing recorded: only the head", csv(), head); g_now = 1000; is("csv: no clock: only the head", csv(), head);
    set(20.04f, -5.26f, 49.6f, true); start(T0); go(300); set(NAN, 22, 50, false); start(g_now); go(0); fresh(); set(20.04f, -5.26f, 49.6f, true); start(T0); go(300); is("csv: a line", csv(), head + "2025-12-01 00:00,1764547200,20.0,-5.3,50,100\r\n");
    fresh(); set(NAN, 22, 50, false); start(T0); go(300); is("csv: no ambient sensor", lines(csv())[1], "2025-12-01 00:00,1764547200,,22.0,,0");
    fresh(); set(20, NAN, 0, true); start(T0); go(300); is("csv: no floor sensor", lines(csv())[1], "2025-12-01 00:00,1764547200,20.0,,0,100");
    fresh(); set(NAN, NAN, 0, false); start(T0 + 47 * 300); go(300); is("csv: no sensor, time of day", lines(csv())[1], "2025-12-01 03:55,1764561300,,,,0");
    for (int h : {24, 168, 720}) { fresh(); g_now = T0; is("csv: nothing for an empty range " + S(h), lines(csv(h)).size(), 1); }
    // complete and in order, also when the flash has gone round
    for (int days : {1, 2, 29, 45}) {
        fresh(); set(-19.96f, -19.96f, 100, true); start(T0); quick(288 * days);
        for (int h : {24, 168, 720}) {
            size_t pieces, big; std::string s = csv(h, &pieces, &big); auto l = lines(s); long start_s = parse(h).start; int good = 0; long last = 0;
            for (size_t i = 1; i < l.size(); i++) { long ts = 0; if (l[i].size() > 17 && sscanf(l[i].c_str() + 17, "%ld", &ts) == 1 && (last == 0 || ts == last + 300) && l[i].substr(27) == ",-20.0,-20.0,100,100") good++; last = ts; }
            long want = (g_now - 300 - std::max((long)T0, start_s)) / 300 + 1;
            ck("csv: every value, in order: " + S(days) + " days, range " + S(h), good == want && (long)l.size() == want + 1 && last == g_now - 300, S(good) + " of " + S((long)l.size()) + ", not " + S(want));
            ck("csv: pieces: " + S(days) + " days, range " + S(h), big <= TrendLog::CSV_PIECE && pieces >= s.size() / TrendLog::CSV_PIECE && (s.size() < 5000 || pieces < s.size() / 800), S((long)pieces) + " of up to " + S((long)big));
        }
    }
    ck("csv: the first one of the range", lines(csv(168))[1].find("," + S(parse(168).start) + ",") == 16, lines(csv(168))[1]);
    { fresh(); set(20, 20, 50, false); start(T0); quick(10); g_now = T0 + 600; is("csv: values from the future are left out", lines(csv()).size(), 1 + 3); g_now = T0 + 599; is("csv: nor the very next one", lines(csv()).size(), 1 + 2); g_now = T0 + 86400 + 299; is("csv: the oldest one", lines(csv()).size(), 1 + 9); }
    fresh(3); set(20, 20, 50, false); start(T0); quick(340 * 5 + 10); is("csv: a full flash: from the oldest sector on", lines(csv(168)).size(), 1 + 340 * 2 + 10);
    // only good records
    fresh(); set(20, 20, 50, false); start(T0); quick(10); g_flash.data[16 + 3 * 12 + 5] ^= 1; is("csv: a damaged one is left out", lines(csv()).size(), 1 + 9); L->clear(); is("csv: cleared", csv(), head);
    fresh(); set(20, 20, 50, false); start(T0); quick(400); g_flash.fail_data = 1; is("csv: a sector that cannot be read is left out", lines(csv(168)).size(), 1 + 60); g_flash.fail_data = 0; g_flash.fail_read = 2; is("csv: nor one with a bad header", lines(csv(168)).size(), 1 + 340); g_flash.fail_read = 0;
    // the connection is lost
    int calls = 0; ck("csv: lost at once", !L->csv(168, [&](const char *, size_t) { calls++; return false; })); is("csv: lost at once: not tried again", calls, 1); calls = 0; ck("csv: lost later", !L->csv(168, [&](const char *, size_t) { return ++calls < 5; })); is("csv: lost later: not tried again", calls, 5);
    { fresh(); g_now = T0; calls = 0; ck("csv: lost with the last piece", !L->csv(24, [&](const char *, size_t) { calls++; return false; })); }
    // recording goes on while it is being sent
    fresh(); set(20, 20, 50, false); start(T0); quick(400); int64_t n0 = g_now; size_t total = 0; bool ok = L->csv(168, [&](const char *, size_t k) { total += k; if (g_now < n0 + 1500) quick(1); return true; }); ck("csv: the thermostat is not held up by it", ok && total > 400 * 40 && g_now == n0 + 1500); is("csv: and nothing is lost", lines(csv(168)).size(), 1 + 405);
    { calls = 0; ok = L->csv(168, [&](const char *, size_t) { if (++calls == 3) L->clear(); return true; }); ck("csv: cleared meanwhile", ok && calls < 25, S(calls)); is("csv: cleared meanwhile: empty after it", csv(168), head); }
    for (int when : {1, 2, 9, 12}) {  // the next sector is begun in the middle of it, also with the flash full
        for (int days : {3, 60}) { fresh(); set(20, 20, 50, false); start(T0); quick(340 * (days == 3 ? 3 : 48)); calls = 0; std::string all; int64_t last = g_now - 300; ok = L->csv(168, [&](const char *p, size_t k) { all.append(p, k); if (++calls == when) quick(1); return true; });
            auto l = lines(all); long prev = 0; int n = 0; for (size_t i = 1; i < l.size(); i++) { long ts = atol(l[i].c_str() + 17); if (!prev || ts == prev + 300) n++; prev = ts; }
            ck("csv: a new sector meanwhile: no gap (" + S(when) + ", " + S(days) + ")", ok && n == (int)l.size() - 1 && n >= (days == 3 ? 1020 : 2010) && prev >= last, S(n) + " of " + S((long)l.size() - 1) + " to " + S(prev - last)); } }
    for (int day : {0, 1}) { fresh(); set(20, 20, 50, false); start(T0 + day * 86400); quick(3); ck("csv: date", lines(csv())[1].substr(0, 10) == (day ? "2025-12-02" : "2025-12-01")); }
    g_flash.there = false; boot(); g_now = T0; is("csv: no partition: only the head", csv(), head); g_flash.there = true;
}

int main()
{
    freopen("NUL", "w", stderr);
    ranges(); measuring(); clock_changes(); longer_ranges(); flash_use(); clearing(); contents(); power_cuts(); failures(); csv_export();
    printf("%d passed, %d failed\n", n_pass, n_fail);
    return n_fail != 0;
}
