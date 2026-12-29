// GreasyCratez Shortz - circuit bent synthesizer for Akai MPC standalone.
//
// SPDX-License-Identifier: MIT
//
// Signal flow:
//   MIDI -> 1, 4 or 8 voices, each with two chip sockets (Pulse, Oper, Table, Phase, Talk, Rom, Pluck, Add)
//     -> mix mode (mix, ring, cross FM, swap, fight) -> data lines and ladder converter -> envelope -> bus
//   -> crash -> level guard -> supply -> filter -> toy cone -> echo -> room -> volume -> soft limit (0.9)
//   The bends act on the chips themselves: the master clock, address and data lines, loops, supply, feedback.
//   With every amount at 0, or Damage at 0, the synth is clean, bit for bit.
//
// Files: sz_params.h (generated contract, tools/panel.py), sz_chips.h, sz_engine.h, sz_bank.h (programs, tools/bank.py).
// Parameter 0 is Volume. The last 8 parameters are lamps that the plugin sets itself.
#include "sz_engine.h"
#include "sz_bank.h"
#include "gc_preset_report.h"

#include <atomic>
#include <cstdio>
#include <memory>

using namespace sz;

class Shortz : public mpc::Plugin
{
    std::unique_ptr<Engine> engine_{new Engine()};
    Patch patch_{}, last_{};
    float lastBpm_ = 0.0f, sr_ = 44100.0f;
    bool stale_ = true;
    std::atomic<bool> clearReq_{true};

    float bufL_[kTick]{}, bufR_[kTick]{};
    int bufPos_ = kTick;
    double freeBeat_ = 0.0;
    float volSm_ = -1.0f;
    float latchX_ = 0.0f, latchY_ = 0.0f;

    int quiet_ = 0, lampClock_ = 0, shownLamp_[kLamps]{};
    // parameters the plugin changed itself and still has to tell the MPC about (at most 8 a block)
    bool tell_[kSound]{};
    int tellLeft_ = 0, tellNext_ = 0;

    static constexpr int kKeys = 4;
    float undo_[kSound]{};
    bool haveUndo_ = false;
    uint32_t zaps_ = 0;
    int shownChip_[2] = {-1, -1};

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name = "Shortz";
        info.vendor = "GreasyCratez";
        info.isInstrument = true;
        info.uniqueId = MPC_FOURCC('S', 'h', 't', 'z');
        info.version = 1000; // 0.1.0
        info.numInputs = 0;
        info.numOutputs = 2;
        info.tailSamples = 441000;
        return info;
    }

    void change(int id, float v)
    {
        if (get(id) == v) return;
        set(id, v);
        if (!tell_[id]) { tell_[id] = true; ++tellLeft_; }
    }
    void tellSome()
    {
        for (int sent = 0; tellLeft_ > 0 && sent < 8; tellNext_ = (tellNext_ + 1) % kSound)
            if (tell_[tellNext_]) { tell_[tellNext_] = false; --tellLeft_; ++sent; notifyHostParameterChanged(tellNext_); }
    }

    // ------------------------------------------------------------------------------------------- ZAP, HEAL, UNDO
    // Everything a ZAP or a HEAL may touch.
    static bool isBendParam(int i)
    {
        return (i >= p_clock_on && i <= p_tap) || i == p_addrm || i == p_datam || i == p_lstart || i == p_tapto || i == p_cx || i == p_cy ||
               i == p_latch || (i >= p_p1_to && i <= p_p8_amt) || i == p_steps;
    }
    void keep()
    {
        for (int i = 0; i < kSound; ++i) undo_[i] = get(i);
        haveUndo_ = true;
    }
    bool locked(int section) const { return get(p_lock_clock + section) > 0.5f; }
    void clearSection(int s)
    {
        for (int b = 0; b < kBends; ++b)
            if (kBendSection[b] == s)
            {
                if (b == b_crash) change(kBendOnParam[b], 0.0f);
                else { change(kBendParam[b], 0.0f); change(kBendOnParam[b], 1.0f); }
            }
        if (s == 4) for (int i = 0; i < kSources; ++i) change(p_p1_to + i, 0.0f);
    }
    void heal()
    {
        keep();
        for (int s = 0; s < kSections; ++s) clearSection(s);
        change(p_cx, 0); change(p_cy, 0); change(p_latch, 0); change(p_steps, 0);
        latchX_ = latchY_ = 0;
    }
    void undo()
    {
        if (!haveUndo_) return;
        for (int i = 0; i < kSound; ++i)
            if (isBendParam(i)) { const float now = get(i); change(i, undo_[i]); undo_[i] = now; }     // pressing again redoes
    }
    void zap()
    {
        keep();
        Rng r; r.seed(mixHash((uint32_t)getInt(p_seed), ++zaps_));
        auto between = [&](float a, float b) { return std::floor(a + (b - a) * r.uni()); };
        auto chance = [&](float p) { return r.uni() < p; };
        auto bend = [&](int b, float a) { change(kBendOnParam[b], 1.0f); change(kBendParam[b], a); };
        for (int s = 0; s < kSections; ++s) if (!locked(s)) clearSection(s);
        int thrown = 0;
        if (!locked(0))
        {
            if (chance(0.45f)) { bend(b_clock, chance(0.6f) ? between(-45, -8) : between(10, 45)); ++thrown; }
            if (chance(0.25f)) { bend(b_drift, between(12, 45)); ++thrown; }
        }
        if (!locked(1))
        {
            static const int pick[6] = {b_addr, b_data, b_dac, b_csel, b_sync, b_taps};
            static const float lo[6] = {20, 18, 25, 25, 18, 25}, hi[6] = {70, 60, 80, 65, 65, 85};
            const int a = (int)(r.next() % 6), b = (a + 1 + (int)(r.next() % 5)) % 6;
            bend(pick[a], between(lo[a], hi[a])); ++thrown;
            if (chance(0.4f)) { bend(pick[b], between(lo[b], hi[b])); ++thrown; }
            change(p_addrm, (float)(r.next() % 3)); change(p_datam, (float)(r.next() % 4));
        }
        if (!locked(2))
        {
            const float x = r.uni();
            if (x < 0.22f) { bend(b_loop, between(18, 60)); change(p_lstart, between(0, 80)); ++thrown; }
            else if (x < 0.42f) { bend(b_refr, between(20, 70)); ++thrown; }
            else if (x < 0.60f) { bend(b_rot, between(20, 60)); ++thrown; }
            if (chance(0.07f)) { bend(b_crash, between(20, 70)); ++thrown; }
        }
        if (!locked(3))
        {
            static const int pick[5] = {b_starve, b_hum, b_stick, b_scram, b_tap};
            static const float lo[5] = {20, 20, 20, 20, 10}, hi[5] = {65, 60, 60, 60, 45};
            if (chance(0.6f) || thrown < 2) { const int a = (int)(r.next() % 5); bend(pick[a], between(lo[a], hi[a])); ++thrown; change(p_tapto, (float)(r.next() % 3)); }
        }
        if (!locked(4))
        {
            const int n = (int)(r.next() % 4) - 1;
            for (int k = 0; k < n; ++k)
            {
                const int from = (int)(r.next() % kSources), to = 1 + (int)(r.next() % (kInputs - 1));
                change(p_p1_to + from, (float)to);
                change(p_p1_amt + from, between(30, 70) * (chance(0.25f) ? -1.0f : 1.0f));
            }
        }
    }

    bool keys()
    {
        bool acted = false;
        for (int k = 0; k < kKeys; ++k)
        {
            const int id = p_k_zap + k;
            if (get(id) <= 0.5f) continue;
            set(id, 0.0f);
            notifyHostParameterChanged(id);
            acted = true;
            if (k == 0) zap();
            else if (k == 1) heal();
            else if (k == 2) { engine_->resetKey(); latchX_ = latchY_ = 0; }
            else undo();
        }
        return acted;
    }

    void handleMidi(const mpc::MidiEvent& e)
    {
        Engine& en = *engine_;
        if (e.isNoteOn()) { if (!en.sounding() && en.silent()) freeBeat_ = 0.0; en.noteOn(e.note(), (float)e.velocity() / 127.0f); }
        else if (e.isNoteOff()) en.noteOff(e.note());
        else if (e.isAllNotesOff()) en.allOff();
        else if (e.isPitchBend()) en.pitchWheel = clampf((float)e.pitchBend() / 8191.0f, -1.0f, 1.0f);
        else if (e.status() == 0xD0) en.pressure = (float)e.data[1] / 127.0f;
        else if (e.isController())
        {
            const float v = (float)e.controllerValue() / 127.0f;
            if (e.controller() == 1) en.modWheel = v;
            else if (e.controller() == 64) { if (v >= 0.5f) en.pedal = true; else en.pedalUp(); }
        }
    }

    void lamps(int n)
    {
        if (quiet_ > 0) { quiet_ -= n; return; }
        lampClock_ += n;
        if (lampClock_ < (int)(0.1f * sr_)) return;
        lampClock_ = 0;
        const Engine& e = *engine_;
        const bool on = e.sounding();
        const float v[kLamps] = {on ? e.actClock : 0, on ? (e.actLines > 0 ? 1.0f : 0.0f) : 0, on ? (e.actMemory > 0 ? 1.0f : 0.0f) : 0,
                                 on ? (e.actPower > 0 ? 1.0f : 0.0f) : 0, on ? e.actPatch : 0, e.crashed ? 1.0f : 0.0f,
                                 std::floor(e.supply * 8.0f + 0.5f) / 8.0f, e.stepNow < 0 ? 0.0f : (float)(e.stepNow + 1) / 16.0f};
        for (int i = 0; i < kLamps; ++i)
        {
            const int f = (int)(v[i] * 16.0f + 0.5f);
            if (f == shownLamp_[i]) continue;
            shownLamp_[i] = f;
            set(p_lamp0 + i, v[i]);
            notifyHostParameterChanged(p_lamp0 + i);
        }
    }

    void startClean(float rate)
    {
        sr_ = rate;
        engine_->reset();
        freeBeat_ = 0.0; volSm_ = -1.0f; latchX_ = latchY_ = 0; zaps_ = 0; haveUndo_ = false;
        quiet_ = (int)(2.0f * sr_); lampClock_ = 0;
        for (int i = 0; i < kLamps; ++i) shownLamp_[i] = i == 6 ? 16 : 0;
        for (bool& t : tell_) t = false;
        tellLeft_ = 0; tellNext_ = 0;
        for (int k = 0; k < kKeys; ++k) set(p_k_zap + k, 0.0f);
        shownChip_[0] = shownChip_[1] = -1;
        bufPos_ = kTick; stale_ = true;
    }

public:
    Shortz() : mpc::Plugin(makeInfo())
    {
        std::vector<float> base;
        for (int i = 0; i < Count; ++i)
        {
            mpc::Param d = descriptor(i);
            if ((i >= p_k_zap && i <= p_lock_patch) || i == p_latch) d.automatable = false;
            if (i >= kSound) d.automatable = false;
            addParam(d);
            base.push_back(d.def);
        }
        for (const Program& pr : kPrograms)
        {
            std::vector<float> v(base.begin(), base.begin() + kSound);
            for (int j = 0; j < pr.count; ++j) v[(size_t)pr.set[j].id] = pr.set[j].v;
            addProgram(pr.name, v);
        }
        // a fresh track plays the first program
        for (int j = 0; j < kPrograms[0].count; ++j) set(kPrograms[0].set[j].id, kPrograms[0].set[j].v);
        set(p_lamp6, 1.0f);
    }

    bool presetReportSkips(int i) const { return i >= kSound; }

    bool formatValue(int i, float v, std::string& out) override
    {
        if (i < 0 || i >= Count) return false;
        if (i >= kSound || (i >= p_k_zap && i <= p_k_undo)) { out.clear(); return true; }
        char b[32];
        const int n = (int)std::floor(v + 0.5f);
        if (i == p_ak1 || i == p_bk1)
        {
            const int chip = getInt(i == p_ak1 ? p_achip : p_bchip);
            const float u = v * 0.01f;
            static const char* words[kWords] = {"Bah Boo", "Kee Wah", "So Sick", "Mama Mo", "Bi Beh", "Oo Ah Ee", "Cus Cas", "Yo Yay"};
            static const char* sounds[4] = {"Flute", "Dog", "Piano", "Drums"};
            switch (chip)
            {
            case cPulse: std::snprintf(b, sizeof b, "Duty %.0f", (double)(50.0f - 42.0f * u)); break;
            case cOper: std::snprintf(b, sizeof b, "Index %.1f", (double)(5.0f * u)); break;
            case cTable: std::snprintf(b, sizeof b, "Wave %d", 1 + (int)(u * 15.0f + 0.5f)); break;
            case cPhase: std::snprintf(b, sizeof b, "Warp %.0f", (double)v); break;
            case cTalk: std::snprintf(b, sizeof b, "%s", words[std::min(kWords - 1, (int)(u * 7.99f))]); break;
            case cRom: std::snprintf(b, sizeof b, "%s", sounds[std::min(3, (int)(u * 3.999f))]); break;
            case cPluck: std::snprintf(b, sizeof b, "Damp %.0f", (double)v); break;
            default: std::snprintf(b, sizeof b, "Tilt %.0f", (double)v); break;
            }
        }
        else if (i == p_ak2 || i == p_bk2)
        {
            const int chip = getInt(i == p_ak2 ? p_achip : p_bchip);
            const float u = v * 0.01f;
            static const char* ratios[8] = {"1:2", "1:1", "2:1", "3:1", "4:1", "5:1", "7:1", "9:1"};
            switch (chip)
            {
            case cPulse: std::snprintf(b, sizeof b, "Noise %.0f", (double)v); break;
            case cOper: std::snprintf(b, sizeof b, "Ratio %s", ratios[std::min(7, (int)(u * 7.99f))]); break;
            case cTable: std::snprintf(b, sizeof b, "Sweep %.0f", (double)v); break;
            case cPhase: std::snprintf(b, sizeof b, "Fall %.0f", (double)v); break;
            case cTalk: std::snprintf(b, sizeof b, "Speed %.0f", (double)v); break;
            case cRom: std::snprintf(b, sizeof b, "Grain %d", 1 + (int)(u * u * 11.0f)); break;
            case cPluck: std::snprintf(b, sizeof b, "Pick %.0f", (double)v); break;
            default: std::snprintf(b, sizeof b, "Odd %.0f", (double)v); break;
            }
        }
        else if (i == p_clock)
        {
            const float o = v * 0.01f * (v < 0 ? 4.0f : 2.0f);
            if (n == 0) { out = "1.00 x"; return true; }
            std::snprintf(b, sizeof b, "%.2f x", (double)std::pow(2.0f, o));
        }
        else
        {
            const char* u = kUnit[i];
            if (!u[0]) return false;
            if (u[0] == 'm')
            {
                if (v < 9.95f) std::snprintf(b, sizeof b, "%.1f ms", (double)v);
                else if (v < 999.5f) std::snprintf(b, sizeof b, "%.0f ms", (double)v);
                else std::snprintf(b, sizeof b, "%.1f s", (double)(v * 0.001f));
            }
            else if (u[0] == 'H')
            {
                if (v < 999.5f) std::snprintf(b, sizeof b, "%.0f Hz", (double)v);
                else std::snprintf(b, sizeof b, "%.1f k", (double)(v * 0.001f));
            }
            else if (u[0] == '%') std::snprintf(b, sizeof b, "%.0f %%", (double)(std::fabs(v) < 0.5f ? 0.0f : v));
            else if (u[0] == 'd') std::snprintf(b, sizeof b, "%.1f dB", (double)v);
            else if (i == p_heal_t) std::snprintf(b, sizeof b, "%.1f s", (double)v);
            else if (n > 0 && param(i).min < 0) std::snprintf(b, sizeof b, "+%d %s", n, u);
            else std::snprintf(b, sizeof b, "%d %s", n, u);
        }
        out = b;
        return true;
    }

    void prepare(double, int) override { reset(); }
    void reset() override { clearReq_.store(true, std::memory_order_release); }

    const Engine& engine() const { return *engine_; }

    void process(mpc::ProcessContext& ctx) override
    {
        if (ctx.numOutputs < 1 || ctx.numFrames <= 0) return;
        auto read = [&] { for (int i = 0; i < Count; ++i) { const float x = get(i); patch_[(size_t)i] = std::isfinite(x) ? x : param(i).def; } };
        const float rate = (ctx.sampleRate >= 16000.0 && ctx.sampleRate <= 192000.0) ? (float)ctx.sampleRate : 44100.0f;
        if (clearReq_.exchange(false, std::memory_order_acq_rel) || sr_ != rate) startClean(rate);
        keys();
        if (tellLeft_ > 0) tellSome();
        read();
        for (int k = 0; k < 2; ++k)                                  // a new chip in a socket renames its two knobs
        {
            const int chip = (int)(patch_[(size_t)(k ? p_bchip : p_achip)] + 0.5f);
            if (chip != shownChip_[k])
            {
                if (shownChip_[k] >= 0 && quiet_ <= 0)
                {
                    notifyHostParameterChanged(k ? p_bk1 : p_ak1);
                    notifyHostParameterChanged(k ? p_bk2 : p_ak2);
                    requestDisplayUpdate();
                }
                shownChip_[k] = chip;
            }
        }
        for (int i = kSound; i < Count; ++i) patch_[(size_t)i] = 0.0f;   // our own lamps are no reason to work anything out
        // the contact plate says nothing when the finger lifts: the far end (0) means lifted. Hold keeps the last touch.
        const bool touched = patch_[p_cx] > 0.5f || patch_[p_cy] > 0.5f;
        if (touched) { latchX_ = patch_[p_cx]; latchY_ = patch_[p_cy]; }
        else if (patch_[p_latch] > 0.5f) { patch_[p_cx] = latchX_; patch_[p_cy] = latchY_; }

        const float hostBpm = (float)ctx.transport.bpm;
        const float bpm = (ctx.transport.tempoValid && hostBpm >= 20.0f && hostBpm <= 400.0f) ? hostBpm : 120.0f;
        Engine& en = *engine_;
        if (stale_ || bpm != lastBpm_ || std::memcmp(&patch_, &last_, sizeof patch_) != 0)
        {
            const int was = en.c.voices;
            en.c = derive(patch_, sr_, bpm);
            if (!stale_ && was != en.c.voices) en.allOff();
            last_ = patch_; lastBpm_ = bpm; stale_ = false;
        }

        const double perSample = bpm / (60.0 * sr_);
        const bool playing = ctx.transport.playing && ctx.transport.ppqValid && std::isfinite(ctx.transport.ppqPos);
        const float vol = patch_[p_volume] <= -39.95f ? 0.0f : std::pow(10.0f, patch_[p_volume] * 0.05f);
        if (volSm_ < 0) volSm_ = vol;

        int ev = 0, done = 0;
        while (done < ctx.numFrames)
        {
            while (ev < ctx.numMidiEvents && ctx.midi[ev].sampleOffset <= done)
            {
                if (ctx.midi[ev].isNoteOn() && en.silent()) bufPos_ = kTick;        // a note after silence starts its own tick
                handleMidi(ctx.midi[ev++]);
            }
            if (bufPos_ >= kTick)
            {
                if (en.silent()) for (int i = 0; i < kTick; ++i) bufL_[i] = bufR_[i] = 0.0f;
                else
                {
                    en.tick(playing ? ctx.transport.ppqPos + done * perSample : freeBeat_, bufL_, bufR_);
                    freeBeat_ += kTick * perSample;
                }
                bufPos_ = 0;
            }
            int n = std::min(kTick - bufPos_, ctx.numFrames - done);
            if (ev < ctx.numMidiEvents) n = std::min(n, std::max(1, ctx.midi[ev].sampleOffset - done));
            for (int i = 0; i < n; ++i)
            {
                volSm_ += 0.004f * (vol - volSm_);
                const float l = limit(bufL_[bufPos_ + i] * volSm_), r = limit(bufR_[bufPos_ + i] * volSm_);
                ctx.outputs[0][done + i] = l;
                if (ctx.numOutputs > 1) ctx.outputs[1][done + i] = r;
            }
            bufPos_ += n; done += n;
        }
        while (ev < ctx.numMidiEvents) handleMidi(ctx.midi[ev++]);
        lamps(ctx.numFrames);
    }

private:
    // Untouched below 0.7, never above 0.9.
    static float limit(float x)
    {
        const float a = std::fabs(x);
        if (a <= 0.7f) return x;
        if (!(a < 100.0f)) return 0.0f;
        const float over = (a - 0.7f) * 5.0f;
        const float y = 0.7f + 0.2f * over / (1.0f + over);
        return x < 0 ? -y : y;
    }
};

GC_PLUGIN_ENTRY(Shortz)
