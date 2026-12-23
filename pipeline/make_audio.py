"""Collect the browser game's sounds and synthesise the ones it makes at run time: Saved/audio/*.wav

    python pipeline/make_audio.py [folder of the browser game]

Needs FFmpeg on PATH. The class voices come from a licensed library, so the imported copies stay out of git.
"""
import math
import random
import shutil
import struct
import subprocess
import sys
import wave
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
game = Path(sys.argv[1]) if len(sys.argv) > 1 else repo.parent / "tbs-threejs"
out = repo / "Saved/audio"
RATE = 44100

SAMPLES = {"walk0": "Player_Step_01", "walk1": "Player_Step_02", "run0": "Player_Run_01", "run1": "Player_Run_02",
           "jump": "Player_Whoosh_01", "attack": "Monster_Horned_Attack_01", "growl": "Monster_Horned_Hurt_02",
           "roar": "Monster_Horned_Roar_02", "fall": "Monster_Horned_Death_01", "impact": "Blood_Splat_04", "body": "Env_BodyFall_01"}
VOICES = {f"{who}-{take}": "Player_Death_05" if take == "death" else "Player_Hurt_01"
          for who in ("soldier", "mage", "martial", "medic") for take in ("hurt0", "hurt1", "hurt2", "death")}
VOICES["cast"] = "Player_Whoosh_01"
TRACKS = {"music": "battle8", "music2": "battle10", "roam": "roam"}


def pulse(track, kind, start, end, length, volume, delay=0.0, noise=random.Random(5)):
    """The browser's sound effect: a pitch sweep, or noise through a sweeping low-pass filter, fading out."""
    first, count = int(delay * RATE), int(length * RATE)
    track.extend([0.0] * max(0, first + count - len(track)))
    phase, x1, x2, y1, y2 = 0.0, 0.0, 0.0, 0.0, 0.0
    for i in range(count):
        t = i / count
        hz = min(start * (end / start) ** t, RATE * 0.45)
        gain = volume * (0.0001 / volume) ** t
        if kind == "noise":
            w = 2 * math.pi * hz / RATE
            alpha, c = math.sin(w) / 2 / 10 ** (1 / 20), math.cos(w)
            x = noise.uniform(-1, 1)
            y = ((1 - c) / 2 * x + (1 - c) * x1 + (1 - c) / 2 * x2 + 2 * c * y1 - (1 - alpha) * y2) / (1 + alpha)
            x2, x1, y2, y1 = x1, x, y1, y
            value = y
        else:
            phase += hz / RATE
            p = phase % 1
            value = {"sine": math.sin(2 * math.pi * p), "sawtooth": 2 * p - 1, "triangle": 1 - 4 * abs(p - 0.5)}[kind]
        track[first + i] += value * gain


def save(name, track):
    top = max(1.0, max(abs(v) for v in track))
    with wave.open(str(out / f"{name}.wav"), "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(RATE)
        f.writeframes(b"".join(struct.pack("<h", int(v / top * 32000)) for v in track))


RECIPES = {
    "shot_rifle": [("noise", 9000, 320, 0.34, 0.85), ("sine", 197, 40, 0.22, 0.55), ("noise", 1400, 130, 0.55, 0.33, 0.045)],
    "shot_pistol": [("noise", 11000, 750, 0.22, 0.76), ("sine", 300, 68, 0.2, 0.48)],
    "reload": [p for d in (0, 0.12, 0.72, 0.93, 1.02) for p in (("noise", 5200, 700, 0.13, 0.36, d), ("triangle", 720 if d < 0.5 else 1250, 220, 0.08, 0.17, d))],
    "shot_bolt": [("sawtooth", 1400, 95, 0.34, 0.25)],
    "shot_fire": [("noise", 550, 120, 0.68, 0.9)],
    "shot_round": [("noise", 6500, 450, 0.24, 0.8)],
    "clank": [("triangle", 720, 360, 0.18, 0.5), ("noise", 4200, 550, 0.22, 0.7)],
    "wreck": [("triangle", 720, 60, 0.7, 0.5), ("noise", 4200, 250, 0.55, 0.9), ("noise", 700, 90, 0.7, 0.6, 0.05)],
    "note_go": [("sine", hz, hz, 0.33, 0.3, i * 0.11) for i, hz in enumerate((440, 660))],
    "note_won": [("sine", hz, hz, 0.33, 0.3, i * 0.11) for i, hz in enumerate((440, 554, 659, 880))],
    "note_empty": [("sine", hz, hz, 0.33, 0.3, i * 0.11) for i, hz in enumerate((220, 155))],
    "chime": [("sine", 880, 880, 0.5, 0.3), ("sine", 1320, 1320, 0.6, 0.18, 0.09)],
    "slide": [("noise", 900, 300, 0.4, 0.4)],
}
out.mkdir(parents=True, exist_ok=True)
for name, parts in RECIPES.items():
    track = []
    for part in parts:
        pulse(track, *part)
    save(name, track)
for name, file in SAMPLES.items():
    shutil.copyfile(game / f"public/audio/{file}.wav", out / f"{name}.wav")
for name, fallback in VOICES.items():
    voice = game / f"public/local/{'Player_Cast_Fire_01' if name == 'cast' else name}.wav"
    shutil.copyfile(voice if voice.exists() else game / f"public/audio/{fallback}.wav", out / f"{name}.wav")
for name, file in TRACKS.items():
    track = game / f"public/local/{file}.mp3"
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", str(track if track.exists() else game / "public/audio/combat.mp3"),
                    "-ar", str(RATE), "-ac", "2", "-sample_fmt", "s16", str(out / f"{name}.wav")], check=True)
print(f"{len(list(out.glob('*.wav')))} sounds in {out}")
