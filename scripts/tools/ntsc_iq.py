#!/usr/bin/env python3
"""Generate synthetic NTSC-M I/Q (or simple test tones) in the formats used on the bench.

Patterns:
  ntsc  one loopable monochrome 8-bar frame (composite in IRE -> AM with vestigial sideband), full frame
  tone  complex exponential at --tone-hz (--samples long, default 4096)

Formats (--format):
  cf32    interleaved float32 I,Q (4 B per complex sample)
  iq16    interleaved int16 I,Q (4 B per complex sample)
  iq16x2  8-byte element: two int16 I/Q lanes (lane0 = sample, lane1 = --lane1 zero|same)
          -- the element size of the Sparrow2 TXDFE/RXDFE DMA pair
"""

import argparse
from pathlib import Path

import numpy as np
from scipy import fft

LINE_PERIOD = 1001 / 15_750_000
HALF_LINE = LINE_PERIOD / 2
HALF_LINES_PER_FIELD = 525
HORIZONTAL_SYNC = 4.7e-6
EQUALIZING_SYNC = 2.3e-6
ACTIVE_START = 9.4e-6
ACTIVE_END = LINE_PERIOD - 1.5e-6
BAR_LEVELS = np.linspace(7.5, 100.0, 8)
VESTIGE = 0.75e6
VIDEO_BANDWIDTH = 4.2e6


def composite_frame(sample_rate: int) -> np.ndarray:
    """Build two interlaced fields on a common horizontal-sync grid, in IRE."""
    samples_per_frame = sample_rate * 1001 // 30_000
    video = np.zeros(samples_per_frame, dtype=np.float32)

    def fill(start: float, end: float, level: float) -> None:
        video[round(start * sample_rate):round(end * sample_rate)] = level

    for field in range(2):
        field_start = field * HALF_LINES_PER_FIELD
        field_end = field_start + HALF_LINES_PER_FIELD

        # Six pre-equalizing, six serrated vertical sync and six post-equalizing pulses.
        for pulse in range(18):
            start = (field_start + pulse) * HALF_LINE
            width = HALF_LINE - HORIZONTAL_SYNC if 6 <= pulse < 12 else EQUALIZING_SYNC
            fill(start, start + width, -40.0)

        # The equalizing groups start half a line apart across fields.
        # Regular horizontal sync resumes on even half-lines in both fields.
        for half_line in range(field_start + 18 + field, field_end, 2):
            start = half_line * HALF_LINE
            fill(start, start + HORIZONTAL_SYNC, -40.0)

        bar_edges = np.linspace(ACTIVE_START, ACTIVE_END, len(BAR_LEVELS) + 1)
        for row in range(240):
            start = (field_start + 40 + field + 2 * row) * HALF_LINE
            for left, right, level in zip(bar_edges, bar_edges[1:], BAR_LEVELS):
                fill(start + left, start + right, level)

    return video


def sideband_gain(frequency: np.ndarray) -> np.ndarray:
    """Keep the upper sideband and a complementary vestige around DC."""
    crossfade = np.clip((frequency + VESTIGE) / (2 * VESTIGE), 0.0, 1.0)
    cutoff = np.clip((frequency - 3.8e6) / (VIDEO_BANDWIDTH - 3.8e6), 0.0, 1.0)
    # A sum of two across +/-f gives unity gain in the recovered real part.
    return ((1 - np.cos(np.pi * crossfade)) * (1 + np.cos(np.pi * cutoff)) / 2).astype(
        np.float32
    )


def modulate(video: np.ndarray, sample_rate: int) -> np.ndarray:
    # Unscaled RF envelope levels: sync 1.0, blanking 0.75, white 0.125.
    envelope = 0.75 - video * np.float32(0.00625)
    spectrum = fft.fft(envelope)
    spectrum *= sideband_gain(fft.fftfreq(len(envelope), d=1 / sample_rate))
    return fft.ifft(spectrum)


def tone(n: int, sample_rate: int, frequency: float) -> np.ndarray:
    t = np.arange(n, dtype=np.float64) / sample_rate
    return np.exp(2j * np.pi * frequency * t).astype(np.complex64)


def encode(iq: np.ndarray, fmt: str, lane1: str) -> bytes:
    if fmt == "cf32":
        return iq.astype("<c8", copy=False).tobytes()
    i = np.clip(np.round(iq.real * 32767.0), -32768, 32767).astype("<i2")
    q = np.clip(np.round(iq.imag * 32767.0), -32768, 32767).astype("<i2")
    iq16 = np.empty(iq.size * 2, dtype="<i2")
    iq16[0::2] = i
    iq16[1::2] = q
    if fmt == "iq16":
        return iq16.tobytes()
    if fmt == "iq16x2":
        if lane1 == "same":
            lane = iq16
        else:
            lane = np.zeros_like(iq16)
        out = np.empty(iq.size * 4, dtype="<i2")
        out[0::4] = iq16[0::2]
        out[1::4] = iq16[1::2]
        out[2::4] = lane[0::2]
        out[3::4] = lane[1::2]
        return out.tobytes()
    raise ValueError(fmt)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new output file")
    parser.add_argument("--sample-rate", type=int, default=15_360_000, help="sample rate in Hz")
    parser.add_argument("--pattern", choices=("ntsc", "tone"), default="ntsc")
    parser.add_argument("--tone-hz", type=float, default=1.0e6, help="tone offset from center, Hz")
    parser.add_argument("--samples", type=int, default=None, help="limit sample count")
    parser.add_argument("--repeat", type=int, default=1, help="repeat the pattern N times")
    parser.add_argument("--amplitude", type=float, default=0.9, help="peak magnitude, 0..1")
    parser.add_argument("--format", choices=("cf32", "iq16", "iq16x2"), default="cf32")
    parser.add_argument("--lane1", choices=("zero", "same"), default="zero")
    args = parser.parse_args()
    rate = args.sample_rate
    if rate <= 2 * VIDEO_BANDWIDTH or rate % 30_000:
        parser.error("sample rate must exceed 8.4 MHz and be a multiple of 30000 Hz")

    if args.pattern == "ntsc":
        iq = modulate(composite_frame(rate), rate)
    else:
        n = args.samples if args.samples is not None else 4096
        iq = tone(n, rate, args.tone_hz)
    if args.pattern == "ntsc" and args.samples is not None:
        iq = iq[: args.samples]
    if args.repeat > 1:
        iq = np.tile(iq, args.repeat)
    iq = iq * np.float32(args.amplitude / np.max(np.abs(iq)))

    data = encode(iq, args.format, args.lane1)
    try:
        with args.output.open("xb") as output:
            output.write(data)
    except OSError as error:
        parser.exit(1, f"{error}\n")

    print(f"{args.output}: {len(iq)} complex samples, {rate} samples/s, "
          f"{len(iq) / rate:.9f} s, {len(data)} bytes ({args.format})")


if __name__ == "__main__":
    main()
