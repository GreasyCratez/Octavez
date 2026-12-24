// octavez_bank.h - the polyphonic octave bank: four organ-like octave voices (-2, -1, +1, +2) made from any chord.
//
// SPDX-License-Identifier: MIT
//
//   input -> 76 overlapping complex band-pass filters with a finite memory (25 Hz apart at the bottom, ERB-like at the top)
//         -> per band y = m * u  (m = size, u = unit phasor)
//      +1:  m * u^2      +2:  m * u^4      -1:  m * h, h = the half angle of u      -2:  m * q, q = the half angle of h
//   -> each band turned by a fixed phase, so that all bands that share a partial add up in step -> sum
//
// This is phase scaling done with plain algebra on the band signals, after the approach of E. Thuillier's 2016 Aalto
// University thesis (ERB-PS2). Nothing here measures a frequency and nothing drives an oscillator. Two things are ours
// (derivation and measurements in docs/DESIGN.md):
//
//   * The half angle without branches: h' = normalise(h + u * conj(h)). h and u*conj(h) are two unit phasors whose
//     angles average to exactly angle(u) / 2, so h' is the half angle that lies next to the last one. No sign to track,
//     no square root of a phasor, no error that builds up.
//   * The latency is a choice. The fixed phases make every band behave as if it had a pure delay TAU (10 ms at the bottom,
//     less higher up), shorter than the band filter's own group delay. So the filters can be narrower, and chords cleaner,
//     than the latency would seem to allow.
//   * The band filters forget. Each is a pair of complex resonators whose input is cancelled again half a window and one
//     window later (window 50 ms at the bottom): its impulse response is a triangle, exactly zero after the window. A plain
//     resonator rings on, and that ringing puts deep notches between the bands of the octave-up voices.
//
// A half angle has two answers and a quarter angle four, so after a new note two neighbouring bands that carry the same
// partial may answer differently and cancel. align() watches the slow average of band(b) * conj(band(b - 1)) and turns the
// quieter band of a pair round when they disagree for longer than a beat would.
//
// Bands below about 1.1 kHz run at a quarter of the sample rate. Four bands at a time (GCC / clang vector types: SSE,
// NEON). No allocation anywhere; Tables is built once, off the audio thread.

#ifndef OCTAVEZ_BANK_H
#define OCTAVEZ_BANK_H

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>

namespace ppz {

constexpr float kPi = 3.14159265358979f;
constexpr double kPiD = 3.14159265358979323846;

typedef float v4 __attribute__((vector_size(16), aligned(16)));
typedef int32_t v4i __attribute__((vector_size(16), aligned(16)));
inline v4 splat(float x) { return (v4){ x, x, x, x }; }
inline v4 vmin(v4 a, v4 b) { return a < b ? a : b; }
inline v4 vmax(v4 a, v4 b) { return a > b ? a : b; }
inline float hsum(v4 a) { return a[0] + a[1] + a[2] + a[3]; }

// 1 / sqrt(x) for any positive x: bit trick + two Newton steps (error < 5e-6)
inline v4 rsqrt(v4 x)
{
    const v4i i = 0x5f375a86 - ((v4i)x >> 1);
    v4 y = (v4)i;
    y = y * (1.5f - 0.5f * x * y * y);
    return y * (1.5f - 0.5f * x * y * y);
}
// 1 / sqrt(x) for x in 1 .. 4 (the length of a sum of two unit phasors, squared): a parabola + one Newton step. Outside
// that range it is only a fair guess, which the next samples put right.
inline v4 rsqrt14(v4 x)
{
    const v4 y = 1.3790f + x * (-0.4460f + x * 0.0573f);
    return y * (1.5f - 0.5f * x * y * y);
}

constexpr int kMaxGroups = 24, kMaxBands = kMaxGroups * 4;
constexpr int kDecTaps = 24, kIntTaps = 16;      // decimator length; interpolator taps per phase (4 phases)
enum Voice { vDry, vUp1, vUp2, vDn1, vDn2, vQuint, vTierce, kNumVoices };   // the last two: BENT stops on the +2 fader
constexpr double kTau = 0.0096, kWindow = 0.050, kRing = 0.060, kStep = 25.0;   // seconds, seconds, seconds, Hz
constexpr int kHist = 8192, kKeep = 2600;        // samples of input the band filters look back into (192 kHz is fine)
constexpr double kMul[kNumVoices] = { 1.0, 2.0, 4.0, 0.5, 0.25, 3.0, 5.0 };

// the band filters: turn a (per sample), input gains now / half a window ago / a window ago
struct Coefs { v4 ar[kMaxGroups], ai[kMaxGroups], k0[kMaxGroups], k1r[kMaxGroups], k1i[kMaxGroups], k2r[kMaxGroups], k2i[kMaxGroups]; };

// ---------------------------------------------------------------------------------------------------------------------
// Everything that depends only on the sample rate.
// ---------------------------------------------------------------------------------------------------------------------
struct Tables {
    typedef std::complex<double> Z;
    double fs = 0.0;
    int nLow = 0, nHigh = 0, groups = 0, lowGroups = 0;       // bands (always whole groups of four), groups
    double fc[kMaxBands], sc[kMaxBands], acc[2][kMaxBands], rr[kMaxBands];   // acc: the fixed phases, +1 / the others
    int half[kMaxBands];                                       // half the window, samples of the band's own rate
    Coefs co;
    v4 pan[kMaxGroups];
    v4 wr[kNumVoices][kMaxGroups], wi[kNumVoices][kMaxGroups];   // phase * level per voice and band
    float dec[kDecTaps], itp[4][kIntTaps];
    std::complex<float> seam1, seam2;                          // the low part's extra delay, as the -1 / -2 voices see it
    double lowDelay = 0.0;                                     // seconds, both resamplers

    static double erb(double f) { return 24.7 * (0.00437 * f + 1.0); }
    // the time scale of the band at f: 1 at the bottom, shorter from about 320 Hz up, as the ear's own bandwidths grow
    static double scale(double f)
    {
        return std::min(1.0, 58.8 / erb(f));
    }

    Z raw(int b, double f) const                               // band filter at f, before its gain
    {
        const double rate = b < nLow ? fs / 4.0 : fs, w = 2.0 * kPiD * (fc[b] - f) / rate;
        const Z z = std::polar(rr[b], w), zL = std::polar(std::pow(rr[b], half[b]), w * half[b]);
        const Z q = (1.0 - zL) / (1.0 - z);
        return q * q;
    }
    Z response(int b, double f) const { return raw(b, f) * (double)gain[b] * std::polar(1.0, b < nLow ? -2.0 * kPiD * f * lowDelay : 0.0); }
    double gain[kMaxBands];

    static void windowedSinc(float* h, int n, double cut, double gain)   // Kaiser, cut as a part of the rate
    {
        double sum = 0.0, t[64 + 1];
        auto bessel = [](double x) { double s = 1.0, k = 1.0; for (int i = 1; i < 24; ++i) { k *= (x / (2.0 * i)) * (x / (2.0 * i)); s += k; } return s; };
        for (int i = 0; i < n; ++i)
        {
            const double c = i - 0.5 * (n - 1), w = 2.0 * c / (n + 1);
            t[i] = (std::fabs(c) < 1e-9 ? 2.0 * cut : std::sin(2.0 * kPiD * cut * c) / (kPiD * c)) * bessel(6.5 * std::sqrt(1.0 - w * w));
            sum += t[i];
        }
        for (int i = 0; i < n; ++i) h[i] = (float)(t[i] * gain / sum);
    }

    void build(double sampleRate)
    {
        fs = sampleRate;
        const double seam = 1050.0, top = std::min(8600.0, 0.21 * fs);
        nLow = nHigh = 0;
        double f = 34.0;
        while (nLow < kMaxBands - 40 && (f < seam || (nLow & 3))) { fc[nLow++] = f; f += kStep / scale(f); }
        int n = nLow;
        while (n < kMaxBands && (f < top || (n & 3))) { fc[n++] = f; f += kStep / scale(f); }
        nHigh = n - nLow; groups = n / 4; lowGroups = nLow / 4;
        for (int b = 0; b < n; ++b)
        {
            const double rate = b < nLow ? fs / 4.0 : fs;
            sc[b] = scale(fc[b]);
            rr[b] = std::exp(-1.0 / (kRing * sc[b] * rate));
            half[b] = std::max(4, (int)(0.5 * kWindow * sc[b] * rate + 0.5));
            gain[b] = 1.0; gain[b] = 1.0 / std::abs(raw(b, fc[b]));
        }

        windowedSinc(dec, kDecTaps, 0.085, 1.0);               // keeps 0 .. 1.4 kHz, stops what would fold into it
        float proto[4 * kIntTaps];
        windowedSinc(proto, 4 * kIntTaps, 0.125, 4.0);
        for (int p = 0; p < 4; ++p) for (int k = 0; k < kIntTaps; ++k) itp[p][k] = proto[p + 4 * k];
        lowDelay = (0.5 * (kDecTaps - 1) + 0.5 * (4 * kIntTaps - 1)) / fs;

        // The pure delay every band pretends to have, resamplers included. +1 wants a fifth of the window, no more (above a
        // quarter it grows notches); the others are smoother with the resamplers' millisecond on top.
        for (int kind = 0; kind < 2; ++kind)
        {
            auto phaseOf = [&](int b, double x)
            {
                const double low = b < nLow ? lowDelay : 0.0, tau = kTau * sc[b] + (kind == 0 ? 0.0 : lowDelay);
                return -2.0 * kPiD * ((x - fc[b]) * (tau - low) + x * low);
            };
            acc[kind][0] = 0.0;
            for (int b = 1; b < n; ++b)
            {
                const double x = 0.5 * (fc[b] + fc[b - 1]);
                acc[kind][b] = acc[kind][b - 1] - (phaseOf(b, x) - phaseOf(b - 1, x));
            }
        }
        const int nn = n;
        const double dInt = 0.5 * (4 * kIntTaps - 1) / fs, fx = 0.5 * (fc[nLow] + fc[nLow - 1]);
        seam1 = std::complex<float>(std::polar(1.0, -2.0 * kPiD * fx * dInt * 0.5));
        seam2 = std::complex<float>(std::polar(1.0, -2.0 * kPiD * fx * dInt * 0.25));

        // level of every voice for one steady sine at each band's centre -> 1
        static const double kTop[kNumVoices] = { 1.0, 0.24, 0.12, 1.0, 1.0, 0.16, 0.096 };   // highest input, part of fs
        double cal[kNumVoices][kMaxBands];
        for (auto& c : cal) for (double& e : c) e = 1.0;
        for (int pass = 0; pass < 2; ++pass)
        {
            double got[kNumVoices][kMaxBands];
            for (int b = 0; b < nn; ++b)
            {
                Z sum[kNumVoices] = {};
                for (int k = std::max(0, b - 14); k <= std::min(nn - 1, b + 14); ++k)
                {
                    const Z h = response(k, fc[b]);
                    const double m = std::abs(h);
                    const double t[2] = { std::arg(h * std::polar(1.0, acc[0][k] - acc[0][b])), std::arg(h * std::polar(1.0, acc[1][k] - acc[1][b])) };
                    for (int v = 0; v < kNumVoices; ++v) sum[v] += cal[v][k] * m * std::polar(1.0, kMul[v] * t[v != vUp1]);
                }
                for (int v = 0; v < kNumVoices; ++v) got[v][b] = std::abs(sum[v]);
            }
            for (int v = 0; v < kNumVoices; ++v) for (int b = 0; b < nn; ++b) cal[v][b] /= std::max(0.02, got[v][b]);
        }
        for (int b = 0; b < nn; ++b)
        {
            const int G = b >> 2, L = b & 3;
            fill(co, b, rr[b], gain[b], 1.0);
            // a slow left / right pattern over the ERB scale for Width: neighbours stay together, partials spread
            pan[G][L] = (float)std::sin(2.6 * 21.4 * std::log10(1.0 + 0.00437 * fc[b]));
            for (int v = 0; v < kNumVoices; ++v)
            {
                double lim = kTop[v] * fs;                      // no band whose octave would fold back
                double k = 2.0 * cal[v][b] * (kMul[v] <= 1.0 ? 1.0 : std::min(1.0, std::max(0.0, (lim - fc[b]) / (0.12 * lim))));
                // the octaves are voiced like organ stops: a gentle roll-off, or they are all sizzle
                if (v == vUp1) k /= std::sqrt(1.0 + std::pow(fc[b] / 2600.0, 2.0));
                if (v == vUp2 || v >= vQuint) k /= std::sqrt(1.0 + std::pow(fc[b] / 1100.0, 2.0));
                wr[v][G][L] = (float)(k * std::cos(kMul[v] * acc[v != vUp1][b]));
                wi[v][G][L] = (float)(k * std::sin(kMul[v] * acc[v != vUp1][b]));
            }
        }
    }

    // the coefficients of one band; taps = 1: the finite window, 0: a plain resonator
    void fill(Coefs& c, int b, double r, double g, double taps) const
    {
        const double w = 2.0 * kPiD * fc[b] / (b < nLow ? fs / 4.0 : fs), rh = std::pow(r, half[b]) * g * taps;
        const int G = b >> 2, L = b & 3;
        c.ar[G][L] = (float)(r * std::cos(w)); c.ai[G][L] = (float)(r * std::sin(w));
        c.k0[G][L] = (float)g;
        c.k1r[G][L] = (float)(-2.0 * rh * std::cos(w * half[b])); c.k1i[G][L] = (float)(-2.0 * rh * std::sin(w * half[b]));
        const double r2 = std::pow(r, 2 * half[b]) * g * taps;
        c.k2r[G][L] = (float)(r2 * std::cos(2.0 * w * half[b])); c.k2i[G][L] = (float)(r2 * std::sin(2.0 * w * half[b]));
    }
};

// Voice levels and settings for one run of samples (already smoothed by the caller).
struct BankCtl {
    float up1 = 0, up2 = 0, dn1 = 0, dn2 = 0;      // linear gains
    bool dry = false;                              // also re-build the unshifted signal (DRY FX with ATTACK)
    float attack = 0.0f;                           // seconds, 0 = off
    // BENT
    bool bend = false;
    float slip = 0, bag = 0, cross = 0, rot = 0;   // 0..1
    int stops = 0;                                 // 0 stock, 1 quint (x3), 2 tierce (x5) on the +2 voice
};

struct Out { float up = 0, side = 0, down = 0, dry = 0; };

// ---------------------------------------------------------------------------------------------------------------------
class Bank {
public:
    void clear()
    {
        for (int G = 0; G < kMaxGroups; ++G)
        {
            z1r[G] = z1i[G] = z2r[G] = z2i[G] = ms[G] = me[G] = mm[G] = hi[G] = qi[G] = splat(0.0f);
            hr[G] = qr[G] = splat(1.0f);
            w3r[G] = w3i[G] = w4r[G] = w4i[G] = splat(0.0f);
        }
        for (int b = 0; b < kMaxBands; ++b) { sg[b] = 1.0f; rot[b] = 0; c1[b] = c2[b] = 0.0f; }
        std::memset(din, 0, sizeof din); std::memset(xl, 0, sizeof xl); std::memset(xh, 0, sizeof xh); pl = ph = kKeep; for (v4& h : hist) h = splat(0.0f);
        decPos = 0; phase = 0; histPos = 0; tick = 0; rng = 0x1234567u;
        first = true;
    }

    // n samples; ctl is constant for the call, the gains glide from the last call's
    void process(const Tables& t, const BankCtl& c, const float* in, Out* out, int n)
    {
        const v4 goal = { c.up1, c.up2, c.dn1, c.dn2 };
        if (first) { gain = goal; first = false; retarget(t, true); }
        const v4 step = (goal - gain) * (1.0f / (float)n);
        const float fsL = (float)t.fs * 0.25f, fsH = (float)t.fs;
        const Rates lo = rates(c, fsL), hiR = rates(c, fsH);
        const float bag = c.bend ? c.bag : 0.0f;
        if (bag != bagNow) { bagNow = bag; if (bag > 0.0f) windbag(t, bag); }
        const Coefs& co = bag > 0.0f ? own : t.co;
        for (int i = 0; i < n; ++i)
        {
            gain += step;
            // quarter-rate part
            din[decPos] = din[decPos + kDecTaps] = in[i];
            decPos = decPos + 1 == kDecTaps ? 0 : decPos + 1;
            if (phase == 0)
            {
                float x = 0.0f;
                const float* d = din + decPos;                  // oldest first; the filter is symmetrical
                for (int k = 0; k < kDecTaps; ++k) x += t.dec[k] * d[k];
                histPos = histPos == 0 ? kIntTaps - 1 : histPos - 1;
                hist[histPos] = hist[histPos + kIntTaps] = run(t, c, co, lo, 0, t.lowGroups, push(xl, pl, x));
            }
            v4 s = splat(0.0f);
            const float* h = t.itp[phase];
            for (int k = 0; k < kIntTaps; ++k) s += h[k] * hist[histPos + k];
            phase = (phase + 1) & 3;
            // full-rate part
            s += run(t, c, co, hiR, t.lowGroups, t.groups, push(xh, ph, in[i]));
            out[i].up = s[0]; out[i].side = s[1]; out[i].down = s[2]; out[i].dry = s[3];
            if (++tick >= 32) { tick = 0; align(t, c); }
        }
        gain = goal;
    }

private:
    struct Rates { float atk, rel, turn; };
    static Rates rates(const BankCtl& c, float fs)
    {
        Rates r;
        r.atk = c.attack > 0.0f ? 1.0f / (c.attack * fs) : 1.0e9f;
        r.rel = 1.0f - 1.0f / (0.030f * fs);
        r.turn = 1.0f - std::exp(-1.0f / (0.003f * fs));
        return r;
    }

    // the input line: always kKeep samples of past behind the newest one, no wrapping to think about
    static const float* push(float* buf, int& p, float x)
    {
        if (++p >= kHist) { std::memmove(buf, buf + kHist - kKeep, kKeep * sizeof(float)); p = kKeep; }
        buf[p] = x;
        return buf + p;
    }

    // BENT, Bag: the taps that make the filters forget are cut, bit by bit, and the resonators leak less: the pipes ring on
    void windbag(const Tables& t, float bag)
    {
        for (int b = 0; b < t.groups * 4; ++b)
        {
            const double rate = b < t.nLow ? t.fs / 4.0 : t.fs, T0 = kRing * t.sc[b];
            const double T = T0 * std::pow(0.35 / T0, (double)bag), full = 1.0 / (T * T * rate * rate);
            t.fill(own, b, std::exp(-1.0 / (T * rate)), t.gain[b] * std::pow(full / t.gain[b], 0.8 * std::sqrt((double)bag)), (1.0 - bag) * (1.0 - bag));
        }
    }

    v4 run(const Tables& t, const BankCtl& c, const Coefs& co, const Rates& r, int from, int to, const float* x)
    {
        const bool useUp2 = gain[1] > 1e-6f, useDn2 = gain[3] > 1e-6f, useDn = useDn2 || gain[2] > 1e-6f;
        const v4 vx = splat(*x), g1 = splat(gain[0]), g2 = splat(gain[1]), g3 = splat(gain[2]), g4 = splat(gain[3]);
        const v4 atk = splat(r.atk), rel = splat(r.rel), turn = splat(r.turn);
        const int v2 = !c.bend || c.stops == 0 ? vUp2 : c.stops == 1 ? vQuint : vTierce;
        v4 up = splat(0.0f), side = splat(0.0f), down = splat(0.0f), dry = splat(0.0f);
        v4 yr[kMaxGroups], yi[kMaxGroups], rs[kMaxGroups], m[kMaxGroups], hold[kMaxGroups];
        // Several short loops, not one long one: small cores (and big ones) get through the waiting for results faster.
        for (int G = from; G < to; ++G)
        {   // a pair of complex resonators; the older inputs take back what the window has left behind
            const int* d = t.half + 4 * G;
            const v4 x1 = { x[-d[0]], x[-d[1]], x[-d[2]], x[-d[3]] };
            const v4 x2 = { x[-2 * d[0]], x[-2 * d[1]], x[-2 * d[2]], x[-2 * d[3]] };
            const v4 ar = co.ar[G], ai = co.ai[G], pr = z1r[G], pi = z1i[G], qr0 = z2r[G], qi0 = z2i[G];
            const v4 ar1 = (ar * pr - ai * pi) + (co.k0[G] * vx + (co.k1r[G] * x1 + co.k2r[G] * x2));
            const v4 ai1 = (ar * pi + ai * pr) + (co.k1i[G] * x1 + co.k2i[G] * x2);
            z1r[G] = ar1; z1i[G] = ai1;
            yr[G] = z2r[G] = (ar * qr0 - ai * qi0) + ar1; yi[G] = z2i[G] = (ar * qi0 + ai * qr0) + ai1;
        }
        for (int G = from; G < to; ++G)
        {   // size and unit phasor
            const v4 m2 = yr[G] * yr[G] + yi[G] * yi[G] + 1.0e-24f;
            rs[G] = rsqrt(m2);
            mm[G] = m[G] = m2 * rs[G];
        }
        if (c.bend) { for (int G = from; G < to; ++G) hold[G] = bent(c, G, from, to, m[G]); for (int G = from; G < to; ++G) m[G] = hold[G]; }
        for (int G = from; G < to; ++G)
        {   // octaves up
            const v4 ur = yr[G] * rs[G], ui = yi[G] * rs[G];
            yr[G] = ur; yi[G] = ui;
            // ATTACK, band by band: the size may only climb at its own speed, but falls at once
            m[G] = ms[G] = vmin(m[G], ms[G] + atk * m[G]);
            const v4 u2r = ur * ur - ui * ui, u2i = 2.0f * ur * ui;
            v4 a = g1 * (u2r * t.wr[vUp1][G] - u2i * t.wi[vUp1][G]);
            if (useUp2)
            {
                v4 pr = u2r, pi = u2i;                          // u^2 -> u^4, or u^3 / u^5 with the BENT stops
                if (v2 != vQuint) { const v4 k = pr * pr - pi * pi; pi = 2.0f * pr * pi; pr = k; }
                if (v2 != vUp2) { const v4 k = pr * ur - pi * ui; pi = pr * ui + pi * ur; pr = k; }
                a += g2 * (pr * t.wr[v2][G] - pi * t.wi[v2][G]);
            }
            a *= m[G];
            up += a; side += a * t.pan[G];
        }
        if (useDn) for (int G = from; G < to; ++G)
        {   // one octave down: the half angle, next to the last one
            const v4 ur = yr[G], ui = yi[G], pr = hr[G], pi = hi[G];
            const v4 cr = pr + (ur * pr + ui * pi) + 1.0e-7f, ci = pi + (ui * pr - ur * pi), k = rsqrt14(cr * cr + ci * ci);
            hr[G] = cr * k; hi[G] = ci * k;
            me[G] = vmax(m[G], me[G] * rel);
            w3r[G] += turn * (t3r[G] - w3r[G]); w3i[G] += turn * (t3i[G] - w3i[G]);
            down += me[G] * g3 * (hr[G] * w3r[G] - hi[G] * w3i[G]);
        }
        if (useDn2) for (int G = from; G < to; ++G)
        {   // two octaves down: the same once more
            const v4 ur = hr[G], ui = hi[G], pr = qr[G], pi = qi[G];
            const v4 cr = pr + (ur * pr + ui * pi) + 1.0e-7f, ci = pi + (ui * pr - ur * pi), k = rsqrt14(cr * cr + ci * ci);
            qr[G] = cr * k; qi[G] = ci * k;
            w4r[G] += turn * (t4r[G] - w4r[G]); w4i[G] += turn * (t4i[G] - w4i[G]);
            down += me[G] * g4 * (qr[G] * w4r[G] - qi[G] * w4i[G]);
        }
        if (c.dry) for (int G = from; G < to; ++G) dry += m[G] * (yr[G] * t.wr[vDry][G] - yi[G] * t.wi[vDry][G]);
        return (v4){ hsum(up), hsum(side), hsum(down), hsum(dry) };
    }

    // BENT: what happens to the band sizes on their way through the memory
    v4 bent(const BankCtl& c, int G, int from, int to, v4 m) const
    {
        if (c.rot > 0.0f)
        {   // bit rot: the low bits of the size are gone: coarse steps on a log-like scale, and the quietest bands drop out
            const v4i keep = splati(~((1 << (int)(17.0f + 6.9f * c.rot)) - 1));
            const v4 k = (v4)((v4i)m & keep);
            m += splat(std::min(1.0f, c.rot * 4.0f)) * (k - m);
        }
        if (c.cross > 0.0f)
        {   // address lines crossed: a band gets the size of a band a few places away
            const int other = from + (G - from + 2) % (to - from);
            const v4 o = mm[other], w = { o[3], o[2], o[1], o[0] };
            m += splat(c.cross) * (w - m);
        }
        return m;
    }
    static v4i splati(int32_t x) { return (v4i){ x, x, x, x }; }

    // every 32 samples: neighbours that carry the same partial must give the same one of the 2 (4) possible answers
    void align(const Tables& t, const BankCtl& c)
    {
        const int n = t.groups * 4;
        const float ka = 1.0f - std::exp(-32.0f / ((float)t.fs * 0.015f));
        std::complex<float> p1, p2;
        float amp[kMaxBands];
        for (int b = 0; b < n; ++b)
        {
            const int G = b >> 2, L = b & 3;
            amp[b] = mm[G][L];
            // the band's half and quarter angle after its fixed phase (unit length)
            std::complex<float> a(hr[G][L] * u3r[b] - hi[G][L] * u3i[b], hr[G][L] * u3i[b] + hi[G][L] * u3r[b]);
            std::complex<float> q(qr[G][L] * u4r[b] - qi[G][L] * u4i[b], qr[G][L] * u4i[b] + qi[G][L] * u4r[b]);
            if (b == t.nLow) { p1 = times(p1, t.seam1); p2 = times(p2, t.seam2); }
            if (b > 0) { c1[b] += ka * (timesConj(a, p1) - c1[b]); c2[b] += ka * (timesConj(q, p2) - c2[b]); }
            p1 = a; p2 = q;
        }
        for (int b = 1; b < n; ++b) if (amp[b] < amp[b - 1]) settle(b, b - 1);
        for (int b = n - 2; b >= 0; --b) if (amp[b] < amp[b + 1]) settle(b, b + 1);
        if (c.bend && c.slip > 0.0f)
        {   // the sign tracker slips: bands lose their place now and then
            const uint32_t limit = (uint32_t)(c.slip * c.slip * 0.10f * 4294967295.0);
            for (int b = 0; b < n; ++b)
            {
                rng = rng * 1664525u + 1013904223u;
                if (rng < limit) { sg[b] = -sg[b]; rot[b] = (rot[b] + 1 + (int)((rng >> 8) & 1)) & 3; }
            }
        }
        retarget(t, false);
    }

    void settle(int b, int lead)
    {
        const int hiB = std::max(b, lead);
        if (c1[hiB].real() * sg[b] * sg[lead] < -0.6f) sg[b] = -sg[b];
        std::complex<float> e = b > lead ? c2[hiB] : std::conj(c2[hiB]);
        e = turned(e, (rot[b] - rot[lead]) & 3);
        const float len2 = std::norm(e);
        if (len2 > 0.36f && !(e.real() > 0.0f && e.real() * e.real() > 0.36f * len2))
        {
            int best = 0; float bv = e.real() + 0.3f * std::sqrt(len2);
            for (int k = 1; k < 4; ++k) { const float r = turned(e, k).real(); if (r > bv) { bv = r; best = k; } }
            rot[b] = (rot[b] + best) & 3;
        }
    }
    static std::complex<float> turned(std::complex<float> z, int k)
    {
        switch (k & 3) { case 1: return { -z.imag(), z.real() }; case 2: return { -z.real(), -z.imag() }; case 3: return { z.imag(), -z.real() }; default: return z; }
    }
    static std::complex<float> times(std::complex<float> a, std::complex<float> b)
    { return { a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real() }; }
    static std::complex<float> timesConj(std::complex<float> a, std::complex<float> b)
    { return { a.real() * b.real() + a.imag() * b.imag(), a.imag() * b.real() - a.real() * b.imag() }; }

    void retarget(const Tables& t, bool now)
    {
        for (int b = 0; b < t.groups * 4; ++b)
        {
            const int G = b >> 2, L = b & 3;
            if (now)
            {
                u3r[b] = (float)std::cos(0.5 * t.acc[1][b]); u3i[b] = (float)std::sin(0.5 * t.acc[1][b]);
                u4r[b] = (float)std::cos(0.25 * t.acc[1][b]); u4i[b] = (float)std::sin(0.25 * t.acc[1][b]);
            }
            t3r[G][L] = sg[b] * t.wr[vDn1][G][L]; t3i[G][L] = sg[b] * t.wi[vDn1][G][L];
            const std::complex<float> w = turned({ t.wr[vDn2][G][L], t.wi[vDn2][G][L] }, rot[b]);
            t4r[G][L] = w.real(); t4i[G][L] = w.imag();
            if (now) { w3r[G] = t3r[G]; w3i[G] = t3i[G]; w4r[G] = t4r[G]; w4i[G] = t4i[G]; }
        }
    }

    v4 z1r[kMaxGroups], z1i[kMaxGroups], z2r[kMaxGroups], z2i[kMaxGroups];   // resonators
    v4 ms[kMaxGroups], me[kMaxGroups], mm[kMaxGroups];                       // sizes: after ATTACK, held for the downs, raw
    v4 hr[kMaxGroups], hi[kMaxGroups], qr[kMaxGroups], qi[kMaxGroups];       // half and quarter angle phasors
    v4 w3r[kMaxGroups], w3i[kMaxGroups], w4r[kMaxGroups], w4i[kMaxGroups];   // their output phases, gliding ...
    v4 t3r[kMaxGroups], t3i[kMaxGroups], t4r[kMaxGroups], t4i[kMaxGroups];   // ... to these
    v4 hist[2 * kIntTaps], gain = {};
    Coefs own;                                                               // the filters while Bag is up
    float din[2 * kDecTaps], xl[kHist], xh[kHist];
    float bagNow = 0.0f;
    int pl = kKeep, ph = kKeep;
    float sg[kMaxBands]; int rot[kMaxBands];
    float u3r[kMaxBands], u3i[kMaxBands], u4r[kMaxBands], u4i[kMaxBands];
    std::complex<float> c1[kMaxBands], c2[kMaxBands];
    int decPos = 0, phase = 0, histPos = 0, tick = 0;
    uint32_t rng = 1;
    bool first = true;
};

}  // namespace ppz

#endif
