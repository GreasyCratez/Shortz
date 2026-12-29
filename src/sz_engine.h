// Shortz: the board. Up to six voices with two chip sockets each, one master clock for all chips, and the bends.
//
// SPDX-License-Identifier: MIT
//
//   notes -> voices: chip A + chip B -> mix mode -> data / ladder bends -> envelope -> bus
//   bus -> crash (repeats its last buffer) -> level guard (only while a bend acts) -> starve / hum
//   -> filter -> toy cone -> echo -> room
//
// Every bend works out to exactly nothing when its amount is 0, so the clean synth is the same to the last bit.
#pragma once
#include "sz_chips.h"
#include "sz_params.h"

namespace sz {

constexpr int kVoices = 6, kTick = 16;
constexpr int kEcho = 1 << 18, kCrash = 1 << 15;

inline float lineRate(int i) { static const float b[6] = {1.0f, 0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f}; return b[i < 0 ? 0 : i > 5 ? 5 : i]; }
inline float exp2f_(float x) { return std::pow(2.0f, x); }          // control rate only

// ------------------------------------------------------------------------------------------- what the knobs ask for
struct Ctl {
    float sr = 44100.0f, bpm = 120.0f;
    int chip[2] = {0, 2}, tune[2] = {0, 0}, mix = 0, voices = 6, brange = 2, seed = 7;
    float lvl[2] = {0.8f, 0}, k1[2] = {0.5f, 0.5f}, k2[2] = {0.25f, 0.25f}, mixamt = 0.4f, glide = 0;
    bool inTune = true;
    float bend[kBends] = {};                // effective amounts, 0..1 (clock -1..1)
    int addrm = 0, datam = 2, tapto = 0;
    float lstart = 0.2f, healT = 3.0f;
    int cableTo[kSources] = {};
    float cableAmt[kSources] = {};
    bool patched = false;
    float cx = 0, cy = 0, cdepth = 0.6f;    // contact, 0 when not touched
    float cutoff = 14000, reso = 0.12f, fenv = 0;
    int ftype = 0;
    float att = 3, dec = 600, sus = 0.7f, rel = 250;
    float echoBeats = 0.75f, efb = 0.35f, emix = 0, rsize = 0.4f, rmix = 0.08f, cone = 0.2f, width = 0.4f;
    bool stepsOn = false;
    float stepBeats = 0.25f;
    int slen = 16, sbend[16] = {};
    float samt[16] = {};
    float damage = 1.0f;
};

inline Ctl derive(const Patch& p, float sr, float bpm)
{
    Ctl c;
    c.sr = sr; c.bpm = bpm;
    auto pct = [&](int i) { return p[(size_t)i] * 0.01f; };
    auto n = [&](int i) { return (int)std::floor(p[(size_t)i] + 0.5f); };
    c.damage = pct(p_damage);
    c.chip[0] = n(p_achip); c.chip[1] = n(p_bchip); c.tune[0] = n(p_atune); c.tune[1] = n(p_btune);
    c.lvl[0] = pct(p_alvl); c.lvl[1] = pct(p_blvl); c.k1[0] = pct(p_ak1); c.k1[1] = pct(p_bk1); c.k2[0] = pct(p_ak2); c.k2[1] = pct(p_bk2);
    c.mix = n(p_mix); c.mixamt = pct(p_mixamt);
    c.voices = n(p_voices) == 0 ? 1 : n(p_voices) == 1 ? 4 : 6;
    c.glide = pct(p_glide); c.brange = n(p_brange); c.seed = n(p_seed); c.inTune = p[p_intune] > 0.5f;
    for (int b = 0; b < kBends; ++b)
    {
        const float v = p[(size_t)kBendParam[b]] * 0.01f * c.damage;
        c.bend[b] = p[(size_t)kBendOnParam[b]] > 0.5f ? v : 0.0f;
    }
    c.addrm = n(p_addrm); c.datam = n(p_datam); c.tapto = n(p_tapto);
    c.lstart = pct(p_lstart); c.healT = p[p_heal_t];
    static const int to[kSources] = {p_p1_to, p_p2_to, p_p3_to, p_p4_to, p_p5_to, p_p6_to, p_p7_to, p_p8_to};
    static const int am[kSources] = {p_p1_amt, p_p2_amt, p_p3_amt, p_p4_amt, p_p5_amt, p_p6_amt, p_p7_amt, p_p8_amt};
    for (int i = 0; i < kSources; ++i)
    {
        c.cableTo[i] = n(to[i]);
        c.cableAmt[i] = pct(am[i]) * c.damage;
        if (c.cableTo[i] > 0 && c.cableAmt[i] != 0.0f) c.patched = true; else c.cableTo[i] = 0;
    }
    c.cx = pct(p_cx); c.cy = pct(p_cy); c.cdepth = pct(p_cdepth) * c.damage;
    c.cutoff = p[p_cutoff]; c.reso = pct(p_reso); c.ftype = n(p_ftype); c.fenv = pct(p_fenv);
    c.att = p[p_att]; c.dec = p[p_dec]; c.sus = pct(p_sus); c.rel = p[p_rel];
    static const float eb[6] = {0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
    c.echoBeats = eb[std::min(5, std::max(0, n(p_etime)))]; c.efb = pct(p_efb); c.emix = pct(p_emix);
    c.rsize = pct(p_rsize); c.rmix = pct(p_rmix); c.cone = pct(p_cone); c.width = pct(p_width);
    c.stepsOn = p[p_steps] > 0.5f; c.stepBeats = lineRate(n(p_srate)); c.slen = std::max(1, std::min(16, n(p_slen)));
    for (int i = 0; i < 16; ++i) { c.sbend[i] = n(p_s1_bend + i); c.samt[i] = pct(p_s1_amt + i); }
    return c;
}

struct Voice {
    bool on = false, gate = false, held = false;
    int note = 60, stage = 0, number = 0;
    float vel = 1.0f, env = 0.0f;
    float pitch = 60.0f, target = 60.0f;
    uint64_t born = 0;
    int scramble = 0;
    ChipState s[2];
    Rng rng;
    uint32_t seed = 1;
    float last = 0.0f, fade = 0.0f;                  // for a soft hand-over when a voice is taken
    float stickLeft = 0.0f, hang = 0.0f;             // the stuck envelope
    bool csel = false;
    float panL = 1, panR = 1;
    // worked out each tick
    double inc[2] = {0.01, 0.01}, syncInc = 0.01, syncPh = 0;
    float hz = 261.6f;
};

class Engine {
public:
    Memory mem;
    Ctl c;
    Voice v[kVoices];

    // hands
    float pitchWheel = 0, modWheel = 0, pressure = 0;
    bool pedal = false;

    // what the lamps and tests read
    float actLines = 0, actClock = 0, actMemory = 0, actPower = 0, actPatch = 0, supply = 1.0f;
    bool crashed = false;
    int stepNow = -1;
    float fold[kBends] = {};                         // bend amounts in force now, steps and patch included

    Engine() : line_((size_t)kVoices * 2 * kDelay), echo_((size_t)kEcho * 2), crashBuf_(kCrash), room_(kRoomLen)
    {
        for (int i = 0; i < kVoices; ++i)
            for (int k = 0; k < 2; ++k) v[i].s[k].line = &line_[(size_t)(i * 2 + k) * kDelay];
        reset();
    }

    void reset()                                      // everything off and forgotten
    {
        for (auto& x : v) { clearVoice(x); x.on = x.gate = x.held = false; x.env = 0; x.fade = 0; x.last = 0; }
        std::fill(echo_.begin(), echo_.end(), 0.0f);
        std::fill(room_.begin(), room_.end(), 0.0f);
        ew_ = 0; echoLen_ = 0; rw_ = 0; quiet_ = 1 << 28;
        pitchWheel = modWheel = pressure = 0; pedal = false; monoN_ = 0;
        fl_[0] = fl_[1] = fb_[0] = fb_[1] = 0; dcx_[0] = dcx_[1] = dcy_[0] = dcy_[1] = 0;
        coneL_[0] = coneL_[1] = coneH_[0] = coneH_[1] = 0; rlp_[0] = rlp_[1] = 0;
        born_ = 0; lastNote_ = 60; cutSm_ = 0; freeBeat_ = 0;
        boardReset(1);
    }

    // The board as it is at power on. Called when the first note after silence arrives, so a program and a note
    // always give the same glitch, and by the Reset key.
    void boardReset(int seed)
    {
        acc_ = 0; held_ = 0; heldSide_ = 0; count_ = 0;
        rng_.seed((uint32_t)seed * 2654435761u);
        drift_ = driftTo_ = 0; driftLeft_ = 0;
        rotK1_ = rotK2_ = rotTune_ = rotPh_ = 0; rotLeft_ = 0;
        crashed = false; crashWait_ = 0; crashLeft_ = 0; crashPos_ = 0; crashW_ = 0; loud_ = 0;
        brownLeft_ = 0; brownNext_ = 0; humPh_ = 0; lfoPh_ = 0; sh_ = 0; shLeft_ = 0;
        guard_ = 1; meas_ = 0; bus_ = 0; busA_ = 0; busB_ = 0; boardT_ = 0; guardOn_ = false;
    }

    bool sounding() const
    {
        for (const auto& x : v) if (x.on) return true;
        return false;
    }
    bool silent() const { return !sounding() && quiet_ > (int)(2.0f * c.sr); }

    // ------------------------------------------------------------------------------------------------------- notes
    void noteOn(int note, float vel)
    {
        if (!sounding() && quiet_ > (int)(0.05f * c.sr)) { boardReset(c.seed); born_ = 0; }
        if (silent())                                   // nothing left of the last tail: start from the same place every time
        {
            fl_[0] = fl_[1] = fb_[0] = fb_[1] = 0; dcx_[0] = dcx_[1] = dcy_[0] = dcy_[1] = 0;
            coneL_[0] = coneL_[1] = coneH_[0] = coneH_[1] = 0; for (float& x : lpc_) x = 0;
            cutSm_ = 0; echoLen_ = 0;
        }
        lastNote_ = note;
        if (c.voices == 1)
        {
            pushMono(note);
            Voice& x = v[0];
            if (x.on && x.gate) { x.note = note; x.target = (float)note; x.held = false; return; }     // legato
            start(x, note, vel);
            return;
        }
        Voice* pick = nullptr;
        for (int i = 0; i < c.voices && !pick; ++i) if (v[i].on && v[i].note == note) pick = &v[i];     // the same key again
        for (int i = 0; i < c.voices && !pick; ++i) if (!v[i].on) pick = &v[i];
        if (!pick)
        {
            float best = 1e9f;
            for (int i = 0; i < c.voices; ++i)
            {
                const float score = (v[i].gate ? 10.0f : 0.0f) + v[i].env + (float)(v[i].born % 1000000) * 1e-7f;
                if (score < best) { best = score; pick = &v[i]; }
            }
        }
        start(*pick, note, vel);
    }
    void noteOff(int note)
    {
        if (c.voices == 1)
        {
            popMono(note);
            Voice& x = v[0];
            if (!x.on) return;
            if (monoN_ > 0) { x.note = mono_[monoN_ - 1]; x.target = (float)x.note; return; }
            if (x.note == note) release(x);
            return;
        }
        for (auto& x : v) if (x.on && x.gate && x.note == note) release(x);
    }
    void pedalUp() { pedal = false; for (auto& x : v) if (x.on && x.held) { x.held = false; x.gate = false; x.stage = 2; } }
    void allOff() { monoN_ = 0; pedal = false; for (auto& x : v) if (x.on) { x.held = false; x.gate = false; x.stage = 2; x.hang = 0; x.stickLeft = 0; } }
    void resetKey()                                   // the reset button on the board
    {
        boardReset(c.seed);
        for (auto& x : v) if (x.on) { const float e = x.env; clearVoice(x); x.env = e; x.fade = x.last; }
        std::fill(echo_.begin(), echo_.end(), 0.0f);
    }

    // ----------------------------------------------------------------------------------------- one tick of kTick samples
    // beat is the song position of the first sample.
    void tick(double beat, float* L, float* R)
    {
        const float sr = c.sr, dt = (float)kTick / sr;
        boardT_ += dt;
        const bool active = sounding();

        // ---- the sequencer: one bend thrown per step ----
        float amt[kBends];
        for (int b = 0; b < kBends; ++b) amt[b] = c.bend[b];
        stepNow = -1;
        {
            const double pos = std::floor(beat / c.stepBeats + 1e-6);
            int st = (int)std::fmod(pos, (double)c.slen);
            if (st < 0) st += c.slen;
            stepVal_ = c.samt[st] * 2.0f - 1.0f;
            if (c.stepsOn && active)
            {
                stepNow = st;
                const int b = c.sbend[st] - 1;
                if (b >= 0 && b < kBends)
                {
                    const float a = c.samt[st];
                    if (b == b_clock) { const float x = (a * 2.0f - 1.0f) * c.damage; if (x != 0) amt[b] = x; }
                    else amt[b] = std::max(amt[b], a * c.damage);
                }
            }
        }

        // ---- the body contact and the patch cables ----
        const float cd = c.cdepth;
        const bool touched = (c.cx > 0.005f || c.cy > 0.005f) && cd > 0.0f;
        float in[kInputs] = {};
        if (c.patched)
        {
            lfoPh_ += dt * c.bpm / 60.0f * 2.0f; lfoPh_ -= std::floor(lfoPh_);
            if ((shLeft_ -= dt) <= 0) { shLeft_ = 1.0f / 24.0f; sh_ = rng_.bi(); }
            float envMax = 0;
            for (const auto& x : v) if (x.on) envMax = std::max(envMax, x.env);
            const float src[kSources] = {lfoPh_ < 0.5f ? 1.0f : -1.0f, clampf(busA_ * 4.0f, -1, 1), clampf(busB_ * 4.0f, -1, 1), sh_, envMax,
                                         clampf((float)(lastNote_ - 60) / 24.0f, -1, 1), stepVal_, touched ? c.cx * 2.0f - 1.0f : 0.0f};
            for (int i = 0; i < kSources; ++i)
                if (c.cableTo[i] > 0 && active) in[c.cableTo[i]] += src[i] * c.cableAmt[i];
        }

        float clockAmt = amt[b_clock];
        if (in[1] != 0) clockAmt += in[1] * 0.7f;
        float tapAmt = amt[b_tap];
        float starveAmt = amt[b_starve] + std::fabs(in[5]) * 0.7f;
        float loopAmt = amt[b_loop] + std::fabs(in[4]) * 0.6f;
        float clockOct = clockAmt < 0 ? clockAmt * 4.0f : clockAmt * 2.0f;
        if (touched) { clockOct += (c.cx - 0.5f) * 2.4f * cd; tapAmt += c.cy * cd * 0.8f; }

        // drift clock: the crystal wanders
        if (amt[b_drift] > 0)
        {
            if ((driftLeft_ -= dt) <= 0) { driftLeft_ = 0.08f + 0.5f * rng_.uni(); driftTo_ = rng_.bi(); }
            drift_ += std::min(1.0f, dt * 7.0f) * (driftTo_ - drift_);
            clockOct += drift_ * amt[b_drift] * 1.4f;
        }
        else { drift_ = 0; driftLeft_ = 0; }
        clockOct = clampf(clockOct, -4.0f, 2.0f);
        const float mul = clockOct == 0.0f ? 1.0f : exp2f_(clockOct);
        starveAmt = clampf(starveAmt, 0, 1); loopAmt = clampf(loopAmt, 0, 1); tapAmt = clampf(tapAmt, 0, 1);

        // supply
        const float volt = 1.0f - 0.75f * starveAmt;
        supply = volt;
        float brown = 1.0f;
        bool brownReset = false;
        if (starveAmt > 0.75f && active)
        {
            if (brownLeft_ > 0) { brownLeft_ -= dt; brown = 0.4f; }
            else if ((brownNext_ -= dt) <= 0) { brownNext_ = 0.22f + 0.4f * rng_.uni(); brownLeft_ = 0.04f + 0.06f * rng_.uni(); brownReset = true; }
        }
        else { brownLeft_ = 0; brownNext_ = 0.1f; }

        // rot: faults that pile up until Reset
        const float rot = amt[b_rot];
        if (rot > 0)
        {
            if (active && (rotLeft_ -= dt) <= 0)
            {
                rotLeft_ = (0.25f + 2.2f * rng_.uni()) * (1.3f - rot);
                const int what = (int)(rng_.next() % 4);
                const float x = rng_.bi();
                if (what == 0) rotK1_ = clampf(rotK1_ + x * 0.5f, -0.6f, 0.6f);
                else if (what == 1) rotK2_ = clampf(rotK2_ + x * 0.5f, -0.6f, 0.6f);
                else if (what == 2) rotTune_ = clampf(rotTune_ + x * 1.5f, -3.0f, 3.0f);
                else rotPh_ = x * 0.45f;
            }
        }
        else { rotK1_ = rotK2_ = rotTune_ = rotPh_ = 0; rotLeft_ = 0.15f; }

        // ---- the lines every chip sees this tick ----
        Lines ln;
        ln.inTune = c.inTune;
        const float addrAmt = clampf(amt[b_addr] + std::fabs(in[2]) * 0.6f, 0, 1);
        ln.mode = c.addrm;
        ln.nlines = 1 + (int)(addrAmt * 2.999f);
        if (addrAmt > 0)                              // which lines are shorted comes from the seed
        {
            int perm[6] = {0, 1, 2, 3, 4, 5};
            for (int i = 5; i > 0; --i) std::swap(perm[i], perm[mixHash((uint32_t)c.seed, (uint32_t)i) % (uint32_t)(i + 1)]);
            for (int i = 0; i < 6; ++i) ln.order[i] = perm[i];
        }
        ln.loop = loopAmt > 0;
        ln.loopStart = c.lstart + (in[4] != 0 ? in[4] * 0.3f : 0.0f);
        ln.loopStart -= std::floor(ln.loopStart);
        ln.loopLen = 1.0f - 0.94f * loopAmt;
        ln.tapsShort = amt[b_taps];
        ln.jitter = amt[b_taps] * 0.012f;
        const float dataAmt = clampf(amt[b_data] + std::fabs(in[3]) * 0.6f, 0, 1);
        const float dacAmt = amt[b_dac], cselAmt = amt[b_csel], syncAmt = amt[b_sync], refrAmt = amt[b_refr], stick = amt[b_stick];

        for (int b = 0; b < kBends; ++b) fold[b] = amt[b];
        fold[b_addr] = addrAmt; fold[b_data] = dataAmt; fold[b_loop] = loopAmt; fold[b_tap] = tapAmt; fold[b_starve] = starveAmt; fold[b_clock] = clockAmt;
        const bool anyBend = clockOct != 0.0f || addrAmt > 0 || dataAmt > 0 || dacAmt > 0 || cselAmt > 0 || syncAmt > 0 || ln.tapsShort > 0 || loopAmt > 0 ||
                             refrAmt > 0 || rot > 0 || starveAmt > 0 || tapAmt > 0 || amt[b_scram] > 0 || stick > 0 || c.patched;
        actClock = clockOct != 0.0f ? 1.0f : 0.0f;
        actLines = std::max({addrAmt, dataAmt, dacAmt, cselAmt, syncAmt, ln.tapsShort});
        actMemory = std::max({loopAmt, refrAmt, rot, amt[b_crash]});
        actPower = std::max({starveAmt, amt[b_hum], stick, amt[b_scram], tapAmt});
        actPatch = c.patched ? 1.0f : 0.0f;

        ln.prepare();
        const double coreMul = std::min(1.0f, mul);
        const float coreDt = 1.0f / sr;              // chip seconds per tick: a slow clock makes the chip's own time slow

        // ---- per voice control: pitch, envelope faults, chip select ----
        const float vibPh = (float)std::fmod(boardT_ * 5.6, 1.0);
        const float vib = modWheel > 0 ? mem.sn(vibPh) * modWheel * 0.5f : 0.0f;
        const float gl = c.glide <= 0 ? 1.0f : 1.0f - std::exp(-dt / (0.01f + 0.5f * c.glide * c.glide));
        const float aInc = 1.0f / std::max(1.0f, c.att * 0.001f * sr);
        const float dCo = std::exp(-4.6f / std::max(1.0f, c.dec * 0.001f * sr));
        const float rCo = std::exp(-4.6f / std::max(1.0f, c.rel * 0.001f * sr));
        const bool needB = c.lvl[1] > 0 || c.mix != 0 || dataAmt > 0 || cselAmt > 0 || c.cableAmt[2] != 0;

        ChipIn ci[kVoices][2];
        for (int i = 0; i < kVoices; ++i)
        {
            Voice& x = v[i];
            if (!x.on) continue;
            x.pitch += gl * (x.target - x.pitch);
            if (std::fabs(x.target - x.pitch) < 0.002f) x.pitch = x.target;

            // stuck envelope: it freezes for a while, and lets go late. Never longer than a few seconds.
            if (stick > 0)
            {
                if (x.stickLeft > 0) x.stickLeft -= dt;
                else if (x.rng.uni() < dt * (0.5f + 4.0f * stick)) x.stickLeft = 0.1f + 0.9f * stick * x.rng.uni();
                if (x.hang > 0) x.hang -= dt;
            }
            else { x.stickLeft = 0; x.hang = 0; }

            const bool was = x.csel;
            x.csel = cselAmt > 0 && unit(mixHash(x.seed, (uint32_t)(x.s[0].t * 14.0))) < cselAmt * 0.75f;
            if (was != x.csel) x.s[0].primed = false;

            float semis = x.pitch - 69.0f + pitchWheel * (float)c.brange + vib + (float)x.scramble;
            if (rotTune_ != 0 && !c.inTune) semis += rotTune_ * rot;
            float sag = 1.0f;
            if (starveAmt > 0 && !c.inTune) sag = 1.0f - 0.11f * starveAmt * (0.6f + 0.4f * x.env);
            for (int k = 0; k < 2; ++k)
            {
                float st = semis + (float)c.tune[k];
                const float t = in[6 + k];
                if (t != 0) st += c.inTune ? std::floor(t * 1.6f + 0.5f) * 12.0f : t * 12.0f;
                const float hz = 440.0f * exp2f_(st / 12.0f) * sag;
                if (k == 0) x.hz = hz;
                const double f = c.inTune ? hz : (double)hz * mul;
                x.inc[k] = std::min(0.48, f / ((double)sr * coreMul));
            }
            x.syncInc = x.inc[0];
            if (syncAmt > 0)                           // the reset line: the chips run fast and are cut off at the note's own rate
                for (int k = 0; k < 2; ++k) x.inc[k] = std::min(0.48, x.inc[k] * (1.0 + 2.6 * syncAmt));
            if (brownReset) for (int k = 0; k < 2; ++k) { x.s[k].ph = 0; x.s[k].pos = 0; }

            const int ta = x.csel ? 1 : 0;
            for (int k = 0; k < 2; ++k)
            {
                const int from = k == 0 ? ta : (x.csel ? 0 : 1);
                ChipIn& q = ci[i][k];
                q.inc = x.inc[k]; q.dt = coreDt; q.note = x.note;
                q.per = 1.0f / std::max(20.0f, (float)(q.inc / std::max(1e-9f, q.dt)));
                q.k1 = c.k1[from]; q.k2 = c.k2[from];
                if (rot > 0) { q.k1 = clampf(q.k1 + rotK1_ * rot, 0, 1); q.k2 = clampf(q.k2 + rotK2_ * rot, 0, 1); }
                q.pm = rot > 0 ? rotPh_ * rot : 0.0f;
                if (in[2] != 0) q.pm += in[2] * 0.2f;
            }
        }

        // ---- the chips, sample by sample on the board's clock ----
        if (dacAmt > 0 && dacSeed_ != c.seed) buildLadder();
        const float humInc = 50.0f / sr;
        float busA = 0, busB = 0, busPk = 0, envSum = 0;
        float out[kTick];
        const float tapPm = c.tapto == 0 ? tapAmt * 1.6f : 0.0f;
        for (int n = 0; n < kTick; ++n)
        {
            double cm = coreMul;
            if (tapAmt > 0 && c.tapto == 1) cm = coreMul * std::max(0.08f, 1.0f - tapAmt * std::min(1.0f, std::fabs(bus_) * 4.0f) * 0.9f);
            acc_ += cm;
            const bool core = acc_ >= 1.0 - 1e-9;
            if (core) { acc_ -= 1.0; if (acc_ < 0) acc_ = 0; }
            float sum = 0, side = 0;
            envSum = 0;
            for (int i = 0; i < kVoices; ++i)
            {
                Voice& x = v[i];
                if (!x.on) continue;
                // envelope, on the host's time
                if (x.stickLeft <= 0)
                {
                    if (x.stage == 0) { x.env += aInc; if (x.env >= 1.0f) { x.env = 1.0f; x.stage = 1; } }
                    else if (x.stage == 1) x.env = c.sus + (x.env - c.sus) * dCo;
                    else if (x.hang <= 0) x.env *= rCo;
                }
                if ((x.stage == 2 && x.env < 2e-4f) || (x.stage == 1 && x.env < 2e-4f && c.sus <= 0.0f)) { x.on = false; x.env = 0; x.last = 0; continue; }

                if (core)
                {
                    bool wa = false, wb = false;
                    // short on the address bus: connected for some cycles, all of them when fully in
                    ln.addr = addrAmt > 0 && unit(mixHash(x.seed, x.s[0].cycle * 7u + 3u)) < addrAmt * 1.05f;
                    if (syncAmt > 0)
                    {
                        x.syncPh += x.syncInc;
                        if (x.syncPh >= 1.0) { x.syncPh -= 1.0; x.s[0].ph = x.s[1].ph = 0; for (auto& k : x.s) k.pos -= (double)kCycle * (double)(int64_t)(k.pos / (double)kCycle); }
                    }
                    ChipIn qa = ci[i][0], qb = ci[i][1];
                    if (tapPm != 0) { const float fb = clampf(bus_ * 2.0f, -1.0f, 1.0f) * tapPm; qa.pm += fb; qb.pm += fb; }
                    const int ta = c.chip[x.csel ? 1 : 0], tb = c.chip[x.csel ? 0 : 1];
                    const bool swapOff = c.mix == 3;
                    float a = 0, b = 0;
                    const bool useA = !swapOff || !(x.number & 1), useB = !swapOff || (x.number & 1);
                    if (needB && (useB || dataAmt > 0)) b = chipRun(tb, x.s[1], qb, ln, mem, wb);
                    if (c.mix == 2) qa.pm += b * c.mixamt * 2.5f;
                    if (useA || dataAmt > 0 || syncAmt > 0) a = chipRun(ta, x.s[0], qa, ln, mem, wa);
                    if (refrAmt > 0)                  // memory cells that lose what they held
                    {
                        const uint32_t row = (uint32_t)(x.s[0].ph * 24.0);
                        const bool lost = unit(mixHash(row + x.seed, (uint32_t)(x.s[0].t * 9.0))) < refrAmt * 0.65f;
                        if (lost) a = x.s[0].held; else x.s[0].held = a;
                        if (lost) b = x.s[1].held; else x.s[1].held = b;
                    }
                    if (dataAmt > 0 && unit(mixHash(x.seed + 9u, x.s[0].cycle)) < dataAmt * 1.05f) dataShort(a, b, dataAmt);
                    const float la = c.lvl[0], lb = c.lvl[1];
                    float m;
                    switch (c.mix)
                    {
                    case 1: m = a * la + b * lb + a * b * c.mixamt * 9.0f * la; break;
                    case 2: m = a * la + b * lb; break;
                    case 3: m = (x.number & 1) ? b * std::max(lb, la) : a * la; break;
                    case 4:                             // one data bus, two chips: they take turns and tread on each other
                    {
                        const int ia = (int)(a * 255.0f), ib = (int)(b * 255.0f);
                        const float both = (float)(ia | ib) * (1.0f / 255.0f) - 0.08f;
                        const float turn = (x.s[0].cycle & 1u) ? a : b;
                        m = a * la + b * lb + c.mixamt * ((both + turn) * 0.5f * std::max(la, lb) - (a * la + b * lb) * 0.6f);
                        break;
                    }
                    default: m = a * la + b * lb; break;
                    }
                    x.fade = flush(x.fade * 0.93f);
                    x.last = m;
                    busA += a; busB += b;
                }
                const float amp = x.env * (0.3f + 0.7f * x.vel);
                envSum += amp * amp;
                float s = x.last * amp + x.fade;
                sum += s * x.panL; side += s * x.panR;
            }
            if (core)
            {
                if (dacAmt > 0) { sum = ladder(sum, dacAmt); side = ladder(side, dacAmt); }
                if (tapAmt > 0 && c.tapto == 2) { const int fbk = (int)(bus_ * 127.0f) & ((1 << (1 + (int)(tapAmt * 4.0f))) - 1); sum = (float)(((int)(sum * 127.0f)) ^ fbk) / 127.0f; side = (float)(((int)(side * 127.0f)) ^ fbk) / 127.0f; }
                held_ = sum; heldSide_ = side;
            }
            out[n] = held_;
            R[n] = heldSide_;
            bus_ = held_;
            busPk = std::max(busPk, std::max(std::fabs(held_), std::fabs(heldSide_)));
        }
        busA_ = busA / kTick; busB_ = busB / kTick;
        for (int n = 0; n < kTick; ++n) L[n] = out[n];

        crashStep(L, R, amt[b_crash], dt, busPk);

        // ---- level guard: a thrown bend may not jump far out of the range of the clean sound ----
        if (anyBend || guardOn_)
        {
            guardOn_ = true;
            double sq = 0;
            for (int n = 0; n < kTick; ++n) sq += (double)L[n] * L[n] + (double)R[n] * R[n];
            const float now = (float)std::sqrt(sq / (2 * kTick));
            meas_ += std::min(1.0f, dt * (now > meas_ ? 60.0f : 8.0f)) * (now - meas_);
            const float nominal = 0.16f * std::max(c.lvl[0], c.lvl[1]) * std::sqrt(envSum);
            float want = 1.0f;
            if (anyBend && nominal > 0.002f && !crashed)
            {
                if (meas_ > nominal * 1.7f) want = nominal * 1.7f / meas_;
                else if (meas_ < nominal * 0.5f) want = std::min(4.0f, nominal * 0.5f / std::max(1e-5f, meas_));
            }
            // a small bend is left alone, so Damage turns up without a step
            float big = c.patched ? 1.0f : 0.0f;
            for (int b = 0; b < kBends; ++b) big = std::max(big, std::fabs(fold[b]));
            if (want != 1.0f) want = 1.0f + (want - 1.0f) * clampf(big * 2.5f, 0.0f, 1.0f);
            const float g0 = guard_;
            guard_ += std::min(1.0f, dt * 40.0f) * (want - guard_);
            if (!anyBend && std::fabs(guard_ - 1.0f) < 1e-3f) { guard_ = 1.0f; guardOn_ = false; }
            for (int n = 0; n < kTick; ++n) { const float g = g0 + (guard_ - g0) * (float)(n + 1) / kTick; L[n] *= g; R[n] *= g; }
        }

        // ---- supply and mains ----
        const float hum = amt[b_hum];
        if (starveAmt > 0 || hum > 0)
        {
            const float level = (starveAmt > 0 ? 0.4f + 0.6f * volt * volt : 1.0f) * brown;
            const float steps = exp2f_(7.0f - 4.5f * starveAmt), is = 1.0f / steps;
            const float envAll = std::sqrt(envSum);
            for (int n = 0; n < kTick; ++n)
            {
                humPh_ += humInc; if (humPh_ >= 1.0f) humPh_ -= 1.0f;
                float g = level;
                if (hum > 0) g *= 1.0f - 0.45f * hum * std::fabs(mem.sn(humPh_));
                float buzz = hum > 0 ? hum * 0.05f * envAll * (mem.sn(2.0f * humPh_) + 0.5f * mem.sn(6.0f * humPh_)) : 0.0f;
                if (starveAmt > 0) buzz += starveAmt * 0.02f * envAll * rng_.bi();
                for (float* p : {L + n, R + n})
                {
                    float s = *p;
                    if (starveAmt > 0) s += starveAmt * (ffloor(s * steps + 0.5f) * is - s);      // the converter runs out of steps
                    *p = s * g + buzz;
                }
            }
        }
        boardEnv_ = 0;
        for (const auto& x : v) if (x.on) boardEnv_ = std::max(boardEnv_, x.env);

        effects(L, R);
    }

    float guardGain() const { return guard_; }

private:
    static constexpr int kRoomLen = 1 << 16;
    std::vector<float> line_, echo_, crashBuf_, room_;
    Rng rng_;
    double acc_ = 0, boardT_ = 0, freeBeat_ = 0;
    float held_ = 0, heldSide_ = 0, bus_ = 0, busA_ = 0, busB_ = 0, boardEnv_ = 0, stepVal_ = 0;
    float drift_ = 0, driftTo_ = 0, driftLeft_ = 0, rotK1_ = 0, rotK2_ = 0, rotTune_ = 0, rotPh_ = 0, rotLeft_ = 0;
    float crashWait_ = 0, crashLeft_ = 0, loud_ = 0, brownLeft_ = 0, brownNext_ = 0, humPh_ = 0, lfoPh_ = 0, sh_ = 0, shLeft_ = 0, guard_ = 1, meas_ = 0, cutSm_ = 0;
    bool guardOn_ = false;
    int crashPos_ = 0, crashLen_ = 1, crashW_ = 0, ew_ = 0, rw_ = 0, count_ = 0, quiet_ = 1 << 28, lastNote_ = 60, mono_[16] = {}, monoN_ = 0;
    uint64_t born_ = 0;
    float echoLen_ = 0, fl_[2] = {}, fb_[2] = {}, dcx_[2] = {}, dcy_[2] = {}, coneL_[2] = {}, coneH_[2] = {}, rlp_[2] = {};

    void clearVoice(Voice& x)
    {
        for (auto& s : x.s) { float* l = s.line; s = ChipState(); s.line = l; }
        x.syncPh = 0; x.stickLeft = 0; x.hang = 0; x.csel = false;
    }
    void start(Voice& x, int note, float vel)
    {
        const bool was = x.on;
        const float fade = was ? x.last * x.env * (0.3f + 0.7f * x.vel) + x.fade : 0.0f;
        const float from = was ? x.pitch : (float)(c.glide > 0 ? prevNote_ : note);
        clearVoice(x);
        x.on = x.gate = true; x.held = false; x.note = note; x.vel = vel; x.stage = 0; x.env = 0; x.born = ++born_;
        x.number = count_++;
        x.pitch = c.glide > 0 ? from : (float)note; x.target = (float)note;
        prevNote_ = note;
        x.seed = mixHash((uint32_t)c.seed, (uint32_t)note);
        x.rng.seed(x.seed);
        x.s[0].lfsr = (x.seed & 0x7FFF) | 1; x.s[1].lfsr = ((x.seed >> 13) & 0x7FFF) | 1;
        x.fade = fade; x.last = 0;
        x.scramble = 0;
        const float sc = std::max(c.bend[b_scram], fold[b_scram]);
        if (sc > 0 && x.rng.uni() < sc)
        {
            static const int good[6] = {-12, 12, 7, -5, -24, 19};
            x.scramble = c.inTune ? good[x.rng.next() % 6] : (int)(x.rng.next() % 19) - 9;
        }
        const float side = c.width * 0.6f * (((int)(x.number % 4) - 1.5f) / 1.5f);
        x.panL = 1.0f - std::max(0.0f, side); x.panR = 1.0f + std::min(0.0f, side);
    }
    int prevNote_ = 60;
    void release(Voice& x)
    {
        if (pedal) { x.held = true; return; }
        x.gate = false; x.stage = 2;
        const float stick = fold[b_stick];
        x.hang = stick > 0 ? 2.5f * stick * x.rng.uni() : 0.0f;
    }
    void pushMono(int n) { popMono(n); if (monoN_ == 16) popMono(mono_[0]); mono_[monoN_++] = n; }
    void popMono(int n)
    {
        int w = 0;
        for (int i = 0; i < monoN_; ++i) if (mono_[i] != n) mono_[w++] = mono_[i];
        monoN_ = w;
    }

    void dataShort(float& a, float& b, float amt) const
    {
        const int ia = (int)ffloor(clampf(a * 2.0f, -1, 1) * 127.0f + 0.5f) + 128, ib = (int)ffloor(clampf(b * 2.0f, -1, 1) * 127.0f + 0.5f) + 128;
        const int bits = 1 + (int)(amt * 5.999f);
        const int m = ((1 << bits) - 1) << 1;
        auto op = [&](int x, int y) {
            switch (c.datam) { case 0: return x & (y | ~m); case 1: return x | (y & m); case 2: return x ^ (y & m); default: return (x & ~m) | (y & m); }
        };
        a = (float)((op(ia, ib) & 255) - 128) / 254.0f;
        b = (float)((op(ib, ia) & 255) - 128) / 254.0f;
    }
    // A resistor ladder converter with bad resistors: some bits weigh the wrong amount. One table per board (seed).
    void buildLadder()
    {
        static const float bad[8] = {0, 2, -3, 5, -9, 21, -52, 36};
        float w[8];
        for (int k = 0; k < 8; ++k) w[k] = (float)(1 << k) + (k ? bad[k] * (unit(mixHash((uint32_t)c.seed, (uint32_t)(100 + k))) * 0.8f + 0.6f) : 0.0f);
        float zero = 0;
        for (int q = 0; q < 256; ++q)
        {
            float y = 0;
            for (int k = 0; k < 8; ++k) if (q & (1 << k)) y += w[k];
            dac_[q] = y;
        }
        zero = dac_[127];
        for (float& y : dac_) y = (y - zero - 0.5f) / (255.0f * 0.8f);   // silence stays silence
        dac_[127] = 0; dac_[128] = 0;
        dacSeed_ = c.seed;
    }
    float ladder(float x, float amt) const
    {
        const int q = (int)(clampf(x * 0.8f + 0.5f, 0.0f, 1.0f) * 255.0f);
        return x + amt * (dac_[q] - x);
    }

    void crashStep(float* L, float* R, float amt, float dt, float pk)
    {
        if (amt <= 0)
        {
            crashed = false; crashWait_ = 0.12f; loud_ = 0;
        }
        else if (crashed)
        {
            if ((crashLeft_ -= dt) <= 0) { crashed = false; crashWait_ = c.healT * (0.6f + 1.2f * rng_.uni()); loud_ = 0; }
        }
        else
        {
            if (pk > 0.02f) loud_ += dt; else loud_ = 0;
            if (crashWait_ > 0) crashWait_ -= dt;
            const int len = std::min(kCrash - 1, (int)(c.sr * (0.004f + amt * amt * 0.24f)));
            if (crashWait_ <= 0 && loud_ > (float)len / c.sr + 0.05f)
            {
                crashed = true; crashLen_ = std::max(64, len); crashPos_ = 0; crashLeft_ = c.healT;
            }
        }
        for (int n = 0; n < kTick; ++n)
        {
            if (crashed)
            {
                const int at = (crashW_ - crashLen_ + crashPos_) & (kCrash - 1);
                const float e = std::min(1.0f, std::min((float)crashPos_, (float)(crashLen_ - 1 - crashPos_)) / 24.0f);
                const float s = crashBuf_[(size_t)at] * e;
                L[n] = R[n] = s;
                if (++crashPos_ >= crashLen_) crashPos_ = 0;
            }
            else
            {
                crashBuf_[(size_t)crashW_] = 0.5f * (L[n] + R[n]);
                crashW_ = (crashW_ + 1) & (kCrash - 1);
            }
        }
    }

    void effects(float* L, float* R)
    {
        const float sr = c.sr, dt = (float)kTick / sr;
        // ---- the filter ----
        float oct = c.fenv * 5.0f * boardEnv_ + pressure * 2.0f;
        const float target = std::log2(std::max(20.0f, c.cutoff));
        if (cutSm_ <= 0) cutSm_ = target; else cutSm_ += std::min(1.0f, dt * 90.0f) * (target - cutSm_);
        float patchCut = 0;
        if (c.patched) for (int i = 0; i < kSources; ++i) if (c.cableTo[i] == 8) patchCut += cableValue_(i) * c.cableAmt[i];
        const float hz = clampf(exp2f_(cutSm_ + oct + patchCut * 3.0f), 30.0f, std::min(18000.0f, sr * 0.45f));
        const float g = std::tan(kPi * hz / sr), k = 2.0f - 1.9f * c.reso, a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const float hpK = 1.0f - std::exp(-2.0f * kPi * (30.0f + 320.0f * c.cone) / sr);
        const float lpK = 1.0f - std::exp(-2.0f * kPi * (17000.0f - 12500.0f * c.cone) / sr);
        const float drive = 1.0f + 2.5f * c.cone;
        float* ch[2] = {L, R};
        for (int s = 0; s < 2; ++s)
        {
            float* p = ch[s];
            for (int n = 0; n < kTick; ++n)
            {
                const float v0 = p[n] * 1.0f, v3 = v0 - fb_[s], v1 = a1 * fl_[s] + a2 * v3, v2 = fb_[s] + a2 * fl_[s] + a3 * v3;
                fl_[s] = 2.0f * v1 - fl_[s]; fb_[s] = 2.0f * v2 - fb_[s];
                float y = c.ftype == 0 ? v2 : c.ftype == 1 ? v1 * (0.7f + k * 0.5f) : v0 - k * v1 - v2;
                if (c.cone > 0)                        // a toy's small speaker
                {
                    coneH_[s] += hpK * (y - coneH_[s]); y -= coneH_[s] * std::min(1.0f, c.cone * 1.5f);
                    float z = y * drive; z = z / std::sqrt(1.0f + z * z * 2.0f);
                    y += c.cone * (z - y);
                    coneL_[s] += lpK * (y - coneL_[s]); y = coneL_[s];
                }
                p[n] = y;
            }
        }
        // ---- echo: ping pong in time with the MPC ----
        const float want = clampf(c.echoBeats * 60.0f / std::max(20.0f, c.bpm) * sr, 32.0f, (float)kEcho - 8.0f);
        if (echoLen_ <= 0) echoLen_ = want;
        for (int n = 0; n < kTick; ++n)
        {
            echoLen_ += 0.0007f * (want - echoLen_);
            const float rp = (float)ew_ - echoLen_ + (float)kEcho;
            const int i = (int)rp; const float f = rp - (float)i;
            float e[2];
            for (int s = 0; s < 2; ++s) { const float a = echo_[(size_t)((i & (kEcho - 1)) * 2 + s)], b = echo_[(size_t)(((i + 1) & (kEcho - 1)) * 2 + s)]; e[s] = a + f * (b - a); }
            const float send = c.emix > 0 ? 1.0f : 0.0f;
            echo_[(size_t)(ew_ * 2)] = flush(send * L[n] + e[1] * c.efb);
            echo_[(size_t)(ew_ * 2 + 1)] = flush(send * R[n] * (1.0f - c.width) + e[0] * c.efb);
            ew_ = (ew_ + 1) & (kEcho - 1);
            L[n] += e[0] * c.emix; R[n] += e[1] * c.emix;
        }
        // ---- room: four combs a side ----
        static const int len[8] = {1557, 1617, 1491, 1422, 1617, 1689, 1557, 1491};
        const float fbk = 0.66f + 0.27f * c.rsize, scale = clampf(sr / 44100.0f, 0.3f, 2.0f) * (0.5f + 0.7f * c.rsize);
        int comb[8];
        for (int k = 0; k < 8; ++k) comb[k] = std::min(4095, (int)((float)len[k] * scale) + (k >= 4 ? 37 : 0));
        for (int n = 0; n < kTick; ++n)
        {
            const float in = 0.5f * (L[n] + R[n]) * 0.22f;
            float o[2] = {0, 0};
            for (int k2 = 0; k2 < 8; ++k2)
            {
                const int l = comb[k2];
                float* buf = &room_[(size_t)k2 * 4096];
                const float y = buf[(size_t)((rw_ - l) & 4095)];
                lpc_[k2] += 0.45f * (y - lpc_[k2]);
                buf[(size_t)(rw_ & 4095)] = flush(in + lpc_[k2] * fbk);
                o[k2 >= 4] += y;
            }
            rw_ = (rw_ + 1) & 4095;
            L[n] += o[0] * c.rmix * 0.8f; R[n] += o[1] * c.rmix * 0.8f;
        }
        // ---- take out any offset ----
        const float dc = std::exp(-2.0f * kPi * 12.0f / sr);
        float pk = 0;
        for (int s = 0; s < 2; ++s)
        {
            float* p = ch[s];
            for (int n = 0; n < kTick; ++n)
            {
                const float y = p[n] - dcx_[s] + dc * dcy_[s];
                dcx_[s] = p[n]; dcy_[s] = flush(y); p[n] = y;
                pk = std::max(pk, std::fabs(y));
            }
            fl_[s] = flush(fl_[s]); fb_[s] = flush(fb_[s]); coneL_[s] = flush(coneL_[s]); coneH_[s] = flush(coneH_[s]);
        }
        for (float& x : lpc_) x = flush(x);
        if (!(pk < 16.0f))                             // cannot happen; silence rather than noise
        {
            reset();
            for (int n = 0; n < kTick; ++n) L[n] = R[n] = 0;
        }
        if (sounding() || pk > 2e-5f) quiet_ = 0; else if (quiet_ < (1 << 28)) quiet_ += kTick;
    }
    static float flush(float x) { return std::fabs(x) < 1e-15f ? 0.0f : x; }
    float lpc_[8] = {}, dac_[256] = {};
    int dacSeed_ = -1;
    float cableValue_(int i) const
    {
        switch (i)
        {
        case 0: return lfoPh_ < 0.5f ? 1.0f : -1.0f;
        case 1: return clampf(busA_ * 4.0f, -1, 1);
        case 2: return clampf(busB_ * 4.0f, -1, 1);
        case 3: return sh_;
        case 4: return boardEnv_;
        case 5: return clampf((float)(lastNote_ - 60) / 24.0f, -1, 1);
        case 6: return stepVal_;
        default: return c.cx > 0.005f ? c.cx * 2.0f - 1.0f : 0.0f;
        }
    }
};

} // namespace sz
