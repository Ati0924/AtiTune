// Tests for the new features: dry/wet mix alignment, gate, key detection (end-to-end through the corrector)
#include "../Source/PitchCore.h"
#include <cstdio>
#include <random>
using namespace atitune;
static const double SR = 44100;

static std::vector<float> sing (const std::vector<std::pair<int, double>>& melody, double centsOff = 0)
{
    std::vector<float> x; double ph = 0;
    for (auto& [midi, dur] : melody)
    {
        const int len = (int) (dur * SR);
        for (int i = 0; i < len; ++i)
        {
            const double t = i / SR, env = std::min (1.0, t / 0.03) * std::min (1.0, (dur - t) / 0.04);
            const double f = 440 * std::pow (2.0, (midi - 69 + centsOff / 100) / 12.0);
            ph += 2 * kPi * f / SR;
            x.push_back ((float) (0.15 * env * (std::sin (ph) + 0.5 * std::sin (2 * ph) + 0.3 * std::sin (3 * ph) + 0.15 * std::sin (4 * ph))));
        }
        for (int i = 0; i < (int) (0.08 * SR); ++i) x.push_back (0.f);
    }
    return x;
}

int main()
{
    int fails = 0;
    auto check = [&] (const char* what, bool ok) { printf ("  [%s] %s\n", ok ? "ok" : "FAIL", what); fails += ! ok; };

    // ---------------- mix
    {
        auto x = sing ({ { 60, 1.0 }, { 64, 1.0 } }, 35);
        PitchCorrector pc; pc.prepare (SR, 2, 70.f);
        Params P; P.retuneMs = 0; P.vibrato = 0; P.allowed = scaleNotes (Major, 0);
        const int D = pc.latencySamples();
        auto render = [&] (float mix)
        {
            pc.reset(); P.mix = mix; pc.setParams (P);
            std::vector<float> y (x.size());
            for (size_t pos = 0; pos < x.size(); pos += 256)
            {
                const int n = (int) std::min<size_t> (256, x.size() - pos);
                std::vector<float> l (x.begin() + (long) pos, x.begin() + (long) pos + n), r = l;
                const float* in[2] = { l.data(), r.data() }; float* out[2] = { l.data(), r.data() };
                pc.process (in, out, n);
                std::copy (l.begin(), l.end(), y.begin() + (long) pos);
            }
            return y;
        };
        auto y0 = render (0.f), y1 = render (1.f), yh = render (0.5f);
        double d0 = 0, dh = 0;
        for (size_t i = (size_t) D + 2000; i < x.size(); ++i)
        {
            d0 = std::max (d0, (double) std::fabs (y0[i] - x[i - (size_t) D]));
            dh = std::max (dh, (double) std::fabs (yh[i] - (0.5f * x[i - (size_t) D] + 0.5f * y1[i])));
        }
        printf ("mix: dry vs delayed input max diff %.3g, half-mix vs average of dry/wet max diff %.3g\n", d0, dh);
        check ("mix=0 is the input delayed by the reported latency", d0 < 1e-5);
        check ("mix=0.5 is the average of dry and wet", dh < 1e-4);
    }

    // ---------------- gate: quiet singing (-50 dB) is tracked with a low gate, ignored with a high gate
    {
        auto x = sing ({ { 60, 1.0 } }, 35);
        for (auto& v : x) v *= 0.01f; // ~ -50 dB peak
        auto run = [&] (float gateDb)
        {
            PitchCorrector pc; pc.prepare (SR, 1, 70.f);
            Params P; P.retuneMs = 0; P.vibrato = 0; P.gateDb = gateDb; P.allowed = scaleNotes (Major, 0); pc.setParams (P);
            int voiced = 0, frames = 0;
            std::vector<float> y (x.size());
            for (size_t pos = 0; pos < x.size(); pos += 256)
            {
                const int n = (int) std::min<size_t> (256, x.size() - pos);
                const float* in[1] = { x.data() + pos }; float* out[1] = { y.data() + pos };
                pc.process (in, out, n);
                if (pc.dbgDetected.load() > 0) ++voiced;
                ++frames;
            }
            return 100.0 * voiced / frames;
        };
        const double lo = run (-70.f), hi = run (-40.f);
        printf ("gate: tracked %.0f%% of blocks with gate -70 dB, %.0f%% with gate -40 dB\n", lo, hi);
        check ("low gate tracks quiet singing", lo > 60);
        check ("high gate ignores it", hi < 5);
    }

    // ---------------- key detection through the corrector (learning mode)
    auto detect = [&] (const std::vector<std::pair<int, double>>& mel, float cents, int& root, bool& minor)
    {
        auto x = sing (mel, cents);
        PitchCorrector pc; pc.prepare (SR, 1, 70.f);
        Params P; pc.setParams (P);
        pc.resetHistogram(); pc.setLearning (true);
        std::vector<float> y (x.size());
        for (size_t pos = 0; pos < x.size(); pos += 512)
        {
            const int n = (int) std::min<size_t> (512, x.size() - pos);
            const float* in[1] = { x.data() + pos }; float* out[1] = { y.data() + pos };
            pc.process (in, out, n);
        }
        float h[12]; float tot = 0;
        for (int i = 0; i < 12; ++i) { h[i] = pc.histogram (i); tot += h[i]; }
        const float corr = PitchCorrector::detectKey (h, root, minor);
        printf ("  heard %.1f s of voiced singing, key=%d %s (corr %.2f)\n", tot, root, minor ? "minor" : "major", corr);
    };
    const char* nm[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    (void) nm;
    {   // G major: "twinkle"-like line
        std::vector<std::pair<int, double>> m;
        for (int n : { 67, 67, 74, 74, 76, 76, 74, 72, 72, 71, 71, 69, 69, 67, 74, 74, 72, 72, 71, 71, 69, 74, 74, 72, 72, 71, 71, 69, 67, 67, 74, 74, 76, 76, 74, 72, 72, 71, 71, 69, 69, 67 }) m.push_back ({ n, 0.35 });
        int r; bool mi; detect (m, -30, r, mi);   // sung 30 cents flat on purpose
        check ("G major melody sung flat -> G major", r == 7 && ! mi);
    }
    {   // A minor line
        std::vector<std::pair<int, double>> m;
        for (int n : { 69, 72, 76, 76, 74, 72, 71, 71, 69, 72, 76, 81, 79, 77, 76, 74, 72, 71, 69, 69, 68, 69, 71, 72, 74, 76, 76, 69 }) m.push_back ({ n, 0.35 });
        int r; bool mi; detect (m, +25, r, mi);
        check ("A minor melody sung sharp -> A minor", r == 9 && mi);
    }
    printf (fails ? "\n%d FAILED\n" : "\nall feature tests passed\n", fails);
    return fails;
}
