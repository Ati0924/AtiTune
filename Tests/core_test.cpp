// Offline test: renders a synthetic "sung" phrase through the corrector and writes raw float32 files.
// usage: core_test <out_prefix> <retuneMs> <vibrato> <humanize> <flex>
#include "../Source/PitchCore.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>

using namespace atitune;

int main (int argc, char** argv)
{
    const char* prefix = argc > 1 ? argv[1] : "out";
    Params p;
    p.retuneMs = argc > 2 ? (float) atof (argv[2]) : 0.f;
    p.vibrato = argc > 3 ? (float) atof (argv[3]) : 0.f;
    p.humanize = argc > 4 ? (float) atof (argv[4]) : 0.f;
    p.flex = argc > 5 ? (float) atof (argv[5]) : 0.f;
    p.allowed = scaleNotes (Major, 0); // C major

    const double sr = argc > 6 ? atof (argv[6]) : 44100.0;
    // notes: midi, cents off, vibrato depth (cents), duration s
    struct N { double midi, off, vib, dur; };
    const std::vector<N> notes = { { 60, +35, 0, 0.7 }, { 64, -30, 0, 0.7 }, { 67, +20, 40, 1.0 },
                                   { 69, -45, 0, 0.7 }, { 72, +10, 35, 1.0 }, { 55, -25, 0, 0.8 },
                                   { 62, +40, 0, 0.7 } };
    std::vector<float> x;
    std::vector<float> truth; // expected corrected midi (C major target) or 0 for silence
    std::mt19937 rng (1);
    std::normal_distribution<float> nd (0.f, 1.f);
    double phase = 0, vph = 0;
    for (auto& n : notes)
    {
        const int len = (int) (n.dur * sr);
        for (int i = 0; i < len; ++i)
        {
            const double t = i / sr;
            const double env = std::min (1.0, t / 0.03) * std::min (1.0, (n.dur - t) / 0.04);
            vph += 2 * kPi * 5.5 / sr;
            const double cents = n.off + n.vib * std::sin (vph);
            const double f = 440.0 * std::pow (2.0, (n.midi - 69.0 + cents / 100.0) / 12.0);
            phase += 2 * kPi * f / sr;
            double s = 0;
            for (int k = 1; k <= 25; ++k)
            {
                const double fk = f * k;
                if (fk > 9000) break;
                // crude formant bumps (700Hz, 1200Hz)
                const double g = 1.0 / k + 1.6 * std::exp (-std::pow ((fk - 700) / 250, 2)) + 0.9 * std::exp (-std::pow ((fk - 1200) / 300, 2));
                s += g * std::sin (k * phase);
            }
            x.push_back ((float) (0.12 * env * s) + 0.0004f * nd (rng));
            truth.push_back ((float) n.midi);
        }
        const int gap = (int) (0.12 * sr); // consonant-like gap (noise)
        for (int i = 0; i < gap; ++i) { x.push_back (0.01f * nd (rng)); truth.push_back (0.f); }
    }

    PitchCorrector pc;
    pc.prepare (sr, 1, 70.f);
    pc.setParams (p);
    std::vector<float> y (x.size());
    const float* in[1] = { x.data() };
    float* out[1] = { y.data() };

    auto t0 = std::chrono::steady_clock::now();
    const int blk = 512;
    for (size_t pos = 0; pos < x.size(); pos += blk)
    {
        const int n = (int) std::min<size_t> (blk, x.size() - pos);
        const float* ib[1] = { in[0] + pos };
        float* ob[1] = { out[0] + pos };
        pc.process (ib, ob, n);
    }
    auto t1 = std::chrono::steady_clock::now();
    const double secs = std::chrono::duration<double> (t1 - t0).count();
    printf ("rendered %.2f s audio in %.1f ms  -> %.2f %% of one core, latency %d samples (%.1f ms)\n", x.size() / sr, secs * 1000,
            100.0 * secs / (x.size() / sr), pc.latencySamples(), 1000.0 * pc.latencySamples() / sr);

    auto dump = [&] (const std::string& name, const std::vector<float>& v)
    {
        FILE* f = fopen (name.c_str(), "wb");
        fwrite (v.data(), sizeof (float), v.size(), f);
        fclose (f);
    };
    dump (std::string (prefix) + "_in.f32", x);
    dump (std::string (prefix) + "_out.f32", y);
    dump (std::string (prefix) + "_truth.f32", truth);
    printf ("latency %d\n", pc.latencySamples());
    return 0;
}
