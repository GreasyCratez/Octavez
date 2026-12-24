// DSP tests for Octavez (no plugin framework). Build and run: python tools/run_tests.py (or tools/build_all.py).
// Every number printed here is the one quoted in docs/DESIGN.md; every CHECK is a limit it may not cross.
//
//   dsp_test                 all checks
//   dsp_test demos <dir>     also writes a few WAV files (synthetic sources through the programs)
#include "octavez_engine.h"
#include "octavez_programs.h"

#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using namespace ppz;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static const double FS = 44100.0;
static const int B = 128;
typedef std::vector<float> Vec;
typedef std::function<float(int)> Fn;

static Settings defaults() { Settings s; for (int i = 0; i < kNumParams; ++i) s.v[i] = kDefaults[i]; return s; }
static Settings program(int p) { Settings s = defaults(); for (const Pv& x : kPrograms[p].list) if (x.id >= 0) s.v[x.id] = x.v; return s; }
// one voice alone at unity, nothing else
static Settings solo(int fader) { Settings s = defaults(); for (int i = kDry; i <= kOct2Up; ++i) s.v[i] = 0; if (fader >= 0) s.v[fader] = 75; s.v[kTight] = 0; return s; }
static const int kFader[4] = { kOct2Dn, kOct1Dn, kOct1Up, kOct2Up };
static const double kRatio[4] = { 0.25, 0.5, 2.0, 4.0 };
static const char* kName[4] = { "-2", "-1", "+1", "+2" };
static double db(double a, double b = 1.0) { return 20.0 * std::log10(std::max(a, 1e-9) / std::max(b, 1e-9)); }

struct Run {
    std::unique_ptr<Engine> e{ new Engine() };
    Vec L, R;
    explicit Run(const Settings& s, double fs = FS) { e->set(s); e->prepare(fs); }
    void feed(int n, const Fn& f, const Settings& s, const Fn& fr = nullptr, int block = B) { feedVar(n, f, [&](int) { return s; }, fr, block); }
    void feedVar(int n, const Fn& f, const std::function<Settings(int)>& sf, const Fn& fr = nullptr, int block = B)
    {
        L.assign((size_t)n, 0.0f); R.assign((size_t)n, 0.0f);
        Vec a((size_t)block), b((size_t)block);
        for (int i = 0; i < n; i += block)
        {
            const int m = std::min(block, n - i);
            for (int k = 0; k < m; ++k) { a[k] = f(i + k); b[k] = fr ? fr(i + k) : a[k]; }
            e->set(sf(i));
            e->process(a.data(), b.data(), &L[i], &R[i], m);
        }
    }
};
static double rms(const Vec& x, int from, int to) { double s = 0; for (int i = from; i < to; ++i) s += (double)x[i] * x[i]; return std::sqrt(s / std::max(1, to - from)); }
static bool finite(const Vec& x, float lim) { for (float v : x) if (!(std::fabs(v) <= lim)) return false; return true; }

// a note with 10 harmonics, -6 dB per octave, soft start
static Fn note(std::vector<double> hz, double amp = 0.12)
{
    return [=](int i)
    {
        const double t = i / FS; double y = 0;
        for (double f : hz) for (int k = 1; k <= 10 && k * f < 9000; ++k) y += std::sin(2 * kPiD * k * f * t + 0.7 * k) / k;
        return (float)(amp * y * std::min(1.0, i / 200.0));
    };
}
static Fn sine(double hz, double amp = 0.25) { return [=](int i) { return (float)(amp * std::sin(2 * kPiD * hz * i / FS)); }; }

typedef std::complex<double> Z;
static void fft(std::vector<Z>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(a[i], a[j]); }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const Z w = std::polar(1.0, -2 * kPiD / (double)len);
        for (size_t i = 0; i < n; i += len) { Z k = 1; for (size_t j = 0; j < len / 2; ++j) { const Z u = a[i + j], v = a[i + j + len / 2] * k; a[i + j] = u + v; a[i + j + len / 2] = u - v; k *= w; } }
    }
}
// Blackman-Harris power spectrum of 65536 samples from `at`
static const int NF = 65536;
static std::vector<double> spectrum(const Vec& x, int at)
{
    std::vector<Z> a(NF);
    for (int i = 0; i < NF; ++i)
    {
        const double p = 2 * kPiD * i / NF;
        a[i] = x[at + i] * (0.35875 - 0.48829 * std::cos(p) + 0.14128 * std::cos(2 * p) - 0.01168 * std::cos(3 * p));
    }
    fft(a);
    std::vector<double> o(NF / 2);
    for (int i = 0; i < NF / 2; ++i) o[i] = std::norm(a[i]);
    return o;
}
// dB below the strongest wanted partial / below all wanted power / worst that is not even on the played note's own harmonics
struct Purity { double worst, total, alien; };
static Purity purity(const Vec& x, int at, const std::vector<double>& notes, double ratio)
{
    const std::vector<double> p = spectrum(x, at);
    std::vector<char> want(p.size(), 0);
    const double hz = FS / NF;
    for (size_t i = 0; i < p.size(); ++i) if (i * hz < 15) want[i] = 2;
    for (double f : notes) for (int k = 1; k <= 60; ++k)
    {
        const double c = f * ratio * k, w = std::max(4.0 * hz, 0.03 * f * ratio);       // within 3 % of the note is the note
        for (int i = std::max(0, (int)((c - w) / hz)); i <= (int)((c + w) / hz) && i < (int)p.size(); ++i) if (!want[i]) want[i] = 1;
    }
    double pw = 0, pu = 0, mw = 0, mu = 0, ma = 0;
    for (size_t i = 0; i < p.size(); ++i) { if (want[i] == 1) { pw += p[i]; mw = std::max(mw, p[i]); } else if (!want[i]) { pu += p[i]; mu = std::max(mu, p[i]); const double g = i * hz / notes[0], w = std::max(4.0 * hz / notes[0], 0.03); if (std::fabs(g - std::round(g)) > w || g < 0.5) ma = std::max(ma, p[i]); } }
    return { 10 * std::log10(mu / mw + 1e-15), 10 * std::log10(pu / pw + 1e-15), 10 * std::log10(ma / mw + 1e-15) };
}
// pitch of the partial near f: phase advance over half a second
static double centsOff(const Vec& x, int at, double f)
{
    auto ph = [&](int s0) { Z z = 0; const int n = 8192; for (int i = 0; i < n; ++i) z += (double)x[s0 + i] * (0.5 - 0.5 * std::cos(2 * kPiD * i / n)) * std::polar(1.0, -2 * kPiD * f * (s0 + i) / FS); return z; };
    const Z a = ph(at), b = ph(at + 22050);
    return 1200.0 * std::log2(1.0 + std::arg(b * std::conj(a)) / (2 * kPiD * 0.5) / f);
}
static double hf(const Vec& x, int from, int to)   // third difference: what clicks and zipper noise look like
{ double s = 0; for (int i = from + 3; i < to; ++i) s = std::max(s, std::fabs((double)x[i] - 3.0 * x[i - 1] + 3.0 * x[i - 2] - x[i - 3])); return s; }

static uint32_t seed_ = 7;
static float white() { seed_ = seed_ * 1664525u + 1013904223u; return (float)(int32_t)seed_ * (1.0f / 2147483648.0f); }

static void purityTests()
{
    std::printf("-- wanted octave against everything else (dB; worst single component / all of it / worst foreign tone), pitch error, level ripple\n");
    const double notes[5] = { 55, 110, 220, 440, 880 };
    for (int v = 0; v < 4; ++v)
    {
        std::printf("   %s ", kName[v]);
        for (double f : notes)
        {
            Run r(solo(kFader[v])); r.feed(NF + 44100, note({ f }), solo(kFader[v]));
            const Purity q = purity(r.L, 22050, { f }, kRatio[v]);
            const double ct = centsOff(r.L, 22050, f * kRatio[v]);
            double lo = 1e9, hi = 0; const int w = (int)(FS / (f * std::min(1.0, kRatio[v])) * std::ceil(0.02 * f * std::min(1.0, kRatio[v])) + 0.5);
            for (int i = 22050; i + w < NF; i += w) { const double e = rms(r.L, i, i + w); lo = std::min(lo, e); hi = std::max(hi, e); }
            std::printf("  A%.0f %.0f/%.0f/%.0f %+.2fct %.1fdB", std::log2(f / 27.5), q.worst, q.total, q.alien, ct, db(hi, lo));
            // A1 is a case of its own for the octaves up: its upper harmonics lie 55 Hz apart, closer than a band is wide,
            // and two harmonics in one band give their sum as well: again a harmonic of A1, never a foreign note
            // -2 of A1 is 13.75 Hz: below hearing, and the bands between two harmonics flutter. Looser there.
            const bool low = f < 60; const double lim = v == 0 && low ? -14 : v < 2 ? -38 : low ? -6 : -24;
            CHECK(q.worst < lim, "%s at %.0f Hz: worst unwanted %.1f dB", kName[v], f, q.worst);
            if (v >= 2) CHECK(q.alien < -45, "%s at %.0f Hz: foreign tone %.1f dB", kName[v], f, q.alien);
            CHECK(std::fabs(ct) < (v == 0 && low ? 2.0 : 0.1), "%s at %.0f Hz: %.2f cents off", kName[v], f, ct);
            CHECK(db(hi, lo) < 2.5, "%s at %.0f Hz: ripple %.2f dB", kName[v], f, db(hi, lo));
        }
        std::printf("\n");
    }
    struct Ch { const char* n; std::vector<double> f; double lim[4]; } ch[3] = { { "major triad C4", { 261.63, 329.63, 392.00 }, { -17, -20, -15, -14 } }, { "minor seventh A3", { 220.0, 261.63, 329.63, 392.0 }, { -13, -18, -11, -7 } }, { "power chord A2", { 110.0, 164.81, 220.0 }, { -23, -26, -14, -10.5 } } };
    for (const Ch& c : ch)
    {
        std::printf("   %-17s", c.n);
        for (int v = 0; v < 4; ++v)
        {
            Run r(solo(kFader[v])); r.feed(NF + 44100, note(c.f, 0.06), solo(kFader[v]));
            const Purity q = purity(r.L, 22050, c.f, kRatio[v]);
            std::printf("  %s %.1f/%.1f", kName[v], q.worst, q.total);
            CHECK(q.worst < c.lim[v], "%s %s: worst unwanted %.1f dB", c.n, kName[v], q.worst);
        }
        std::printf("\n");
    }
}

static void latencyTests()
{
    std::printf("-- latency: tone burst, input start to half of the settled level (ms)\n");
    for (double f : { 55.0, 100.0, 200.0, 400.0, 1000.0, 3000.0 })
    {
        std::printf("   %5.0f Hz ", f);
        for (int v = 0; v < 4; ++v)
        {
            if (v == 3 && f > 2000) continue;
            Run r(solo(kFader[v])); r.feed(30000, [&](int i) { return i < 4410 ? 0.0f : 0.25f * (float)std::sin(2 * kPiD * f * (i - 4410) / FS); }, solo(kFader[v]));
            // envelope from the output and its quarter-period partner
            const double fo = f * kRatio[v]; const int q = std::max(1, (int)(FS / fo / 4 + 0.5));
            auto env = [&](int i) { return std::sqrt((double)r.L[i] * r.L[i] + (double)r.L[i + q] * r.L[i + q]); };
            double top = 0; for (int i = 20000; i < 26000; ++i) top += env(i) / 6000.0;
            int at = 4410; while (at < 20000 && env(at) < 0.5 * top) ++at;
            const double ms = (at - 4410) * 1000.0 / FS;
            std::printf("  %s %.1f", kName[v], ms);
            CHECK(ms < (f < 90 ? 22 : f < 300 ? 15 : f < 900 ? 13 : 8), "latency %s at %.0f Hz: %.1f ms", kName[v], f, ms);
        }
        std::printf("\n");
    }
    // a snare: 180 Hz body + noise. How far is the energy smeared?
    auto snare = [&](int i) { const double t = (i - 4410) / FS; return t < 0 ? 0.0f : (float)(0.35 * std::sin(2 * kPiD * 180 * t) * std::exp(-t * 28) + 0.35 * white() * std::exp(-t * 22)); };
    auto mark = [](const Vec& x, double part) { double all = 0, s = 0; for (float a : x) all += (double)a * a; for (size_t i = 0; i < x.size(); ++i) { s += (double)x[i] * x[i]; if (s >= part * all) return ((int)i - 4410) * 1000.0 / FS; } return 0.0; };
    Vec in(22050); seed_ = 7; for (int i = 0; i < 22050; ++i) in[i] = snare(i);
    std::printf("-- snare: 10 / 50 / 90 %% of the energy is out after (ms):  dry %.1f / %.1f / %.1f", mark(in, .1), mark(in, .5), mark(in, .9));
    for (int v = 0; v < 4; ++v)
    {
        seed_ = 7; Run r(solo(kFader[v])); r.feed(22050, snare, solo(kFader[v]));
        std::printf("   %s %.1f / %.1f / %.1f", kName[v], mark(r.L, .1), mark(r.L, .5), mark(r.L, .9));
        CHECK(mark(r.L, .5) - mark(in, .5) < 32, "snare smear %s", kName[v]);
    }
    std::printf("\n");
}

static void controlTests()
{
    // LEVEL and DRY are straight wires
    Settings s = solo(kDry); s.v[kFilter] = 30;
    { Run r(s); r.feed(8192, sine(300), s); double e = 0; for (int i = 2000; i < 8192; ++i) e = std::max(e, std::fabs((double)r.L[i] - sine(300)(i))); std::printf("-- dry at unity: largest difference from the input %.1f dB\n", db(e)); CHECK(e < 1e-6, "dry is not a straight wire (%g)", e); }
    // LP FILTER: +1 voice through the filter; frequency response by the ratio of open and closed
    std::printf("-- filter at 50: gain at cutoff per Q step (dB):");
    for (int q = 0; q < 4; ++q)
    {
        const double fc = filterHz(50); Settings a = solo(kOct1Up), b = a; b.v[kFilter] = 50; b.v[kQ] = (float)q;
        Run ra(a), rb(b); ra.feed(44100, sine(fc / 2, 0.08), a); rb.feed(44100, sine(fc / 2, 0.08), b);
        const double g = db(rms(rb.L, 22050, 44100), rms(ra.L, 22050, 44100)), want = db(kResonance[q] / std::sqrt(std::max(1.0f, kResonance[q] * 0.75f)));
        std::printf(" %.1f", g);
        CHECK(std::fabs(g - want) < 0.6, "Q %d: %.1f dB at cutoff, wanted %.1f", q, g, want);
    }
    std::printf("\n-- attack: time to 90 %% of a +1 tone (s):");
    for (float a : { 25.0f, 50.0f, 75.0f })
    {
        Settings t = solo(kOct1Up); t.v[kAttack] = a; Run r(t); r.feed(110250, sine(220), t);
        const double top = rms(r.L, 100000, 110000); int i = 0; while (i + 400 < 110250 && rms(r.L, i, i + 400) < 0.9 * top) i += 50;
        const double sec = (i + 200) / FS; std::printf(" %.0f: %.3f (set %.3f)", a, sec, attackSec(a));
        CHECK(sec > 0.75 * attackSec(a) && sec < 1.15 * attackSec(a) + 0.02, "attack %.0f took %.3f s", a, sec);
    }
    // DRY FX: with ATTACK up the dry sound swells too, and its level ends where it was
    { Settings t = solo(kDry); t.v[kAttack] = 40; t.v[kDryFx] = 1; Run r(t); r.feed(88200, sine(220), t);
      const double early = db(rms(r.L, 200, 1400), 0.25 / std::sqrt(2.0)), late = db(rms(r.L, 60000, 88000), 0.25 / std::sqrt(2.0));
      std::printf("\n-- DRY FX Attack: dry at 16 ms %.1f dB, later %.2f dB\n", early, late); CHECK(early < -12 && std::fabs(late) < 1.2, "DRY FX attack %.1f %.1f", early, late); }
    // DETUNE: both copies' distance from the plain octave
    { std::printf("-- detune, measured cents of the two copies:");
      for (float d : { 30.0f, 100.0f })
      {
        Settings t = solo(kOct1Up); t.v[kDetune] = d; t.v[kWidth] = 100; Run r(t); r.feed(NF + 44100, sine(1000), t);
        const std::vector<double> p = spectrum(r.L, 22050), q = spectrum(r.R, 22050);
        auto peak = [&](const std::vector<double>& z, double lo, double hi) { int b = (int)(lo * NF / FS); for (int i = b; i < (int)(hi * NF / FS); ++i) if (z[i] > z[b]) b = i; return 1200 * std::log2(b * FS / NF / 2000.0); };
        const double c = detuneCents(d), up = peak(p, 2000 * std::exp2(c * 0.5 / 1200), 2100), dn = peak(q, 1900, 2000 * std::exp2(-c * 0.5 / 1200));
        std::printf(" %.0f: %+.1f %+.1f (set %.1f)", d, up, dn, c);
        CHECK(std::fabs(up - c) < 1.5 && std::fabs(dn + c) < 1.5, "detune %.1f / %.1f, set %.1f", up, dn, c);
      } std::printf("\n"); }
    // STEREO keeps the sides apart; mono sums
    { Settings t = defaults(); t.v[kStereo] = 1; t.v[kDry] = 0; Run r(t); r.feed(44100, note({ 220 }), t, [](int) { return 0.0f; });
      std::printf("-- stereo: left only in, right out %.1f dB\n", db(rms(r.R, 22050, 44100))); CHECK(rms(r.R, 0, 44100) < 1e-6, "stereo leaks"); }
    // WIDTH is mono-safe
    { Settings a = solo(kOct1Up), b = a; a.v[kWidth] = 0; b.v[kWidth] = 100; Run ra(a), rb(b); ra.feed(44100, note({ 220, 330 }), a); rb.feed(44100, note({ 220, 330 }), b);
      double e = 0; for (int i = 0; i < 44100; ++i) e = std::max(e, std::fabs(0.5 * ((double)rb.L[i] + rb.R[i]) - ra.L[i])); std::printf("-- width: mono sum differs by %.1f dB\n", db(e)); CHECK(e < 1e-4, "width is not mono-safe %g", e); }
    // DRIVE: level steady, aliasing
    { std::printf("-- drive: level against drive 0 / worst non-harmonic of a 1.1 kHz -> 2.2 kHz tone (dB):");
      Settings a = solo(kOct1Up); Run r0(a); r0.feed(44100, note({ 220 }), a); const double base = rms(r0.L, 22050, 44100);
      for (float d : { 25.0f, 50.0f, 100.0f })
      {
        Settings t = a; t.v[kDrive] = d; Run r(t), h(t); r.feed(44100, note({ 220 }), t); h.feed(NF + 44100, sine(1100, 0.25), t);
        const double lv = db(rms(r.L, 22050, 44100), base); const Purity q = purity(h.L, 22050, { 2200 }, 1.0);
        std::printf(" %.0f: %+.1f / %.0f", d, lv, q.worst); CHECK(std::fabs(lv) < 4.5, "drive %.0f moves the level %.1f dB", d, lv); CHECK(q.worst < -30, "drive %.0f: alias %.1f", d, q.worst);
      } std::printf("\n"); }
}

static void safetyTests()
{
    // Bend off: whatever the BENT knobs say, bit for bit the stock pedal; Bend on with everything at 0 too
    for (int p = 0; p < 6; ++p)
    {
        Settings a = program(p), b = a, c = a; a.v[kBend] = 0; b.v[kBend] = 0; for (int i = kBSlip; i < kBStops; ++i) b.v[i] = 100; b.v[kBStops] = 2; c.v[kBend] = 1;
        Run ra(a), rb(b), rc(c); const Fn f = note({ 130.8, 164.8 }); ra.feed(30000, f, a); rb.feed(30000, f, b); rc.feed(30000, f, c);
        CHECK(ra.L == rb.L && ra.R == rb.R, "program %d: BENT knobs reach the sound with Bend off", p);
        CHECK(ra.L == rc.L && ra.R == rc.R, "program %d: Bend on at zero is not stock", p);
    }
    // bypass: bit-exact once settled, no click on the way
    { Settings a = defaults(), b = a; b.v[kEngage] = 0; const Fn f = sine(180, 0.4), g = note({ 111 }, 0.1); Run r(b); r.feed(4096, g, b);
      bool same = true; for (int i = 0; i < 4096; ++i) same &= r.L[i] == g(i); CHECK(same, "bypass is not bit-exact");
      Run t(a), u(a); t.feedVar(88200, f, [&](int i) { return i > 40000 && i < 60000 ? b : a; }); u.feed(88200, f, a);
      const double steady = hf(u.L, 20000, 88200), sw = hf(t.L, 39000, 64000); std::printf("-- engage click: %.1f dB (steady signal itself %.1f)\n", db(sw), db(steady)); CHECK(sw < steady + 0.0012, "engage clicks: %g against %g", sw, steady);
      same = true; for (int i = 44000; i < 59000; ++i) same &= t.L[i] == f(i); CHECK(same, "bypass after a toggle is not bit-exact"); }
    // zipper: every knob swept end to end in 0.25 s steps of a block, against the same sound held still
    { std::printf("-- knob sweeps, worst step in dB:"); double worst = -200; int who = 0;
      for (int id = 0; id < kNumParams; ++id)
      {
        if (id == kEngage || id == kBend || (id >= kBSlip && id != kBRegen) || id == kDryFx || id == kQ || id == kStereo) continue;
        Settings a = defaults(); a.v[kOct2Up] = 0; a.v[kFilter] = id == kFilter ? 100 : 80;
        const float lo = id == kLevel ? -30.0f : id == kTilt ? -100.0f : 0.0f, hi = id == kLevel ? 0.0f : id == kOct2Up ? 70.0f : id == kDrive ? 60.0f : 100.0f;
        double still = 0; for (float v : { lo, 0.5f * (lo + hi), hi }) { Settings z = a; z.v[id] = v; Run r(z); r.feed(33000, sine(110, 0.2), z); still = std::max(still, hf(r.L, 22050, 33000)); }
        Run r(a); r.feedVar(66150, sine(110, 0.2), [&](int i) { Settings z = a; const double u = i / 11025.0; z.v[id] = (float)(lo + (hi - lo) * std::fabs(u - 2.0 * std::floor(0.5 * u + 0.5))); return z; });
        const double e = db(std::max(1e-9, hf(r.L, 22050, 66150) - still)); if (e > worst) { worst = e; who = id; }
        CHECK(e < -50, "parameter %d: steps at %.1f dB", id, e);
      } std::printf(" %.1f (parameter %d)\n", worst, who); }
    // switches: Stereo, Dry FX, Q, Stops while playing
    for (int id : { (int)kStereo, (int)kDryFx, (int)kQ, (int)kBStops })
    { Settings a = defaults(), b = a; a.v[kBend] = b.v[kBend] = 1; a.v[kAttack] = b.v[kAttack] = 20; a.v[kFilter] = b.v[kFilter] = 60; b.v[id] = id == kStereo ? 1.0f : 2.0f; Run r(a), u(a); r.feedVar(66150, sine(110, 0.3), [&](int i) { return i > 40000 ? b : a; }); u.feed(66150, sine(110, 0.3), a);
      const double e = hf(r.L, 39000, 60000), st = hf(u.L, 39000, 60000); CHECK(e < st * 6 + 0.003, "switch %d clicks: %g against %g", id, e, st); }
    // no DC, silence is silence
    { Settings a = defaults(); a.v[kDrive] = 80; Run r(a); r.feed(88200, note({ 82.4, 123.5 }), a); double m = 0; for (int i = 44100; i < 88200; ++i) m += r.L[i] / 44100.0; std::printf("-- DC %.1f dB\n", db(std::fabs(m))); CHECK(std::fabs(m) < 1e-3, "DC %g", m);
      a.v[kBend] = 1; a.v[kBRegen] = 60; r.feed(44100 * 14, [](int i) { return i < 2000 ? white() * 0.3f : 0.0f; }, a); CHECK(rms(r.L, 44100 * 13, 44100 * 14) < 1e-5, "does not fall silent: %g", rms(r.L, 44100 * 13, 44100 * 14)); }
    // abuse: bad numbers, any block size, every knob thrown about, every sample rate
    for (double fs : { 32000.0, 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        Settings s = defaults(); Run r(s, fs); Vec a(512), b(512), o(512), q(512); seed_ = 99; float peak = 0; bool ok = true;
        for (int k = 0; k < 900; ++k)
        {
            const int n = 1 + (int)(std::fabs(white()) * 511);
            for (int i = 0; i < n; ++i) { a[i] = white() * (k % 50 == 7 ? 40.0f : 0.8f); b[i] = -a[i] * 0.5f; }
            if (k % 40 == 3) { a[0] = std::numeric_limits<float>::quiet_NaN(); b[n / 2] = std::numeric_limits<float>::infinity(); }
            if (k % 5 == 0) for (int i = 0; i < kNumParams; ++i) { const float u = std::fabs(white()); s.v[i] = i == kLevel ? -30 + 42 * u : i == kTilt ? 200 * u - 100 : i == kDryFx || i == kQ ? 3.99f * u : i == kBStops ? 2.99f * u : i == kEngage || i == kStereo || i == kBend ? (u > 0.3f ? 1.0f : 0.0f) : 100 * u; }
            r.e->set(s); r.e->process(a.data(), b.data(), o.data(), q.data(), n);
            if (s.v[kEngage] > 0.5f) for (int i = 0; i < n; ++i) { ok &= std::isfinite(o[i]) && std::isfinite(q[i]); peak = std::max(peak, std::fabs(o[i])); }
        }
        CHECK(ok, "not finite at %.0f Hz", fs); CHECK(peak < 40.0f, "abuse peak %.1f at %.0f", peak, fs);
        Settings c = defaults(); Run z(c, fs); z.feed(20000, [&](int i) { return 0.25f * (float)std::sin(2 * kPiD * 220 * i / fs); }, c); CHECK(rms(z.L, 10000, 20000) > 0.1 && rms(z.L, 10000, 20000) < 0.5, "level at %.0f Hz: %g", fs, rms(z.L, 10000, 20000));
    }
    // Regen and Bag at the top stay bounded for a long time
    { Settings a = defaults(); for (int i = kDry; i <= kOct2Up; ++i) a.v[i] = 100; a.v[kBend] = 1; a.v[kBRegen] = 100; a.v[kBBag] = 100; Run r(a); r.feed(44100 * 20, [](int i) { return 0.6f * white() * (i % 20000 < 3000); }, a); CHECK(finite(r.L, 1.3f), "Regen + Bag run away"); }
    // the block size does not change the sound (settings held still)
    { Settings a = program(1); Run r(a), u(a); r.feed(20480, note({ 196 }), a, nullptr, 32); u.feed(20480, note({ 196 }), a, nullptr, 512); CHECK(r.L == u.L, "block size matters"); }
}

static Vec material(int kind, int n)
{
    Vec x((size_t)n); seed_ = 3;
    if (kind == 0)
    {   // a two-bar beat: kick, snare, hats
        for (int i = 0; i < n; ++i)
        {
            const double t = std::fmod(i / FS, 2.0), step = 0.25; double y = 0;
            for (int h = 0; h < 8; ++h) { const double u = t - h * step; if (u < 0) continue; if (h == 0 || h == 3 || h == 5) y += 0.55 * std::sin(2 * kPiD * (48 * u + 5.0 * (1 - std::exp(-u * 30)))) * std::exp(-u * 9); if (h == 2 || h == 6) y += 0.3 * (std::sin(2 * kPiD * 185 * u) * std::exp(-u * 22) + white() * std::exp(-u * 18)); if (u < 0.05) y += 0.08 * white() * std::exp(-u * 90); }
            x[i] = (float)y;
        }
    }
    else
    {   // electric-piano-like chords / a plucked line
        static const double ch[4][4] = { { 220, 261.63, 329.63, 392 }, { 174.61, 220, 261.63, 329.63 }, { 130.81, 196, 246.94, 329.63 }, { 196, 246.94, 293.66, 369.99 } };
        static const double ln[8] = { 110, 164.81, 220, 196, 130.81, 164.81, 146.83, 98 };
        for (int i = 0; i < n; ++i)
        {
            const double T = i / FS; double y = 0;
            if (kind == 1) { const double t = std::fmod(T, 1.5); const double* c = ch[(int)(T / 1.5) & 3]; for (int k = 0; k < 4; ++k) y += 0.12 * std::sin(2 * kPiD * c[k] * t + 1.2 * std::exp(-t * 5) * std::sin(2 * kPiD * c[k] * t)) * std::exp(-t * 1.4) * std::min(1.0, t * 400) * std::min(1.0, (1.5 - t) * 100); }
            else { const double t = std::fmod(T, 0.375), f = ln[(int)(T / 0.375) & 7]; for (int h = 1; h < 12; ++h) y += 0.22 / h * std::sin(2 * kPiD * f * h * t) * std::exp(-t * (3 + h * 1.6)) * std::min(1.0, t * 800) * std::min(1.0, (0.375 - t) * 200); }
            x[i] = (float)y;
        }
    }
    return x;
}

static void programTests()
{
    std::printf("-- CPU, %% of one PC core at 44.1 kHz (best of 12), and peak per program\n   ");
    double worst = 0; int who = 0; const int n = 44100 * 2; const Vec m = material(1, n), d = material(0, n);
    for (int p = 0; p < kNumPrograms; ++p)
    {
        const Settings s = program(p); Run r(s); double best = 1e9; Vec a = m, b = m;
        for (int k = 0; k < 12; ++k) { r.L.assign(n, 0); r.R.assign(n, 0); const auto t0 = std::chrono::steady_clock::now(); for (int i = 0; i + B <= n; i += B) r.e->process(&a[i], &b[i], &r.L[i], &r.R[i], B); best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 2.0); }
        CHECK(finite(r.L, 1.0f), "%s clips on chords", kPrograms[p].name);
        double pk = 0; for (float v : r.L) pk = std::max(pk, (double)std::fabs(v));
        Run q(s); q.feed(n, [&](int i) { return d[i]; }, s); CHECK(finite(q.L, 1.0f), "%s clips on drums", kPrograms[p].name); CHECK(rms(q.L, 0, n) > 0.02, "%s is silent on drums", kPrograms[p].name);
        std::printf("%s %.2f/%.2f%s", kPrograms[p].name, best * 100, pk, p % 5 == 4 ? "\n   " : "  "); if (best > worst) { worst = best; who = p; }
    }
    std::printf("\n   worst: %s %.2f %%\n", kPrograms[who].name, worst * 100);
    CHECK(worst < 0.06, "CPU %.2f %%", worst * 100);   // loose: other work may share the machine
}

static void demos(const std::string& dir)
{
    const char* src[3] = { "beat", "chords", "line" };
    const int pick[][2] = { { 0, 1 }, { 1, 1 }, { 2, 2 }, { 3, 1 }, { 4, 1 }, { 6, 2 }, { 8, 0 }, { 10, 0 }, { 13, 1 }, { 15, 1 }, { 16, 2 } };
    auto wav = [&](const std::string& name, const Vec& L, const Vec& R)
    {
        std::FILE* f = std::fopen((dir + "/" + name + ".wav").c_str(), "wb"); if (!f) return;
        const uint32_t bytes = (uint32_t)L.size() * 4, h[11] = { 0x46464952u, 36 + bytes, 0x45564157u, 0x20746d66u, 16, 0x00020001u, 44100, 176400, 0x00100004u, 0x61746164u, bytes };
        std::fwrite(h, 4, 11, f); for (size_t i = 0; i < L.size(); ++i) { const int16_t v[2] = { (int16_t)(L[i] * 32700), (int16_t)(R[i] * 32700) }; std::fwrite(v, 2, 2, f); } std::fclose(f);
    };
    for (int k = 0; k < 3; ++k) { const Vec x = material(k, 44100 * 6); wav(std::string("dry ") + src[k], x, x); }
    for (const auto& p : pick)
    {
        const Vec x = material(p[1], 44100 * 6); const Settings s = program(p[0]); Run r(s); r.feed(44100 * 6, [&](int i) { return x[i]; }, s);
        std::string nm = kPrograms[p[0]].name; for (char& c : nm) if (c == ':') c = '-'; wav(nm + " (" + src[p[1]] + ")", r.L, r.R);
    }
}

int main(int argc, char** argv)
{
    static Tables t; t.build(FS); std::printf("-- %d bands, %d of them at a quarter of the rate\n", t.nLow + t.nHigh, t.nLow);
    purityTests(); latencyTests(); controlTests(); safetyTests(); programTests();
    if (argc > 2 && std::string(argv[1]) == "demos") demos(argv[2]);
    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
