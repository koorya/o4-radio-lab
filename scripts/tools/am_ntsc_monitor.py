#!/usr/bin/env python3
"""am_ntsc_monitor.py — анализ захвата HackRF на предмет АМ-NTSC (несущая + видеосигнал).

Вход: сырой файл HackRF (int8 I/Q, чередование) либо complex float32 (.cf32/.cfile).
Ищет несущую (пик в спектре), переносит её в 0, считает:
  * синфазную видео-компоненту Re(z) (для VSB/АМ с несущей) и огибающую |z|;
  * спектры обоих: пик на строке 15,734 кГц и гармоники, поле 59,94 Гц;
  * вердикт: AM-NTSC / только несущая / сигнала нет;
  * по желанию (--pgm) — картинку из огибающей, привязанную к строке.

LO HackRF лучше ставить на 2–3 МГц в стороне от канала: DC-спур HackRF (~±50 кГц)
не мешает поиску несущей.

Пример:
  hackrf_transfer -r cap.iq -f 5798000000 -s 20000000 -n 40000000 -a 1 -l 24 -g 22
  python3 am_ntsc_monitor.py cap.iq --fs 20e6 --pgm cap.pgm
Самопроверка на синтетике (ntsc_iq.py): python3 am_ntsc_monitor.py --selftest
"""

import argparse
import sys
from pathlib import Path

import numpy as np
from scipy import signal as S

LINE_HZ = 15734.264
FIELD_HZ = 59.94
DC_GUARD_HZ = 60_000.0


def load_iq(path: Path, fmt: str, max_samples: int | None) -> np.ndarray:
    if fmt == "auto":
        fmt = "cf32" if path.suffix.lower() in (".cf32", ".cfile") else "int8"
    if fmt == "int8":
        raw = np.memmap(path, dtype=np.int8, mode="r")
        raw = raw[: len(raw) // 2 * 2]
        if max_samples:
            raw = raw[: max_samples * 2]
        z = raw[0::2].astype(np.float32) + 1j * raw[1::2].astype(np.float32)
    elif fmt == "cf32":
        raw = np.memmap(path, dtype=np.float32, mode="r")
        raw = raw[: len(raw) // 2 * 2]
        if max_samples:
            raw = raw[: max_samples * 2]
        z = raw[0::2] + 1j * raw[1::2]
    else:
        raise SystemExit(f"unknown format {fmt}")
    return np.asarray(z, dtype=np.complex64)


def psd_welch(x: np.ndarray, fs: float, nperseg: int) -> tuple[np.ndarray, np.ndarray]:
    f, p = S.welch(x, fs=fs, nperseg=min(nperseg, len(x)),
                   return_onesided=not np.iscomplexobj(x), window="hann")
    return f, p


def find_carrier(z: np.ndarray, fs: float) -> tuple[float, float, list[tuple[float, float]]]:
    """Вернуть (f_offset_Hz, пик/медиана_дБ, топ-пики). Игнорирует DC-область HackRF."""
    nperseg = min(len(z), 1 << 16)
    f, p = psd_welch(z, fs, nperseg)
    f = np.fft.fftshift(f)
    p = np.fft.fftshift(p)
    mask = np.abs(f) >= DC_GUARD_HZ
    if not mask.any():
        return 0.0, 0.0, []
    # локальные максимумы
    idx = np.where(mask & (p > np.concatenate(([0], p[:-1]))) & (p > np.concatenate((p[1:], [0]))))[0]
    if len(idx) == 0:
        return float(f[np.argmax(np.where(mask, p, 0))]), 0.0, []
    med = np.median(p[mask])
    order = idx[np.argsort(p[idx])[::-1]][:5]
    peaks = [(float(f[i]), float(10 * np.log10(p[i] / med))) for i in order]
    f0, snr = peaks[0]
    return f0, snr, peaks


def mix_down(z: np.ndarray, fs: float, f_hz: float) -> np.ndarray:
    n = np.arange(len(z), dtype=np.float64)
    return (z * np.exp(-2j * np.pi * (f_hz / fs) * n)).astype(np.complex64)


def lowpass(z: np.ndarray, fs: float, cutoff_hz: float) -> np.ndarray:
    if cutoff_hz >= fs / 2 * 0.98:
        return z
    h = S.firwin(129, cutoff_hz, fs=fs).astype(np.float32)
    return (S.oaconvolve(z.real, h, "same") + 1j * S.oaconvolve(z.imag, h, "same")).astype(np.complex64)


def line_metric(x: np.ndarray, fs: float) -> dict:
    """Пик на строке 15,734 кГц, гармоники и поле в спектре baseband-сигнала x."""
    x = x - np.mean(x)
    nperseg = int(min(len(x), max(1 << 16, fs * 0.25)))
    f, p = psd_welch(x.astype(np.float32), fs, nperseg)
    sel = (f > 2_000) & (f < 200_000)
    if not sel.any():
        return {"ok": False}
    med = np.median(p[sel]) + 1e-30

    def peak_in(lo: float, hi: float) -> tuple[float, float]:
        m = (f >= lo) & (f <= hi)
        if not m.any():
            return 0.0, 0.0
        i = np.argmax(p[m])
        return float(f[m][i]), float(10 * np.log10(p[m][i] / med))

    f1, s1 = peak_in(LINE_HZ * 0.97, LINE_HZ * 1.03)
    f2, s2 = peak_in(2 * LINE_HZ * 0.97, 2 * LINE_HZ * 1.03)
    f3, s3 = peak_in(3 * LINE_HZ * 0.97, 3 * LINE_HZ * 1.03)
    ff, sf = peak_in(FIELD_HZ * 0.9, FIELD_HZ * 1.1)
    return {"ok": True, "line_hz": f1, "line_snr_db": s1, "line2_snr_db": s2,
            "line3_snr_db": s3, "field_hz": ff, "field_snr_db": sf}


def analyze(z: np.ndarray, fs: float) -> dict:
    info: dict = {"n": len(z), "fs": fs, "rms": float(np.sqrt(np.mean(np.abs(z) ** 2)))}
    if info["rms"] == 0:
        info["verdict"] = "NO SIGNAL"
        return info
    f_c, snr_c, peaks = find_carrier(z, fs)
    info["carrier_offset_hz"] = f_c
    info["carrier_snr_db"] = snr_c
    info["peaks"] = peaks
    zc = lowpass(mix_down(z, fs, f_c), fs, 6.5e6)
    re = zc.real
    env = np.abs(zc)
    info["coherent"] = line_metric(re, fs)
    info["envelope"] = line_metric(env, fs)
    c, e = info["coherent"], info["envelope"]
    best = max(c.get("line_snr_db", 0), e.get("line_snr_db", 0))
    info["best_line_snr_db"] = best
    info["best_source"] = "coherent" if c.get("line_snr_db", 0) >= e.get("line_snr_db", 0) else "envelope"
    env_flat = float(np.std(env) / (np.mean(env) + 1e-30))
    info["env_flatness"] = env_flat
    if best >= 10.0 and snr_c >= 8.0:
        info["verdict"] = "AM-NTSC"
    elif snr_c >= 12.0 and env_flat < 0.02 and best < 6.0:
        info["verdict"] = "CARRIER ONLY"
    elif snr_c >= 12.0:
        info["verdict"] = "CARRIER (no line structure)"
    else:
        info["verdict"] = "NO SIGNAL"
    info["z"] = zc
    return info


def write_pgm(info: dict, out: Path, width: int = 480, rows: int = 240) -> bool:
    """Грубая картинка: строки по найденной частоте строки, активная часть 9.4..61.5 мкс."""
    fs = info["fs"]
    src = info.get("best_source", "envelope")
    z = info["z"]
    v = z.real if src == "coherent" else np.abs(z)
    line_hz = info[src].get("line_hz") or LINE_HZ
    if not line_hz:
        line_hz = LINE_HZ
    per = fs / line_hz  # отсчётов на строку
    nlines = int(len(v) / per) - 2
    if nlines < 16:
        return False
    # профиль строки (fold) — ищем максимум (sync в нашей конвенции = максимум огибающей)
    nb = 256
    k = int(nlines * per)
    idx = ((np.arange(k) / per * nb) % nb).astype(int)
    prof = np.bincount(idx, weights=v[:k], minlength=nb) / np.maximum(np.bincount(idx, minlength=nb), 1)
    sync_bin = int(np.argmax(prof))
    # активная часть после sync: 9.4..61.5 мкс
    t0 = 9.4e-6 * fs
    t1 = 61.5e-6 * fs
    img = np.zeros((rows, width), dtype=np.uint8)
    for r in range(rows):
        line = r % min(rows, nlines)
        start = sync_bin / nb * per + line * per + t0
        xs = start + (t1 - t0) * np.linspace(0, 1, width)
        if xs[-1] >= len(v) - 1:
            break
        img[r] = np.clip(np.interp(xs, np.arange(len(v)), v) * 200 + 20, 0, 255).astype(np.uint8)
    out.write_bytes(f"P5\n{width} {rows}\n255\n".encode() + img.tobytes())
    return True


def selftest() -> int:
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import ntsc_iq  # noqa: E402

    rng = np.random.default_rng(1)
    fs_src, fs_rx = 15_360_000, 20_000_000
    m = ntsc_iq.modulate(ntsc_iq.composite_frame(fs_src), fs_src)
    m = m / np.max(np.abs(m))
    # к 20 МГц и +2.5 МГц от LO, + шум
    up = S.resample_poly(m, 125, 96).astype(np.complex64)
    t = np.arange(len(up)) / fs_rx
    up = up * np.exp(2j * np.pi * 2.5e6 * t)
    sig = up[: int(1.0 * fs_rx)]
    sig = sig + (rng.standard_normal(len(sig)) + 1j * rng.standard_normal(len(sig))).astype(np.complex64) * 0.05

    cases = {
        "AM-NTSC (VSB, +2.5 МГц)": sig,
        "чистая несущая +2.5 МГц": (np.exp(2j * np.pi * 2.5e6 * np.arange(int(fs_rx)) / fs_rx)).astype(np.complex64),
        "шум": (rng.standard_normal(int(fs_rx)) + 1j * rng.standard_normal(int(fs_rx))).astype(np.complex64) * 0.05,
    }
    ok = True
    for name, z in cases.items():
        res = analyze(z, fs_rx)
        print(f"[{name}] verdict={res['verdict']} carrier={res.get('carrier_offset_hz', 0)/1e6:+.3f} МГц "
              f"(snr {res.get('carrier_snr_db', 0):.1f} дБ) line={res.get('best_line_snr_db', 0):.1f} дБ "
              f"({res.get('best_source')}) flat={res.get('env_flatness', 0):.3f}")
        if name.startswith("AM-NTSC"):
            ok &= res["verdict"] == "AM-NTSC" and abs(res["carrier_offset_hz"] - 2.5e6) < 5e4
        elif name.startswith("чистая"):
            ok &= res["verdict"] in ("CARRIER ONLY", "CARRIER (no line structure)")
        else:
            ok &= res["verdict"] == "NO SIGNAL"
    ts = Path("/tmp/am_ntsc_selftest.pgm")
    res = analyze(sig, fs_rx)
    ok &= write_pgm(res, ts)
    print("pgm:", ts if ts.exists() else "FAIL", "selftest:", "OK" if ok else "FAIL")
    return 0 if ok else 1


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("file", nargs="?", type=Path)
    ap.add_argument("--fs", type=float, default=20e6, help="sample rate, Hz (default 20e6)")
    ap.add_argument("--format", choices=("auto", "int8", "cf32"), default="auto")
    ap.add_argument("--seconds", type=float, default=1.0, help="сколько секунд разбирать (default 1.0)")
    ap.add_argument("--pgm", type=Path, help="сохранить картинку PGM")
    ap.add_argument("--selftest", action="store_true")
    args = ap.parse_args()
    if args.selftest:
        return selftest()
    if not args.file:
        ap.error("нужен файл захвата или --selftest")
    z = load_iq(args.file, args.format, int(args.fs * args.seconds))
    res = analyze(z, args.fs)
    res.pop("z", None)
    print(f"файл: {args.file}  отсчётов {res['n']}  fs {res['fs']/1e6:g} Мвыб/с  rms {res['rms']:.1f}")
    print(f"вердикт: {res['verdict']}")
    print(f"несущая: {res.get('carrier_offset_hz', 0)/1e6:+.4f} МГц от LO, над медианой {res.get('carrier_snr_db', 0):.1f} дБ")
    for f, s in res.get("peaks", [])[:3]:
        print(f"  пик {f/1e6:+.4f} МГц  +{s:.1f} дБ")
    for src in ("coherent", "envelope"):
        m = res.get(src, {})
        if m.get("ok"):
            print(f"{src:9s}: строка {m['line_hz']:.1f} Гц +{m['line_snr_db']:.1f} дБ, "
                  f"2f +{m['line2_snr_db']:.1f}, 3f +{m['line3_snr_db']:.1f}; поле {m['field_hz']:.1f} Гц +{m['field_snr_db']:.1f}")
    if args.pgm:
        info = analyze(z, args.fs)
        print("pgm:", args.pgm if write_pgm(info, args.pgm) else "не записан (мало строк)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
