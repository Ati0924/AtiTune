import sys
import numpy as np

sr = int(sys.argv[3]) if len(sys.argv) > 3 else 44100
prefix = sys.argv[1]
lat = int(sys.argv[2])
x = np.fromfile(prefix + "_in.f32", dtype=np.float32)
y = np.fromfile(prefix + "_out.f32", dtype=np.float32)
truth = np.fromfile(prefix + "_truth.f32", dtype=np.float32)


def f0(seg):
    seg = seg - seg.mean()
    n = len(seg)
    if np.sqrt(np.mean(seg ** 2)) < 0.01:
        return None
    X = np.fft.rfft(seg, 2 * n)
    ac = np.fft.irfft(X * np.conj(X))[:n]
    ac /= ac[0] + 1e-12
    lo, hi = int(sr / 1000), int(sr / 65)
    k = lo + np.argmax(ac[lo:hi])
    if ac[k] < 0.5:
        return None
    a, b, c = ac[k - 1], ac[k], ac[k + 1]
    k = k + 0.5 * (a - c) / (a - 2 * b + c)
    return sr / k


def midi(f):
    return 69 + 12 * np.log2(f / 440.0)


def track(sig, shift=0):
    res = []
    win, hop = 2048, 441
    for s in range(0, len(sig) - win, hop):
        f = f0(sig[s:s + win])
        res.append((s + win // 2 - shift, midi(f) if f else np.nan))
    return res


cmaj = {0, 2, 4, 5, 7, 9, 11}
notes_in = [60, 64, 67, 69, 72, 55, 62]
tin = track(x)
tout = track(y, lat)  # compensate latency
# per note segments from truth
segs = []
cur = None
for i, t in enumerate(truth):
    if t != 0 and (cur is None or cur[0] != t):
        cur = [t, i, i]
        segs.append(cur)
    elif t != 0:
        cur[2] = i
    else:
        cur = None

print("note | in mean (cents vs C-maj target) | out mean | out std | in std")
for t, a, b in segs:
    # target in C major
    tgt = min([k for k in range(int(t) - 3, int(t) + 4) if k % 12 in cmaj], key=lambda k: abs(k - t))
    # skip first/last 0.25 s (attack / transitions)
    lo, hi = a + int(0.25 * sr), b - int(0.08 * sr)
    vin = [m for (p, m) in tin if lo <= p <= hi and not np.isnan(m)]
    vout = [m for (p, m) in tout if lo <= p <= hi and not np.isnan(m)]
    if not vout or not vin:
        print(int(t), "no data")
        continue
    print(f"{int(t):3d} target {tgt} | in {np.mean(vin) * 100 - tgt * 100:+7.1f} | out {np.mean(vout) * 100 - tgt * 100:+7.1f} | out std {np.std(vout) * 100:6.1f} | in std {np.std(vin) * 100:6.1f}")

# level check
print("RMS in/out:", np.sqrt(np.mean(x ** 2)), np.sqrt(np.mean(y ** 2)))
print("max |y|:", np.max(np.abs(y)), " nan:", np.isnan(y).any())
