"""Make the sounds of a click in the launcher: python tools/launcher_sounds.py

Writes them into assets/launcher/sounds/. Everything is computed here from noise and decaying tones, nothing is
recorded and nothing comes from the game. Needs numpy. Only for changing them; the build reads the files.
"""

import wave
from pathlib import Path

import numpy as np

OUT = Path(__file__).resolve().parent.parent / "assets" / "launcher" / "sounds"
RATE = 44100
rng = np.random.default_rng()


def seconds(length):
    return np.arange(int(length * RATE)) / RATE


def noise(length, centre, wide):
    """Noise around a frequency, `wide` in octaves."""
    freq = np.maximum(np.fft.rfftfreq(length, 1 / RATE), 1e-3)
    return np.fft.irfft(np.fft.rfft(rng.standard_normal(length)) * np.exp(-(np.log2(freq / centre) / wide) ** 2), length)


def tones(t, parts):
    """Decaying tones: frequency, loudness, seconds until it is a third as loud."""
    return sum(a * np.exp(-t / d) * np.sin(2 * np.pi * f * t + p) for (f, a, d), p in zip(parts, rng.uniform(0, 1.2, len(parts))))


def wood(t, f):
    """A soft mallet on a bar of wood: warm, and gone before it can ring."""
    tap = noise(len(t), 700, 1.0) * np.exp(-t / .007)
    return (tones(t, [(f, 1, .060), (f * 3.93, .13, .014)]) + .35 * tap / np.abs(tap).max()) * np.minimum(1, t / .003)


def two(first, second, after, length=.45, loud=(1, .65)):
    """One bar and then another."""
    t, out = seconds(length), np.zeros(int(length * RATE))
    at = int(after * RATE)
    out += loud[0] * wood(t, first)
    out[at:] += loud[1] * wood(t, second)[:len(out) - at]
    return out


def hall(x, long=.16, share=.16):
    """A small room, in two channels: noise that dies away, its heights first."""
    n = int(long * 2.6 * RATE)
    t, last = np.arange(n) / RATE, len(x) // 3
    # Whatever still sounds at the end would stop with a click.
    x = np.concatenate([x[:-last], x[-last:] * (.5 + .5 * np.cos(np.linspace(0, np.pi, last))), np.zeros(n)])
    out = []
    for _ in range(2):
        room = sum(noise(n, f, .8) * np.exp(-t / (long * k)) for f, k in ((260, .50), (900, .42), (2400, .30), (2600, .18))) * np.minimum(1, t / .012)
        room = np.concatenate([room / np.sqrt(np.sum(room ** 2)), np.zeros(len(x) - n)])
        out.append(x + share * np.fft.irfft(np.fft.rfft(x) * np.fft.rfft(room), len(x)))
    return np.stack(out)


# The sound and how loud its loudest moment is.
SOUNDS = {"select": (lambda: two(330, 495, .058), .20), "back": (lambda: two(392, 262, .062, loud=(1, .72)), .18), "change": (lambda: wood(seconds(.22), 440), .13),
          "switch_on": (lambda: two(392, 587, .070, .4, (.7, 1)), .18), "switch_off": (lambda: two(587, 392, .070, .4, (.7, 1)), .17)}


def main():
    global rng
    OUT.mkdir(parents=True, exist_ok=True)
    for number, (name, (make, loud)) in enumerate(SOUNDS.items()):
        rng = np.random.default_rng(100 + number)       # the same again each time
        sound = hall(make())
        sound *= loud / np.abs(sound).max()
        sound = sound[:, :np.nonzero(np.abs(sound).max(0) > 6e-4)[0][-1] + 1]
        fade = int(.05 * RATE)
        sound[:, -fade:] *= np.linspace(1, 0, fade) ** 2
        with wave.open(str(OUT / f"{name}.wav"), "wb") as file:
            file.setnchannels(2)
            file.setsampwidth(2)
            file.setframerate(RATE)
            file.writeframes(np.round(sound.T * 32767).astype("<i2").tobytes())
        print(f"{name}: {sound.shape[1] / RATE:.2f} s")


if __name__ == "__main__":
    main()
