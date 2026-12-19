"""Rancha sound set, made from scratch (synthesized here, no samples from anywhere).

Writes marimba/*.wav (48 kHz, 16-bit, mono) and marimba/pack.json: the sound pack Rancha ships.
Run: python3 -I make_marimba.py
With --preview TEMPLATE.html OUT.html it also writes a page to listen to them in a browser.

One family for everything: soft mallet notes (like a small wooden marimba) on the A major pentatonic
(A C# E F# B), so any two sounds that play together still sound right. Short, quiet, nothing sharp.
"""

import base64
import json
import os
import sys
import wave

import numpy as np

SR = 48000
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "marimba")
rng = np.random.default_rng(7)  # the same sounds every run


def t_of(d):
    return np.arange(int(SR * d)) / SR


def mallet(f, d, decay, bright=0.25, attack=0.002):
    """A soft struck note: the tone, plus the short bright partials of a wooden bar."""
    t = t_of(d)
    env = np.minimum(t / attack, 1.0) * np.exp(-t / decay)
    x = np.sin(2 * np.pi * f * t)
    x += bright * 0.5 * np.sin(2 * np.pi * f * 4.0 * t) * np.exp(-t / (decay * 0.25))
    x += bright * 0.15 * np.sin(2 * np.pi * f * 9.9 * t) * np.exp(-t / (decay * 0.1))
    return x * env


def sweep(f0, f1, d):
    """A tone that glides from f0 to f1."""
    k = t_of(d) / d
    ph = 2 * np.pi * np.cumsum(f0 * (f1 / f0) ** k) / SR
    return np.sin(ph) + 0.12 * np.sin(2 * ph)


def bell(d, power=1.0):
    return np.sin(np.pi * t_of(d) / d) ** power


def lowpass(x, fc):
    fc = np.broadcast_to(np.asarray(fc, float), x.shape)
    a = 1 - np.exp(-2 * np.pi * fc / SR)
    y = np.empty_like(x)
    s = 0.0
    for i in range(len(x)):
        s += a[i] * (x[i] - s)
        y[i] = s
    return y


def highpass(x, fc):
    return x - lowpass(x, fc)


def noise(d):
    return rng.standard_normal(int(SR * d))


def click(d=0.005, lo=1800, hi=6000):
    n = highpass(lowpass(noise(d), hi), lo)
    return n * np.exp(-t_of(d) / (d / 4))


def place(parts):
    """parts: (start seconds, signal, gain)."""
    end = max(int(s * SR) + len(x) for s, x, _ in parts)
    out = np.zeros(end)
    for s, x, g in parts:
        i = int(s * SR)
        out[i:i + len(x)] += g * x
    return out


_ir_t = t_of(0.2)
IR = lowpass(rng.standard_normal(len(_ir_t)) * np.exp(-_ir_t / 0.045), 5000)
IR /= np.sqrt(np.sum(IR ** 2))


def air(x, mix=0.12):
    """A small room around the sound."""
    wet = np.convolve(x, IR)
    out = np.zeros(len(wet))
    out[:len(x)] += x
    return out + mix * wet


def finish(x, db):
    x = np.asarray(x, float)
    x = x / (np.max(np.abs(x)) or 1.0)
    loud = np.nonzero(np.abs(x) > 10 ** (-60 / 20))[0]
    x = x[: loud[-1] + 1 if len(loud) else len(x)].copy()
    nf = min(int(0.008 * SR), len(x) // 4)
    x[-nf:] *= np.linspace(1, 0, nf)
    ni = int(0.0008 * SR)
    x[:ni] *= np.linspace(0, 1, ni)
    return x * 10 ** (db / 20)


# Notes (A major pentatonic)
A4, CS5, E5, FS5, A5, CS6, E6, FS6, A6 = 440, 554.4, 659.3, 740, 880, 1108.7, 1318.5, 1480, 1760
A3, E4, CS4 = 220, 329.6, 277.2


def s_tap():
    return finish(place([(0, mallet(E6, .12, .022, .15), 1), (0, click(.004), .25)]), -16)


def s_toggle_on():
    return finish(air(place([(0, mallet(A5, .2, .05, .2), .8), (.045, mallet(E6, .3, .07, .2), 1)])), -15)


def s_toggle_off():
    return finish(air(place([(0, mallet(E6, .2, .05, .2), .8), (.045, mallet(A5, .3, .06, .2), .9)])), -16)


def s_open():
    d = .12
    return finish(air(place([(0, sweep(520, 980, d) * bell(d, 1.5), .7),
                             (.07, mallet(E6, .25, .06, .1), .4)]), .18), -17)


def s_close():
    d = .11
    return finish(air(place([(0, sweep(980, 520, d) * bell(d, 1.5), .7),
                             (.06, mallet(E5, .2, .05, .1), .35)]), .15), -18)


def s_pop():
    t = t_of(.07)
    f = 600 + 800 * np.exp(-t / .012)
    x = np.sin(2 * np.pi * np.cumsum(f) / SR) * np.minimum(t / .001, 1) * np.exp(-t / .02)
    return finish(place([(0, x, 1), (0, click(.003, 2500, 8000), .15)]), -15)


def s_lift():
    return finish(place([(0, mallet(CS5, .15, .035, .1), 1), (.03, mallet(FS5, .15, .035, .1), .5),
                         (0, click(.005, 800, 4000), .2)]), -17)


def s_drop():
    t = t_of(.08)
    thump = np.sin(2 * np.pi * 110 * t) * np.exp(-t / .03)
    return finish(place([(0, mallet(E4, .18, .04, .3), .8), (0, thump, .6), (0, click(.004, 600, 3000), .3)]), -15)


def s_whoosh():
    d = .26
    k = t_of(d) / d
    fc = 400 + 3500 * np.sin(np.pi * k) ** 2
    x = lowpass(highpass(noise(d), 200), fc) * np.sin(np.pi * k) ** 2
    return finish(x, -20)


def s_success():
    return finish(air(place([(0, mallet(E5, .3, .25, .2), .8), (.075, mallet(A5, .35, .3, .2), .8),
                             (.15, mallet(E6, .7, .5, .25), 1)]), .2), -12)


def s_error():
    return finish(air(place([(0, mallet(E4, .3, .08, .05), 1), (0, mallet(E4 * 2, .2, .04, 0), .15),
                             (.11, mallet(CS4, .4, .1, .05), 1), (.11, mallet(CS4 * 2, .25, .05, 0), .15)])), -13)


def s_notify():
    return finish(air(place([(0, mallet(CS6, .6, .15, .3), .9), (.09, mallet(FS6, .7, .18, .3), .8)]), .2), -14)


def s_delete():
    t = t_of(.09)
    crumple = lowpass(noise(.09), 1500) * np.exp(-t / .03)
    t2 = t_of(.14)
    thud = sweep(260, 130, .14) * np.exp(-t2 / .05)
    return finish(place([(0, crumple, .5), (.01, thud, 1)]), -15)


def s_page():
    # Its own noise source, so adding it left every other sound exactly as it was.
    r = np.random.default_rng(11)
    d = .16
    k = t_of(d) / d
    fc = 1200 + 4000 * np.sin(np.pi * k) ** 2
    brush = lowpass(highpass(r.standard_normal(len(k)), 700), fc) * np.sin(np.pi * k) ** 1.5 * (1 - k) ** .5
    return finish(place([(0, brush, 1), (.09, mallet(FS6, .1, .02, .05), .12)]), -21)


def s_bp_move():
    return finish(place([(0, mallet(A6, .05, .010, .05), 1), (0, click(.003, 3000, 9000), .3)]), -19)


def s_bp_row():
    return finish(place([(0, mallet(CS6, .08, .016, .1), 1), (0, click(.003, 2000, 7000), .2)]), -18)


def s_bp_edge():
    t = t_of(.07)
    thud = np.sin(2 * np.pi * 150 * t) * np.exp(-t / .025)
    return finish(lowpass(place([(0, thud, 1), (0, mallet(A3, .08, .02, 0), .6)]), 2500), -16)


def s_bp_select():
    return finish(air(place([(0, mallet(A5, .35, .09, .25), .7), (0, mallet(E6, .35, .09, .25), .6),
                             (.05, mallet(A6, .4, .1, .2), .5)]), .2), -13)


def s_bp_back():
    return finish(air(place([(0, mallet(CS6, .15, .04, .15), .8), (.04, mallet(FS5, .2, .05, .15), .9)])), -15)


def s_bp_launch():
    d = .95
    t = t_of(d)
    rise = .55
    env = np.where(t < rise, (t / rise) ** 2, np.exp(-(t - rise) / .12))
    chord = sum(np.sin(2 * np.pi * f * (1 + .002 * i) * t) / (1 + i * .3)
                for i, f in enumerate([A4, CS5, E5, A5, CS6]))
    k = np.minimum(t / rise, 1)
    riser = lowpass(highpass(noise(d), 300), 500 + 5500 * k) * env
    return finish(air(place([(0, chord * env, 1), (0, riser, .25), (rise, mallet(A6, .5, .2, .3), .5)]), .3), -10)


def s_bp_enter():
    d = .5
    t = t_of(d)
    glide = sweep(A3, A5, d) * (t / d) ** 1.5
    return finish(air(place([(0, glide, .5), (.38, mallet(A4, .6, .25, .2), .5), (.38, mallet(E5, .6, .25, .2), .45),
                             (.38, mallet(A5, .7, .3, .25), .5)]), .3), -11)


def s_bp_exit():
    d = .45
    t = t_of(d)
    glide = sweep(A5, A3, d) * np.exp(-t / .15)
    return finish(air(place([(0, mallet(A5, .4, .15, .2), .6), (0, glide, .5)]), .25), -13)


def s_queue_add():
    # A short rising pair: "added to the queue"
    return finish(air(place([(0, mallet(E5, .18, .05, .2), .8), (.065, mallet(A5, .22, .06, .2), 1),
                             (0, click(.003, 2500, 7000), .12)]), .18), -15)


def s_queue_move():
    # A soft wooden step: a song moved one place up or down in the queue
    return finish(air(place([(0, mallet(A5, .1, .025, .12), .9), (.03, mallet(CS6, .12, .03, .12), .7),
                             (0, click(.003, 1500, 5000), .12)]), .12), -17)


# id, maker, group, Persian: when it plays
SOUNDS = [
    ("tap", s_tap, "desk", "کلیک روی دکمهها، تبها و آیتمهای منو"),
    ("toggle_on", s_toggle_on, "desk", "روشن کردن یک سوییچ یا تیک زدن"),
    ("toggle_off", s_toggle_off, "desk", "خاموش کردن یک سوییچ یا برداشتن تیک"),
    ("open", s_open, "desk", "باز شدن منوی راستکلیک، پنجره (Dialog) یا پنل"),
    ("close", s_close, "desk", "بسته شدن منو، پنجره یا پنل"),
    ("pop", s_pop, "desk", "افزودن به علاقهمندیها و کارهای کوچک روی کارت"),
    ("lift", s_lift, "desk", "برداشتن یک کارت برای جابهجایی (Drag)"),
    ("drop", s_drop, "desk", "رها کردن کارت در جای جدید"),
    ("whoosh", s_whoosh, "desk", "رفتن به یک صفحه یا بخش دیگر"),
    ("delete", s_delete, "desk", "حذف یک آیتم"),
    ("success", s_success, "desk", "تمام شدن یک دانلود یا Import"),
    ("notify", s_notify, "desk", "چیزی که باید دیده شود (یک پیغام یا بهروزرسانی)"),
    ("error", s_error, "desk", "خطا: دانلود ناموفق، فایلی که پیدا نشد"),
    ("page", s_page, "desk", "ورق زدن صفحه در مانگاخوان"),
    ("bp_move", s_bp_move, "bp", "حرکت انتخاب بین کارتها (اسکرول با دسته یا کیبورد)"),
    ("bp_row", s_bp_row, "bp", "رفتن به ردیف یا قفسهٔ بالا و پایین"),
    ("bp_edge", s_bp_edge, "bp", "رسیدن به ته لیست (دیگر جلوتر نمیرود)"),
    ("bp_select", s_bp_select, "bp", "تأیید (دکمهٔ A) و باز کردن یک آیتم"),
    ("bp_back", s_bp_back, "bp", "برگشت (دکمهٔ B)"),
    ("bp_launch", s_bp_launch, "bp", "اجرای بازی"),
    ("bp_enter", s_bp_enter, "bp", "ورود به Big Picture"),
    ("bp_exit", s_bp_exit, "bp", "خروج از Big Picture"),
    ("queue_add", s_queue_add, "desk", "اضافه شدن آهنگ به صف پخش (Queue)"),
    ("queue_move", s_queue_move, "desk", "بالا یا پایین بردن آهنگ در صف پخش"),
]


def wav_bytes(x):
    import io
    buf = io.BytesIO()
    with wave.open(buf, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype("<i2").tobytes())
    return buf.getvalue()


def main():
    os.makedirs(OUT, exist_ok=True)
    cards = []
    files = {}
    for sid, make, group, when in SOUNDS:
        data = wav_bytes(make())
        with open(os.path.join(OUT, sid + ".wav"), "wb") as f:
            f.write(data)
        files[sid] = sid + ".wav"
        ms = int((len(data) - 44) / 2 / SR * 1000)
        cards.append({"id": sid, "group": group, "when": when, "ms": ms,
                      "src": "data:audio/wav;base64," + base64.b64encode(data).decode()})
    pack = {"format": 1, "name": "Soft Marimba", "author": "Rancha",
            "description": "Soft wooden notes on one scale: short, quiet, and never out of tune with each other.",
            "sounds": files}
    with open(os.path.join(OUT, "pack.json"), "w", encoding="utf-8") as f:
        json.dump(pack, f, indent=2)
        f.write("\n")
    if len(sys.argv) == 4 and sys.argv[1] == "--preview":
        with open(sys.argv[2], encoding="utf-8") as f:
            page = f.read().replace("/*SOUNDS*/[]", json.dumps(cards, ensure_ascii=False))
        with open(sys.argv[3], "w", encoding="utf-8") as f:
            f.write(page)
    print(len(cards), "sounds")


if __name__ == "__main__":
    main()
