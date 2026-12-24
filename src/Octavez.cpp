// Octavez.cpp - Octavez: polyphonic, organ-like octaves up and down for standalone MPCs (sources: docs/DESIGN.md).
//
// SPDX-License-Identifier: MIT
//
// The octave bank is src/octavez_bank.h, the signal path round it src/octavez_engine.h, the parameter meanings
// src/octavez_params.h (all shared with the tests). This file declares the parameters and programs, writes the value texts
// and hands the settings to the engine.
//
// Threads: Octavez starts none, never writes its own parameters and never calls the host (one exception: after a preset
// pick, gc_preset_report.h). prepare() and reset() may arrive on the UI thread while process() runs, so they only leave a
// note and the audio thread acts on it at the start of its next block.
//
// The MPC gives effects no MIDI, so there is no MIDI code.

#include "mpc_plugin.h"
#include "gc_preset_report.h"   // the MPC's knobs follow a preset pick
#include "octavez_engine.h"
#include "octavez_programs.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace ppz;

class Octavez : public mpc::Plugin
{
public:
    Octavez() : mpc::Plugin(makeInfo()), engine_(new Engine())
    {
        using namespace mpc;
        auto knob = [&](const char* id, const char* name, float def) { addParam(floatParam(id, name, 0.0f, 100.0f, def, "", 0)); };
        // 0: the big white corner knob: output level, harmless
        addParam(floatParam("level", "Level", -30.0f, 12.0f, 0.0f, "", 1));
        // VOICE MIX: 0 = off, 75 = as loud as the input
        knob("dry", "Dry Output", kDefaults[kDry]);
        knob("oct2dn", "-2 Oct", kDefaults[kOct2Dn]);
        knob("oct1dn", "-1 Oct", kDefaults[kOct1Dn]);
        knob("oct1up", "+1 Oct", kDefaults[kOct1Up]);
        knob("oct2up", "+2 Oct", kDefaults[kOct2Up]);
        // the two white buttons
        addParam(choiceParam("dryfx", "Dry FX", { "Off", "Attack", "Atk+Filter", "All" }, 0));   // which effects the dry sound takes
        addParam(choiceParam("q", "Q", { "Off", "Low", "Mid", "High" }, 0));                      // resonance of the filter
        // EFFECTS
        knob("attack", "Attack", kDefaults[kAttack]);        // the octaves swell in, note by note
        knob("filter", "LP Filter", kDefaults[kFilter]);   // full = out
        knob("detune", "Detune", kDefaults[kDetune]);        // the up octaves doubled a few cents sharp and flat
        addParam(boolParam("engage", "Engage", true));
        // control deck (ours)
        knob("width", "Width", kDefaults[kWidth]);         // spreads the up octaves over the stereo field; mono-safe
        knob("tight", "Tight", kDefaults[kTight]);         // high-pass on the down octaves
        addParam(floatParam("tilt", "Tilt", -100.0f, 100.0f, 0.0f, "", 0));   // dark .. bright, up octaves only
        knob("drive", "Drive", kDefaults[kDrive]);          // tonewheel-preamp warmth on the wet sound
        addParam(choiceParam("stereo", "Stereo", { "Mono", "Stereo" }, 0));   // one bank for both sides, or one each
        // BENT: circuit bends on the octave board. Inert while Bend is down (bit for bit the stock pedal).
        knob("b_slip", "Slip", 0);          // the sign trackers lose their place: the down octaves gargle
        knob("b_cross", "Cross", 0);        // crossed address lines: bands get their neighbours' loudness
        knob("b_rot", "Bit Rot", 0);        // the loudness of every band in ever coarser steps
        knob("b_regen", "Regen", 0);        // output patched to input: octaves of octaves
        knob("b_bag", "Bag", 0);            // the filters forget to forget: the pipes keep blowing
        knob("b_xtal", "Xtal", 0);          // converter clock below spec
        addParam(choiceParam("b_stops", "Stops", { "Oct", "Quint", "Tierce" }, 0));   // the +2 fader multiplies by 4, 3 or 5
        addParam(boolParam("b_bend", "Bend", false));
        if (numParams() != kNumParams) mpc::log("Octavez: parameter count mismatch");
        addPrograms();
    }

    void prepare(double sampleRate, int /*maxBlockSize*/) override
    {
        pendingFs_.store(sampleRate > 8000.0 && sampleRate < 200000.0 ? sampleRate : 48000.0, std::memory_order_release);
    }
    void reset() override { resetPending_.store(true, std::memory_order_release); }

    void process(mpc::ProcessContext& ctx) override
    {
        Settings s;
        for (int i = 0; i < kNumParams; ++i) s.v[i] = get(i);
        engine_->set(s);
        const double fs = pendingFs_.exchange(0.0, std::memory_order_acq_rel);
        if (fs > 0.0) { engine_->prepare(fs); resetPending_.store(false, std::memory_order_relaxed); }
        if (resetPending_.exchange(false, std::memory_order_acq_rel)) engine_->reset();
        const float* inL = ctx.inputs[0];
        const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : ctx.inputs[0];
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        engine_->process(inL, inR, outL, outR, ctx.numFrames);
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        char b[40];
        const int iv = (int)std::lround(v);
        auto text = [&](const char* f, double x) { std::snprintf(b, sizeof b, f, x); out = b; return true; };
        switch (index)
        {
            case kLevel: return text("%+.1f dB", std::fabs(v) < 0.05f ? 0.0 : (double)v);
            case kDry: case kOct2Dn: case kOct1Dn: case kOct1Up: case kOct2Up:
                if (v < 1.0f) { out = "Off"; return true; }
                return text("%+.1f dB", std::fabs(v - 75.0f) < 0.2f ? 0.0 : 20.0 * std::log10((double)faderGain(v)));
            case kAttack:
            {
                const float t = attackSec(v);
                if (t <= 0.0f) { out = "Off"; return true; }
                return t < 1.0f ? text("%.0f ms", t * 1000.0) : text("%.2f s", t);
            }
            case kFilter:
            {
                if (v >= 99.5f) { out = "Open"; return true; }
                const float hz = filterHz(v);
                return hz < 1000.0f ? text("%.0f Hz", hz) : text("%.1f kHz", hz * 0.001);
            }
            case kDetune: if (v < 0.5f) { out = "Off"; return true; } return text("%.1f ct", detuneCents(v));
            case kTight: return text("%.0f Hz", tightHz(v));
            case kTilt:
                if (iv == 0) { out = "Flat"; return true; }
                std::snprintf(b, sizeof b, iv < 0 ? "Dark %d" : "Bright %d", std::abs(iv)); out = b; return true;
            case kWidth: if (iv == 0) { out = "Mono"; return true; } return text("%.0f %%", v);
            case kDrive: case kBSlip: case kBCross: case kBRot: case kBRegen: case kBBag: case kBXtal:
                if (iv == 0) { out = "Off"; return true; }
                return text("%.0f %%", v);
            default: return false;
        }
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Octavez";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('P', 'i', 'p', 'z');   // == "uid" in plugin.json
        i.version = 1000;                               // 0.1.0
        i.isInstrument = false;
        i.numInputs = 2;
        i.numOutputs = 2;
        i.sendsMidi = false;
        i.wantsMidi = false;
        i.latencySamples = 0;                           // the dry sound has none; the octaves' own is in the README
        i.tailSamples = 0;
        return i;
    }

    void addPrograms()
    {
        for (int p = 0; p < kNumPrograms; ++p)
        {
            std::vector<float> v;
            for (int i = 0; i < kNumParams; ++i) v.push_back(param(i).def);
            for (const Pv& x : kPrograms[p].list) if (x.id >= 0) v[(size_t)x.id] = x.v;
            addProgram(kPrograms[p].name, v);
        }
    }

    std::unique_ptr<Engine> engine_;
    std::atomic<double> pendingFs_{ 0.0 };
    std::atomic<bool> resetPending_{ false };
};

GC_PLUGIN_ENTRY(Octavez)
