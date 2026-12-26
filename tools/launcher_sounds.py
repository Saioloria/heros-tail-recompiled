"""Make the launcher's sounds: python tools/launcher_sounds.py

    python tools/launcher_sounds.py               all of them into assets/launcher/sounds/
    python tools/launcher_sounds.py burst dive    only these
    python tools/launcher_sounds.py --sheet       and a picture of each in build/launcher-sounds.png

Everything is computed here from noise and decaying tones, nothing is recorded and nothing comes from the game.
Needs numpy, and Pillow for the sheet. Only for changing them; the build reads the files.
"""

import argparse
import struct
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "assets" / "launcher" / "sounds"
RATE, LOOP_RATE, BLOCK = 44100, 32000, 2048
FRAMES = BLOCK - 8 + 1                      # of a block of IMA ADPCM with two channels
rng = np.random.default_rng(7)


def seconds(length, rate=RATE):
    return np.arange(int(length * rate)) / rate


def spectrum(x, gain, rate=RATE):
    """The sound with each frequency made as loud as `gain` says."""
    freq = np.fft.rfftfreq(len(x), 1 / rate)
    return np.fft.irfft(np.fft.rfft(x) * gain(np.maximum(freq, 1e-3)), len(x))


def around(centre, wide):
    """`wide` in octaves."""
    return lambda f: np.exp(-(np.log2(f / centre) / wide) ** 2)


def moving(length, centre, wide, gain, rate=RATE):
    """Noise whose colour moves: centre in Hz, width in octaves and gain are functions of time from 0 to 1."""
    size, hop, n = 1024, 256, int(length * rate)
    x, out, window = rng.standard_normal(n + 2 * size), np.zeros(n + 2 * size), np.hanning(size)
    freq = np.maximum(np.fft.rfftfreq(size, 1 / rate), 1)
    for at in range(0, n + size, hop):
        t = np.clip((at - size / 2) / n, 0, 1)
        out[at:at + size] += np.fft.irfft(np.fft.rfft(x[at:at + size] * window) * around(centre(t), wide(t))(freq) * gain(t), size) * window
    return out[size:size + n]


def tones(t, parts):
    """Decaying tones: frequency, loudness, seconds until it is a third as loud."""
    return sum(a * np.exp(-t / d) * np.sin(2 * np.pi * f * t + p) for (f, a, d), p in zip(parts, rng.uniform(0, 1.2, len(parts))))


def bell(t, f, long=.9):
    return tones(t, [(f, 1, long), (f * 2.0, .42, long * .55), (f * 2.76, .30, long * .34), (f * 5.40, .16, long * .16), (f * 8.93, .07, long * .08), (f * 1.003, .5, long * .9)]) * np.minimum(1, t / .002)


def knock(t, low=1.0):
    click = spectrum(rng.standard_normal(len(t)), around(1800 * low, 1.1)) * np.exp(-t / .006)
    return tones(t, [(172 * low, 1, .055), (318 * low, .7, .038), (590 * low, .45, .024), (1130 * low, .2, .012)]) + .5 * click


def wood(t, f):
    """A soft mallet on a bar of wood: warm, and gone before it can ring."""
    tap = spectrum(rng.standard_normal(len(t)), around(700, 1.0)) * np.exp(-t / .007)
    return (tones(t, [(f, 1, .060), (f * 3.93, .13, .014)]) + .35 * tap / np.abs(tap).max()) * np.minimum(1, t / .003)


def later(x, length, begin, rate=RATE):
    """x beginning there, in a silence of that length."""
    out, at = np.zeros(int(length * rate)), int(begin * rate)
    part = x[:max(0, len(out) - at)]
    out[at:at + len(part)] = part
    return out


def wide(x, pan=0.0):
    """Two channels, from -1 left to 1 right."""
    angle = (pan + 1) * np.pi / 4
    return np.stack([x * np.cos(angle), x * np.sin(angle)]) * 1.414


def hall(x, long, share, bright=5200, rate=RATE, around_=False):
    """A room: noise that dies away, its heights first. `around_` lets the end run into the beginning, for a loop."""
    n = int(long * 2.6 * rate)
    t = np.arange(n) / rate
    if not around_:
        # Whatever still sounds at the end would stop with a click.
        last = x.shape[1] // 3
        x = x * np.concatenate([np.ones(x.shape[1] - last), .5 + .5 * np.cos(np.linspace(0, np.pi, last))])
    out = np.zeros((2, x.shape[1] if around_ else x.shape[1] + n))
    for side in range(2):
        room = sum(spectrum(rng.standard_normal(n), around(f, .8), rate) * np.exp(-t / (long * k)) for f, k in ((260, .50), (900, .42), (2400, .30), (bright, .18)))
        room *= np.minimum(1, t / .012)
        room /= np.sqrt(np.sum(room ** 2))
        size = out.shape[1]
        kernel = np.zeros(size)
        kernel[:min(n, size)] = room[:size]
        dry = np.zeros(size)
        dry[:x.shape[1]] = x[side]
        out[side] = dry + share * np.fft.irfft(np.fft.rfft(dry) * np.fft.rfft(kernel), size)
    return out


def glass(length, count, begin, spread, low, high, rise=False):
    """Splinters: many small bells, thinning out from `begin` on, or growing denser."""
    out = np.zeros((2, int(length * RATE)))
    for _ in range(count):
        at = length - rng.exponential(spread) - .25 if rise else begin + rng.exponential(spread)
        if not 0 <= at < length - .05:
            continue
        f, d = np.exp(rng.uniform(np.log(low), np.log(high))), rng.uniform(.02, .16)
        t = seconds(min(.5, length - at))
        out += wide(later(tones(t, [(f, 1, d), (f * 2.76, .4, d * .4), (f * 5.4, .15, d * .2)]) * rng.uniform(.2, 1), length, at), rng.uniform(-.9, .9))
    return out


# ---- the menus ----

def move():
    t = seconds(.13)
    return wide(tones(t, [(2090, .7, .020), (4810, .3, .010), (640, .8, .013)]) * np.minimum(1, t / .0012))


def select():
    t = seconds(.45)
    return hall(wide(wood(t, 330) + .62 * later(wood(t, 495), .45, .058)), .16, .16, 2600)


def back():
    t = seconds(.45)
    return hall(wide(wood(t, 392) + .72 * later(wood(t, 262), .45, .062)), .16, .16, 2600)


def change():
    t = seconds(.22)
    return wide(tones(t, [(880, .8, .040), (1760, .35, .025), (2430, .2, .016)]) * np.minimum(1, t / .0015) + .3 * knock(t, 1.5))


def switch_on():
    t = seconds(.4)
    return hall(wide(.7 * wood(t, 392) + later(wood(t, 587), .4, .070)), .14, .15, 2600)


def switch_off():
    t = seconds(.4)
    return hall(wide(.7 * wood(t, 587) + later(wood(t, 392), .4, .070)), .14, .15, 2600)


def page():
    leather = moving(.42, lambda x: 380 + 1900 * np.sin(np.pi * min(1, x * 1.15)) ** 2, lambda x: .95, lambda x: np.sin(np.pi * x) ** 1.4)
    t = seconds(.42)
    thump = later(tones(t, [(96, 1, .05), (151, .6, .035)]), .42, .25)
    return hall(wide(leather / np.abs(leather).max() + .55 * thump) + .10 * glass(.42, 9, .12, .1, 2600, 6200), .22, .22)


def error():
    t = seconds(.9)
    low = np.sin(2 * np.pi * (88 * t - 20 * t ** 2)) * np.exp(-t / .16)
    return hall(wide(low + .42 * tones(t, [(220, 1, .24), (233.1, .9, .24), (440, .3, .12), (466.2, .3, .12)]) + .3 * knock(t, .6)), .3, .25)


def stone():
    n = int(1.1 * RATE)
    scrape = moving(1.1, lambda x: 620 + 500 * x, lambda x: .75, lambda x: np.exp(-((x - .22) / .17) ** 2))
    grains = np.interp(np.arange(n), np.arange(0, n + 300, 300), rng.uniform(.25, 1, len(np.arange(0, n + 300, 300))))
    t = seconds(1.1)
    hum = sum(a * np.sin(2 * np.pi * f * t) for f, a in ((293.7, 1), (440, .7), (587.3, .5), (880.9, .25))) * np.sin(np.pi * np.clip(t / 1.1, 0, 1)) ** 2
    return hall(wide(scrape / np.abs(scrape).max() * grains + .30 * hum) + .12 * glass(1.1, 14, .35, .2, 1800, 5200), .5, .38)


def ready():
    t = seconds(1.7)
    return hall(sum(wide(later(bell(t, f, .55), 1.7, i * .11) * .5, (i - 1.5) * .3) for i, f in enumerate((587.3, 740, 880, 1174.7))), .8, .5)


def chirp():
    """The hatchling."""
    def voice(length, ways, vibrato):
        t = seconds(length)
        f = np.interp(t / length, [w[0] for w in ways], [w[1] for w in ways]) * (1 + .025 * np.sin(2 * np.pi * vibrato * t))
        phase = 2 * np.pi * np.cumsum(f) / RATE
        buzz = sum(np.sin(k * phase) * a for k, a in ((1, 1), (2, .55), (3, .30), (4, .12), (5, .07)))
        rough = 1 + .30 * np.sin(2 * np.pi * 46 * t)
        return buzz * rough * np.sin(np.pi * np.clip(t / length, 0, 1)) ** 1.1
    a, b = voice(.13, ((0, 620), (.6, 1080), (1, 900)), 22), voice(.24, ((0, 760), (.35, 1420), (.7, 1300), (1, 820)), 17)
    return hall(wide(later(a, .62, 0) * .7 + later(b, .62, .165)), .25, .22)


# ---- the valley ----

def crack():
    """Rock that gives way: only noise and a thump, as anything that rings sounds like a bell when it comes again and again."""
    long, t = 1.1, seconds(1.1)
    out = np.zeros(len(t))
    for at, strong in ((0, 1), (.035, .45), (.085, .8), (.19, .35)):
        f = rng.uniform(330, 760)
        out += later(spectrum(rng.standard_normal(len(t)), around(f, .8)) * np.exp(-t / rng.uniform(.012, .030)), long, at) * strong
    crumbs = np.zeros(len(t))
    for _ in range(46):
        at = .06 + rng.exponential(.17)
        if at < long - .1:
            crumbs += later(spectrum(rng.standard_normal(2048), around(rng.uniform(500, 1500), .6)) * np.exp(-np.arange(2048) / RATE / rng.uniform(.003, .009)), long, at) * rng.uniform(.1, 1) * np.exp(-at / .35)
    thump = np.sin(2 * np.pi * (58 * t + 2.2 * (1 - np.exp(-t / .03)))) * np.exp(-t / .11)
    return hall(wide(out / np.abs(out).max() + .30 * crumbs / np.abs(crumbs).max() + .55 * thump), .7, .30, 1500)


def burst():
    long, t = 4.2, seconds(4.2)
    boom = np.sin(2 * np.pi * (38 * t + 9 * (1 - np.exp(-t / .12)))) * np.exp(-t / .42)
    blast = spectrum(rng.standard_normal(len(t)), around(900, 1.8)) * np.exp(-t / .10)
    chord = sum(wide(later(bell(t, f, 1.5), long, .30 + i * .095), (i % 3 - 1) * .5) * .26 for i, f in enumerate((293.7, 440, 587.3, 740, 880, 1174.7, 1318.5)))
    pad = sum(np.sin(2 * np.pi * f * t) + np.sin(2 * np.pi * f * 1.004 * t) for f in (146.8, 220, 293.7, 370)) * np.clip((t - .2) / 1.0, 0, 1) * np.exp(-np.maximum(t - 1.2, 0) / .9)
    return hall(wide(.95 * boom + .55 * blast / np.abs(blast).max() + .05 * pad) + .34 * glass(long, 240, 0, .30, 1500, 9000) + chord, 1.5, .55, 6500)


def dive():
    long, t = 1.9, seconds(1.9)
    rush = moving(long, lambda x: 180 * 26 ** min(1, x * 1.5), lambda x: .9, lambda x: min(1, x * 1.6) ** 2.2 * np.clip((1 - x) / .32, 0, 1) ** 1.2)
    glide = 2 ** (np.clip(t / 1.2, 0, 1) ** 2 * 7 / 12)
    choir = sum(np.sin(2 * np.pi * np.cumsum(f * glide * (1 + .004 * np.sin(2 * np.pi * (4.6 + k) * t))) / RATE) for k, f in enumerate((146.8, 220, 293.7, 440, 587.3)))
    choir *= np.clip(t / .9, 0, 1) ** 1.6 * np.clip((long - t) / .7, 0, 1)
    return hall(wide(.8 * rush / np.abs(rush).max() + .10 * choir) + .22 * glass(long, 150, 0, .55, 1900, 8200, True), 1.1, .5, 6500)


def periodic(n, gain, rate):
    """Noise that runs into itself."""
    freq = np.maximum(np.fft.rfftfreq(n, 1 / rate), 1e-3)
    return np.fft.irfft(np.exp(2j * np.pi * rng.uniform(0, 1, len(freq))) * gain(freq), n)


def sway(n, slow, low, high):
    """A slow way up and down that ends where it began."""
    x = periodic(n, lambda f: (f < slow * 1.0) * (f > 1e-2), LOOP_RATE)
    x = (x - x.min()) / (x.max() - x.min())
    return low + (high - low) * x


def hum(n, rate, parts):
    """Tones that fit into the loop; each beats with a twin beside it."""
    t = np.arange(n) / rate
    whole = lambda f: round(f * n / rate) * rate / n
    return sum(a * (np.sin(2 * np.pi * whole(f) * t) + .8 * np.sin(2 * np.pi * whole(f + b) * t + 1)) for f, a, b in parts)


def add_around(out, x, at):
    """Into a loop, over its end into its beginning."""
    places = (at + np.arange(x.shape[1])) % out.shape[1]
    np.add.at(out[0], places, x[0])
    np.add.at(out[1], places, x[1])


def bird(kind):
    def call(length, way, strong=1.0):
        t = seconds(length, LOOP_RATE)
        f = np.interp(t / length, np.linspace(0, 1, len(way)), way)
        return strong * np.sin(2 * np.pi * np.cumsum(f) / LOOP_RATE) * np.sin(np.pi * t / length) ** .8
    rest = lambda s: np.zeros(int(s * LOOP_RATE))
    if kind == 0:
        f = rng.uniform(3300, 4100)
        return np.concatenate([np.concatenate([call(.075, (f, f * 1.22, f * .96), .6 + .1 * i), rest(.055)]) for i in range(rng.integers(3, 6))])
    if kind == 1:
        f = rng.uniform(2300, 2800)
        return np.concatenate([call(.24, (f, f * 1.05, f * 1.02)), rest(.07), call(.30, (f * .80, f * .79, f * .74))])
    f = rng.uniform(4300, 5200)
    t = seconds(.55, LOOP_RATE)
    return call(.55, (f, f * .94, f * 1.04, f * .9), .8) * (.55 + .45 * np.sin(2 * np.pi * 27 * t))


def awake():
    n = 408 * FRAMES                        # 26 seconds
    out = np.stack([periodic(n, lambda f: (around(380, 1.3)(f) + .10 * around(2300, .8)(f)) * f ** -.4, LOOP_RATE) for _ in range(2)])
    out *= sway(n, .16, .25, 1.0) / np.std(out) * .026
    for k in range(17):
        call = bird((0, 1, 2, 0, 1)[k % 5])
        near = rng.uniform(.25, 1)
        room = hall(wide(call * near * .085, rng.uniform(-.9, .9)), .9, 1.3 - near, 4800, LOOP_RATE)
        add_around(out, room, int(n * (k + rng.uniform(.05, .9)) / 17))
    gate = hum(n, LOOP_RATE, ((73.4, .50, .31), (110, .55, .23), (146.8, .40, .42), (220, .22, .27), (293.7, .12, .5)))
    shimmer = np.stack([periodic(n, around(3900, .35), LOOP_RATE) for _ in range(2)])
    shimmer *= sway(n, .5, 0, 1) ** 3 / np.std(shimmer) * .012
    return out + wide(gate * .016 * sway(n, .2, .6, 1), .35) + shimmer


def withered():
    n = 376 * FRAMES                        # 24 seconds
    wind = np.stack([periodic(n, lambda f: around(150, 1.3)(f) * f ** -.3, LOOP_RATE) for _ in range(2)])
    wind *= sway(n, .2, .3, 1.0) / np.std(wind) * .085
    howl = np.stack([periodic(n, around(f, .10), LOOP_RATE) for f in (520, 610)])
    howl *= sway(n, .25, 0, 1) ** 2.5 / np.std(howl) * .030
    crystal = hum(n, LOOP_RATE, ((55, 1, .8), (82.4, .55, .55), (116.5, .35, .7), (233.1, .10, .9)))
    ring = hum(n, LOOP_RATE, ((1244.5, .5, 1.7), (1864.7, .3, 2.3))) * sway(n, .4, 0, 1) ** 4
    out = wind + howl + wide(crystal * .020 * sway(n, .3, .5, 1) + ring * .006, .3)
    for at in (.27, .74):
        t = seconds(4.5, LOOP_RATE)
        roll = spectrum(rng.standard_normal(len(t)), around(62, .9), LOOP_RATE) * np.minimum(1, t / .5) * np.exp(-t / 1.3) * (1 + .5 * np.sin(2 * np.pi * 2.3 * t))
        add_around(out, hall(wide(roll / np.abs(roll).max() * .10, rng.uniform(-.5, .5)), 1.4, .6, 900, LOOP_RATE), int(at * n))
    return out


# The sound, how loud its loudest moment is, and whether it goes on for ever.
SOUNDS = {"move": (move, .10, False), "select": (select, .20, False), "back": (back, .18, False), "change": (change, .16, False),
          "switch_on": (switch_on, .18, False), "switch_off": (switch_off, .17, False), "page": (page, .24, False), "error": (error, .42, False),
          "stone": (stone, .34, False), "ready": (ready, .36, False), "chirp": (chirp, .26, False), "crack": (crack, .30, False),
          "burst": (burst, .80, False), "dive": (dive, .62, False), "awake": (awake, None, True), "withered": (withered, None, True)}

STEPS = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253,
         279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026,
         4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767]
TURNS = [-1, -1, -1, -1, 2, 4, 6, 8]


def adpcm(samples):
    """One channel as IMA ADPCM: the first sample and the step of each block, and four bits for each other sample."""
    heads, codes, index = [], [], 0
    for begin in range(0, len(samples), FRAMES):
        block = samples[begin:begin + FRAMES].tolist()
        value = block[0]
        heads.append((value, index))
        row = []
        for wanted in block[1:]:
            step, off = STEPS[index], wanted - value
            code = 8 if off < 0 else 0
            off, change = abs(off), step >> 3
            for bit, part in ((4, step), (2, step >> 1), (1, step >> 2)):
                if off >= part:
                    code |= bit
                    off -= part
                    change += part
            value = max(-32768, min(32767, value - change if code & 8 else value + change))
            index = max(0, min(88, index + TURNS[code & 7]))
            row.append(code)
        codes.append(row)
    return heads, codes


def write(path, sound, rate):
    """A WAV file with a quarter of the bytes."""
    n = -(-sound.shape[1] // FRAMES) * FRAMES
    pcm = np.zeros((2, n), "int64")
    pcm[:, :sound.shape[1]] = np.round(np.clip(sound, -1, 1) * 32767)
    sides, data = [adpcm(side) for side in pcm], bytearray()
    for block in range(n // FRAMES):
        for heads, _ in sides:
            data += struct.pack("<hBB", heads[block][0], heads[block][1], 0)
        nibbles = np.array([codes[block] for _, codes in sides], "uint8").reshape(2, -1, 8)
        data += (nibbles[..., 0::2] | nibbles[..., 1::2] << 4).transpose(1, 0, 2).tobytes()
    fmt = struct.pack("<HHIIHHHH", 0x11, 2, rate, rate * BLOCK // FRAMES, BLOCK, 4, 2, FRAMES)
    body = b"WAVE" + b"".join(name + struct.pack("<I", len(part)) + part for name, part in ((b"fmt ", fmt), (b"fact", struct.pack("<I", n)), (b"data", bytes(data))))
    path.write_bytes(b"RIFF" + struct.pack("<I", len(body)) + body)


def picture(sounds):
    from PIL import Image, ImageDraw
    sheet = Image.new("RGB", (4 * 400, -(-len(sounds) // 4) * 230), (20, 14, 30))
    draw = ImageDraw.Draw(sheet)
    for i, (name, (sound, rate)) in enumerate(sounds.items()):
        x, y, mono = i % 4 * 400, i // 4 * 230, sound.mean(0)
        size, columns = 1024, 390
        frames = np.stack([np.abs(np.fft.rfft(np.pad(mono, (0, size))[at:at + size] * np.hanning(size))) for at in np.linspace(0, len(mono) - 1, columns).astype(int)], 1)
        rows = np.clip(np.geomspace(40, rate / 2 - 100, 190) * size / rate, 0, size // 2).astype(int)[::-1]
        shown = np.clip((20 * np.log10(frames[rows] + 1e-6) + 50) / 80, 0, 1)
        sheet.paste(Image.fromarray((np.stack([shown, shown ** 2, .4 + .6 * shown], -1) * 255 * shown[..., None] ** .5).astype("uint8")), (x + 5, y + 24))
        draw.text((x + 6, y + 6), f"{name}  {sound.shape[1] / rate:.2f} s, peak {np.abs(sound).max():.2f}, rms {20 * np.log10(np.sqrt(np.mean(sound ** 2)) + 1e-9):.0f} dB", fill=(255, 230, 120))
    (ROOT / "build").mkdir(exist_ok=True)
    sheet.save(ROOT / "build" / "launcher-sounds.png")


def main():
    global rng
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("names", nargs="*", metavar="SOUND", help=", ".join(SOUNDS))
    parser.add_argument("--sheet", action="store_true")
    args = parser.parse_args()
    if unknown := set(args.names) - set(SOUNDS):
        parser.error(f"no sound {unknown.pop()}")
    OUT.mkdir(parents=True, exist_ok=True)
    made = {}
    for number, (name, (make, loud, loops)) in enumerate(SOUNDS.items()):
        if args.names and name not in args.names:
            continue
        rng = np.random.default_rng(100 + number)       # the same again, whatever else is made
        rate, sound = LOOP_RATE if loops else RATE, make()
        if not loops:
            sound *= loud / np.abs(sound).max()
            quiet = np.nonzero(np.abs(sound).max(0) > 6e-4)[0][-1]
            fade = min(quiet, int(.05 * rate))
            sound = sound[:, :quiet + 1]
            sound[:, -fade:] *= np.linspace(1, 0, fade) ** 2
        made[name] = sound, rate
        write(OUT / f"{name}.wav", sound, rate)
        print(f"{name}: {sound.shape[1] / rate:.2f} s", flush=True)
    if args.sheet:
        picture(made)
    print(f"{sum(file.stat().st_size for file in OUT.glob('*.wav')) / 1e6:.1f} MB in {OUT}")


if __name__ == "__main__":
    main()
