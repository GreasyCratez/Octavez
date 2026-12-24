// octavez_engine.h - Octavez: the whole signal path round the octave bank (octavez_bank.h).
//
// SPDX-License-Identifier: MIT
//
//   in --+--------------------------------------------------------------> DRY fader ---------------------------+
//        |                                                                 (DRY FX: joins at A, B or C)        |
//        +-> mono sum (or L and R, STEREO) -> octave bank (ATTACK works in here, band by band)                 |
//               |-> +1, +2 -> TILT ----- C -> DETUNE (two copies, one a little sharp, one a little flat) --+   |
//               |-> -1, -2 -> TIGHT (high-pass) -----------------------------------------------------------+   |
//               '-> A: the input swelled by ATTACK (only when DRY FX and ATTACK are both on)               |   |
//                                                        B -> LP FILTER with Q <---------------------------+   |
//                                                                  '-> DRIVE -> (+) <--------------------------+
//                                                                               '-> LEVEL -> peak guard -> out
//
// Audio thread only, no allocation. Settings are read once per block and glide; the work is done in pieces of 16 samples.

#ifndef OCTAVEZ_ENGINE_H
#define OCTAVEZ_ENGINE_H

#include "octavez_bank.h"
#include "octavez_params.h"

namespace ppz {

constexpr int kChunk = 16;

inline float clean(float x) { return x > -8.0f && x < 8.0f ? x : (x >= 8.0f && x < 1.0e30f ? 8.0f : x <= -8.0f && x > -1.0e30f ? -8.0f : 0.0f); }

// A value that glides to its goal (about 8 ms) and is a straight line inside a chunk.
struct Glide {
    float a = 0.0f, b = 0.0f;
    void next(float goal, float k) { a = b; b += k * (goal - b); if (std::fabs(goal - b) < 1.0e-6f) b = goal; }
    void snap(float x) { a = b = x; }
    float at(float p) const { return a + (b - a) * p; }          // p = 0 .. 1 through the chunk
};

// Trapezoidal state-variable filter (Simper), two channels.
struct Svf {
    float s1[2] = {}, s2[2] = {}, a1 = 1, a2 = 0, a3 = 0, k = 1;
    void set(float hz, float q, float fs)
    {
        const float g = std::tan(kPi * std::min(hz, 0.45f * fs) / fs);
        k = 1.0f / q; a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void tick(int c, float x, float& lp, float& bp)
    {
        const float v3 = x - s2[c], v1 = a1 * s1[c] + a2 * v3, v2 = s2[c] + a2 * s1[c] + a3 * v3;
        s1[c] = 2.0f * v1 - s1[c]; s2[c] = 2.0f * v2 - s2[c];
        lp = v2; bp = v1;
    }
    void clear() { s1[0] = s1[1] = s2[0] = s2[1] = 0.0f; }
};

// DETUNE: a copy that is steadily a few cents off. A read head drifts through a short window of the past and hops back with
// a long crossfade every few seconds.
struct Drifter {
    static constexpr int kLen = 4096;
    float buf[kLen] = {};
    int w = 0;
    struct Head { double pos = 0.0; double old = 0.0; float fade = 1.0f; } h[2];   // sharp, flat
    void clear() { std::memset(buf, 0, sizeof buf); w = 0; h[0] = { 0.7, 0.7, 1.0f }; h[1] = { 0.2, 0.2, 1.0f }; }

    float read(double delay) const
    {
        const double p = (double)w - delay + 2.0 * kLen;
        const int i = (int)p; const float f = (float)(p - i);
        const float a = buf[(i - 1) & (kLen - 1)], b = buf[i & (kLen - 1)], c = buf[(i + 1) & (kLen - 1)], d = buf[(i + 2) & (kLen - 1)];
        const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * f + c2) * f + c1) * f + b;
    }
    // drift: samples of delay per sample. span / base in samples; fadeStep per sample
    void tick(float x, double drift, double base, double span, float fadeStep, float& sharp, float& flat)
    {
        w = (w + 1) & (kLen - 1); buf[w] = x;
        float out[2];
        for (int k = 0; k < 2; ++k)
        {
            Head& q = h[k];
            const double d = (k == 0 ? -drift : drift) / span;
            q.pos += d; q.old += d;
            if (q.fade >= 1.0f && (k == 0 ? q.pos < 0.12 : q.pos > 0.88)) { q.old = q.pos; q.pos = k == 0 ? 1.0 : 0.0; q.fade = 0.0f; }
            if (q.fade < 1.0f)
            {
                q.fade = std::min(1.0f, q.fade + fadeStep);
                const float s = q.fade * q.fade * (3.0f - 2.0f * q.fade);
                out[k] = s * read(base + std::min(1.05, std::max(-0.05, q.pos)) * span) + (1.0f - s) * read(base + std::min(1.05, std::max(-0.05, q.old)) * span);
            }
            else out[k] = read(base + q.pos * span);
        }
        sharp = out[0]; flat = out[1];
    }
};

// DRIVE: x / sqrt(1 + x^2), first-order antiderivative anti-aliasing.
struct Warm {
    float x1[2] = {}, f1[2] = { 1.0f, 1.0f };
    void clear() { x1[0] = x1[1] = 0.0f; f1[0] = f1[1] = 1.0f; }
    float tick(int c, float x)
    {
        const float f = std::sqrt(1.0f + x * x), d = x - x1[c];
        float y;
        if (std::fabs(d) > 1.0e-3f) y = (f - f1[c]) / d;
        else { const float m = 0.5f * (x + x1[c]); y = m / std::sqrt(1.0f + m * m); }
        x1[c] = x; f1[c] = f;
        return y;
    }
};

class Engine {
public:
    Engine() { common_[0].build(44100.0); common_[1].build(48000.0); t_ = &common_[0]; prepare(44100.0); }

    void prepare(double fs)
    {
        fs_ = (float)fs;
        if (fs == 44100.0) t_ = &common_[0];
        else if (fs == 48000.0) t_ = &common_[1];
        else { if (other_.fs != fs) other_.build(fs); t_ = &other_; }   // desktop hosts only
        reset();
    }

    void reset() { wake(); first_ = true; mix_ = goalMix_ = set_[kEngage] >= 0.5f ? 1.0f : 0.0f; }

    void set(const Settings& s) { set_ = s; }

    bool asleep() const { return asleep_; }

    void process(const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        goalMix_ = set_[kEngage] >= 0.5f ? 1.0f : 0.0f;
        if (first_) mix_ = goalMix_;
        for (int i = 0; i < n; i += kChunk)
        {
            const int k = std::min(kChunk, n - i);
            if (mix_ == 0.0f && goalMix_ == 0.0f)
            {   // bypass: the input, bit for bit
                if (outL != inL) std::memmove(outL + i, inL + i, (size_t)k * sizeof(float));
                if (outR != inR) std::memmove(outR + i, inR + i, (size_t)k * sizeof(float));
                off_ = true;
                continue;
            }
            if (off_) { off_ = false; wake(); first_ = true; }
            chunk(inL + i, inR + i, outL + i, outR + i, k);
        }
    }

private:
    void wake()
    {
        bank_[0].clear(); bank_[1].clear(); filter_.clear(); tight_.clear(); drift_.clear(); warm_.clear();
        for (int c = 0; c < 2; ++c) { tiltZ_[c] = 0.0f; fbHp_[c] = hold_[c] = dcX_[c] = dcY_[c] = 0.0f; }
        std::memset(fbBuf_, 0, sizeof fbBuf_); fbPos_ = 0;
        holdPhase_ = 1.0f; quiet_ = 0; asleep_ = false; inEnv_ = 0.0f; guard_ = 1.0f; duck_ = 1.0f; fade_ = 0.0f;
    }

    void chunk(const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        const float k = first_ ? 1.0f : 1.0f - std::exp(-(float)kChunk / (0.008f * fs_));
        const bool bend = set_[kBend] >= 0.5f;
        const int mode = std::clamp((int)std::lround(set_[kDryFx]), 0, 3), q = std::clamp((int)std::lround(set_[kQ]), 0, 3);
        const float attack = attackSec(set_[kAttack]);
        const bool swell = mode >= 1 && attack > 0.0f;

        // STEREO and the BENT stops cannot glide: dip the wet sound, switch, come back
        const bool wantStereo = set_[kStereo] >= 0.5f; const int wantStops = bend ? std::clamp((int)std::lround(set_[kBStops]), 0, 2) : 0;
        if (first_) { stereo_ = wantStereo; stops_ = wantStops; }
        const float duckGoal = wantStereo == stereo_ && wantStops == stops_ ? 1.0f : 0.0f, duckA = duck_;
        duck_ += std::clamp(duckGoal - duck_, -(float)kChunk / (0.004f * fs_), (float)kChunk / (0.012f * fs_));
        if (duckGoal == 0.0f && duck_ <= 0.0f)
        {
            if (stereo_ != wantStereo) { stereo_ = wantStereo; bank_[1].clear(); }
            stops_ = wantStops;
        }

        dry_.next(faderGain(set_[kDry]), k);
        swell_.next(swell ? 1.0f : 0.0f, k);                        // dry: straight wire -> through the bank
        dryFx_.next(mode >= 2 ? 1.0f : 0.0f, k);                    // dry: past the filter -> through it
        dryDet_.next(mode >= 3 ? 1.0f : 0.0f, k);
        width_.next(set_[kWidth] * 0.01f, k);
        tilt_.next(set_[kTilt] * 0.01f, k);
        level_.next(std::pow(10.0f, set_[kLevel] * 0.05f), k);
        drive_.next(set_[kDrive] * 0.01f, k);
        cents_.next(detuneCents(set_[kDetune]), k);
        copies_.next(std::min(1.0f, set_[kDetune] / 12.0f), k);
        cut_.next(std::clamp(set_[kFilter], 0.0f, 100.0f), k);
        res_.next(kResonance[q], k);
        hp_.next(set_[kTight], k);
        regen_.next(bend ? set_[kBRegen] * 0.01f : 0.0f, k);

        BankCtl c;
        c.up1 = faderGain(set_[kOct1Up]); c.up2 = faderGain(set_[kOct2Up]); c.dn1 = faderGain(set_[kOct1Dn]); c.dn2 = faderGain(set_[kOct2Dn]);
        const float sum = c.up1 + c.up2 + c.dn1 + c.dn2;
        up1_.next(c.up1, k); up2_.next(c.up2, k); dn1_.next(c.dn1, k); dn2_.next(c.dn2, k);
        c.up1 = up1_.b; c.up2 = up2_.b; c.dn1 = dn1_.b; c.dn2 = dn2_.b;
        c.attack = attack; c.dry = swell_.a > 0.0f || swell_.b > 0.0f;
        if (bend)
        {
            c.bend = true; c.stops = stops_;
            c.slip = set_[kBSlip] * 0.01f; c.bag = set_[kBBag] * 0.01f; c.cross = set_[kBCross] * 0.01f; c.rot = set_[kBRot] * 0.01f;
        }

        // ----- input of the bank
        float x[2][kChunk]; Out o[2][kChunk];
        const float hop = bend && set_[kBXtal] > 0.0f ? std::pow(2.0f, -5.2f * set_[kBXtal] * 0.01f) * 0.70f * 44100.0f / fs_ : 0.0f;
        const float fbK = 0.72f / std::max(1.0f, sum), hpK = 2.0f * kPi * 60.0f / fs_, fadeUp = 1.0f / (0.004f * fs_);
        const float inv = 1.0f / (float)n;
        float peak = 0.0f, L[kChunk], R[kChunk];
        for (int i = 0; i < n; ++i)
        {
            L[i] = clean(inL[i]); R[i] = clean(inR[i]);
            peak = std::max(peak, std::max(std::fabs(L[i]), std::fabs(R[i])));
            const float p = (float)(i + 1) * inv, g = regen_.at(p) * fbK;
            float a = stereo_ ? L[i] : 0.5f * (L[i] + R[i]), b = R[i];
            if (g > 0.0f) { const int r = (fbPos_ + i) & 63; a += g * fbBuf_[0][r]; b += g * fbBuf_[1][r]; }
            if (hop > 0.0f)
            {   // BENT, Xtal: the converter's clock runs slow
                holdPhase_ += hop;
                if (holdPhase_ >= 1.0f) { holdPhase_ -= (float)(int)holdPhase_; hold_[0] = a; hold_[1] = b; }
                a = hold_[0]; b = hold_[1];
            }
            fade_ = std::min(1.0f, fade_ + fadeUp);                       // after a wake-up the bank must not see a step
            x[0][i] = a * fade_; x[1][i] = b * fade_;
        }
        inEnv_ = std::max(peak, inEnv_ * (1.0f - (float)kChunk / (0.25f * fs_)));
        quiet_ = peak > 1.0e-6f ? 0 : quiet_ + n;
        if (quiet_ > (int)(5.0f * fs_) && !asleep_) { const bool f = first_; const long keep = quiet_; wake(); first_ = f; quiet_ = keep; asleep_ = true; }
        if (peak > 1.0e-6f) asleep_ = false;

        if (asleep_) std::memset((void*)o, 0, sizeof o);
        else
        {
            bank_[0].process(*t_, c, x[0], o[0], n);
            if (stereo_) bank_[1].process(*t_, c, x[1], o[1], n);
        }

        // ----- per-chunk filter settings
        const float open = std::clamp((cut_.b - 96.0f) / 4.0f, 0.0f, 1.0f);      // the top of the fader takes the filter out
        openG_.next(open, 1.0f);
        filter_.set(filterHz(cut_.b), res_.b, fs_);
        const float resTrim = 1.0f / std::sqrt(std::max(1.0f, res_.b * 0.75f));
        trim_.next(resTrim, 1.0f);
        tight_.set(tightHz(hp_.b), 0.75f, fs_);
        const float tk = 1.0f - std::exp(-2.0f * kPi * 1100.0f / fs_);
        const float tl = std::pow(10.0f, -tilt_.b * 0.30f), th = std::pow(10.0f, tilt_.b * 0.30f);   // +-6 dB each side of 1.1 kHz
        tiltL_.next(tl, 1.0f); tiltH_.next(th, 1.0f);
        const float dg = 1.0f + 11.0f * drive_.b * drive_.b;                       // up to +21.6 dB into the curve
        driveG_.next(dg, 1.0f); driveOut_.next(1.0f / std::pow(dg, 0.62f), 1.0f);
        driveMix_.next(std::min(1.0f, drive_.b * 12.0f), 1.0f);
        const double drift = (std::exp2((double)cents_.b / 1200.0) - 1.0), base = 0.0025 * fs_, span = std::min(0.020 * fs_, 2600.0);
        const float fadeStep = (float)(drift > 1e-5 ? std::max(1.0 / (0.08 * fs_), drift / (0.09 * span)) : 1.0 / (0.08 * fs_));
        const bool detuneOn = copies_.a > 0.0f || copies_.b > 0.0f;
        const float dcK = 1.0f - 2.0f * kPi * 8.0f / fs_;

        for (int i = 0; i < n; ++i)
        {
            const float p = (float)(i + 1) * inv, w = width_.at(p), sw = swell_.at(p), dg0 = dry_.at(p), fx = dryFx_.at(p), dd = dryDet_.at(p);
            float up[2], dn[2], dw[2];
            if (stereo_)
            {
                up[0] = o[0][i].up + 0.5f * w * o[0][i].side; up[1] = o[1][i].up - 0.5f * w * o[1][i].side;
                dn[0] = o[0][i].down; dn[1] = o[1][i].down;
                dw[0] = o[0][i].dry; dw[1] = o[1][i].dry;
            }
            else
            {
                up[0] = o[0][i].up + w * o[0][i].side; up[1] = o[0][i].up - w * o[0][i].side;
                dn[0] = dn[1] = o[0][i].down; dw[0] = dw[1] = o[0][i].dry;
            }
            const float dIn[2] = { dg0 * (L[i] + sw * (dw[0] - L[i])), dg0 * (R[i] + sw * (dw[1] - R[i])) };

            for (int ch = 0; ch < 2; ++ch)
            {   // TILT
                tiltZ_[ch] += tk * (up[ch] - tiltZ_[ch]);
                up[ch] = tiltL_.at(p) * tiltZ_[ch] + tiltH_.at(p) * (up[ch] - tiltZ_[ch]);
            }
            float wet[2];
            {   // TIGHT
                float lp, bp;
                if (stereo_) for (int ch = 0; ch < 2; ++ch) { tight_.tick(ch, dn[ch], lp, bp); dn[ch] = dn[ch] - tight_.k * bp - lp; }
                else { tight_.tick(0, dn[0], lp, bp); dn[0] = dn[1] = dn[0] - tight_.k * bp - lp; tight_.s1[1] = tight_.s1[0]; tight_.s2[1] = tight_.s2[0]; }
            }
            if (detuneOn)
            {
                const float m = copies_.at(p), dm = dd * 0.5f * (dIn[0] + dIn[1]);
                float sharp, flat;
                drift_.tick(0.5f * (up[0] + up[1]) + dm, drift, base, span, fadeStep, sharp, flat);
                const float keep = 1.0f - 0.30f * m, g = 0.52f * m, close = 0.5f * (1.0f + w), away = 0.5f * (1.0f - w);
                wet[0] = keep * up[0] + 1.41f * g * (close * sharp + away * flat) + dn[0];
                wet[1] = keep * up[1] + 1.41f * g * (close * flat + away * sharp) + dn[1];
            }
            else { wet[0] = up[0] + dn[0]; wet[1] = up[1] + dn[1]; }
            const float du = duckA + (duck_ - duckA) * p;
            for (int ch = 0; ch < 2; ++ch)
            {
                fbNext_[ch][i] = wet[ch];
                wet[ch] = wet[ch] * du + fx * dIn[ch];
                float lp, bp;
                filter_.tick(ch, wet[ch], lp, bp);
                const float op = openG_.at(p);
                wet[ch] = op * wet[ch] + (1.0f - op) * trim_.at(p) * lp;
                const float dm = driveMix_.at(p);
                if (dm > 0.0f || driveMix_.a > 0.0f)
                {
                    const float y = warm_.tick(ch, wet[ch] * driveG_.at(p)) * driveOut_.at(p);
                    wet[ch] += dm * (y - wet[ch]);
                }
                const float dcIn = wet[ch];                                       // no DC from the bank or a leaning DRIVE
                dcY_[ch] = dcIn - dcX_[ch] + dcK * dcY_[ch]; dcX_[ch] = dcIn;
                wet[ch] = dcY_[ch] + (1.0f - fx) * dIn[ch];
            }
            // LEVEL, then a guard that only acts when the stacked voices would clip: never below the input's own peak
            const float lv = level_.at(p), pk = lv * std::max(std::fabs(wet[0]), std::fabs(wet[1])), top = std::max(0.86f, std::min(1.0f, inEnv_) * std::max(1.0f, lv));
            const float want = pk > top ? top / pk : 1.0f;
            guard_ = want < guard_ ? want : guard_ + (want - guard_) * guardK();
            const float mx = mixStep();
            const float yl = wet[0] * lv * guard_, yr = wet[1] * lv * guard_;
            outL[i] = mx >= 1.0f ? yl : L[i] + mx * (yl - L[i]);
            outR[i] = mx >= 1.0f ? yr : R[i] + mx * (yr - R[i]);
        }
        // BENT, Regen: the wet sound goes back into the bank's input 16 samples later, high-passed and bounded
        for (int i = 0; i < n; ++i)
        {
            const int at = (fbPos_ + i + kChunk) & 63;
            for (int ch = 0; ch < 2; ++ch)
            {
                const float v = stereo_ ? fbNext_[ch][i] : 0.5f * (fbNext_[0][i] + fbNext_[1][i]);
                fbHp_[ch] += hpK * (v - fbHp_[ch]);
                const float y = v - fbHp_[ch];
                fbBuf_[ch][at] = y / std::sqrt(1.0f + y * y);
            }
        }
        fbPos_ = (fbPos_ + n) & 63;
        first_ = false;
    }

    float guardK() const { return 1.0f / (0.12f * fs_); }
    float mixStep()
    {
        if (mix_ != goalMix_)
        {
            const float s = 1.0f / (0.010f * fs_);
            mix_ = goalMix_ > mix_ ? std::min(goalMix_, mix_ + s) : std::max(goalMix_, mix_ - s);
        }
        return mix_ * mix_ * (3.0f - 2.0f * mix_);
    }

    Tables common_[2], other_;
    const Tables* t_ = nullptr;
    Bank bank_[2];
    Settings set_;
    Svf filter_, tight_;
    Drifter drift_;
    Warm warm_;
    Glide dry_, swell_, dryFx_, dryDet_, width_, tilt_, level_, drive_, cents_, copies_, cut_, res_, hp_, regen_, up1_, up2_, dn1_, dn2_;
    Glide openG_, trim_, tiltL_, tiltH_, driveG_, driveOut_, driveMix_;
    float fs_ = 44100.0f, mix_ = 1.0f, goalMix_ = 1.0f, duck_ = 1.0f, inEnv_ = 0.0f, guard_ = 1.0f, holdPhase_ = 1.0f, fade_ = 0.0f;
    float tiltZ_[2] = {}, fbHp_[2] = {}, hold_[2] = {}, dcX_[2] = {}, dcY_[2] = {};
    float fbBuf_[2][64] = {}, fbNext_[2][kChunk] = {};
    long quiet_ = 0;
    int stops_ = 0, fbPos_ = 0;
    bool first_ = true, off_ = false, asleep_ = false, stereo_ = false;
};

}  // namespace ppz

#endif
