import sys
import numpy as np

SR = 44100
D = "/tmp/lt/simout/"
cmaj = {0, 2, 4, 5, 7, 9, 11}


def rd(n):
    return np.fromfile(D + n + ".f32", dtype=np.float32)


truth = rd("truth")


def f0(seg):
    seg = seg - seg.mean()
    n = len(seg)
    if np.sqrt(np.mean(seg ** 2)) < 1e-4:
        return None
    X = np.fft.rfft(seg, 2 * n)
    ac = np.fft.irfft(X * np.conj(X))[:n]
    ac /= ac[0] + 1e-12
    lo, hi = int(SR / 1000), int(SR / 65)
    k = lo + np.argmax(ac[lo:hi])
    if ac[k] < 0.45:
        return None
    a, b, c = ac[k - 1], ac[k], ac[k + 1]
    k = k + 0.5 * (a - c) / (a - 2 * b + c)
    return SR / k


def track(sig, shift):
    res = []
    for s in range(0, len(sig) - 2048, 441):
        f = f0(sig[s:s + 2048])
        res.append((s + 1024 - shift, 69 + 12 * np.log2(f / 440) if f else np.nan))
    return res


segs, cur = [], None
for i, t in enumerate(truth):
    if t != 0 and (cur is None or cur[0] != t or i - cur[2] > 1):
        cur = [t, i, i]
        segs.append(cur)
    elif t != 0:
        cur[2] = i


def tgt_of(t):
    return min([k for k in range(int(t) - 3, int(t) + 4) if k % 12 in cmaj], key=lambda k: abs(k - t))


def env_ripple(sig, a, b):
    w = int(0.005 * SR)
    seg = sig[a:b]
    e = np.array([np.sqrt(np.mean(seg[i:i + w] ** 2)) + 1e-9 for i in range(0, len(seg) - w, w)])
    return np.std(20 * np.log10(e))


def delay_est(x, y, a, b):
    xs, ys = x[a:b], y[a:b + 1500]
    best, bl = -1, 0
    for lag in range(0, 1500, 1):
        c = np.dot(xs, ys[lag:lag + len(xs)])
        if c > best:
            best, bl = c, lag
    return bl


names = sys.argv[1:]
print(f"{'scenario':26s} {'|err|c':>7s} {'jitter':>7s} {'missed':>6s} {'ripple':>7s}(in) {'click':>6s} {'dRMS dB':>7s} {'delay':>10s} {'NaN':>4s}")
for n in names:
    x, y, yR, f = rd(n + "_x"), rd(n + "_y"), rd(n + "_yR"), rd(n + "_f")
    lat = 280 if "160" in n else 634
    tout = track(y, lat)
    errs, jit, miss, nn = [], [], 0, 0
    for t, a, b in segs:
        tgt = tgt_of(t)
        lo, hi = a + int(0.25 * SR), b - int(0.08 * SR)
        vals = [m for (p, m) in tout if lo <= p <= hi and not np.isnan(m)]
        nn += 1
        if len(vals) < 3:
            miss += 1
            continue
        e = np.mean(vals) * 100 - tgt * 100
        errs.append(abs(e))
        jit.append(np.std(vals) * 100)
        if abs(e) > 15:
            miss += 1
    # ripple on steady note 1 (60, +35 cents)
    t, a, b = segs[0]
    a2, b2 = a + int(0.25 * SR) + lat, b - int(0.08 * SR) + lat
    rip_out = env_ripple(y, a2, b2)
    rip_in = env_ripple(x, a2 - lat, b2 - lat)
    # clicks: max sample jump vs input
    clk = np.max(np.abs(np.diff(y[:len(truth)]))) / (np.max(np.abs(np.diff(x[:len(truth)]))) + 1e-9)
    # level
    n0 = len(truth)
    drms = 20 * np.log10((np.sqrt(np.mean(y[lat:n0] ** 2)) + 1e-12) / (np.sqrt(np.mean(x[:n0 - lat] ** 2)) + 1e-12))
    # delay on note 2 (64, -30) steady
    t, a, b = segs[1]
    dl = delay_est(x, y, a + int(0.3 * SR), b - int(0.1 * SR))
    print(f"{n:26s} {np.mean(errs) if errs else float('nan'):7.1f} {np.mean(jit) if jit else float('nan'):7.1f} {miss:3d}/{nn:<2d} {rip_out:5.2f}({rip_in:4.2f}) {clk:6.2f} {drms:7.2f} {dl:6d}({lat}) {int(np.isnan(y).any() or np.isnan(f).any()):4d}")
    if "s09" in n:
        print("    phase-inverted: corr(L,R) of output =", np.corrcoef(y[:n0], yR[:n0])[0, 1])
