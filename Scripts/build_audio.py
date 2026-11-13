"""Synthesise Stellar's ambient sounds and import them as looping sound waves under /Game/Audio.

Run with UnrealEditor-Cmd -run=pythonscript -script=<this file> -unattended -nullrhi.

Everything is generated here (no recorded or downloaded audio: the repository is public): mono,
48 kHz, 16-bit, each a seamless loop. Periodic parts (hums, clanks, gear teeth, gust cycles) use
frequencies with a whole number of cycles per loop; noise parts are generated a little longer and
crossfaded end-over-start. Levels are conservative (peaks -6 to -12 dBFS); the game sets the mix.

    SW_Wind       8 s  filtered noise, cutoff and level breathing with slow gusts, a faint whistle
    SW_Walker     4 s  38 Hz engine hum, low rumble, a heavy footfall every 2 s, metal clanks every 1 s
    SW_Drill      4 s  46 Hz hum with a gear whine, grinding noise pulsed by 11 cutter teeth per second
    SW_Refinery   4 s  50 Hz electrical hum, furnace roar with a slow flutter, a faint fan whine

Source WAVs go to Saved/Audio/Source. The game attaches attenuation and filters in code
(Game/Ambience).
"""

import math
import os
import random
import struct
import wave

SR = 48000
TWO_PI = 2.0 * math.pi


def db(v):
    return 10.0 ** (v / 20.0)


def noise(n, seed):
    r = random.Random(seed)
    return [r.uniform(-1.0, 1.0) for _ in range(n)]


def lowpass(x, fc, passes=1):
    a = math.exp(-TWO_PI * fc / SR)
    b = 1.0 - a
    for _ in range(passes):
        y = 0.0
        out = []
        for v in x:
            y = a * y + b * v
            out.append(y)
        x = out
    return x


def highpass(x, fc):
    lp = lowpass(x, fc)
    return [v - l for v, l in zip(x, lp)]


def bandpass(x, lo, hi):
    return highpass(lowpass(x, hi, 2), lo)


def loop_noise(make, seconds, seed, fade=0.4):
    """A noise layer that loops seamlessly: made longer by the fade, the tail mixed over the head."""
    n = int(seconds * SR)
    f = int(fade * SR)
    x = make(noise(n + f, seed))
    out = x[:n]
    for i in range(f):
        t = i / f
        out[i] = x[i] * math.sin(0.5 * math.pi * t) + x[n + i] * math.cos(0.5 * math.pi * t)
    return out


def tone(seconds, partials, am=None):
    """Sum of sines (freq, amp, phase); every freq must fit a whole number of cycles in the loop."""
    n = int(seconds * SR)
    out = [0.0] * n
    for f, a, p in partials:
        w = TWO_PI * f / SR
        for i in range(n):
            out[i] += a * math.sin(w * i + p)
    if am:
        for i in range(n):
            out[i] *= am(i / SR)
    return out


def add(dst, src, gain=1.0, at=0):
    for i, v in enumerate(src):
        j = at + i
        if j >= len(dst):
            break
        dst[j] += v * gain
    return dst


def normalise(x, peak_db):
    peak = max(abs(v) for v in x) or 1.0
    g = db(peak_db) / peak
    return [v * g for v in x]


def wind():
    secs = 8.0
    n = int(secs * SR)
    # Gust envelope, periodic over the 8 s loop (0.125 and 0.375 Hz).
    def gust(t):
        return 0.5 + 0.3 * math.sin(TWO_PI * 0.125 * t) + 0.2 * math.sin(TWO_PI * 0.375 * t + 1.3)

    def body(x):
        # A one-pole low-pass whose cutoff follows the gusts (250 to 900 Hz), updated every 64 samples.
        y = 0.0
        out = []
        a = b = 0.0
        for i, v in enumerate(x):
            if i % 64 == 0:
                g = gust((i % n) / SR)
                fc = 250.0 + 650.0 * g
                a = math.exp(-TWO_PI * fc / SR)
                b = 1.0 - a
            y = a * y + b * v
            out.append(y)
        return highpass(out, 40.0)

    rush = loop_noise(body, secs, 11)
    whistle = loop_noise(lambda x: bandpass(x, 800.0, 1000.0), secs, 12)
    out = [0.0] * n
    for i in range(n):
        g = gust(i / SR)
        out[i] = rush[i] * (0.35 + 0.65 * g ** 1.5) + whistle[i] * 0.6 * g * g
    return normalise(out, -12.0)


def clank(seed, length=0.4):
    """A struck steel plate: inharmonic partials decaying fast, plus a short bright transient."""
    r = random.Random(seed)
    n = int(length * SR)
    out = [0.0] * n
    for f, decay in ((320, 0.18), (547, 0.12), (893, 0.08), (1371, 0.06), (2110, 0.04)):
        f *= r.uniform(0.97, 1.03)
        a = r.uniform(0.35, 0.6)
        w = TWO_PI * f / SR
        for i in range(n):
            out[i] += a * math.exp(-i / (decay * SR)) * math.sin(w * i)
    burst = highpass(noise(int(0.015 * SR), seed + 1), 2000.0)
    return add(out, burst, 0.8)


def thud(seed, length=0.5):
    """A heavy footfall: a falling 52-to-38 Hz sine and a dull noise thump."""
    n = int(length * SR)
    out = []
    phase = 0.0
    for i in range(n):
        t = i / SR
        f = 38.0 + 14.0 * math.exp(-t / 0.08)
        phase += TWO_PI * f / SR
        out.append(math.exp(-t / 0.35) * math.sin(phase))
    thump = lowpass(noise(int(0.12 * SR), seed), 180.0, 2)
    for i in range(len(thump)):
        thump[i] *= math.exp(-i / (0.04 * SR))
    return add(out, thump, 2.5)


def walker():
    secs = 4.0
    n = int(secs * SR)
    hum = tone(secs, [(38.0 * h, 1.0 / h ** 1.2, 0.7 * h) for h in range(1, 7)],
               am=lambda t: 1.0 + 0.15 * math.sin(TWO_PI * 0.5 * t))
    rumble = loop_noise(lambda x: lowpass(x, 120.0, 2), secs, 21)
    out = [0.0] * n
    add(out, hum, 0.5)
    add(out, rumble, 1.6)
    for k, at in enumerate((0.0, 2.0)):
        add(out, thud(30 + k), 0.9, int(at * SR))
    for k, at in enumerate((0.25, 1.25, 2.25, 3.25)):
        add(out, clank(40 + k), 0.22, int(at * SR))
    return normalise(out, -6.0)


def drill():
    secs = 4.0
    n = int(secs * SR)
    hum = tone(secs, [(46.0 * h, 1.0 / h ** 1.1, 0.4 * h) for h in range(1, 6)] + [(46.0 * 7, 0.08, 0.0)])
    grind = loop_noise(lambda x: bandpass(x, 500.0, 1800.0), secs, 51)
    rumble = loop_noise(lambda x: lowpass(x, 90.0, 2), secs, 52)
    # 11 cutter teeth per second (44 per loop), each biting a little harder or softer.
    r = random.Random(53)
    teeth = [r.uniform(0.6, 1.0) for _ in range(44)]
    out = [0.0] * n
    add(out, hum, 0.45)
    add(out, rumble, 1.4)
    for i in range(n):
        t = i / SR
        tooth = int(t * 11.0) % 44
        pulse = max(0.0, math.sin(TWO_PI * 11.0 * t)) ** 2
        out[i] += grind[i] * 1.3 * (0.35 + 0.65 * pulse * teeth[tooth])
    # A few rock crunches, kept clear of the loop seam.
    for k in range(5):
        at = r.uniform(0.1, secs - 0.4)
        crunch = bandpass(noise(int(0.2 * SR), 60 + k), 300.0, 2500.0)
        for i in range(len(crunch)):
            crunch[i] *= math.exp(-i / (0.06 * SR))
        add(out, crunch, 0.8, int(at * SR))
    return normalise(out, -6.0)


def refinery():
    secs = 4.0
    n = int(secs * SR)
    hum = tone(secs, [(50.0, 1.0, 0.0), (100.0, 0.5, 0.3), (150.0, 0.25, 0.9), (200.0, 0.12, 1.7)])
    fan = tone(secs, [(1200.0, 1.0, 0.0)])
    roar = loop_noise(lambda x: lowpass(x, 300.0, 2), secs, 71)
    out = [0.0] * n
    for i in range(n):
        t = i / SR
        flutter = 0.75 + 0.25 * math.sin(TWO_PI * 0.75 * t)
        out[i] = 0.35 * hum[i] + 1.8 * roar[i] * flutter + 0.03 * fan[i]
    return normalise(out, -9.0)


def write_wav(path, samples):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(b''.join(struct.pack('<h', int(max(-1.0, min(1.0, v)) * 32767)) for v in samples))


SOUNDS = {
    'SW_Wind': wind,
    'SW_Walker': walker,
    'SW_Drill': drill,
    'SW_Refinery': refinery,
}


def main():
    import unreal

    project = unreal.Paths.project_dir()
    source = os.path.join(project, 'Saved', 'Audio', 'Source')
    only = os.environ.get('STELLAR_AUDIO_ONLY', '')
    tasks = []
    for name, make in SOUNDS.items():
        if only and name not in only.split(','):
            continue
        path = os.path.abspath(os.path.join(source, name + '.wav'))
        unreal.log('Stellar audio: synthesising ' + name)
        write_wav(path, make())
        task = unreal.AssetImportTask()
        task.set_editor_property('filename', path)
        task.set_editor_property('destination_path', '/Game/Audio')
        task.set_editor_property('destination_name', name)
        task.set_editor_property('automated', True)
        task.set_editor_property('replace_existing', True)
        task.set_editor_property('save', False)
        tasks.append((name, task))
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([t for _, t in tasks])
    for name, _ in tasks:
        asset = '/Game/Audio/' + name
        wave_asset = unreal.EditorAssetLibrary.load_asset(asset)
        if wave_asset is None:
            unreal.log_error('Stellar audio: import failed for ' + name)
            continue
        wave_asset.set_editor_property('looping', True)
        # Inaudible loops stop costing anything and restart when they become audible again.
        wave_asset.set_editor_property('virtualization_mode', unreal.VirtualizationMode.RESTART)
        unreal.EditorAssetLibrary.save_loaded_asset(wave_asset)
        unreal.log('Stellar audio: imported ' + asset)


if __name__ == '__main__':
    main()
