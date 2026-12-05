"""Analisi dei render del test del motore BOUNCE: colpi, fase del low end, click, presenza del palleggio."""
import sys
import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, sosfilt

D = sys.argv[1] if len(sys.argv) > 1 else "/tmp/bounce"
SR = 48000
names = ["clean140", "dist_rumble", "rolling16", "nokick"]
delay_ms = {v: 45 for v in range(12)}; delay_ms[11] = 30; delay_ms[2] = 30
vnames = ["default", "driven soft", "lungo 0dB", "Hard", "Fold", "Metal (F)", "Band Pass", "High Pass", "Formant", "4x pitch-12", "4x Metal+7", "INFEED Clas"]

log = {}
for line in open(f"{D}/onsets.txt"):
    parts = line.split()
    log[(parts[0], parts[1], parts[2])] = parts[3:]

lp_sub = butter(8, 60, "low", fs=SR, output="sos")      # banda del sub
hp_hf = butter(8, 8000, "high", fs=SR, output="sos")    # alte, per i click

def db(x):
    return 20 * np.log10(max(x, 1e-12))

ok = True
for name in names:
    _, x = wavfile.read(f"{D}/{name}_input.wav")
    x = x[:, 0].astype(np.float64)
    for v in range(12):
        truth = [int(t) for t in log[(name, f"v{v}", "truth")]]
        found = [int(t) for t in log[(name, f"v{v}", "found")]]
        _, y = wavfile.read(f"{D}/{name}_v{v}_out.wav"); y = y[:, 0].astype(np.float64)
        _, w = wavfile.read(f"{D}/{name}_v{v}_solo.wav"); w = w[:, 0].astype(np.float64)

        # 1) colpi: ogni colpo vero deve avere un inizio trovato entro 3 ms, nessun colpo in più
        errs, missed = [], 0
        for t in truth:
            near = [f for f in found if abs(f - t) < 0.01 * SR]
            if near: errs.append(min(near, key=lambda f: abs(f - t)) - t)
            else: missed += 1
        extra = len(found) - (len(truth) - missed)
        errs_ms = np.array(errs) / SR * 1000 if errs else np.array([0.0])

        # 2) fase del low end: differenza nella banda < 60 Hz tra uscita e ingresso
        xs, ys = sosfilt(lp_sub, x), sosfilt(lp_sub, y)
        sub_ref = np.max(np.abs(xs)) if np.max(np.abs(xs)) > 0 else 1
        sub_diff = db(np.max(np.abs(ys - xs)) / sub_ref)
        corr = np.corrcoef(xs, ys)[0, 1]

        # 3) dry intatto: uscita - palleggio solo == ingresso
        dry_err = np.max(np.abs((y - w) - x))

        # 4) click: energia sopra 8 kHz nel palleggio rispetto al palleggio intero
        wl = np.sqrt(np.mean(w ** 2)) if np.any(w) else 0
        hf = np.sqrt(np.mean(sosfilt(hp_hf, w) ** 2)) if np.any(w) else 0
        hf_rel = db(hf / wl) if wl > 0 else -999

        # 5) il palleggio arriva dopo il delay giusto
        lat = []
        for t in found:
            seg = np.abs(w[t: t + int(0.4 * SR)])
            if seg.size and seg.max() > 0:
                lat.append(np.argmax(seg > seg.max() * 0.05) / SR * 1000)
        lat_txt = f"{np.median(lat):5.1f} ms" if lat else "  -  "

        bad = not np.all(np.isfinite(y)) or np.max(np.abs(w)) > 8
        flag = " NaN/ESPLODE!" if bad else ""
        if name != "nokick" and (missed or extra): flag += " COLPI!"
        if name == "nokick" and found: flag += " FALSI!"
        dev_db = 20 * np.log10(1 + 10 ** (sub_diff / 20))
        if dev_db > 0.5: flag += " FASE!"
        if dry_err > 1e-6: flag += " DRY!"
        if flag: ok = False
        print(f"{name:11s} {vnames[v]:11s}: colpi {len(found):2d}/{len(truth):2d} persi {missed} extra {extra} "
              f"err inizio {errs_ms.mean():+.2f} ms (max {np.abs(errs_ms).max():.2f}) | "
              f"sub diff {sub_diff:6.1f} dB (max {dev_db:.2f} dB) corr {corr:.5f} | dry err {dry_err:.1e} | "
              f"HF {hf_rel:6.1f} dB | arrivo {lat_txt} (delay {delay_ms[v]}){flag}")
# Metal: il risonatore deve stare in tonalità (F = 174.6 Hz e armoniche)
_, w = wavfile.read(f"{D}/clean140_v5_solo.wav"); w = w[:, 0].astype(np.float64)
t0 = int(48000 * 0.1) + int(48000 * 60 / 140) * 4 + int(0.06 * SR)          # coda del Metal di un colpo
seg = w[t0: t0 + int(0.25 * SR)] * np.hanning(int(0.25 * SR))
spec = np.abs(np.fft.rfft(seg, 1 << 20)); fr = np.fft.rfftfreq(1 << 20, 1 / SR)
band = (fr > 120) & (fr < 400)
peak = fr[band][np.argmax(spec[band])]
cents = 1200 * np.log2(peak / 174.61 / max(1, round(peak / 174.61)))
in_key = abs(cents) < 20
print(f"Metal: risonanza principale {peak:.1f} Hz ({cents:+.1f} cent da F/armonica) -> in tonalità:", "si" if in_key else "NO")
if not in_key: ok = False
print("TUTTO OK" if ok else "PROBLEMI")
