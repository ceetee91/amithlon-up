#!/usr/bin/env python3
"""Sound quality test: a structured test signal, and a comparison of what
the Amiga played with it.

    python3 soundtest.py make build/soundtest.aiff
    ... have the Amiga play the file while QEMU records, see docs/SOUND.md ...
    python3 soundtest.py check build/soundtest.aiff RECORDING.wav

"make" writes 26 s of 16-bit stereo at 44100 Hz: clicks, a steady tone, a
sweep from 20 Hz to 20 kHz, a quiet tone, a full-scale tone, tone bursts,
synthetic music, and silence between them.

"check" compares a recording with the file that was played, any AIFF. It
goes through the recording in blocks of 512 frames and finds for each one
the place in the original it came from. From that it reports what a
listener would hear as a fault and wavcheck.py's single frequency cannot
show:

    repeats and skips   the place in the original jumps back or forward
    damaged blocks      sound that matches nothing in the original
    dropouts            silence where the original has sound
    level, DC, noise    gain against the original, offset, level of the
                        difference that is left after alignment
    start and end       how much of the original is missing at either end
    rhythm of faults    whether they sit at a fixed spacing (a fragment of
                        the sound card, a buffer of the AUDIO: handler)

The exit status is 0 if there is no repeat, skip, damaged block or dropout.
Needs numpy and scipy.
"""
import argparse
import os
import struct
import sys

import numpy as np
from scipy import signal

RATE = 44100
BLOCK = 512         # frames compared at a time
NEAR = 48           # frames searched either side of the expected place
FAR = 1 << 15       # and after a mismatch
GOOD = 0.98         # correlation of a block that came through intact
FOUND = 0.80        # correlation that still identifies the place


# --- the test signal -------------------------------------------------------

def tone(seconds, frequency, level, fade=0.01):
    n = np.arange(int(seconds * RATE))
    envelope = np.minimum(1.0, np.minimum(n, n[::-1]) / (fade * RATE)) if fade else 1.0
    return level * envelope * np.sin(2 * np.pi * frequency * n / RATE)


def silence(seconds):
    return np.zeros(int(seconds * RATE))


def clicks(positions, seconds, level=0.9):
    out = silence(seconds)
    for p in positions:
        out[int(p * RATE)] = level
        out[int(p * RATE) + 1] = -level
    return out


def sweep(seconds, low=20.0, high=20000.0, level=0.5):
    t = np.arange(int(seconds * RATE)) / RATE
    k = np.log(high / low)
    phase = 2 * np.pi * low * seconds / k * (np.exp(t / seconds * k) - 1)
    n = np.arange(len(t))
    return level * np.minimum(1.0, np.minimum(n, n[::-1]) / 441) * np.sin(phase)


def music(seconds, side):
    """Something with the shape of music: bass, decaying chords, a kick drum
    and noise for a hi-hat. "side" pans the voices differently per channel."""
    random = np.random.default_rng(7)
    out = silence(seconds)
    beat = 0.25
    bass = [55.0, 55.0, 73.42, 82.41]
    chords = [(220.0, 277.18, 329.63), (220.0, 261.63, 329.63),
              (293.66, 369.99, 440.0), (329.63, 415.3, 493.88)]

    def add(start, wave, gain):
        a = int(start * RATE)
        wave = wave[:len(out) - a]
        out[a:a + len(wave)] += gain * wave

    for step in range(int(seconds / beat)):
        at, bar = step * beat, (step // 8) % 4
        t = np.arange(int(0.24 * RATE)) / RATE
        if step % 2 == 0:
            f = bass[bar]
            add(at, sum(np.sin(2 * np.pi * f * h * t) / h for h in (1, 2, 3)) * np.exp(-6 * t),
                0.25 * (0.8 if side else 1.0))
        if step % 4 == 0:
            add(at, np.sin(2 * np.pi * (45 + 90 * np.exp(-30 * t)) * t) * np.exp(-12 * t), 0.4)
        if step % 8 in (2, 5):
            long = np.arange(int(0.7 * RATE)) / RATE
            add(at, sum(np.sin(2 * np.pi * f * (1.003 if side else 0.997) * long)
                        for f in chords[bar]) * np.exp(-4 * long), 0.1 * (1.0 if side else 0.6))
        note = chords[bar][step % 3] * 2
        add(at, np.sin(2 * np.pi * note * t) * np.exp(-14 * t), 0.12 * (0.4 if side else 1.0))
        hat = random.standard_normal(int(0.03 * RATE)) * np.exp(-np.arange(int(0.03 * RATE)) / 300)
        add(at, np.diff(hat, prepend=0), 0.08 * (1.0 if side else 0.5))
    return out


def test_signal():
    """The two channels as arrays of floats in -1..1."""
    channels = []
    for side in (0, 1):
        parts = [
            silence(0.5),
            clicks([0.1, 0.25, 0.3, 0.7, 0.9], 1.0),
            tone(3.0, 1000 if side == 0 else 1500, 0.5),      # steady tone
            silence(0.5),
            sweep(5.0),
            silence(0.3),
            tone(2.0, 440, 0.01),                             # 40 dB down: resolution
            silence(0.2),
            tone(1.0, 997, 1.0 if side == 0 else 0.99),       # full scale: clipping
            silence(0.2),
        ]
        for _ in range(5):                                    # bursts: attack and release
            parts += [tone(0.1, 2000, 0.5, fade=0), silence(0.1)]
        parts += [
            music(8.0, side),
            silence(0.3),
            tone(2.0, 220 if side == 0 else 330, 0.5, fade=0),    # ends at full level
            clicks([0.05, 0.1, 0.2], 0.3),
            silence(1.0),
        ]
        channels.append(np.concatenate(parts))
    return np.clip(np.stack(channels, axis=1), -1.0, 1.0)


def steady_signal(seconds=30.0):
    """Music and a slow sweep together, with no silence anywhere: a stretch
    that is missing, repeated or replaced always shows in the comparison,
    which it does not when it falls into one of the pauses above."""
    channels = [0.7 * music(seconds, side) + sweep(seconds, 100.0 if side == 0 else 150.0, 6000.0, 0.15)
                for side in (0, 1)]
    return np.clip(np.stack(channels, axis=1), -1.0, 1.0)


def extended(value):
    """An integer as the 80-bit IEEE number AIFF stores the sample rate in."""
    exponent = value.bit_length() - 1
    return struct.pack('>HQ', 16383 + exponent, value << (63 - exponent))


def chunk(name, data):
    return name + struct.pack('>I', len(data)) + data + b'\0' * (len(data) & 1)


def write_aiff(path, frames):
    samples = np.round(frames * 32767).astype('>i2').tobytes()
    body = (b'AIFF' + chunk(b'COMM', struct.pack('>hIh', frames.shape[1], len(frames), 16)
                            + extended(RATE)) + chunk(b'SSND', bytes(8) + samples))
    with open(path + '.tmp', 'wb') as f:
        f.write(b'FORM' + struct.pack('>I', len(body)) + body)
    os.replace(path + '.tmp', path)


# --- reading -----------------------------------------------------------------

def read_aiff(path):
    with open(path, 'rb') as f:
        data = f.read()
    if data[:4] != b'FORM' or data[8:12] != b'AIFF':
        sys.exit('%s is not an AIFF file' % path)
    position, channels, rate, samples = 12, 0, 0, None
    while position + 8 <= len(data):
        name, size = data[position:position + 4], struct.unpack('>I', data[position + 4:position + 8])[0]
        body = data[position + 8:position + 8 + size]
        if name == b'COMM':
            channels, _, bits = struct.unpack('>hIh', body[:8])
            exponent, mantissa = struct.unpack('>HQ', body[8:18])
            rate = int(mantissa * 2.0 ** (exponent - 16383 - 63))
            if bits != 16:
                sys.exit('only 16-bit AIFF is handled')
        elif name == b'SSND':
            samples = np.frombuffer(body[8:], dtype='>i2')
        position += 8 + size + (size & 1)
    if not channels or samples is None:
        sys.exit('%s has no sound in it' % path)
    return rate, samples[:len(samples) - len(samples) % channels].reshape(-1, channels).astype(np.float64)


def read_wav(path):
    with open(path, 'rb') as f:
        header, data = f.read(44), f.read()
    # By hand: QEMU fills in the length fields only when it exits cleanly.
    if len(header) < 44 or header[:4] != b'RIFF' or header[8:16] != b'WAVEfmt ' or header[36:40] != b'data':
        sys.exit('not a plain PCM WAV file: %s' % path)
    kind, channels, rate, _, _, bits = struct.unpack('<HHIIHH', header[20:36])
    if kind != 1 or bits != 16:
        sys.exit('only 16-bit PCM WAV is handled')
    samples = np.frombuffer(data[:len(data) - len(data) % (2 * channels)], dtype='<i2')
    return rate, samples.reshape(-1, channels).astype(np.float64)


# --- comparing ---------------------------------------------------------------

def correlations(block, original, first, last):
    """Normalised correlation of a recorded block with the original at each
    start position from first to last. Both have all channels."""
    first, last = max(first, 0), min(last, len(original) - len(block))
    if last < first:
        return first, np.zeros(0)
    piece = original[first:last + len(block)]
    product = sum(signal.correlate(piece[:, c], block[:, c], mode='valid', method='fft')
                  for c in range(block.shape[1]))
    squares = np.concatenate([[0.0], np.cumsum((piece ** 2).sum(axis=1))])
    energy = squares[len(block):] - squares[:-len(block)]
    own = (block ** 2).sum()
    return first, product / np.sqrt(np.maximum(energy * own, 1e-9))


def place_of(block, original, expected):
    """Where in the original this recorded block comes from: the position and
    the correlation there. Looks near the expected place first and prefers
    it among equals, which matters in a steady tone, where every period
    matches."""
    first, scores = correlations(block, original, expected - NEAR, expected + NEAR)
    if len(scores):
        offsets = np.abs(np.arange(first, first + len(scores)) - expected)
        best = int(np.argmax(scores - 1e-4 * offsets))
        if scores[best] >= GOOD:
            return first + best, float(scores[best])
    near = (first + best, float(scores[best])) if len(scores) else (expected, 0.0)
    first, scores = correlations(block, original, expected - FAR, expected + FAR)
    if len(scores):
        offsets = np.abs(np.arange(first, first + len(scores)) - expected)
        best = int(np.argmax(scores - 1e-7 * offsets))
        if scores[best] > near[1] + 0.02:
            return first + best, float(scores[best])
    return near


def boundary(recording, original, start, lag_before, lag_after, gain):
    """The frame in recording[start:start + 2 blocks] at which the lag
    changes: the split with the least error on both sides."""
    index = np.arange(start, min(start + 2 * BLOCK, len(recording)))

    def error(lag):
        source = np.clip(index - lag, 0, len(original) - 1)
        return ((recording[index] - gain * original[source]) ** 2).sum(axis=1)

    before, after = np.cumsum(error(lag_before)), np.cumsum(error(lag_after)[::-1])[::-1]
    total = np.concatenate([[0.0], before]) + np.concatenate([after, [0.0]])
    return start + int(np.argmin(total))


def check(a):
    rate, original = read_aiff(a.original)
    recorded_rate, recording = read_wav(a.recording)
    print('%s: %d Hz, %d channels, %.2f s' % (a.recording, recorded_rate, recording.shape[1],
                                               len(recording) / recorded_rate))
    if recording.shape[1] != original.shape[1]:
        sys.exit('the recording has %d channels, the original %d' % (recording.shape[1], original.shape[1]))
    if recorded_rate != rate:
        print('  recorded at another rate than the original (%d Hz): the original is resampled '
              'for the comparison' % rate)
        original = signal.resample_poly(original, recorded_rate, rate, axis=0)
        rate = recorded_rate
    ms = 1000.0 / rate

    loud = np.flatnonzero(np.abs(recording).max(axis=1) > 3)
    if not len(loud):
        print('  the recording is silent')
        return 1
    peak_original, peak_recording = np.abs(original).max(), np.abs(recording).max()

    # The first lag: where the whole thing correlates best.
    span = min(len(recording), len(original), 8 * rate)
    head = recording[loud[0]:loud[0] + span]
    product = sum(signal.correlate(original[:, c], head[:, c], mode='full', method='fft')
                  for c in range(original.shape[1]))
    lag = loud[0] - (int(np.argmax(product)) - (len(head) - 1))

    blocks = []     # (frame in the recording, lag or None, correlation, silent)
    for start in range(0, len(recording) - BLOCK + 1, BLOCK):
        block = recording[start:start + BLOCK]
        if np.abs(block).max() <= 3:
            blocks.append((start, None, 0.0, True))
            continue
        place, score = place_of(block, original, start - lag)
        if score >= FOUND:
            lag = start - place
            blocks.append((start, lag, score, False))
        else:
            blocks.append((start, None, score, False))

    # One block that was found somewhere else while the blocks around it
    # agree with each other is a damaged block that happens to resemble
    # another place (the first block of a recording, half silence, often
    # does), not a jump away and back.
    found = [i for i, b in enumerate(blocks) if b[1] is not None]
    for n, i in enumerate(found[:-1]):
        lag_here, lag_after = blocks[i][1], blocks[found[n + 1]][1]
        lag_before = blocks[found[n - 1]][1] if n and blocks[found[n - 1]][1] is not None else lag_after
        if abs(lag_here - lag_after) > 4 and lag_before == lag_after:
            blocks[i] = (blocks[i][0], None, blocks[i][2], blocks[i][3])

    matched = [(s, l, c) for s, l, c, quiet in blocks if l is not None]
    if not matched:
        print('  nothing in the recording matches the original')
        return 1

    # Gain: least squares over the blocks that match well.
    num = den = 0.0
    for start, lag, score in matched:
        if score >= GOOD and start - lag >= 0 and start - lag + BLOCK <= len(original):
            source = original[start - lag:start - lag + BLOCK]
            num += (recording[start:start + BLOCK] * source).sum()
            den += (source ** 2).sum()
    gain = num / den if den else peak_recording / peak_original
    print('  level: %.4f of the original (%.1f dB, 1/%.2f), peak %d of 32767'
          % (gain, 20 * np.log10(abs(gain)), 1 / gain, peak_recording))

    # Jumps: the lag changes between two blocks that both match.
    jumps = []
    for (s0, l0, _), (s1, l1, _) in zip(matched, matched[1:]):
        if l1 != l0:
            at = boundary(recording, original, s0, l0, l1, gain) if s1 - s0 == BLOCK else s1
            jumps.append((at, l1 - l0))
    # A jump inside a block can be found as two that nearly cancel (a whole
    # period of a high tone one way, and back): keep what is left of them.
    merged = []
    for at, d in jumps:
        if merged and at - merged[-1][0] <= BLOCK:
            merged[-1] = (merged[-1][0], merged[-1][1] + d)
        else:
            merged.append((at, d))
    jumps = [(at, d) for at, d in merged if d]
    damaged = [(s, c) for s, l, c, quiet in blocks if l is None and not quiet]

    # Silence in the recording where the original, at the lag in force, has sound.
    dropouts, lag = [], matched[0][1]
    for start, block_lag, score, quiet in blocks:
        if block_lag is not None:
            lag = block_lag
        elif quiet and matched[0][0] < start < matched[-1][0]:
            a0, a1 = max(start - lag, 0), min(start - lag + BLOCK, len(original))
            if a1 > a0 and np.sqrt((original[a0:a1] ** 2).mean()) * abs(gain) > 20:
                dropouts.append(start)

    # What is left when the aligned original is taken away.
    residual = wanted = 0.0
    worst, count, offset = 0.0, 0, np.zeros(recording.shape[1])
    for start, lag, score in matched:
        a0 = start - lag
        if score < GOOD or a0 < 0 or a0 + BLOCK > len(original):
            continue
        difference = recording[start:start + BLOCK] - gain * original[a0:a0 + BLOCK]
        residual += (difference ** 2).sum()
        wanted += (recording[start:start + BLOCK] ** 2).sum()
        worst = max(worst, np.abs(difference).max())
        offset += difference.sum(axis=0)
        count += 1
    if count:
        print('  %d of %d sounding blocks match the original; difference in those: %.1f dB below '
              'the signal, at most %.1f steps of 65536'
              % (count, sum(1 for b in blocks if not b[3]), 10 * np.log10(wanted / max(residual, 1e-9)),
                 worst))

    quiet_parts = np.concatenate([recording[s:s + BLOCK] for s, l, c, quiet in blocks if quiet]
                                 or [np.zeros((1, recording.shape[1]))])
    print('  DC offset added to the original: %s; in the silent blocks the largest sample is %d'
          % (', '.join('%.1f' % v for v in offset / max(count * BLOCK, 1)), np.abs(quiet_parts).max()))

    # Start and end, to the frame: from the first and the last block that
    # match, follow the original outwards for as long as the recording does.
    def follows(frame, lag):
        place = frame - lag
        if not 0 <= place < len(original) or not 0 <= frame < len(recording):
            return False
        wanted_here = gain * original[place]
        return bool(np.all(np.abs(recording[frame] - wanted_here) <= 2 + 0.05 * np.abs(wanted_here)))

    sounding = np.flatnonzero(np.abs(original).max(axis=1) > 3 / max(abs(gain), 1e-6))
    first, last = matched[0][0], matched[-1][0] + BLOCK - 1
    while follows(first - 1, matched[0][1]):
        first -= 1
    while follows(last + 1, matched[-1][1]):
        last += 1
    before = np.flatnonzero(np.abs(recording[:first]).max(axis=1) > 3) if first else []
    after = np.flatnonzero(np.abs(recording[last + 1:]).max(axis=1) > 3)
    print('  start: %.1f ms of the original\'s sound are missing; end: %.1f ms are missing'
          % (max(first - matched[0][1] - sounding[0], 0) * ms,
             max(sounding[-1] - (last - matched[-1][1]), 0) * ms))
    if len(before) or len(after):
        print('  sound that is not the original\'s: %.1f ms before its start, %.1f ms after its end'
              % ((first - before[0]) * ms if len(before) else 0.0,
                 (after[-1] + 1) * ms if len(after) else 0.0))
    drift = matched[-1][1] - matched[0][1]
    print('  timing: the recording is %+d frames (%+.1f ms) against the original over %.1f s'
          % (drift, drift * ms, (matched[-1][0] - matched[0][0]) / rate))

    # Faults.
    repeats = [(at, d) for at, d in jumps if d > 0]
    skips = [(at, d) for at, d in jumps if d < 0]
    big = [(at, d) for at, d in jumps if abs(d) > 4]
    print('  repeats: %d (%.1f ms in all)   skips: %d (%.1f ms in all)   '
          'damaged blocks: %d   dropouts: %d blocks'
          % (len(repeats), sum(d for _, d in repeats) * ms, len(skips),
             -sum(d for _, d in skips) * ms, len(damaged), len(dropouts)))
    small = [(at, d) for at, d in jumps if abs(d) <= 4]
    if small:
        print('  of these, %d are steps of at most 4 frames: %s'
              % (len(small), ', '.join('%d x %s %d' % (sum(1 for _, e in small if e == d),
                                                      'repeat' if d > 0 else 'skip', abs(d))
                                       for d in sorted(set(d for _, d in small)))))
    origin = loud[0]
    for label, events in (('jumps of more than 4 frames', big), ('small steps', small)):
        if len(events) < 3:
            continue
        gaps = np.diff([at for at, _ in events])
        for unit in (a.fragment, 8192, 32768):
            off = [(at - origin) % unit for at, _ in events]
            spread = max(off) - min(off)
            if spread < unit // 8:
                print('  the %s all fall %d to %d frames after a multiple of %d frames from the '
                      'start of the sound' % (label, min(off), max(off), unit))
        print('  %s: spacing between them, in frames: median %d, least %d, most %d'
              % (label, np.median(gaps), gaps.min(), gaps.max()))
    limit = a.list
    for at, d in sorted(jumps)[:limit]:
        print('    %8.3f s  %s %d frames (%.1f ms)' % (at / rate, 'repeats' if d > 0 else 'skips',
                                                       abs(d), abs(d) * ms))
    if len(jumps) > limit:
        print('    ... and %d more (--list N shows more)' % (len(jumps) - limit))
    for start, score in damaged[:limit]:
        print('    %8.3f s  damaged block (correlation %.2f)' % (start / rate, score))
    for start in dropouts[:limit]:
        print('    %8.3f s  dropout' % (start / rate))
    return 1 if jumps or damaged or dropouts else 0


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    commands = p.add_subparsers(dest='command', required=True)
    make = commands.add_parser('make', help='write the test signal as an AIFF file')
    make.add_argument('output')
    make.add_argument('--steady', action='store_true',
                      help='30 s of music and a sweep without any silence, for finding dropouts')
    compare = commands.add_parser('check', help='compare a recording with the file that was played')
    compare.add_argument('original', help='the AIFF file the Amiga played')
    compare.add_argument('recording', help="QEMU's recording of it, a WAV file")
    compare.add_argument('--fragment', type=int, default=1024,
                         help='frames in a fragment of the sound card (default 1024)')
    compare.add_argument('--list', type=int, default=20, help='how many faults to list')
    a = p.parse_args()
    if a.command == 'make':
        frames = steady_signal() if a.steady else test_signal()
        write_aiff(a.output, frames)
        print('%s: %.1f s' % (a.output, len(frames) / RATE))
        return 0
    return check(a)


if __name__ == '__main__':
    sys.exit(main())
