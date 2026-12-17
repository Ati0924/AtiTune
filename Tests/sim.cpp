// Mixing-chain compatibility simulator for AtiTune.
// Models typical mix plugins (EQ, comp, de-esser, saturation, gate, reverb, delay, doubler, widener)
// placed before / after the corrector and checks pitch accuracy, level ripple, clicks, latency, host behaviour.
#include "../Source/PitchCore.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <xmmintrin.h>

using namespace atitune;

// ---------------------------------------------------------------- allocation counter (real-time safety)
static std::atomic<long> gAllocs { 0 };
static std::atomic<bool> gCount { false };
void* operator new (size_t n)
{
    if (gCount.load()) ++gAllocs;
    void* p = std::malloc (n ? n : 1);
    if (! p) throw std::bad_alloc();
    return p;
}
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, size_t) noexcept { std::free (p); }

static const double SR = 44100.0;

// ---------------------------------------------------------------- plugin models
struct Rbj
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] = {}, z2[2] = {};
    void set (int type, double f, double Q, double dB = 0)
    {
        const double A = std::pow (10.0, dB / 40), w = 2 * kPi * f / SR, cw = std::cos (w), sw = std::sin (w), al = sw / (2 * Q);
        double a0 = 1;
        if (type == 0) { b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = b0; a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al; }                       // HPF
        if (type == 1) { b0 = 1 + al * A; b1 = -2 * cw; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * cw; a2 = 1 - al / A; }          // peak
        if (type == 2) { const double s = 2 * std::sqrt (A) * al;                                                                    // high shelf
            b0 = A * ((A + 1) + (A - 1) * cw + s); b1 = -2 * A * ((A - 1) + (A + 1) * cw); b2 = A * ((A + 1) + (A - 1) * cw - s);
            a0 = (A + 1) - (A - 1) * cw + s; a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - s; }
        b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
    }
    float tick (int c, float x)
    {
        const double y = b0 * x + z1[c];
        z1[c] = b1 * x - a1 * y + z2[c];
        z2[c] = b2 * x - a2 * y;
        return (float) y;
    }
};

using Fx = std::function<void (float*, float*, int)>;

static Fx makeEq()
{
    auto hp = std::make_shared<Rbj>(), pk = std::make_shared<Rbj>(), pk2 = std::make_shared<Rbj>(), sh = std::make_shared<Rbj>();
    hp->set (0, 90, 0.707); pk->set (1, 350, 1.0, -3); pk2->set (1, 3000, 0.9, 4); sh->set (2, 10000, 0.7, 4);
    return [=] (float* L, float* R, int n) { for (int i = 0; i < n; ++i) for (int c = 0; c < 2; ++c) { float& s = c ? R[i] : L[i]; s = sh->tick (c, pk2->tick (c, pk->tick (c, hp->tick (c, s)))); } };
}
static Fx makeComp (double thr, double ratio, double att, double rel, double makeup)
{
    auto gr = std::make_shared<double> (0);
    const double ca = std::exp (-1 / (att * SR)), cr = std::exp (-1 / (rel * SR));
    return [=] (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const double det = std::max (std::fabs (L[i]), std::fabs (R[i]));
            const double lv = 20 * std::log10 (det + 1e-9), over = lv - thr, target = over > 0 ? over * (1 - 1 / ratio) : 0;
            *gr = target > *gr ? ca * *gr + (1 - ca) * target : cr * *gr + (1 - cr) * target;
            const float g = (float) std::pow (10.0, (-*gr + makeup) / 20);
            L[i] *= g; R[i] *= g;
        }
    };
}
static Fx makeSat (double drive)
{
    return [=] (float* L, float* R, int n) { for (int i = 0; i < n; ++i) { L[i] = (float) (std::tanh (drive * L[i]) / std::tanh (drive)); R[i] = (float) (std::tanh (drive * R[i]) / std::tanh (drive)); } };
}
static Fx makeGate (double thrDb)
{
    auto env = std::make_shared<double> (0), g = std::make_shared<double> (0);
    const double thr = std::pow (10.0, thrDb / 20);
    return [=] (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const double a = std::max (std::fabs (L[i]), std::fabs (R[i]));
            *env = std::max (a, *env * 0.9995);
            const double t = *env > thr ? 1.0 : 0.0;
            *g += (t - *g) * (t > *g ? 0.01 : 0.0008);
            L[i] *= (float) *g; R[i] *= (float) *g;
        }
    };
}
static Fx makeDeEss()
{
    auto hp = std::make_shared<Rbj>(); hp->set (0, 5500, 0.707);
    auto env = std::make_shared<double> (0);
    return [=] (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const float hl = hp->tick (0, L[i]), hr = hp->tick (1, R[i]);
            const double a = std::max (std::fabs (hl), std::fabs (hr));
            *env = a > *env ? 0.7 * *env + 0.3 * a : 0.9985 * *env + 0.0015 * a;
            const double thr = 0.02, g = *env > thr ? thr / *env : 1.0;
            L[i] -= (float) ((1 - g) * hl); R[i] -= (float) ((1 - g) * hr);
        }
    };
}
struct Comb { std::vector<float> b; size_t p = 0; float s = 0; };
static Fx makeReverb (float wet)
{
    struct S { std::vector<Comb> c[2]; std::vector<Comb> ap[2]; };
    auto st = std::make_shared<S>();
    const int cd[8] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 }, ad[4] = { 556, 441, 341, 225 };
    for (int ch = 0; ch < 2; ++ch)
    {
        for (int d : cd) { Comb c; c.b.assign ((size_t) ((d + ch * 23) * SR / 44100), 0.f); st->c[ch].push_back (c); }
        for (int d : ad) { Comb c; c.b.assign ((size_t) ((d + ch * 23) * SR / 44100), 0.f); st->ap[ch].push_back (c); }
    }
    return [=] (float* L, float* R, int n)
    {
        float* io[2] = { L, R };
        for (int i = 0; i < n; ++i)
            for (int ch = 0; ch < 2; ++ch)
            {
                const float in = io[ch][i] * 0.03f;
                float acc = 0;
                for (auto& c : st->c[ch]) { const float o = c.b[c.p]; c.s = o * 0.8f + c.s * 0.2f; c.b[c.p] = in + c.s * 0.86f; if (++c.p >= c.b.size()) c.p = 0; acc += o; }
                for (auto& a : st->ap[ch]) { const float o = a.b[a.p]; const float y = -acc + o; a.b[a.p] = acc + o * 0.5f; if (++a.p >= a.b.size()) a.p = 0; acc = y; }
                io[ch][i] = io[ch][i] * (1 - wet) + acc * wet * 8.f;
            }
    };
}
static Fx makeDelay (float wet)
{
    struct S { std::vector<float> b[2]; size_t p = 0; };
    auto st = std::make_shared<S>();
    const size_t D = (size_t) (0.3 * SR);
    st->b[0].assign (D, 0.f); st->b[1].assign (D, 0.f);
    return [=] (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const float dl = st->b[0][st->p], dr = st->b[1][st->p];
            st->b[0][st->p] = L[i] + dr * 0.45f; st->b[1][st->p] = R[i] + dl * 0.45f;
            if (++st->p >= D) st->p = 0;
            L[i] += dl * wet; R[i] += dr * wet;
        }
    };
}
static Fx makeDoubler()
{
    struct S { std::vector<float> b[2]; size_t p = 0; double ph = 0; };
    auto st = std::make_shared<S>();
    st->b[0].assign (4096, 0.f); st->b[1].assign (4096, 0.f);
    return [=] (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            st->b[0][st->p] = L[i]; st->b[1][st->p] = R[i];
            st->ph += 2 * kPi * 0.6 / SR;
            float o[2];
            for (int c = 0; c < 2; ++c)
            {
                const double d = (0.018 + 0.006 * std::sin (st->ph + c * 2.0)) * SR;
                const double rp = (double) st->p - d + 4096;
                const size_t i0 = (size_t) rp % 4096, i1 = (i0 + 1) % 4096;
                const float fr = (float) (rp - std::floor (rp));
                o[c] = st->b[c][i0] * (1 - fr) + st->b[c][i1] * fr;
            }
            st->p = (st->p + 1) % 4096;
            L[i] = 0.55f * L[i] + 0.45f * o[0]; R[i] = 0.55f * R[i] + 0.45f * o[1];
        }
    };
}
static Fx makeHaas (double ms)
{
    struct S { std::vector<float> b; size_t p = 0; };
    auto st = std::make_shared<S>();
    st->b.assign ((size_t) (ms * 0.001 * SR) + 1, 0.f);
    return [=] (float*, float* R, int n) { for (int i = 0; i < n; ++i) { const float o = st->b[st->p]; st->b[st->p] = R[i]; if (++st->p >= st->b.size()) st->p = 0; R[i] = o; } };
}
static Fx makeNoise (double noiseDb, double humDb)
{
    auto rng = std::make_shared<std::mt19937> (7);
    auto lp = std::make_shared<double> (0), ph = std::make_shared<double> (0);
    return [=] (float* L, float* R, int n)
    {
        std::normal_distribution<double> nd (0, 1);
        const double na = std::pow (10.0, noiseDb / 20), ha = std::pow (10.0, humDb / 20);
        for (int i = 0; i < n; ++i)
        {
            *lp = 0.9 * *lp + 0.1 * nd (*rng);
            *ph += 2 * kPi * 50.0 / SR;
            const float v = (float) (na * *lp * 3 + ha * (std::sin (*ph) + 0.5 * std::sin (2 * *ph) + 0.3 * std::sin (3 * *ph)));
            L[i] += v; R[i] += v;
        }
    };
}
static Fx lambdaGain (double db, double clipAt = 0, double dc = 0)
{
    const float g = (float) std::pow (10.0, db / 20);
    return [=] (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            L[i] = L[i] * g + (float) dc; R[i] = R[i] * g + (float) dc;
            if (clipAt > 0) { L[i] = std::clamp (L[i], (float) -clipAt, (float) clipAt); R[i] = std::clamp (R[i], (float) -clipAt, (float) clipAt); }
        }
    };
}
static Fx invertR() { return [] (float*, float* R, int n) { for (int i = 0; i < n; ++i) R[i] = -R[i]; }; }
static Fx nanBurst (int atSample)
{
    auto pos = std::make_shared<int> (0);
    return [=] (float* L, float*, int n)
    {
        for (int i = 0; i < n; ++i, ++*pos)
            if (*pos >= atSample && *pos < atSample + 10) L[i] = std::nanf ("");
    };
}

// ---------------------------------------------------------------- test voice
struct Voice
{
    std::vector<float> x, truth;
};
static Voice makeVoice()
{
    struct N { double midi, off, vib, dur; };
    const std::vector<N> notes = { { 60, +35, 0, 0.7 }, { 64, -30, 0, 0.7 }, { 67, +20, 40, 1.0 }, { 69, -45, 0, 0.7 }, { 72, +10, 35, 1.0 },
                                   { 55, -25, 0, 0.8 }, { 62, +40, 0, 0.7 }, { 65, +30, 0, 0.7 }, { 71, -35, 30, 0.9 }, { 59, +15, 0, 0.6 }, { 74, +28, 0, 0.7 } };
    Voice v;
    std::mt19937 rng (1);
    std::normal_distribution<float> nd (0.f, 1.f);
    double phase = 0, vph = 0;
    float prev = 0;
    for (auto& n : notes)
    {
        const int len = (int) (n.dur * SR);
        for (int i = 0; i < len; ++i)
        {
            const double t = i / SR, env = std::min (1.0, t / 0.03) * std::min (1.0, (n.dur - t) / 0.04);
            vph += 2 * kPi * 5.5 / SR;
            const double f = 440.0 * std::pow (2.0, (n.midi - 69.0 + (n.off + n.vib * std::sin (vph)) / 100.0) / 12.0);
            phase += 2 * kPi * f / SR;
            double s = 0;
            for (int k = 1; k <= 30; ++k)
            {
                const double fk = f * k;
                if (fk > 10000) break;
                s += (1.0 / k + 1.6 * std::exp (-std::pow ((fk - 700) / 250, 2)) + 0.9 * std::exp (-std::pow ((fk - 1200) / 300, 2))) * std::sin (k * phase);
            }
            v.x.push_back ((float) (0.12 * env * s) + 0.003f * nd (rng)); // breath
            v.truth.push_back ((float) n.midi);
        }
        const int gap = (int) (0.14 * SR); // sibilant-like burst
        for (int i = 0; i < gap; ++i)
        {
            const float w = nd (rng), hp = w - prev; prev = w;
            const float e = (float) std::sin (kPi * i / gap);
            v.x.push_back (0.04f * e * hp + 0.002f * nd (rng));
            v.truth.push_back (0.f);
        }
    }
    return v;
}

// ---------------------------------------------------------------- chain runner
struct Scenario
{
    std::string name;
    std::vector<Fx> pre, post;
    Params P;
    int block = 512;
    std::function<void (int blockIdx, Params&)> automate;
    bool ftz = true;
    float minHz = 70.f;
};

struct Result { std::vector<float> xin, y, yR, fin; double ms = 0; int latency = 0; };

static Result run (const Voice& v, Scenario& s, bool countAllocs = false)
{
    _mm_setcsr (s.ftz ? (_mm_getcsr() | 0x8040) : (_mm_getcsr() & ~0x8040u));
    PitchCorrector pc;
    pc.prepare (SR, 2, s.minHz);
    Result r;
    r.latency = pc.latencySamples();
    const size_t N = v.x.size() + (size_t) (SR * 1.5); // tail
    r.xin.resize (N); r.y.resize (N); r.yR.resize (N); r.fin.resize (N);
    std::vector<float> L (N, 0.f), R (N, 0.f);
    for (size_t i = 0; i < v.x.size(); ++i) L[i] = R[i] = v.x[i];
    Params P = s.P;
    pc.setParams (P);
    auto t0 = std::chrono::steady_clock::now();
    int bi = 0;
    for (size_t pos = 0; pos < N; pos += (size_t) s.block, ++bi)
    {
        const int n = (int) std::min<size_t> ((size_t) s.block, N - pos);
        float* l = L.data() + pos; float* rr = R.data() + pos;
        for (auto& f : s.pre) f (l, rr, n);
        std::memcpy (r.xin.data() + pos, l, sizeof (float) * (size_t) n);
        if (s.automate) { s.automate (bi, P); }
        pc.setParams (P);
        if (countAllocs && pos > SR) gCount = true;
        const float* in[2] = { l, rr }; float* out[2] = { l, rr };
        pc.process (in, out, n);
        gCount = false;
        std::memcpy (r.y.data() + pos, l, sizeof (float) * (size_t) n);
        std::memcpy (r.yR.data() + pos, rr, sizeof (float) * (size_t) n);
        for (auto& f : s.post) f (l, rr, n);
        std::memcpy (r.fin.data() + pos, l, sizeof (float) * (size_t) n);
    }
    r.ms = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() * 1000;
    return r;
}

static void dump (const std::string& f, const std::vector<float>& v) { FILE* fp = fopen (f.c_str(), "wb"); fwrite (v.data(), 4, v.size(), fp); fclose (fp); }

int main()
{
    const std::string dir = "/tmp/lt/simout/";
    system (("mkdir -p " + dir).c_str());
    Voice v = makeVoice();
    {
        std::vector<float> t = v.truth; t.resize (v.truth.size() + (size_t) (SR * 1.5), 0.f);
        dump (dir + "truth.f32", t);
    }

    Params base; base.retuneMs = 0; base.vibrato = 0; base.allowed = scaleNotes (Major, 0); // hard-tune: worst case for artefacts

    std::vector<Scenario> sc;
    auto add = [&] (const std::string& n, std::vector<Fx> pre, std::vector<Fx> post = {})
    { Scenario s; s.name = n; s.pre = pre; s.post = post; s.P = base; sc.push_back (s); };

    add ("s00_clean", {});
    add ("s01_eq_hpf_presence", { makeEq() });
    add ("s02_comp_heavy", { makeComp (-32, 8, 0.001, 0.06, 12) });
    add ("s03_saturation", { makeSat (6) });
    add ("s04_gate_deesser", { makeGate (-42), makeDeEss() });
    add ("s05_reverb_before", { makeReverb (0.35f) });
    add ("s06_delay_before", { makeDelay (0.4f) });
    add ("s07_doubler_before", { makeDoubler() });
    add ("s08_haas_widener", { makeHaas (12) });
    add ("s09_phase_inverted_R", { invertR() });
    add ("s10_noise_and_hum", { makeNoise (-44, -38) });
    add ("s11_very_quiet", { lambdaGain (-34) });
    add ("s12_hot_clipped", { lambdaGain (+14, 0.9) });
    add ("s13_dc_offset", { lambdaGain (0, 0, 0.1) });
    add ("s14_full_vocal_chain", { makeEq(), makeComp (-24, 4, 0.005, 0.08, 6), makeDeEss(), makeSat (2) }, { makeComp (-20, 3, 0.01, 0.1, 3), makeReverb (0.2f), makeDelay (0.2f) });
    add ("s15_nan_burst", { nanBurst ((int) (3.0 * SR)) });
    add ("s16_post_chain_only", {}, { makeComp (-30, 6, 0.002, 0.05, 10), makeSat (4), makeReverb (0.3f) });

    // automation stress: key change + transpose jump + retune sweep mid-note
    {
        Scenario s; s.name = "s17_automation_jumps"; s.P = base;
        s.automate = [] (int bi, Params& P)
        {
            const double t = bi * 512 / SR;
            if (t > 2.2) P.transpose = 12;           // octave jump
            if (t > 3.1) P.transpose = 0;
            if (t > 4.0) P.allowed = scaleNotes (Minor, 9);
            if (t > 5.0) P.retuneMs = 80;
            if (t > 6.0) P.humanize = 1;
            if (t > 7.0) { P.flex = 1; P.vibrato = 1.5f; }
        };
        sc.push_back (s);
    }
    {
        Scenario s; s.name = "s18_tiny_blocks_32"; s.P = base; s.block = 32; sc.push_back (s);
    }
    {
        Scenario s; s.name = "s19_denormals_no_ftz"; s.P = base; s.ftz = false; sc.push_back (s);
    }
    {
        Scenario s; s.name = "s20_high_range_160"; s.P = base; s.minHz = 160.f; sc.push_back (s);
    }

    printf ("%-26s %9s %7s %6s\n", "scenario", "render ms", "lat", "allocs");
    for (auto& s : sc)
    {
        gAllocs = 0;
        Result r = run (v, s, true);
        printf ("%-26s %9.1f %7d %6ld\n", s.name.c_str(), r.ms, r.latency, gAllocs.load());
        dump (dir + s.name + "_x.f32", r.xin);
        dump (dir + s.name + "_y.f32", r.y);
        dump (dir + s.name + "_yR.f32", r.yR);
        dump (dir + s.name + "_f.f32", r.fin);
    }

    // ---- host behaviour tests
    printf ("\n== block-size independence (max abs diff vs block 512)\n");
    {
        Scenario ref; ref.name = "ref"; ref.P = base; ref.pre = { makeEq() };
        Result r0 = run (v, ref);
        for (int b : { 1, 3, 64, 100, 1000, 4096 })
        {
            Scenario s; s.name = "b"; s.P = base; s.block = b; s.pre = { makeEq() };
            Result r1 = run (v, s);
            double md = 0; for (size_t i = 0; i < r0.y.size(); ++i) md = std::max (md, (double) std::fabs (r0.y[i] - r1.y[i]));
            printf ("  block %5d : %.3g\n", b, md);
        }
    }

    printf ("\n== silence after signal: CPU with/without flush-to-zero\n");
    for (bool ftz : { true, false })
    {
        Scenario s; s.name = "sil"; s.P = base; s.ftz = ftz;
        Voice sv; sv.x.assign ((size_t) (SR * 1.0), 0.f);
        for (size_t i = 0; i < (size_t) (0.5 * SR); ++i) sv.x[i] = v.x[i + (size_t) (0.1 * SR)];
        sv.x.resize ((size_t) (SR * 12), 0.f);
        sv.truth.assign (sv.x.size(), 0.f);
        Result r = run (sv, s);
        printf ("  ftz=%d : %.1f ms for %.1f s  (%.2f%% of one core)\n", (int) ftz, r.ms, r.y.size() / SR, 100.0 * r.ms / 1000 / (r.y.size() / SR));
        double mx = 0; for (size_t i = (size_t) (4 * SR); i < r.y.size(); ++i) mx = std::max (mx, (double) std::fabs (r.y[i]));
        printf ("         residual output after 4 s of silence: %.3g\n", mx);
    }

    printf ("\n== sample-rate / re-prepare sequence\n");
    {
        PitchCorrector pc;
        std::vector<float> a (4096, 0.1f), b (4096);
        for (double sr : { 44100.0, 48000.0, 96000.0, 22050.0, 192000.0, 44100.0 })
        {
            pc.prepare (sr, 2, 70.f);
            pc.setParams (base);
            const float* in[2] = { a.data(), a.data() }; float* out[2] = { b.data(), b.data() };
            for (int k = 0; k < 40; ++k) pc.process (in, out, 4096);
            printf ("  prepare(%.0f) ok, latency %d\n", sr, pc.latencySamples());
        }
    }
    return 0;
}
