// AtiTune - lightweight auto pitch correction core (no JUCE dependency)
//
//  1) PitchDetector  : YIN on a decimated signal + full-rate refinement (cheap, ~cent accuracy)
//  2) Correction     : scale / per-note mask, Retune Speed, Humanize, Flex-Tune, Vibrato keep
//  3) PitchShifter   : pitch-synchronous two-head delay-line shifter (PSOLA-like, very light)
//
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace atitune
{
constexpr double kPi = 3.14159265358979323846;

//==============================================================================
// Scales (bit i set = semitone i above the root is part of the scale)
enum Scale { Chromatic = 0, Major, Minor, HarmonicMinor, MajorPent, MinorPent, Blues, Dorian, Mixolydian, NumScales };

inline const char* scaleName (int s)
{
    static const char* n[] = { "Chromatic", "Major", "Minor", "Harmonic Minor", "Major Pentatonic",
                               "Minor Pentatonic", "Blues", "Dorian", "Mixolydian" };
    return n[std::clamp (s, 0, (int) NumScales - 1)];
}

inline std::array<bool, 12> scaleNotes (int scale, int root)
{
    static const std::vector<std::vector<int>> t = {
        { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }, { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 8, 10 },
        { 0, 2, 3, 5, 7, 8, 11 },                 { 0, 2, 4, 7, 9 },        { 0, 3, 5, 7, 10 },
        { 0, 3, 5, 6, 7, 10 },                    { 0, 2, 3, 5, 7, 9, 10 }, { 0, 2, 4, 5, 7, 9, 10 } };
    std::array<bool, 12> r {};
    for (int i : t[(size_t) std::clamp (scale, 0, (int) NumScales - 1)])
        r[(size_t) ((i + root) % 12)] = true;
    return r;
}

//==============================================================================
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    void setLowpass (double fs, double fc, double Q)
    {
        const double w = 2.0 * kPi * fc / fs, cw = std::cos (w), alpha = std::sin (w) / (2.0 * Q);
        const double a0 = 1.0 + alpha;
        b0 = (1.0 - cw) * 0.5 / a0;
        b1 = (1.0 - cw) / a0;
        b2 = b0;
        a1 = -2.0 * cw / a0;
        a2 = (1.0 - alpha) / a0;
    }
    void reset() { z1 = z2 = 0; }
    inline float process (float x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float) y;
    }
};

//==============================================================================
class PitchDetector
{
public:
    void prepare (double sampleRate, float minHz, float maxHz)
    {
        sr = sampleRate;
        D = std::max (1, (int) std::lround (sr / 11025.0));
        sd = sr / D;
        tauMinD = std::max (2, (int) std::floor (sd / maxHz));
        tauMaxD = (int) std::ceil (sd / minHz) + 2;
        winD = tauMaxD + 96;
        hop = D * std::max (1, (int) std::lround (sr * 0.0025 / D));
        minF = minHz;
        maxF = maxHz;
        hpCoef = std::exp (-2.0 * kPi * 70.0 / sr);
        if (D > 1)
        {
            lp1.setLowpass (sr, 0.4 * sd, 0.5412);
            lp2.setLowpass (sr, 0.4 * sd, 1.3065);
        }
        full.assign (16384, 0.f);
        dec.assign (4096, 0.f);
        xd.assign ((size_t) (winD + tauMaxD + 4), 0.f);
        dcurve.assign ((size_t) tauMaxD + 4, 0.f);
        cmnd.assign ((size_t) tauMaxD + 4, 0.f);
        tmp.assign ((size_t) (1536 + tauMaxD * D + 4 * D + 16), 0.f);
        dfull.assign ((size_t) (2 * D + 16), 0.0); // pre-sized: no allocation on the audio thread
        reset();
    }

    void reset()
    {
        std::fill (full.begin(), full.end(), 0.f);
        std::fill (dec.begin(), dec.end(), 0.f);
        wf = wd = 0;
        hpX = hpY = 0;
        lp1.reset();
        lp2.reset();
    }

    int hopSize() const { return hop; }

    inline void push (float x)
    {
        const float hp = (float) (hpCoef * (hpY + x - hpX));
        hpX = x;
        hpY = hp;
        full[wf & 16383] = hp;
        ++wf;
        if (D > 1)
        {
            const float y = lp2.process (lp1.process (hp));
            if (wf % (uint64_t) D == 0) dec[(wd++) & 4095] = y;
        }
        else
            dec[(wd++) & 4095] = hp;
    }

    // returns true when a voiced pitch was found
    bool analyze (float& f0)
    {
        if (wf < 4096 || wd < (uint64_t) (winD + tauMaxD + 4)) return false;

        // level gate
        {
            double e = 0;
            for (int i = 0; i < 512; ++i)
            {
                const float v = full[(wf - 1 - (uint64_t) i) & 16383];
                e += (double) v * v;
            }
            if (std::sqrt (e / 512.0) < gate) return false;
        }

        // ---- coarse YIN on decimated signal
        const int total = winD + tauMaxD;
        for (int i = 0; i < total; ++i) xd[(size_t) i] = dec[(wd - (uint64_t) total + (uint64_t) i) & 4095];
        const float* r = xd.data() + tauMaxD;
        for (int tau = 1; tau <= tauMaxD; ++tau)
        {
            float s = 0;
            const float* a = r;
            const float* b = r - tau;
            for (int j = 0; j < winD; ++j)
            {
                const float df = a[j] - b[j];
                s += df * df;
            }
            dcurve[(size_t) tau] = s;
        }
        cmnd[0] = 1.f;
        float run = 0;
        for (int tau = 1; tau <= tauMaxD; ++tau)
        {
            run += dcurve[(size_t) tau];
            cmnd[(size_t) tau] = dcurve[(size_t) tau] * (float) tau / (run + 1e-12f);
        }

        int best = -1;
        const int last = tauMaxD - 1;
        for (int tau = tauMinD; tau <= last; ++tau)
            if (cmnd[(size_t) tau] < thr)
            {
                while (tau + 1 <= last && cmnd[(size_t) tau + 1] < cmnd[(size_t) tau]) ++tau;
                best = tau;
                break;
            }
        if (best < 0)
        {
            int am = tauMinD;
            for (int tau = tauMinD; tau <= last; ++tau)
                if (cmnd[(size_t) tau] < cmnd[(size_t) am]) am = tau;
            if (cmnd[(size_t) am] > 0.28f) return false;
            best = am;
        }
        const double tauC = best + parab (cmnd[(size_t) best - 1], cmnd[(size_t) best], cmnd[(size_t) best + 1]);

        // ---- refinement at full rate
        const double tau0 = tauC * D;
        const int Wf = std::clamp ((int) tau0, 384, 1536);
        const int t0 = (int) std::lround (tau0);
        const int tlo = std::max (4, t0 - D - 2), thi = t0 + D + 2;
        const int need = Wf + thi;
        if (wf < (uint64_t) need + 8 || (size_t) need >= tmp.size()) return false;
        for (int i = 0; i < need; ++i) tmp[(size_t) i] = full[(wf - (uint64_t) need + (uint64_t) i) & 16383];
        const float* rf = tmp.data() + thi;
        double bestD = 1e300, dm1 = 0, dp1 = 0;
        int bt = tlo;
        std::vector<double>& dd = dfull;
        dd.assign ((size_t) (thi - tlo + 1), 0.0);
        for (int t = tlo; t <= thi; ++t)
        {
            float s = 0;
            const float* b = rf - t;
            for (int j = 0; j < Wf; ++j)
            {
                const float df = rf[j] - b[j];
                s += df * df;
            }
            dd[(size_t) (t - tlo)] = s;
        }
        for (int t = tlo + 1; t < thi; ++t)
            if (dd[(size_t) (t - tlo)] < bestD)
            {
                bestD = dd[(size_t) (t - tlo)];
                bt = t;
            }
        dm1 = dd[(size_t) (bt - tlo - 1)];
        dp1 = dd[(size_t) (bt - tlo + 1)];
        const double tauF = bt + parab ((float) dm1, (float) bestD, (float) dp1);
        const double f = sr / tauF;
        if (f < minF * 0.8 || f > maxF * 1.2) return false;
        if (! std::isfinite (f)) return false;
        f0 = (float) f;
        return true;
    }

    float thr = 0.18f;
    float gate = 0.0015f;

private:
    static double parab (float a, float b, float c)
    {
        const double den = (double) a - 2.0 * b + c;
        if (std::fabs (den) < 1e-20) return 0.0;
        return std::clamp (0.5 * ((double) a - c) / den, -1.0, 1.0);
    }

    double sr = 44100, sd = 11025, hpCoef = 0.99, hpX = 0, hpY = 0;
    int D = 4, tauMinD = 11, tauMaxD = 170, winD = 266, hop = 112;
    float minF = 70, maxF = 1100;
    uint64_t wf = 0, wd = 0;
    Biquad lp1, lp2;
    std::vector<float> full, dec, xd, dcurve, cmnd, tmp;
    std::vector<double> dfull;
};

//==============================================================================
struct Params
{
    float retuneMs = 20.f;   // 0 = instant (hard tune)
    float humanize = 0.f;    // 0..1  slower retune on held notes
    float flex = 0.f;        // 0..1  tolerance around the target note
    float vibrato = 1.f;     // 0..2  1 = keep singer's vibrato
    float transpose = 0.f;   // semitones, added after correction
    float refA = 440.f;
    bool bypass = false;     // keeps the latency, glides back to unity
    float mix = 1.f;         // 0 = dry (latency compensated), 1 = corrected
    float gateDb = -56.f;    // input gate for pitch tracking
    std::array<bool, 12> allowed = { true, true, true, true, true, true, true, true, true, true, true, true };
};

class PitchCorrector
{
public:
    void prepare (double sampleRate, int channels, float minFreqHz = 70.f)
    {
        sr = sampleRate;
        nch = std::clamp (channels, 1, 2);
        minHz = minFreqHz;
        det.prepare (sr, minFreqHz * 0.9f, 1200.f);
        hop = det.hopSize();
        dt = hop / sr;
        D0 = (int) std::ceil (sr / minFreqHz) + 4;
        for (auto& b : buf) b.assign (16384, 0.f);
        cLen = std::max (4, (int) std::lround (0.18 / dt));
        cring.assign ((size_t) cLen, 0.f);
        holdFrames = (int) std::lround (0.05 / dt);
        ratioCoef = 1.0 - std::exp (-1.0 / (0.002 * sr));
        lCoef = 1.0 - std::exp (-1.0 / (0.03 * sr));
        eCoef = (float) (1.0 - std::exp (-1.0 / (0.15 * sr)));
        mixCoef = (float) (1.0 - std::exp (-1.0 / (0.005 * sr)));
        reset();
    }

    void reset()
    {
        det.reset();
        for (auto& b : buf) std::fill (b.begin(), b.end(), 0.f);
        w = 0;
        hopCount = 0;
        q = 0.5;
        Ls = Lt = std::min (2.0 * sr / 200.0, 2.0 * (D0 - 4));
        ratioS = ratioT = 1.0;
        c = 0;
        voicedState = false;
        unvoicedFrames = 1000;
        target = kNone;
        std::fill (cring.begin(), cring.end(), 0.f);
        cSum = 0;
        cIdx = 0;
        hold = 0;
        eM = eS = 0;
        useSide = false;
        mixS = 1.f;
        for (auto& g : gIn) g.store (-1.f, std::memory_order_relaxed);
        for (auto& g : gOut) g.store (-1.f, std::memory_order_relaxed);
    }

    int latencySamples() const { return D0; }
    void setParams (const Params& p)
    {
        P = p;
        det.gate = std::pow (10.f, std::clamp (p.gateDb, -80.f, -20.f) / 20.f);
    }

    // in and out may alias
    void process (const float* const* in, float* const* out, int n)
    {
        const double twoPi = 2.0 * kPi;
        for (int i = 0; i < n; ++i)
        {
            // sanitise: hosts / upstream plugins can occasionally emit NaN, Inf or absurd values
            float xin[2] = { 0.f, 0.f };
            for (int ch = 0; ch < nch; ++ch)
            {
                float v = in[ch][i];
                if (! (v > -64.f && v < 64.f)) v = std::isnan (v) ? 0.f : (v > 0.f ? 64.f : -64.f);
                xin[ch] = v;
            }
            // detection signal: mid, or side if the channels are (partly) out of phase (e.g. widener, polarity flip)
            float mono = xin[0];
            if (nch > 1)
            {
                const float m = 0.5f * (xin[0] + xin[1]), sd = 0.5f * (xin[0] - xin[1]);
                eM += (m * m - eM) * eCoef;
                eS += (sd * sd - eS) * eCoef;
                if (useSide ? (eM > eS * 2.f) : (eS > eM * 2.f)) useSide = ! useSide;
                mono = useSide ? sd : m;
            }
            det.push (mono);
            const size_t wi = (size_t) (w & 16383);
            for (int ch = 0; ch < nch; ++ch) buf[ch][wi] = xin[ch];

            if (++hopCount >= hop)
            {
                hopCount = 0;
                control();
            }

            ratioS += (ratioT - ratioS) * ratioCoef;
            const double Lprev = Ls;
            Ls += (Lt - Ls) * lCoef;
            const double dL = Ls - Lprev;
            const double L = Ls;

            const double d1 = D0 + L * (q - 0.5);
            double q2 = q + 0.5;
            if (q2 >= 1.0) q2 -= 1.0;
            const double d2 = D0 + L * (q2 - 0.5);
            const float w1 = (float) (0.5 - 0.5 * std::cos (twoPi * q));
            const float w2 = 1.f - w1;

            mixS += (std::clamp (P.mix, 0.f, 1.f) - mixS) * mixCoef;
            for (int ch = 0; ch < nch; ++ch)
            {
                float y = w1 * readCubic (buf[ch], d1) + w2 * readCubic (buf[ch], d2);
                if (mixS < 0.9999f) // dry path is delayed by the plugin latency, so both paths stay aligned
                    y = buf[ch][(w - (uint64_t) D0) & 16383] * (1.f - mixS) + y * mixS;
                out[ch][i] = std::isfinite (y) ? y : 0.f;
            }

            double dd = 1.0 - ratioS;
            if (unvoicedFrames > holdFrames) dd += (0.5 - q) * L / (0.025 * sr); // re-centre latency while unvoiced
            q += (dd - dL * (q - 0.5)) / L;
            while (q >= 1.0) q -= 1.0;
            while (q < 0.0) q += 1.0;
            ++w;
        }
    }

    // --- diagnostics for the UI (thread safe)
    std::atomic<float> dbgDetected { -1.f }, dbgTarget { -1.f }, dbgCents { 0.f };

    // pitch graph history (one entry per analysis hop, midi note numbers, -1 = unvoiced)
    static constexpr int kGraph = 2048;
    double hopSeconds() const { return dt; }
    uint32_t graphWriteIndex() const { return gIdx.load (std::memory_order_relaxed); }
    float graphIn (uint32_t i) const { return gIn[i % kGraph].load (std::memory_order_relaxed); }
    float graphOut (uint32_t i) const { return gOut[i % kGraph].load (std::memory_order_relaxed); }

    // key learning: while enabled, the time spent on each pitch class is accumulated
    void setLearning (bool on) { learning.store (on, std::memory_order_relaxed); }
    bool isLearning() const { return learning.load (std::memory_order_relaxed); }
    void resetHistogram() { for (auto& h : pcHist) h.store (0.f, std::memory_order_relaxed); }
    float histogram (int pc) const { return pcHist[(size_t) pc].load (std::memory_order_relaxed); }

    // Krumhansl-Schmuckler key finding. returns correlation (-1..1); root = tonic pitch class, minor = mode
    static float detectKey (const float* hist12, int& root, bool& minor)
    {
        static const float maj[12] = { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f };
        static const float mnr[12] = { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f };
        float best = -2.f;
        root = 0;
        minor = false;
        double mh = 0;
        for (int i = 0; i < 12; ++i) mh += hist12[i];
        mh /= 12.0;
        for (int mode = 0; mode < 2; ++mode)
        {
            const float* prof = mode ? mnr : maj;
            double mp = 0;
            for (int i = 0; i < 12; ++i) mp += prof[i];
            mp /= 12.0;
            for (int r = 0; r < 12; ++r)
            {
                double num = 0, dh = 0, dp = 0;
                for (int i = 0; i < 12; ++i)
                {
                    const double a = hist12[(i + r) % 12] - mh, b = prof[i] - mp;
                    num += a * b; dh += a * a; dp += b * b;
                }
                const float corr = (float) (num / (std::sqrt (dh * dp) + 1e-12));
                if (corr > best) { best = corr; root = r; minor = mode == 1; }
            }
        }
        return best;
    }

private:
    static constexpr int kNone = -9999;

    inline float readCubic (const std::vector<float>& b, double d) const
    {
        const int di = (int) d;
        const float fr = (float) (d - di);
        const uint64_t base = w - (uint64_t) di;
        const float sm1 = b[(base - 2) & 16383];
        const float s0 = b[(base - 1) & 16383];
        const float s1 = b[base & 16383];
        const float s2 = b[(base + 1) & 16383];
        const float t = 1.f - fr;
        return s0 + 0.5f * t * (s1 - sm1 + t * (2.f * sm1 - 5.f * s0 + 4.f * s1 - s2 + t * (3.f * (s0 - s1) + s2 - sm1)));
    }

    static int nearestAllowed (const std::array<bool, 12>& al, float m)
    {
        const int c0 = (int) std::lround (m);
        int best = kNone;
        float bd = 1e9f;
        for (int k = c0 - 7; k <= c0 + 7; ++k)
        {
            if (! al[(size_t) (((k % 12) + 12) % 12)]) continue;
            const float d = std::fabs ((float) k - m);
            if (d < bd) { bd = d; best = k; }
        }
        return best;
    }

    void centerReset (float m)
    {
        std::fill (cring.begin(), cring.end(), m);
        cSum = (double) m * cLen;
        cIdx = 0;
    }

    void control()
    {
        float f0 = 0;
        float gi = -1.f, go = -1.f;
        const bool v = det.analyze (f0);
        if (v)
        {
            unvoicedFrames = 0;
            const float mRaw = 69.f + 12.f * std::log2 (f0 / P.refA);
            if (! voicedState)
            {
                voicedState = true;
                h[0] = h[1] = h[2] = mRaw;
                target = kNone;
                hold = 0;
                centerReset (mRaw);
            }
            h[2] = h[1];
            h[1] = h[0];
            h[0] = mRaw;
            const float m = std::max (std::min (h[0], h[1]), std::min (std::max (h[0], h[1]), h[2]));

            // ---- target note with hysteresis
            const int cand = nearestAllowed (P.allowed, m);
            bool changed = false;
            if (target == kNone || cand == kNone || ! P.allowed[(size_t) (((target % 12) + 12) % 12)])
            {
                changed = (cand != target);
                target = cand;
            }
            else if (cand != target && (std::fabs (m - (float) target) - std::fabs (m - (float) cand)) * 100.f > 30.f)
            {
                target = cand;
                changed = true;
            }
            if (changed)
            {
                hold = 0;
                centerReset (m);
            }
            hold += (float) dt;

            // ---- vibrato / centre tracking
            cSum += (double) m - cring[(size_t) cIdx];
            cring[(size_t) cIdx] = m;
            cIdx = (cIdx + 1) % cLen;
            const float center = (float) (cSum / cLen);
            const float vib = std::clamp (m - center, -1.5f, 1.5f); // semitones

            // ---- error to apply (cents)
            float e = 0.f;
            if (target != kNone)
            {
                const float dev = ((float) target - center) * 100.f;
                float wgt = 1.f;
                const float T = P.flex * 60.f;
                if (T > 0.f)
                {
                    const float x = std::clamp ((std::fabs (dev) - 0.5f * T) / (0.5f * T), 0.f, 1.f);
                    wgt = x * x * (3.f - 2.f * x);
                }
                e = dev * wgt;
            }
            e += (P.vibrato - 1.f) * vib * 100.f;
            e += P.transpose * 100.f;

            if (P.bypass) e = 0.f; // glide back to unity, latency is kept

            // ---- retune speed (+ humanize on sustained notes)
            float tau = P.retuneMs + P.humanize * 100.f * std::clamp (hold / 0.35f, 0.f, 1.f);
            if (P.bypass) tau = 15.f;
            const double alpha = tau <= 0.01f ? 1.0 : 1.0 - std::exp (-(dt * 1000.0) / tau);
            c += (float) (alpha * (e - c));
            c = std::clamp (c, -1200.f, 1200.f);

            const double T0 = sr / f0;
            Lt = std::clamp (2.0 * T0, 16.0, 2.0 * (D0 - 4));

            gi = m;
            go = m + c / 100.f;
            if (learning.load (std::memory_order_relaxed))
            {
                auto& hb = pcHist[(size_t) ((((int) std::lround (m)) % 12 + 12) % 12)];
                hb.store (hb.load (std::memory_order_relaxed) + (float) dt, std::memory_order_relaxed);
            }

            dbgDetected.store (m, std::memory_order_relaxed);
            dbgTarget.store (target == kNone ? -1.f : (float) target + P.transpose, std::memory_order_relaxed);
        }
        else
        {
            ++unvoicedFrames;
            if (unvoicedFrames > holdFrames)
            {
                voicedState = false;
                c *= (float) std::exp (-dt / 0.02);
                dbgDetected.store (-1.f, std::memory_order_relaxed);
                dbgTarget.store (-1.f, std::memory_order_relaxed);
            }
        }
        {
            const uint32_t gi0 = gIdx.load (std::memory_order_relaxed);
            gIn[gi0 % kGraph].store (gi, std::memory_order_relaxed);
            gOut[gi0 % kGraph].store (go, std::memory_order_relaxed);
            gIdx.store (gi0 + 1, std::memory_order_release);
        }
        if (! std::isfinite (c)) c = 0.f; // self-heal
        dbgCents.store (c, std::memory_order_relaxed);
        ratioT = std::pow (2.0, (double) c / 1200.0);
    }

    PitchDetector det;
    Params P;
    double sr = 44100, dt = 0.0025;
    int nch = 2, hop = 112, D0 = 640, cLen = 72, holdFrames = 20;
    float minHz = 70;
    std::array<std::vector<float>, 2> buf;
    uint64_t w = 0;
    int hopCount = 0;
    double q = 0.5, Ls = 400, Lt = 400, ratioS = 1, ratioT = 1, ratioCoef = 0.01, lCoef = 0.001;
    float c = 0, h[3] = { 0, 0, 0 }, hold = 0;
    bool voicedState = false;
    int unvoicedFrames = 1000, target = kNone, cIdx = 0;
    std::vector<float> cring;
    double cSum = 0;
    float eM = 0, eS = 0, eCoef = 0.0002f;
    bool useSide = false;
    float mixS = 1.f, mixCoef = 0.005f;
    std::array<std::atomic<float>, 12> pcHist {};
    std::array<std::atomic<float>, kGraph> gIn {}, gOut {};
    std::atomic<uint32_t> gIdx { 0 };
    std::atomic<bool> learning { false };
};

} // namespace atitune
