#!/usr/bin/env python3
"""Describe a 16-bit WAV recording: is there sound in it, and which tone?

Used to check what the Amiga played into QEMU's "wav" audio backend
(boot.py --sound wav,path=FILE). For each channel it prints the level and,
for the part that is not silent, the dominant frequency and how much of the
energy sits at that frequency. A clean sine gives a purity close to 1.
"""
import cmath
import math
import struct
import sys


def goertzel(samples, rate, frequency):
    """Energy of one frequency in the samples (plain DFT bin, any frequency)."""
    step = cmath.exp(-2j * math.pi * frequency / rate)
    total, phase = 0j, 1 + 0j
    for s in samples:
        total += s * phase
        phase *= step
    return abs(total) ** 2


def dominant(samples, rate):
    """Dominant frequency from zero crossings, refined by a DFT scan."""
    crossings = [i for i in range(1, len(samples)) if samples[i - 1] < 0 <= samples[i]]
    if len(crossings) < 3:
        return 0.0, 0.0
    guess = (len(crossings) - 1) * rate / (crossings[-1] - crossings[0])
    window = samples[:min(len(samples), rate // 2)]
    best = max((guess * (1 + k / 400) for k in range(-20, 21)),
               key=lambda f: goertzel(window, rate, f))
    energy = sum(s * s for s in window)
    purity = 2 * goertzel(window, rate, best) / (len(window) * energy) if energy else 0.0
    return best, purity


def describe(path):
    """(rate, seconds, channels) of a recording. Each channel is a
    dictionary: with start, end, peak, rms, frequency and purity of the part
    that is not silent, or with nothing but the peak if all of it is."""
    with open(path, 'rb') as f:
        header, data = f.read(44), f.read()
    # Read the 44-byte header by hand: QEMU fills in the two length fields
    # only when it exits cleanly, and a killed QEMU leaves them zero.
    if len(header) < 44 or header[:4] != b'RIFF' or header[8:16] != b'WAVEfmt ' or header[36:40] != b'data':
        raise ValueError('not a plain PCM WAV file: %s' % path)
    kind, channels, rate, _, _, bits = struct.unpack('<HHIIHH', header[20:36])
    if kind != 1 or bits != 16:
        raise ValueError('only 16-bit PCM WAV is handled')
    data = data[:len(data) - len(data) % (2 * channels)]
    frames = len(data) // (2 * channels)
    values = struct.unpack('<%dh' % (len(data) // 2), data)
    found = []
    for c in range(channels):
        samples = values[c::channels]
        loud = [i for i, s in enumerate(samples) if abs(s) > 328]      # above -40 dBFS
        if not loud:
            found.append({'peak': max((abs(s) for s in samples), default=0)})
            continue
        active = samples[loud[0]:loud[-1] + 1]
        # Skip the fade at either end before measuring the tone.
        margin = min(len(active) // 4, rate // 10)
        frequency, purity = dominant(active[margin:len(active) - margin], rate)
        found.append({'start': loud[0] / rate, 'end': (loud[-1] + 1) / rate,
                      'peak': max(abs(s) for s in active),
                      'rms': math.sqrt(sum(s * s for s in active) / len(active)),
                      'frequency': frequency, 'purity': purity})
    return rate, frames / rate, found


def main():
    if len(sys.argv) != 2 or sys.argv[1].startswith('-'):
        sys.exit('usage: wavcheck.py RECORDING.wav\n\n' + __doc__.strip())
    try:
        rate, seconds, channels = describe(sys.argv[1])
    except ValueError as problem:
        sys.exit(str(problem))
    print('%s: %d Hz, %d channels, %.2f s' % (sys.argv[1], rate, len(channels), seconds))
    for c, sound in enumerate(channels):
        if 'frequency' not in sound:
            print('  channel %d: silent (peak %d)' % (c, sound['peak']))
        else:
            print('  channel %d: sound from %.2f s to %.2f s, peak %d, rms %.0f, '
                  'dominant %.1f Hz (purity %.3f)'
                  % (c, sound['start'], sound['end'], sound['peak'], sound['rms'],
                     sound['frequency'], sound['purity']))
    return 0 if any('frequency' in sound for sound in channels) else 1


if __name__ == '__main__':
    sys.exit(main())
