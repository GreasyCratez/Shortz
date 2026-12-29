// Shortz: the eight chips. Each one is a small digital sound generator with a real state (phase, registers, memory),
// and every read of that state goes through the bend lines (address short, loop window), so a bend damages the
// chip itself and not the sound after it.
//
// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace sz {

constexpr float kPi = 3.14159265358979f;
inline float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
inline uint32_t mixHash(uint32_t a, uint32_t b)
{
    uint32_t x = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u + (a << 6) + (a >> 2));
    x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
    return x;
}
inline float frac(float x) { const float f = x - (float)(int)x; return f < 0.0f ? f + 1.0f : f; }   // no library call per sample
inline float ffloor(float x) { const float t = (float)(int)x; return t > x ? t - 1.0f : t; }   // floor without a library call
inline float unit(uint32_t h) { return (float)(h >> 8) * (1.0f / 16777216.0f); }          // 0 .. <1
struct Rng {
    uint32_t s = 1;
    void seed(uint32_t v) { s = mixHash(v, 0x51ED27u) | 1u; }
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return unit(next()); }
    float bi() { return uni() * 2.0f - 1.0f; }
};

enum Chip { cPulse, cOper, cTable, cPhase, cTalk, cRom, cPluck, cAdd };
constexpr int kWaves = 16, kMips = 4, kWaveLen = 256, kSine = 1024, kDelay = 8192;
constexpr int kCycle = 64, kRomLen = 1 << 15, kWords = 8, kFrames = 8;

// ------------------------------------------------------------------------------------------------------------ memories
struct RomPart { int start = 0, len = 0, loopStart = 0; };                  // loopStart < 0: one shot
struct Memory {
    float sine[kSine + 1];
    float wave[kMips][kWaves][kWaveLen + 1];
    std::vector<float> rom;
    RomPart part[8];                                                        // flute, dog, piano, kick, snare, hat, tom, clap

    Memory()
    {
        for (int i = 0; i <= kSine; ++i) sine[i] = std::sin(2.0f * kPi * (float)i / kSine);
        buildWaves();
        buildRom();
    }
    float sn(float cyc) const                                                // sine of a phase in cycles, interpolated
    {
        const float f = frac(cyc) * kSine;
        const int i = (int)f & (kSine - 1);
        return sine[i] + (f - (float)(int)f) * (sine[i + 1] - sine[i]);
    }

private:
    void buildWaves()
    {
        // Sixteen waves from a sine to buzzy and hollow ones; four copies with fewer harmonics for the high notes.
        static const int top[kMips] = {48, 24, 12, 6};
        for (int m = 0; m < kMips; ++m)
            for (int w = 0; w < kWaves; ++w)
            {
                float t[kWaveLen] = {}, peak = 0.0f;
                for (int h = 1; h <= top[m]; ++h)
                {
                    float a = 0.0f;
                    if (w == 0) a = h == 1;
                    else if (w < 4) a = (h & 1) ? std::pow((float)h, -(4.0f - (float)w)) : 0.0f;            // towards square
                    else if (w < 8) a = std::pow((float)h, -(1.0f + 0.3f * (float)(7 - w)));                  // towards saw
                    else if (w < 12) a = (h == 1 ? 0.7f : 0.0f) + (std::abs(h - (w - 6) * 2) <= 1 ? 0.8f : 0.0f);   // one singing harmonic
                    else a = unit(mixHash((uint32_t)w, (uint32_t)h)) * std::pow((float)h, -0.7f) + (h == 1 ? 0.6f : 0.0f);
                    if (a == 0.0f) continue;
                    const float off = w >= 12 ? unit(mixHash((uint32_t)h, (uint32_t)w)) : 0.0f;
                    for (int i = 0; i < kWaveLen; ++i) t[i] += a * std::sin(2.0f * kPi * ((float)(h * i) / kWaveLen + off));
                }
                double sq = 0;
                for (float v : t) sq += (double)v * v;
                peak = (float)std::sqrt(sq / kWaveLen) * 1.45f;                 // same strength for every wave
                for (int i = 0; i < kWaveLen; ++i)
                    wave[m][w][i] = std::floor(clampf(t[i] / std::max(peak, 1e-6f), -1.0f, 1.0f) * 127.0f + 0.5f) / 127.0f;   // 8 bits
                wave[m][w][kWaveLen] = wave[m][w][0];
            }
    }
    void buildRom()
    {
        rom.assign(kRomLen, 0.0f);
        Rng r; r.seed(1987);
        int at = 0;
        auto sn64 = [&](float cyc) { return sn(cyc); };
        auto add = [&](int k, int len, int loop, auto f) {
            part[k] = {at, len, loop};
            for (int i = 0; i < len && at < kRomLen; ++i, ++at)
                rom[(size_t)at] = std::floor(clampf(f(i), -1.0f, 1.0f) * 127.0f + 0.5f) / 127.0f;
        };
        // flute-ish: breath, then a steady loop of whole cycles (64 samples a cycle, so the loop is exactly in tune)
        add(0, 64 * 48, 64 * 40, [&](int i) {
            const float c = (float)i / kCycle, a = std::min(1.0f, (float)i / 500.0f), br = std::max(0.0f, 1.0f - (float)i / (64 * 30));
            return a * (0.78f * sn64(c) + 0.16f * sn64(2 * c) + 0.08f * sn64(3 * c)) + 0.3f * br * r.bi() * sn64(c * 0.5f + 0.25f);
        });
        // dog-ish: one bark
        add(1, 64 * 90, -1, [&](int i) {
            const float c = (float)i / kCycle, u = (float)i / (64 * 90), e = std::min(1.0f, u * 30.0f) * std::pow(1.0f - u, 1.6f);
            const float bend = c * (1.0f + 0.12f * (1.0f - u));
            const float w = c - std::floor(c);
            return e * (0.5f * sn64(bend) + 0.45f * (1 - w) * sn64(4.3f * w) + 0.35f * (1 - w) * sn64(7.2f * w) + 0.22f * r.bi() * (1.0f - u));
        });
        // piano-ish: harmonics that die away, then a quiet loop
        add(2, 64 * 150, 64 * 142, [&](int i) {
            const float c = (float)i / kCycle, u = std::min(1.0f, (float)i / (64 * 142.0f));
            const float e = std::min(1.0f, (float)i / 30.0f);
            float v = 0.0f;
            for (int h = 1; h <= 7; ++h) v += sn64(h * c) * std::exp(-u * (0.9f + 0.55f * h)) / (float)h;
            return 0.62f * e * v;
        });
        add(3, 4200, -1, [&](int i) { const float t = (float)i / 16384.0f; return sn64(46.0f * t + 3.4f * (1.0f - std::exp(-t * 30.0f))) * std::exp(-t * 14.0f); });
        add(4, 3200, -1, [&](int i) { const float t = (float)i / 16384.0f; return (0.7f * r.bi() * std::exp(-t * 22.0f) + 0.45f * sn64(185.0f * t) * std::exp(-t * 30.0f)); });
        float last = 0.0f;
        add(5, 1500, -1, [&](int i) { const float x = r.bi(), y = x - last; last = x; return 0.55f * y * std::exp(-(float)i / 260.0f); });
        add(6, 3600, -1, [&](int i) { const float t = (float)i / 16384.0f; return sn64(105.0f * t + 1.5f * (1.0f - std::exp(-t * 20.0f))) * std::exp(-t * 12.0f) * 0.9f; });
        add(7, 2600, -1, [&](int i) { const float t = (float)i / 16384.0f, burst = std::fmod(t, 0.011f) < 0.006f && t < 0.033f ? 1.0f : std::exp(-(t - 0.02f) * 32.0f); return 0.65f * r.bi() * std::min(1.0f, burst); });
    }
};

// ------------------------------------------------------------------------------------------------- the talk chip's words
struct Frame { float f1, f2, f3, voice, hiss; };
// Invented syllables with vowel places of our own: "bah doo", "kee wah", ... A consonant is a short frame of hiss or closed mouth.
inline const Frame& talkFrame(int word, int frame)
{
    static const Frame ah{760, 1180, 2600, 1, 0}, ee{300, 2250, 2900, 0.9f, 0}, oo{330, 820, 2350, 1, 0}, oh{480, 900, 2500, 1, 0},
        eh{560, 1750, 2500, 0.95f, 0}, ih{400, 1900, 2600, 0.9f, 0}, uh{600, 1250, 2400, 1, 0}, mm{260, 1000, 2200, 0.5f, 0},
        ss{2600, 3800, 5200, 0, 0.8f}, kk{1400, 2300, 3200, 0, 0.55f}, bb{220, 700, 2100, 0.3f, 0.05f}, sil{300, 900, 2300, 0, 0};
    static const Frame* words[kWords][kFrames] = {
        {&bb, &ah, &ah, &mm, &bb, &oo, &oo, &sil},       // bah boo
        {&kk, &ee, &ee, &oo, &ah, &ah, &mm, &sil},       // kee wah
        {&ss, &oh, &oh, &uh, &ss, &ih, &kk, &sil},       // so sick
        {&mm, &ah, &mm, &ah, &mm, &oh, &oo, &mm},        // mama mo
        {&bb, &ih, &bb, &eh, &bb, &oh, &ah, &ee},        // bi beh bo
        {&oo, &oh, &ah, &eh, &ee, &ee, &ih, &uh},        // oo-ah-ee
        {&kk, &uh, &ss, &kk, &ah, &ss, &ee, &sil},       // cus-cas
        {&ee, &oh, &ee, &ah, &oo, &eh, &oh, &sil},       // yo yay
    };
    return *words[word & 7][frame & 7];
}

// ------------------------------------------------------------------------------------------------------------ one socket
struct ChipState {
    double ph = 0, p[4] = {0, 0, 0, 0};                    // phases
    double pos = 0;                                        // sample / word position
    double t = 0;                                          // chip time since the note, in chip seconds
    uint32_t lfsr = 0x4A71;
    double nclk = 0;
    float held = 0, lp = 0, apx = 0, apy = 0, hold = 0;
    int wpos = 0, holdN = 0;
    uint32_t cycle = 0;
    float* line = nullptr;                                 // the pluck chip's memory
    bool primed = false;
    // numbers that only change when a knob or the pitch does
    double keyInc = -1;
    float keyA = -1, keyB = -1, cacheA = 0, cacheB = 0, cacheC = 0, amp[16] = {};
    float seam = 1.0f;                                     // the loop bend's join
    double roomInc = -1, dlyInc = -1;                      // the operator and pluck chips: divisions done once a note
    float roomR = -1, room = 0, dlyComp = 0, dlyEta = 0;
    int dlyN = 2;
    float dlyFrac = 0;
    float ampTop[16] = {};                                 // the add chip: the partials that fit under half the rate
    int topKey = -1;
};

// The bend lines as a chip sees them for one tick.
struct Lines {
    bool addr = false;          // address short connected right now
    int mode = 0;               // stuck low, stuck high, crossed
    int nlines = 1;
    int order[6] = {0, 1, 2, 3, 4, 5};
    bool loop = false, inTune = true;
    float loopStart = 0.0f, loopLen = 1.0f;                 // of a cycle
    float loopSec = 1.0f;                                   // of chip time, for the chips that play in time
    float tapsShort = 0.0f;                                 // noise register taps shorted (0..1)
    float jitter = 0.0f;                                    // phase noise from those taps

    uint32_t mask[17] = {};                                 // the shorted lines, for each memory size
    float winAmt = 0.0f, winM = 1.0f;                       // the loop bend's amount and repeat count
    void prepare()                                          // once a tick, after the fields above are set
    {
        for (int bits = 1; bits <= 16; ++bits)
        {
            uint32_t m = 0;
            for (int k = 0; k < nlines; ++k) m |= 1u << std::max(0, bits - 2 - order[k]);
            mask[bits] = m;
        }
        winAmt = (1.0f - loopLen) * (1.0f / 0.94f);
        winM = (float)(1 + (int)(winAmt * 7.0f));
    }
    uint32_t ad(uint32_t a, int bits) const                 // a short on the address bus of a memory with 2^bits cells
    {
        if (!addr) return a;
        if (mode == 2)
        {
            for (int k = 0; k < nlines; ++k)
            {
                const int i = std::max(0, bits - 2 - order[k]), j = std::max(0, bits - 3 - order[(k + 3) % 6]);
                const uint32_t x = ((a >> i) ^ (a >> j)) & 1u;
                a ^= (x << i) | (x << j);
            }
            return a;
        }
        return mode == 0 ? a & ~mask[bits] : a | mask[bits];
    }
    // The loop bend: hold a piece of the cycle and pass through it again. A held piece can be flat, so at the join
    // every second pass is turned over (more as the amount rises): a held line never goes silent.
    float window(float ph, float& seam) const
    {
        seam = 1.0f;
        if (!loop) return ph;
        float x;
        int pass;
        if (inTune) { x = ph * winM; pass = (int)x; x = (x - (float)pass) * loopLen; }
        else { pass = (int)(ph / loopLen); x = ph - (float)pass * loopLen; }
        if (pass & 1) seam = 1.0f - 2.0f * winAmt;
        return frac(loopStart + x);
    }
};

struct ChipIn {
    double inc = 0.01;          // cycles per tick
    float dt = 1.0f / 44100;    // chip seconds per tick
    float k1 = 0.5f, k2 = 0.25f;
    float pm = 0.0f;            // phase push, cycles
    float per = 0.002f;         // seconds a period, for the talk chip
    int note = 60;
};

inline void noiseClock(ChipState& s, const Lines& ln, double rate)
{
    s.nclk += rate;
    while (s.nclk >= 1.0)
    {
        s.nclk -= 1.0;
        const int tap = ln.tapsShort > 0.0f && unit(mixHash(s.cycle, 77u)) < ln.tapsShort ? 6 : 1;
        const uint32_t b = (s.lfsr ^ (s.lfsr >> tap)) & 1u;
        s.lfsr = (s.lfsr >> 1) | (b << 14);
        if (!s.lfsr) s.lfsr = 0x4A71;
    }
}
inline float noiseBit(const ChipState& s) { return (s.lfsr & 1u) ? 1.0f : -1.0f; }

inline float blep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

// A read of a 2^bits memory holding a table: clean = between two cells, bent = the one cell the shorted lines point at.
inline float readCells(const float* tab, int bits, float ph, const Lines& ln)
{
    const float f = ph * (float)(1 << bits);
    const uint32_t i = (uint32_t)f & ((1u << bits) - 1u);
    if (ln.addr) return tab[ln.ad(i, bits) & ((1u << bits) - 1u)];
    return tab[i] + (f - (float)(int)f) * (tab[i + 1] - tab[i]);
}

// One tick of a chip. The phase runs on; wrap is set when a new cycle starts. Loudness of all chips is about 0.2 RMS.
#if defined(__GNUC__) || defined(__clang__)
__attribute__((always_inline))
#endif
inline float chipTick(int type, ChipState& s, const ChipIn& in, const Lines& ln, const Memory& mem, bool& wrap)
{
    s.t += in.dt;
    s.ph += in.inc;
    wrap = false;
    if (s.ph >= 1.0) { s.ph -= (double)(int)s.ph; ++s.cycle; wrap = true; }
    // the noise register only turns where somebody listens to it
    if ((type == cPulse && in.k2 > 0.0f) || type == cTalk || type == cPluck || ln.jitter > 0.0f) noiseClock(s, ln, std::min(4.0, in.inc * 32.0));
    const float ph = ln.window(frac((float)s.ph + in.pm + ln.jitter * noiseBit(s)), s.seam);
    const float inc = (float)std::min(0.45, in.inc);

    switch (type)
    {
    case cPulse:
    {
        const float duty = 0.5f - 0.42f * in.k1;
        float v;
        if (ln.addr) { const uint32_t a = ln.ad((uint32_t)(ph * 256.0f) & 255u, 8) & 255u; v = (float)a < duty * 256.0f ? 1.0f : -1.0f; }
        else
        {
            v = ph < duty ? 1.0f : -1.0f;
            float q = ph - duty; if (q < 0) q += 1.0f;
            v += blep(ph, inc) - blep(q, inc);
        }
        v -= 2.0f * duty - 1.0f;                                              // no offset at narrow duty
        v *= 0.5f / std::sqrt(duty * (1.0f - duty));
        return 0.2f * (v * (1.0f - in.k2) + in.k2 * noiseBit(s));
    }
    case cOper:
    {
        static const float ratios[8] = {0.5f, 1, 2, 3, 4, 5, 7, 9};
        const float r = ratios[std::min(7, (int)(in.k2 * 7.99f))];
        // fewer sidebands for high notes, so they do not fold over
        if (s.roomInc != in.inc || s.roomR != r)
        {
            s.roomInc = in.inc; s.roomR = r;
            s.room = clampf((0.45f / std::max(1e-4f, inc) - 1.0f) / (r + 1.0f) - 1.0f, 0.0f, 5.0f);
        }
        const float room = s.room;
        const float index = std::min(5.0f * in.k1, room) * (0.55f + 0.45f / (1.0f + (float)s.t * 3.0f)) * (1.0f / (2.0f * kPi));
        const uint32_t cyc = s.cycle;
        const float whole = (float)(cyc & 1u);                                  // half ratios need two cycles
        const float m1 = readCells(mem.sine, 10, frac((ph + whole) * r), ln);
        const float c1 = readCells(mem.sine, 10, frac(ph + index * m1 + 4.0f), ln);
        const float m2 = readCells(mem.sine, 10, frac((ph + whole) * r * 2.0f), ln);
        const float c2 = readCells(mem.sine, 10, frac(ph + index * 0.5f * m2 + 4.25f), ln);
        return 0.2f * (c1 + c2 * 0.75f);
    }
    case cTable:
    {
        const int mip = inc < 0.01f ? 0 : inc < 0.02f ? 1 : inc < 0.04f ? 2 : 3;
        float at = in.k1 * (kWaves - 1.001f) + in.k2 * 4.0f * mem.sn((float)(s.t * (0.2 + 3.0 * in.k2)));
        at = clampf(at, 0.0f, kWaves - 1.001f);
        const int w = (int)at;
        const float f = at - (float)w;
        const float a = readCells(mem.wave[mip][w], 8, ph, ln), b = readCells(mem.wave[mip][w + 1], 8, ph, ln);
        return 0.29f * (a + f * (b - a));
    }
    case cPhase:
    {
        const float fall = 1.0f / (1.0f + (float)s.t * in.k2 * in.k2 * 30.0f);
        const float warp = std::min(in.k1 * (0.25f + 0.75f * fall), clampf(1.0f - 6.0f * inc, 0.0f, 1.0f));
        const float d = 0.5f - 0.47f * warp;
        const float q = ph < d ? 0.5f * ph / d : 0.5f + 0.5f * (ph - d) / (1.0f - d);
        const float v = -readCells(mem.sine, 10, frac(q + 0.25f), ln);
        const float off = 2.0f / kPi * warp * 0.55f;                            // take most of the lean back out
        return 0.28f * (v + off);
    }
    case cTalk:
    {
        const int word = (int)(in.k1 * 7.99f);
        const float rate = 3.0f + 12.0f * in.k2;                                // frames a second
        double when = s.t * rate;
        if (ln.loop)
        {
            const double span = std::max(0.12, (double)ln.loopLen * kFrames);
            when = ln.loopStart * kFrames + (when - span * (double)(int64_t)(when / span));
        }
        uint32_t fi = (uint32_t)when & 7u;
        fi = ln.ad(fi, 4) & 7u;
        const Frame& a = talkFrame(word, (int)fi);
        const Frame& b = talkFrame(word, (int)fi + 1);
        const float u = clampf(((float)(when - (double)(int64_t)when) - 0.6f) * 2.5f, 0.0f, 1.0f);      // glide into the next
        const float per = in.per;
        const float tau = ph * per;                                             // seconds since the glottis closed
        const float env = std::min(1.0f, ph * 24.0f) * (1.0f - ph) * (1.0f - ph);
        const float f1 = a.f1 + u * (b.f1 - a.f1), f2 = a.f2 + u * (b.f2 - a.f2), f3 = a.f3 + u * (b.f3 - a.f3);
        auto form = [&](float f) { const float x = f * tau; return ln.addr ? mem.sine[ln.ad((uint32_t)(frac(x) * 1024.0f) & 1023u, 10) & 1023u] : mem.sn(x); };
        const float voiced = (form(f1) + 0.6f * form(f2) + 0.3f * form(f3)) * env * 1.9f + 0.35f * mem.sn(ph);
        const float voice = a.voice + u * (b.voice - a.voice), hiss = a.hiss + u * (b.hiss - a.hiss);
        s.lp += 0.5f * (noiseBit(s) - s.lp);
        return 0.25f * (voice * voiced + hiss * (noiseBit(s) - s.lp) * 0.8f);
    }
    case cRom:
    {
        const int sound = std::min(3, (int)(in.k1 * 3.999f));
        int k = sound;
        double step = in.inc * kCycle;
        if (sound == 3)                                                        // drums: the note picks the drum
        {
            static const int kit[12] = {3, 3, 4, 4, 7, 6, 5, 6, 5, 6, 5, 5};
            k = kit[in.note % 12];
            if (s.keyA != (float)in.note) { s.keyA = (float)in.note; s.cacheA = std::pow(2.0f, (float)((in.note / 12) - 4) * 0.25f); }
            step = (double)in.dt * 16384.0 * s.cacheA;
        }
        const RomPart& p = mem.part[k];
        double pos = s.pos;
        s.pos += step;
        if (ln.loop)
        {
            const double span = std::max((double)kCycle, (double)ln.loopLen * p.len);
            const double len = ln.inTune ? (double)((int)(span / kCycle) * kCycle) : span;
            pos = (double)((int)(ln.loopStart * p.len / kCycle) * kCycle) + (pos - len * (double)(int64_t)(pos / len));
        }
        else if (pos >= p.len)
        {
            if (p.loopStart < 0) return 0.0f;
            const int span = p.len - p.loopStart;
            pos = p.loopStart + (pos - p.loopStart - (double)span * (double)(int64_t)((pos - p.loopStart) / span));
        }
        uint32_t i = (uint32_t)std::max(0.0, pos + in.pm * kCycle);
        i = ln.ad(i, 12);
        const int grain = 1 + (int)(in.k2 * in.k2 * 11.0f);                     // the toy's slow converter
        if (--s.holdN <= 0 || grain == 1)
        {
            s.holdN = grain;
            const float a = mem.rom[(size_t)((p.start + (int)(i % (uint32_t)p.len)) & (kRomLen - 1))];
            const uint32_t j = i % (uint32_t)p.len + 1u;
            const float b = mem.rom[(size_t)((p.start + (int)(j == (uint32_t)p.len ? 0u : j)) & (kRomLen - 1))];
            const float f = (float)(pos - (double)(int64_t)pos);
            s.hold = ln.addr || in.k2 > 0.01f ? a : a + f * (b - a);
        }
        return 0.34f * s.hold * (ln.jitter > 0 ? 1.0f + ln.jitter * 8.0f * noiseBit(s) : 1.0f);
    }
    case cPluck:
    {
        const double period = 1.0 / std::max(1e-5, in.inc);
        const float c = 0.5f - 0.42f * in.k2;                                   // loop filter: y = (1-c) x + c x[n-1]
        const float loopKey = ln.loop ? ln.loopLen : 2.0f;
        if (s.keyInc != in.inc || s.keyA != in.k2 || s.keyB != in.k1 + loopKey * 4.0f)
        {
            s.keyInc = in.inc; s.keyA = in.k2; s.keyB = in.k1 + loopKey * 4.0f;
            const float w = (float)(2.0 * kPi * std::min(0.45, in.inc));
            s.cacheA = std::atan2(c * std::sin(w), 1.0f - c + c * std::cos(w)) / w;       // the filter's own delay
            const float t60 = 9.0f * (1.0f - 0.92f * in.k1) * (1.0f - 0.92f * in.k1) + 0.15f;
            float g = std::exp(-6.9f * (float)period * in.dt / t60);
            if (ln.loop) g = 1.0f - (1.0f - g) * ln.loopLen * 0.2f;              // the held line: the string does not die
            s.cacheB = std::min(0.99995f, g);
        }
        if (s.dlyInc != in.inc || s.dlyComp != s.cacheA)
        {
            s.dlyInc = in.inc; s.dlyComp = s.cacheA;
            const float D = clampf((float)period - s.cacheA, 2.0f, (float)kDelay - 4.0f);
            s.dlyN = (int)(D - 0.5f);
            s.dlyFrac = D - (float)s.dlyN;
            s.dlyEta = (1.0f - s.dlyFrac) / (1.0f + s.dlyFrac);
        }
        int N = s.dlyN;
        if (!s.primed)                                                          // the pick: one period of noise
        {
            s.primed = true;
            std::memset(s.line, 0, sizeof(float) * kDelay);
            Rng r; r.seed(s.lfsr + (uint32_t)in.note * 131u);
            float lp = 0.0f, mean = 0.0f;
            const int n = std::min(kDelay, N + 2);
            const float a = 0.12f + 0.88f * in.k2;
            for (int i = 0; i < n; ++i) { lp += a * (r.bi() - lp); s.line[(s.wpos - n + i) & (kDelay - 1)] = lp; mean += lp; }
            mean /= (float)n;
            float sq = 0.0f;
            for (int i = 0; i < n; ++i) { float& x = s.line[(s.wpos - n + i) & (kDelay - 1)]; x -= mean; sq += x * x; }
            const float g = 0.42f / std::sqrt(std::max(1e-9f, sq / (float)n));
            for (int i = 0; i < n; ++i) s.line[(s.wpos - n + i) & (kDelay - 1)] *= g;
        }
        if (ln.addr) N = (int)clampf((float)ln.ad((uint32_t)N, 12), 2.0f, (float)kDelay - 4.0f);
        const float x = s.line[(s.wpos - N) & (kDelay - 1)];
        const float eta = s.dlyEta;
        const float y = eta * (x - s.apy) + s.apx;                              // fraction of a sample (all-pass)
        s.apx = x; s.apy = y;
        float f = (1.0f - c) * y + c * s.lp;
        s.lp = y;
        f *= s.cacheB;
        if (ln.tapsShort > 0.0f) f += noiseBit(s) * ln.tapsShort * 0.012f * std::min(1.0f, std::fabs(f) * 8.0f);
        if (ln.jitter != 0.0f) f *= 1.0f + ln.jitter * noiseBit(s);
        s.line[s.wpos & (kDelay - 1)] = clampf(f, -1.5f, 1.5f);
        s.wpos = (s.wpos + 1) & (kDelay - 1);
        return 0.75f * (x + (in.pm != 0.0f ? in.pm * s.line[(s.wpos - N / 2) & (kDelay - 1)] : 0.0f));
    }
    default:    // cAdd: sixteen partials read one after the other from the same sine memory
    {
        if (s.keyA != in.k1 || s.keyB != in.k2)
        {
            s.keyA = in.k1; s.keyB = in.k2;
            const float tilt = 2.2f - 1.9f * in.k1;
            float sq = 0.0f;
            for (int h = 1; h <= 16; ++h)
            {
                s.amp[h - 1] = std::pow((float)h, -tilt) * ((h & 1) ? 1.0f : 1.0f - in.k2);
                sq += s.amp[h - 1] * s.amp[h - 1];
                s.cacheA = 0;
            }
            s.cacheA = 0.27f / std::sqrt(std::max(0.2f, sq));
            s.topKey = -1;
        }
        const int top = inc * 16.0f <= 0.45f ? 16 : (int)(0.45f / inc);
        if (top != s.topKey)
        {
            s.topKey = top;
            for (int h = 0; h < 16; ++h) s.ampTop[h] = h < top ? s.amp[h] : 0.0f;
        }
        // shorted address lines bend the phase the partials are read at
        const float at = ln.addr ? (float)(ln.ad((uint32_t)(ph * 1024.0f) & 1023u, 10) & 1023u) * (1.0f / 1024.0f) : ph;
        // sin(h x) from the two before it, four partials side by side (h, h+4, h+8, h+12) so the processor can overlap them
        const float s1 = mem.sn(at), c1 = mem.sn(at + 0.25f), two = 2.0f * c1;
        const float s2 = two * s1, s3 = two * s2 - s1, s4 = two * s3 - s2;
        const float c2 = 2.0f * c1 * c1 - 1.0f, two4 = 2.0f * (2.0f * c2 * c2 - 1.0f);
        float was[4] = {-s3, -s2, -s1, 0.0f}, now[4] = {s1, s2, s3, s4}, sum[4] = {0, 0, 0, 0};
        for (int g = 0; g < 16; g += 4)
            for (int j = 0; j < 4; ++j)
            {
                sum[j] += s.ampTop[g + j] * now[j];
                const float next = two4 * now[j] - was[j];
                was[j] = now[j]; now[j] = next;
            }
        const float v = (sum[0] + sum[1]) + (sum[2] + sum[3]);
        return s.cacheA * v;
    }
    }
}

// The sound of one tick, with the loop's join. Kept inside the sample loop: about 13 % cheaper than a call.
#if defined(__GNUC__) || defined(__clang__)
__attribute__((always_inline))
#endif
inline float chipRun(int type, ChipState& s, const ChipIn& in, const Lines& ln, const Memory& mem, bool& wrap)
{
    const float y = chipTick(type, s, in, ln, mem, wrap);
    return type == cRom || type == cPluck ? y : y * s.seam;
}

} // namespace sz
