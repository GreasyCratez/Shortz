// Sound and behaviour checks for GreasyCratez Shortz. It runs the real plugin class, not a copy of its loop.
//
//   probe                 all parts (tools/probe.py runs them side by side); --parts, --part N
//   probe --level I N     measures every Nth program from I (tools/level.py turns that into trims)
//   probe --wav DIR       renders five demo phrases
#include "mpc_plugin.h"
#define GC_PLUGIN_ENTRY(x)
#include "../src/Shortz.cpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

using mpc::MidiEvent;
typedef std::vector<float> Buf;
static int fails = 0;
static void check(bool ok, const std::string& what)
{
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++fails;
}
static std::string f2(double x) { char b[32]; std::snprintf(b, sizeof b, "%.2f", x); return b; }

struct Rig
{
    std::unique_ptr<Shortz> p{new Shortz()};
    int block = 128; double sr = 44100, ppq = 0, bpm = 120; bool playing = false;
    std::vector<MidiEvent> q; Buf L, R;
    Rig(double rate = 44100) { sr = rate; p->prepare(sr, 512); run(0.001); clear(); }
    void put(int i, float v) { p->set(i, v); }
    void clean()                          // a plain synth: no room, echo or speaker
    {
        for (int j = 0; j < kSound; ++j) p->set(j, p->param(j).def);
        put(p_rmix, 0); put(p_emix, 0); put(p_cone, 0); put(p_width, 0);
    }
    void send(MidiEvent e) { e.sampleOffset = 0; q.push_back(e); }
    void on(int n, int v = 100) { send(MidiEvent::noteOn(0, n, v)); }
    void off(int n) { send(MidiEvent::noteOff(0, n)); }
    void run(double sec) { runN((long)(sec * sr)); }
    void runN(long n)
    {
        while (n > 0)
        {
            const int k = (int)std::min<long>(n, block);
            const size_t at = L.size(); L.resize(at + k); R.resize(at + k);
            float* o[2] = {&L[at], &R[at]};
            mpc::ProcessContext c; c.outputs = o; c.numOutputs = 2; c.numFrames = k; c.sampleRate = sr;
            c.midi = q.data(); c.numMidiEvents = (int)q.size();
            c.transport.bpm = bpm; c.transport.tempoValid = true;
            c.transport.valid = true; c.transport.playing = playing; c.transport.ppqValid = playing; c.transport.ppqPos = ppq;
            p->process(c);
            if (playing) ppq += k * bpm / (60.0 * sr);
            q.clear(); n -= k;
        }
    }
    void clear() { L.clear(); R.clear(); }
    void prog(int i) { p->setProgram(i); p->reset(); runN(1); clear(); }
};

static double rms(const Buf& b, size_t a = 0, size_t e = (size_t)-1)
{ e = std::min(e, b.size()); double s = 0; for (size_t i = a; i < e; ++i) s += (double)b[i] * b[i]; return std::sqrt(s / std::max<size_t>(1, e - a)); }
static double peak(const Buf& b) { double m = 0; for (float x : b) m = std::max(m, (double)std::fabs(x)); return m; }
static double db(double x) { return 20 * std::log10(std::max(1e-9, x)); }
static bool finite(const Buf& b) { for (float x : b) if (!std::isfinite(x)) return false; return true; }
static double diffRel(const Buf& a, const Buf& b)
{ double s = 0, r = 0; for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) { s += (a[i] - b[i]) * (double)(a[i] - b[i]); r += (double)a[i] * a[i]; } return std::sqrt(s / std::max(1e-12, r)); }
static bool same(const Buf& a, const Buf& b) { return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0; }

// the strongest frequency within 70 cents of `want`, as cents from it
static double cents(const Buf& b, size_t at, size_t n, double want, double sr)
{
    auto mag = [&](double f) {
        double re = 0, im = 0;
        for (size_t i = 0; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos(2 * M_PI * i / (n - 1)), a = 2 * M_PI * f * i / sr; re += w * b[at + i] * std::cos(a); im += w * b[at + i] * std::sin(a); }
        return re * re + im * im;
    };
    double best = 0, bm = -1;
    for (double c = -70; c <= 70; c += 5) { const double m = mag(want * std::pow(2, c / 1200)); if (m > bm) { bm = m; best = c; } }
    for (double step = 2.5; step > 0.05; step *= 0.5)
        for (double c : {best - step, best + step}) { const double m = mag(want * std::pow(2, c / 1200)); if (m > bm) { bm = m; best = c; } }
    return best;
}

static const char* kChipNames[8] = {"Pulse", "Oper", "Table", "Phase", "Talk", "Rom", "Pluck", "Add"};

static void oneChip(Rig& r, int chip)
{
    r.clean();
    r.put(p_achip, (float)chip);
    r.put(p_ak1, chip == cTable || chip == cRom ? 0 : chip == cTalk ? 66 : 40);
    r.put(p_ak2, chip == cTable || chip == cPulse || chip == cRom ? 0 : 25);
    r.put(p_att, 2); r.put(p_sus, 100);
}

static void tuning(double sr)
{
    double worst = 0; std::string where;
    for (int chip = 0; chip < 8; ++chip)
    {
        std::string line = std::string("  ") + kChipNames[chip] + ":";
        for (int note : {36, 48, 60, 72, 84})
        {
            Rig r(sr); oneChip(r, chip);
            r.on(note); r.run(0.9);
            const double want = 440 * std::pow(2, (note - 69) / 12.0);
            const double c = cents(r.L, (size_t)(0.15 * sr), (size_t)(0.7 * sr), want, sr);
            line += " " + f2(c);
            if (std::fabs(c) > worst) { worst = std::fabs(c); where = kChipNames[chip] + std::string(" note ") + std::to_string(note); }
        }
        std::printf("%s cents (C2..C6)\n", line.c_str());
    }
    check(worst <= 3.0, "clean tuning at " + std::to_string((int)sr) + " Hz: worst " + f2(worst) + " cents (" + where + ")");
}

static Buf phrase(Rig& r, double sec = 1.6)
{
    r.on(48); r.on(60); r.run(0.45); r.off(48); r.on(64); r.run(0.45); r.off(60); r.on(67); r.run(sec - 1.2); r.off(64); r.off(67); r.run(0.3);
    return r.L;
}

// two different chips, both audible, for the bend tests
static void pair(Rig& r, int a, int b)
{
    r.clean();
    r.put(p_achip, (float)a); r.put(p_bchip, (float)b); r.put(p_blvl, 70); r.put(p_ak1, 45); r.put(p_bk1, 40);
}

static void bendsChange()
{
    static const int pairs[4][2] = {{cPulse, cTable}, {cOper, cPhase}, {cTalk, cRom}, {cPluck, cAdd}};
    for (int b = 0; b < kBends; ++b)
    {
        double least = 1e9; std::string at;
        for (int k = 0; k < 4; ++k)
        {
            Rig a, c; pair(a, pairs[k][0], pairs[k][1]); pair(c, pairs[k][0], pairs[k][1]);
            c.put(kBendOnParam[b], 1); c.put(kBendParam[b], 80);
            const Buf x = phrase(a, 2.4), y = phrase(c, 2.4);
            const double d = diffRel(x, y);
            if (d < least) { least = d; at = std::string(kChipNames[pairs[k][0]]) + "+" + kChipNames[pairs[k][1]]; }
        }
        check(least > 0.02, std::string("bend ") + descriptor(kBendParam[b]).name + " changes the output on all four chip pairs (least " + f2(least) + " on " + at + ")");
    }
    for (int in = 1; in < kInputs; ++in)
    {
        Rig a, c; pair(a, cOper, cPhase); pair(c, cOper, cPhase);
        a.put(p_cutoff, 3000); c.put(p_cutoff, 3000);
        c.put(p_p1_to, (float)in); c.put(p_p1_amt, 80);
        const double d = diffRel(phrase(a), phrase(c));
        check(d > 0.02, "patch input " + descriptor(p_p1_to).choices[(size_t)in] + " changes the output (" + f2(d) + ")");
    }
    for (int s = 0; s < kSources; ++s)
    {
        Rig a, c; pair(a, cOper, cPhase); pair(c, cOper, cPhase);
        if (s == 7) { a.put(p_cx, 80); a.put(p_cy, 30); a.put(p_cdepth, 0); c.put(p_cx, 80); c.put(p_cy, 30); c.put(p_cdepth, 0); }
        if (s == 6) { a.put(p_s1_amt, 95); c.put(p_s1_amt, 95); }
        c.put(p_p1_to + s, 6); c.put(p_p1_amt + s, 70);
        const double d = diffRel(phrase(a), phrase(c));
        check(d > 0.02, std::string("patch output ") + descriptor(p_p1_to + s).name + " reaches Tune A (" + f2(d) + ")");
    }
    Rig a, c; pair(a, cPulse, cTable); pair(c, cPulse, cTable); c.put(p_cx, 85); c.put(p_cy, 60);
    check(diffRel(phrase(a), phrase(c)) > 0.05, "a finger on the contact plate changes the output");
}

// forget the constructor's program (its volume is still gliding)
static Buf fresh(Rig& r) { r.p->reset(); r.run(0.001); r.clear(); return phrase(r); }

static void offIdentity()
{
    for (int k = 0; k < 8; ++k)
    {
        Rng rnd; rnd.seed(100 + k);
        auto base = [&](Rig& r) { pair(r, k, (k + 3) % 8); r.put(p_mix, (float)(k % 5)); r.put(p_emix, 20); r.put(p_rmix, 12); r.put(p_cone, 30); r.put(p_cutoff, 4000); r.put(p_fenv, 20); };
        auto junk = [&](Rig& r, bool switches, bool patches) {
            Rng j; j.seed(500 + k);
            for (int b = 0; b < kBends; ++b) { r.put(kBendOnParam[b], switches ? 1 : 0); r.put(kBendParam[b], b == b_clock ? (float)(int)(j.bi() * 90) : 20 + 70 * j.uni()); }
            if (patches) { for (int s = 0; s < kSources; ++s) { r.put(p_p1_to + s, (float)(1 + j.next() % 8)); r.put(p_p1_amt + s, 60); }
                r.put(p_cx, 70); r.put(p_cy, 40); r.put(p_steps, 1); for (int s = 0; s < 16; ++s) r.put(p_s1_bend + s, (float)(1 + j.next() % kBends)); }
            r.put(p_lstart, 50); r.put(p_addrm, 1); r.put(p_datam, 1); r.put(p_tapto, 1);
        };
        Rig a; base(a); const Buf x = fresh(a);
        Rig b; base(b); junk(b, false, false); const Buf y = fresh(b);
        Rig c; base(c); junk(c, true, true); c.put(p_damage, 0); const Buf z = fresh(c);
        Rig d; base(d); junk(d, true, true); d.put(p_k_heal, 1); d.run(0.01); d.clear(); const Buf w = fresh(d);
        check(same(x, y) && same(x, z) && same(x, w), std::string("bit identical with switches off / Damage 0 / after HEAL, ") + kChipNames[k] + "+" + kChipNames[(k + 3) % 8] +
                  (same(x, y) ? "" : " [off differs]") + (same(x, z) ? "" : " [damage 0 differs]") + (same(x, w) ? "" : " [heal differs]"));
    }
}

static void determinism()
{
    for (int pr : {8, 19, 28, 41, 45, 46})
    {
        Rig a, b; a.prog(pr); b.prog(pr);
        const Buf x = phrase(a, 2.5), y = phrase(b, 2.5);
        bool blocks = true;
        for (int bl : {1, 37, 512}) { Rig c; c.block = bl; c.prog(pr); blocks = blocks && same(phrase(c, 2.5), x); }
        Rig s; s.prog(pr); s.put(p_seed, 500);
        const Buf z = phrase(s, 2.5);
        check(same(x, y), std::string("same program, same notes, same glitch: ") + kPrograms[pr].name);
        check(blocks, std::string("blocks 1 / 37 / 512 give the same audio: ") + kPrograms[pr].name);
        std::printf("  seed 500 differs by %.2f\n", diffRel(x, z));
    }
    Rig a; a.prog(8); const Buf x = phrase(a); a.run(6); a.clear(); const Buf y = phrase(a);
    check(diffRel(x, y) < 0.05, "after silence the board starts again the same (difference " + f2(diffRel(x, y)) + ")");
    Rig b; b.prog(34); const Buf u = phrase(b); Rig c; c.prog(34); c.put(p_seed, 900); check(!same(u, phrase(c)), "another seed gives another glitch");
}

static void continuity()
{
    double worstStep = 0, worstFar = 0; std::string ws, wf;
    for (int pr = 8; pr < kProgramCount; ++pr)
    {
        double prev = 0, cleanDb = 0;
        for (int d = 0; d <= 100; d += 10)
        {
            Rig r; r.prog(pr); r.put(p_damage, (float)d); r.put(p_crash_on, 0);
            r.on(48); r.on(60); r.on(67); r.run(1.8);
            const double v = db(rms(r.L, 0, r.L.size()));
            if (d == 0) cleanDb = v;
            else if (std::fabs(v - prev) > worstStep) { worstStep = std::fabs(v - prev); ws = std::string(kPrograms[pr].name) + " at " + std::to_string(d); }
            if (std::fabs(v - cleanDb) > worstFar) { worstFar = std::fabs(v - cleanDb); wf = std::string(kPrograms[pr].name) + " at " + std::to_string(d); }
            prev = v;
        }
    }
    check(worstStep <= 6.0, "Damage in steps of 10: largest level step " + f2(worstStep) + " dB (" + ws + ")");
    check(worstFar <= 12.0, "Damage anywhere: at most " + f2(worstFar) + " dB from clean (" + wf + ")");
}

static void thrown()
{
    static const int pairs[4][2] = {{cPulse, cTable}, {cOper, cPhase}, {cTalk, cRom}, {cPluck, cAdd}};
    double worst = 0, quiet = 0; std::string w, wq;
    for (int k = 0; k < 4; ++k)
        for (int b = 0; b < kBends; ++b)
            for (int amt : {40, 100, b == b_clock ? -100 : 70})
            {
                if (b == b_crash) continue;
                Rig r; pair(r, pairs[k][0], pairs[k][1]); r.put(p_sus, 100);
                r.on(48); r.on(64); r.run(0.6);
                const double before = db(rms(r.L, r.L.size() - 13230));
                r.clear(); r.put(kBendOnParam[b], 1); r.put(kBendParam[b], (float)amt); r.run(1.2);
                const double after = db(rms(r.L));
                const std::string name = descriptor(kBendParam[b]).name + " " + std::to_string(amt) + " on " + kChipNames[pairs[k][0]] + "+" + kChipNames[pairs[k][1]];
                if (std::fabs(after - before) > worst) { worst = std::fabs(after - before); w = name; }
                for (size_t at = 4410; at + 13230 <= r.L.size(); at += 13230) { const double d = before - db(rms(r.L, at, at + 13230)); if (d > quiet) { quiet = d; wq = name; } }
            }
    check(worst <= 12.0, "a bend thrown on a held note moves the level at most " + f2(worst) + " dB (" + w + ")");
    check(quiet <= 18.0, "and no 300 ms stretch falls more than " + f2(quiet) + " dB (" + wq + ")");
}

static void recovery()
{
    Rig r; pair(r, cPulse, cTable); r.put(p_sus, 100);
    r.on(48); r.run(1.0);
    const Buf before(r.L.end() - 22050, r.L.end());
    r.put(p_starve, 100); r.run(3.0);
    const double starved = db(rms(r.L, r.L.size() - 44100));
    r.put(p_starve, 0); r.clear(); r.run(1.0);
    const double after = db(rms(r.L, 22050)), was = db(rms(before));
    check(std::fabs(after - was) < 1.0, "brown-out recovers: before " + f2(was) + " dB, starved " + f2(starved) + " dB, after " + f2(after) + " dB");
    check(starved > was - 14, "starved board is still heard");

    Rig c; pair(c, cPulse, cTable); c.put(p_crash_on, 1); c.put(p_crash, 60); c.put(p_heal_t, 1.0f); c.put(p_sus, 100);
    c.on(48); c.run(0.9); c.off(48); c.run(0.3);
    const bool was_crashed = c.p->engine().crashed;
    const double stuck = rms(c.L, c.L.size() - 4410);
    c.run(8.0);
    const double late = rms(c.L, c.L.size() - 44100);
    check(was_crashed && stuck > 0.005, "crash repeats its last buffer after the key is up (" + f2(db(stuck)) + " dB)");
    check(late < 1e-4, "and heals by itself: " + f2(db(late)) + " dB later");
    c.clear(); c.on(60); c.run(0.1);
    check(rms(c.L) > 0.02, "and the keys work again");
    Rig d; pair(d, cPulse, cTable); d.put(p_crash_on, 1); d.put(p_crash, 60); d.put(p_heal_t, 10); d.on(48); d.run(0.8); d.off(48);
    d.put(p_k_reset, 1); d.run(2.0);
    check(rms(d.L, d.L.size() - 4410) < 1e-4 && !d.p->engine().crashed, "Reset ends a crash at once");
}

static void limiter()
{
    double worst = 0; bool fin = true;
    for (int pr = 0; pr < kProgramCount; ++pr)
    {
        Rig r; r.prog(pr); r.put(p_volume, 6); r.put(p_reso, 100);
        for (int n : {36, 43, 48, 52, 55, 60, 64, 67}) r.on(n, 127);
        r.run(1.2);
        worst = std::max({worst, peak(r.L), peak(r.R)}); fin = fin && finite(r.L) && finite(r.R);
    }
    check(fin && worst <= 0.9, "eight keys flat out at +6 dB, every program: peak " + f2(worst) + " (ceiling 0.9)");
}

static void fuzz(uint32_t seed)
{
    Rig r; Rng j; j.seed(seed);
    double worst = 0; bool fin = true; double t = 0;
    while (t < 20.0)
    {
        for (int k = 0; k < 6; ++k)
        {
            const int i = (int)(j.next() % kSound);
            const mpc::Param& d = r.p->param(i);
            float v = d.min + (d.max - d.min) * j.uni();
            if (d.kind == mpc::Param::Kind::Choice || d.kind == mpc::Param::Kind::Int || d.kind == mpc::Param::Kind::Bool) v = std::floor(v + 0.5f);
            if (j.uni() < 0.2f) v = j.uni() < 0.5f ? d.min : d.max;
            if (i == p_volume) v = 6;
            r.put(i, v);
        }
        const uint32_t a = j.next() % 8;
        const int note = (int)(j.next() % 128);
        if (a < 4) r.on(note, 1 + (int)(j.next() % 127));
        else if (a == 4) r.off(note);
        else if (a == 5) r.send(MidiEvent::cc(0, j.uni() < 0.5f ? 1 : 64, (int)(j.next() % 128)));
        else if (a == 6) { r.playing = j.uni() < 0.5f; r.ppq = j.uni() * 500 - 2; r.bpm = 40 + 250 * j.uni(); }
        else if (j.uni() < 0.2f) r.send(MidiEvent::cc(0, 123, 0));
        r.block = 1 + (int)(j.next() % 512);
        const double s = 0.005 + 0.06 * j.uni();
        r.run(s); t += s;
        fin = fin && finite(r.L) && finite(r.R); worst = std::max({worst, peak(r.L), peak(r.R)});
        r.clear();
    }
    check(fin && worst <= 0.9, "20 s of random knobs, bends, cables and notes (seed " + std::to_string(seed) + "): finite, peak " + f2(worst));
    r.clean(); r.send(MidiEvent::cc(0, 64, 0)); r.send(MidiEvent::cc(0, 123, 0)); r.send(MidiEvent::cc(0, 1, 0)); r.playing = false; r.run(12); r.clear(); r.run(0.5);
    check(peak(r.L) < 1e-4, "and after all notes off it is quiet again (" + f2(db(peak(r.L))) + " dB)");
}

static void zaps()
{
    Rig r; pair(r, cPulse, cOper); r.put(p_sus, 90);
    double quietest = 0, worstPk = 0; int silent = 0;
    Rig ref; pair(ref, cPulse, cOper); ref.put(p_sus, 90); ref.on(48); ref.on(60); ref.on(64); ref.run(1.0);
    const double cleanDb = db(rms(ref.L));
    for (int i = 0; i < 200; ++i)
    {
        r.put(p_achip, (float)(i % 8)); r.put(p_bchip, (float)((i / 8) % 8));
        r.put(p_k_zap, 1); r.run(0.05); r.clear();
        r.on(48); r.on(60); r.on(64); r.run(1.0);
        const double v = db(rms(r.L));
        if (v < cleanDb - 18) ++silent;
        quietest = std::min(quietest, v - cleanDb);
        worstPk = std::max({worstPk, peak(r.L), peak(r.R)});
        r.off(48); r.off(60); r.off(64); r.run(0.05); r.clear();
    }
    check(silent == 0, "200 ZAPs: none silent (quietest " + f2(quietest) + " dB from clean)");
    check(worstPk <= 0.9, "200 ZAPs: none over the ceiling (peak " + f2(worstPk) + ")");
    // lock and undo
    Rig u; u.put(p_lock_clock, 1); u.put(p_clock, 33); u.put(p_drift, 7);
    int thrown = 0; bool locked = true;
    for (int i = 0; i < 40; ++i) { u.put(p_k_zap, 1); u.run(0.3); locked = locked && std::fabs(u.p->get(p_clock) - 33) < 0.01f && std::fabs(u.p->get(p_drift) - 7) < 0.01f; for (int b = 2; b < kBends; ++b) if (u.p->get(kBendParam[b]) != 0 && b != b_crash) { ++thrown; break; } }
    check(locked && thrown > 30, "a locked section stays, the others are thrown (" + std::to_string(thrown) + " of 40)");
    std::vector<float> a; for (int i = 0; i < kSound; ++i) a.push_back(u.p->get(i));
    u.put(p_k_zap, 1); u.run(0.3); u.put(p_k_undo, 1); u.run(0.3);
    bool back = true; for (int i = 0; i < kSound; ++i) back = back && std::fabs(u.p->get(i) - a[(size_t)i]) < 1e-3f;
    check(back, "Undo puts the board back as it was before the ZAP");
    u.put(p_k_heal, 1); u.run(0.3);
    bool healed = u.p->get(p_crash_on) == 0 && u.p->get(p_steps) == 0;
    for (int b = 0; b < kBends; ++b) healed = healed && (b == b_crash || u.p->get(kBendParam[b]) == 0);
    for (int s = 0; s < kSources; ++s) healed = healed && u.p->get(p_p1_to + s) == 0;
    check(healed, "HEAL takes every bend and cable off");
}

static void sequencer()
{
    // step 3 of 4 throws Starve: at 120 bpm and 1/4 the level dips from 1.0 to 1.5 s, every 2 s
    Rig r; pair(r, cPulse, cTable); r.put(p_sus, 100); r.put(p_steps, 1); r.put(p_srate, 0); r.put(p_slen, 4);
    r.put(p_s1_bend + 2, (float)(1 + b_starve)); r.put(p_s1_amt + 2, 70);
    r.playing = true; r.ppq = 0; r.on(48); r.run(6.0);
    auto level = [&](double a, double b) { return db(rms(r.L, (size_t)(a * 44100), (size_t)(b * 44100))); };
    bool ok = true; std::string s;
    for (int bar = 0; bar < 3; ++bar) { const double base = bar * 2.0, up = level(base + 0.6, base + 0.95), dip = level(base + 1.05, base + 1.45), after = level(base + 1.6, base + 1.95); ok = ok && up - dip > 1.5 && after - dip > 1.5; s += " " + f2(up - dip); }
    check(ok, "step 3 lands on beat 3 in every bar (dips" + s + " dB)");
    // jump: at song position beat 2 the dip is there at once
    Rig j; pair(j, cPulse, cTable); j.put(p_sus, 100); j.put(p_steps, 1); j.put(p_srate, 0); j.put(p_slen, 4); j.put(p_s1_bend + 2, (float)(1 + b_starve)); j.put(p_s1_amt + 2, 70);
    j.playing = true; j.ppq = 402.0; j.on(48); j.run(0.45);
    check(level(0.6, 0.95) - db(rms(j.L, 4410, 19000)) > 1.5, "after a jump to beat 402 the third step plays at once");
    // exact edge
    Rig e; pair(e, cPulse, cTable); e.put(p_sus, 100); e.playing = true; e.ppq = 0; e.put(p_steps, 1); e.put(p_srate, 0); e.put(p_slen, 4); e.put(p_s1_bend + 2, (float)(1 + b_clock)); e.put(p_s1_amt + 2, 100);
    Rig f; pair(f, cPulse, cTable); f.put(p_sus, 100); f.playing = true; f.ppq = 0;
    e.on(48); f.on(48); e.run(1.6); f.run(1.6);
    size_t first = 0; while (first < e.L.size() && e.L[first] == f.L[first]) ++first;
    check(first >= 44100 - 40 && first <= 44100 + 40, "the step's bend starts at sample " + std::to_string(first) + " (beat 3 = 44100)");
}

static void notes()
{
    Rig r; pair(r, cPluck, cRom); r.put(p_stick, 100); r.put(p_rel, 100);
    Rng j; j.seed(3);
    for (int i = 0; i < 300; ++i) { const int n = 30 + (int)(j.next() % 60); r.on(n); r.run(0.01 * (1 + j.next() % 5)); if (j.uni() < 0.7f) r.off(n); if (j.uni() < 0.2f) r.off(30 + (int)(j.next() % 60)); }
    for (int n = 0; n < 128; ++n) r.off(n);
    r.run(9.0);
    check(!r.p->engine().sounding(), "with envelope stick at 100 %, every voice ends after the keys are up");
    Rig m; m.put(p_voices, 0); m.on(48); m.run(0.1); m.on(60); m.run(0.1); m.off(60); m.run(0.3);
    check(m.p->engine().sounding(), "mono: letting go of the second key returns to the first");
    m.off(48); m.run(1.5); check(!m.p->engine().sounding(), "mono: and stops with the first");
    Rig s; s.send(MidiEvent::cc(0, 64, 127)); s.on(60); s.run(0.1); s.off(60); s.run(1.5); const bool held = s.p->engine().sounding();
    s.send(MidiEvent::cc(0, 64, 0)); s.run(1.5); check(held && !s.p->engine().sounding(), "the sustain pedal holds and lets go");
    Rig c; for (int n = 40; n < 52; ++n) c.on(n); c.run(0.2); for (int n = 40; n < 52; ++n) c.off(n); c.run(2); check(!c.p->engine().sounding(), "twelve keys on six voices: none left hanging");
}

static void silence()
{
    Rig r; r.run(1.0);
    check(peak(r.L) == 0 && peak(r.R) == 0, "no notes: exact silence");
    Rig b; b.prog(47); b.put(p_hum, 100); b.put(p_starve, 100); b.put(p_tap, 100); b.put(p_emix, 30); b.on(60); b.run(1.0); b.off(60); b.run(25.0); b.clear(); b.run(1.0);
    check(peak(b.L) == 0, "after the tail, exact silence again even with hum, starve and tap up (" + f2(db(peak(b.L))) + " dB)");
}

static void clicks()
{
    // knobs turned on a held note: the largest sample step stays close to that of the sound left alone
    double worst = 0; std::string w;
    for (int k : {(int)p_volume, (int)p_cutoff, (int)p_reso, (int)p_alvl, (int)p_blvl, (int)p_ak1, (int)p_etime, (int)p_cone, (int)p_width, (int)p_rmix, (int)p_emix})
    {
        Rig r; r.clean(); r.put(p_achip, cAdd); r.put(p_bchip, cAdd); r.put(p_blvl, 50); r.put(p_sus, 100); r.put(p_cutoff, 6000);
        r.on(45); r.run(0.5);
        auto step = [&](size_t a) { double m = 0; for (size_t i = a + 1; i < r.L.size(); ++i) m = std::max(m, (double)std::fabs(r.L[i] - r.L[i - 1])); return m; };
        const double alone = step(8820);
        r.clear(); const mpc::Param& d = r.p->param(k);
        for (int i = 0; i <= 100; ++i) { r.p->setNormalised(k, k == p_volume ? 0.4f + 0.005f * i : i / 100.0f); (void)d; r.run(0.008); }
        const double s = step(0) / std::max(1e-6, alone);
        if (s > worst) { worst = s; w = d.name; }
    }
    check(worst < 4.0, "knobs swept on a held note: largest step " + f2(worst) + " x the steady sound (" + w + ")");
}

static void cpu()
{
    double worst = 0; std::string w; double total = 0;
    for (int pr = 0; pr < kProgramCount; ++pr)
    {
        double best = 1e9;
        for (int rep = 0; rep < 12; ++rep)
        {
            Rig r; r.prog(pr); r.playing = true;
            for (int n : {36, 43, 48, 55, 60, 64}) r.on(n);
            r.run(0.1 + 0.12 * (rep % 4));
            const auto t0 = std::chrono::steady_clock::now();
            r.run(0.25);
            best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 400.0);
        }
        total += best;
        if (best > worst) { worst = best; w = kPrograms[pr].name; }
    }
    // everything at once: the dearest chips with every bend up
    for (int chip : {(int)cAdd, (int)cOper, (int)cPluck, (int)cTalk})
    {
        Rig r; r.clean(); r.put(p_achip, (float)chip); r.put(p_bchip, (float)chip); r.put(p_blvl, 80); r.put(p_emix, 30); r.put(p_rmix, 30); r.put(p_cone, 50);
        for (int b = 0; b < kBends; ++b) { r.put(kBendOnParam[b], 1); r.put(kBendParam[b], b == b_clock ? 0.0f : 60.0f); }
        for (int s = 0; s < kSources; ++s) r.put(p_p1_to + s, (float)(1 + s % 8));
        for (int n : {36, 43, 48, 55, 60, 64}) r.on(n);
        double pc = 1e9;
        for (int rep = 0; rep < 8; ++rep)
        {
            const auto t0 = std::chrono::steady_clock::now();
            r.run(0.25);
            pc = std::min(pc, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 400.0);
        }
        std::printf("  every bend up, two %s chips: %.2f %%\n", kChipNames[chip], pc);
        if (pc > worst) { worst = pc; w = std::string("all bends on ") + kChipNames[chip]; }
    }
    check(worst <= 3.0, "6 voices: worst " + f2(worst) + " % of a PC core (" + w + "), mean program " + f2(total / kProgramCount) + " %");
}

static void rates()
{
    for (double sr : {48000.0, 96000.0})
    {
        tuning(sr);
        double worst = 0;
        for (int pr = 0; pr < 8; ++pr)
        {
            Rig a, b(sr); a.prog(pr); b.prog(pr); a.on(60); b.on(60); a.run(0.8); b.run(0.8);
            worst = std::max(worst, std::fabs(db(rms(a.L)) - db(rms(b.L))));
        }
        check(worst < 2.0, "clean programs at " + std::to_string((int)sr) + " Hz sound as loud as at 44100 (" + f2(worst) + " dB)");
    }
}

static void programs()
{
    for (int pr = 0; pr < kProgramCount; ++pr)
    {
        Rig r; r.prog(pr); r.on(60, 100); r.run(1.0);
        double loud = 0;
        for (size_t at = 0; at + 4410 <= r.L.size(); at += 2205) loud = std::max(loud, rms(r.L, at, at + 4410));
        const double v = db(loud);
        if (v < -38 || !finite(r.L)) check(false, std::string("one pad alone: ") + kPrograms[pr].name + " " + f2(v) + " dB");
    }
    check(true, "48 programs sound from one pad");
    Rig r; r.on(60); r.run(0.5); check(rms(r.L) > 0.02, "a fresh instance plays at once");
}

typedef std::function<void()> Part;
static std::vector<Part> parts()
{
    return {[] { tuning(44100); }, bendsChange, offIdentity, determinism, continuity, thrown, recovery, limiter, [] { fuzz(11); }, [] { fuzz(22); }, [] { fuzz(33); },
            zaps, sequencer, notes, silence, clicks, rates, programs, cpu};
}

static void wav(const std::string& path, const Buf& L, const Buf& R)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    const uint32_t n = (uint32_t)L.size() * 4;
    std::fwrite("RIFF", 1, 4, f); u32(36 + n); std::fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2); u32(44100); u32(44100 * 4); u16(4); u16(16); std::fwrite("data", 1, 4, f); u32(n);
    for (size_t i = 0; i < L.size(); ++i) { u16((uint16_t)(int16_t)std::lround(clampf(L[i], -1, 1) * 32767)); u16((uint16_t)(int16_t)std::lround(clampf(R[i], -1, 1) * 32767)); }
    std::fclose(f);
}

int main(int argc, char** argv)
{
    const std::string a = argc > 1 ? argv[1] : "";
    const auto all = parts();
    if (a == "--parts") { std::printf("%d\n", (int)all.size()); return 0; }
    if (a == "--part") { all[(size_t)std::stoi(argv[2]) - 1](); return fails ? 1 : 0; }
    if (a == "--bench")
    {
        auto t = [](const char* name, std::function<void(Rig&)> set, int voices) {
            double best = 1e9;
            for (int rep = 0; rep < 25; ++rep)
            {
                Rig r; r.clean(); set(r);
                static const int n[8] = {36, 43, 48, 52, 55, 60, 64, 67};
                for (int i = 0; i < voices; ++i) r.on(n[i]);
                r.run(0.1);
                const auto t0 = std::chrono::steady_clock::now();
                r.run(0.25);
                best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 400.0);
            }
            std::printf("%-22s %.2f %%\n", name, best);
        };
        t("1 pulse", [](Rig&) {}, 1);
        t("6 pulse", [](Rig&) {}, 6);
        t("6 pulse+pulse", [](Rig& r) { r.put(p_blvl, 80); r.put(p_bchip, 0); }, 6);
        t("6 add+add", [](Rig& r) { r.put(p_achip, 7); r.put(p_bchip, 7); r.put(p_blvl, 80); }, 6);
        t("6 oper+oper", [](Rig& r) { r.put(p_achip, 1); r.put(p_bchip, 1); r.put(p_blvl, 80); }, 6);
        t("6 pulse, fx", [](Rig& r) { r.put(p_rmix, 30); r.put(p_emix, 30); r.put(p_cone, 50); }, 6);
        return 0;
    }
    if (a == "--dump")          // every program, the same phrase, raw floats: for comparing builds
    {
        for (int i = 0; i < kProgramCount; ++i)
        {
            Rig r; r.prog(i); r.playing = true;
            r.on(36, 110); r.on(48, 95); r.on(55, 80); r.run(0.9); r.on(64, 100); r.on(67, 127); r.run(0.9);
            r.off(36); r.off(48); r.on(72, 90); r.on(84, 60); r.run(0.9); r.off(55); r.off(64); r.off(67); r.off(72); r.off(84); r.run(0.8);
            FILE* f = std::fopen((std::string(argv[2]) + "/" + std::to_string(i) + ".f32").c_str(), "wb");
            std::fwrite(r.L.data(), 4, r.L.size(), f); std::fwrite(r.R.data(), 4, r.R.size(), f); std::fclose(f);
        }
        return 0;
    }
    if (a == "--cost")          // per cent of a core, 6 voices: per chip, and per bend on its own
    {
        auto cost = [](const std::function<void(Rig&)>& set) {
            Rig r; r.clean(); set(r);
            for (int n : {36, 43, 48, 55, 60, 64}) r.on(n);
            r.run(0.1);
            double best = 1e9;
            for (int rep = 0; rep < 60; ++rep)
            {
                r.clear();
                const auto t0 = std::chrono::steady_clock::now();
                r.run(0.05);
                best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 2000.0);
            }
            return best;
        };
        for (int c = 0; c < 8; ++c)
            std::printf("chip %-6s two, clean %.2f\n", kChipNames[c], cost([c](Rig& r) { r.put(p_achip, (float)c); r.put(p_bchip, (float)c); r.put(p_blvl, 80); }));
        auto base = [](Rig& r) { r.put(p_achip, cTalk); r.put(p_bchip, cTalk); r.put(p_blvl, 80); r.put(p_emix, 30); r.put(p_rmix, 30); r.put(p_cone, 50); };
        const double b0 = cost(base);
        std::printf("base (two Talk, fx) %.2f\n", b0);
        for (int b = 0; b < kBends; ++b)
            std::printf("bend %-11s +%.2f\n", descriptor(kBendParam[b]).name.c_str(),
                        cost([&](Rig& r) { base(r); r.put(kBendOnParam[b], 1); r.put(kBendParam[b], b == b_clock ? -30.0f : 60.0f); }) - b0);
        std::printf("cables all     +%.2f\n", cost([&](Rig& r) { base(r); for (int s = 0; s < kSources; ++s) r.put(p_p1_to + s, (float)(1 + s % 8)); }) - b0);
        return 0;
    }
    if (a == "--level")
    {
        for (int i = std::stoi(argv[2]); i < kProgramCount; i += std::stoi(argv[3]))
        {
            auto render = [&](int vel) {
                Rig r; r.prog(i); r.playing = true;
                r.on(48, vel); r.on(55, vel); r.on(64, vel); r.run(1.6); r.off(48); r.off(55); r.off(64);
                r.on(50, vel); r.on(57, vel); r.on(65, vel); r.on(69, vel); r.run(1.6); r.off(50); r.off(57); r.off(65); r.off(69); r.run(0.6);
                return r;
            };
            const Rig m = render(95), h = render(127);
            double loud = 0;
            for (size_t at = 0; at + 17640 <= m.L.size(); at += 4410) loud = std::max(loud, (rms(m.L, at, at + 17640) + rms(m.R, at, at + 17640)) / 2);
            std::printf("%s\t%.2f\t%.3f\t%.3f\t%.0f\t%.1f\n", kPrograms[i].name, db(loud), std::max(peak(m.L), peak(m.R)), std::max(peak(h.L), peak(h.R)), 0.0,
                        db(rms(m.L)) - db(rms(m.R)));
        }
        return 0;
    }
    if (a == "--wav")
    {
        const std::string dir = argv[2];
        const struct { const char* file; int prog; } demo[5] = {{"1-clean-organ-and-pluck", 7}, {"2-soldered-wrong", 8}, {"3-low-battery", 9}, {"4-sixteen-shorts", 40}, {"5-heal-me-zaps", 47}};
        for (const auto& d : demo)
        {
            Rig r; r.prog(d.prog); r.playing = true;
            static const int seq[8][3] = {{48, 60, 64}, {48, 62, 67}, {45, 60, 64}, {45, 57, 72}, {41, 60, 65}, {41, 57, 69}, {43, 59, 62}, {43, 55, 74}};
            for (int bar = 0; bar < 8; ++bar)
            {
                if (d.prog == 47 && bar % 2 == 0 && bar) r.put(p_k_zap, 1);
                for (int k = 0; k < 3; ++k) { r.on(seq[bar][k]); r.run(0.12); }
                r.run(0.8);
                for (int k = 0; k < 3; ++k) r.off(seq[bar][k]);
                r.run(0.14);
            }
            r.run(2.0);
            wav(dir + "/" + d.file + ".wav", r.L, r.R);
            std::printf("%s.wav  %.1f s  peak %.3f  rms %.1f dB\n", d.file, r.L.size() / 44100.0, std::max(peak(r.L), peak(r.R)), db(rms(r.L)));
        }
        return 0;
    }
    for (const auto& p : all) p();
    std::printf("%s (%d fails)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
