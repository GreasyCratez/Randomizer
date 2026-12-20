#!/usr/bin/env python3
"""make_skin.py - Randomizer "Nebula" skin: three tabs. RAND is one huge Randomize orb floating in a nebula; MENU
holds Delay / Reverb / Recall / Style / Volume and MIXER the four track strips (filter, freq, pan, volume), both on
frosted glass panes with glass knobs the nebula shows through.

Run from the SDK root. The first time, a normal build must have generated the base kit skin from ui.json:

    python tools/build.py plugins/Randomizer          (writes the base kit widgets into build/.../Plugin Skins)
    python plugins/Randomizer/tools/make_skin.py      (writes plugins/Randomizer/skins/: the final TUI.json, Q-Links.json, PNGs)
    python tools/build.py plugins/Randomizer          (a skins/ folder is used as it is)

It can be run again at any time: it starts from its own last TUI.json and replaces only its own parts.
Needs numpy, scipy and Pillow. Everything is drawn here; no photograph is used.
"""
import json, math, os, shutil, sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
from scipy.ndimage import gaussian_filter, map_coordinates

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.dirname(os.path.dirname(PROJ))
sys.path.insert(0, os.path.join(SDK, "tools"))
import skin_art as A                                                   # noqa: E402
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gc_mark                                                         # noqa: E402

BASE = os.path.join(PROJ, "build", "GreasyCratez - VST - Randomizer", "Plugin Skins")
OUT = os.path.join(PROJ, "skins")
FONT = os.path.join(HERE, "fonts")
W, H = 1280, 628
F32 = np.float32

# the skin's three lights: cyan -> violet -> pink. Every control runs through them.
CYAN, VIOLET, PINK = (70, 215, 255), (150, 120, 255), (255, 110, 200)


# ---- small tools -------------------------------------------------------------------------------------------------
def fbm(w, h, base=3, octaves=6, gain=0.52, seed=0):
    r = np.random.default_rng(seed)
    out = np.zeros((h, w), F32)
    amp, tot = 1.0, 0.0
    for o in range(octaves):
        gw, gh = base * 2 ** o + 2, int(base * 2 ** o * h / w) + 2
        g = r.random((gh, gw)).astype(F32)
        out += amp * np.asarray(Image.fromarray(g, "F").resize((w, h), Image.BICUBIC))
        tot += amp
        amp *= gain
    lo, hi = np.percentile(out, 1), np.percentile(out, 99)
    return np.clip((out - lo) / (hi - lo), 0, 1)


def smooth(x, a, b):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def sample(tex, x, y):
    return map_coordinates(tex, [y, x], order=1, mode="mirror")


def ramp(t, stops):
    """Colour ramp: stops = [(pos, (r, g, b)), ...]; t an array in 0..1. Returns (..., 3) in 0..255."""
    t = np.clip(t, 0, 1)
    out = np.zeros(t.shape + (3,), F32)
    for (p0, c0), (p1, c1) in zip(stops, stops[1:]):
        k = np.clip((t - p0) / (p1 - p0), 0, 1)[..., None]
        seg = ((t >= p0) & (t <= p1))[..., None]
        out = np.where(seg, np.array(c0, F32) * (1 - k) + np.array(c1, F32) * k, out)
    return out


LIGHTS = [(0.0, CYAN), (0.5, VIOLET), (1.0, PINK)]


def font(size, weight=500):
    f = ImageFont.truetype(os.path.join(FONT, "Jura-VF.ttf"), int(size))
    f.set_variation_by_axes([weight])
    return f


def spaced(d, xy, text, f, fill, spacing):
    widths = [d.textlength(c, font=f) for c in text]
    x, y = xy
    x -= (sum(widths) + spacing * (len(text) - 1)) / 2
    for c, wd in zip(text, widths):
        d.text((x, y), c, font=f, fill=fill, anchor="lm")
        x += wd + spacing


class Paint:
    """A small premultiplied-alpha painter, drawn k times oversize and box-filtered down, so thin arcs and glows
    come out smooth and transparent edges carry no dark fringe."""

    def __init__(self, w, h, k=3):
        self.w, self.h, self.k = w, h, k
        yy, xx = np.mgrid[0:h * k, 0:w * k].astype(F32)
        self.x, self.y = (xx + 0.5) / k, (yy + 0.5) / k             # in final pixels
        self.rgb = np.zeros((h * k, w * k, 3), F32)                # premultiplied, 0..255
        self.a = np.zeros((h * k, w * k), F32)

    def over(self, colour, alpha):
        alpha = np.clip(alpha, 0, 1)
        col = np.asarray(colour, F32)
        self.rgb = self.rgb * (1 - alpha[..., None]) + col * alpha[..., None]
        self.a = self.a * (1 - alpha) + alpha

    def add(self, colour, amount):
        """Light: brightens what is there and shows on its own over the background."""
        amount = np.clip(amount, 0, 1)
        self.rgb += np.asarray(colour, F32) * amount[..., None]
        self.a = np.maximum(self.a, amount)

    def edge(self, dist):
        """Coverage of a shape from its signed distance in final pixels (positive inside)."""
        return np.clip(dist * self.k + 0.5, 0, 1)

    def blur(self, mask, px):
        return gaussian_filter(mask, px * self.k)

    def image(self):
        k = self.k
        rgb = self.rgb.reshape(self.h, k, self.w, k, 3).mean((1, 3))
        a = np.clip(self.a.reshape(self.h, k, self.w, k).mean((1, 3)), 0, 1)
        rgb = np.where(a[..., None] > 1e-4, rgb / np.maximum(a[..., None], 1e-4), 0)
        out = np.dstack([np.clip(rgb, 0, 255), a * 255]).astype(np.uint8)
        return Image.fromarray(out, "RGBA")


# ---- the nebula --------------------------------------------------------------------------------------------------
def nebula_field():
    """The sky itself, no lettering: twice-warped noise for the gas, dust lanes with lit edges, a hot core behind
    the orb, and stars that thin out where the gas is thick."""
    s = 2
    w, h = W * s, H * s
    yy, xx = np.mgrid[0:h, 0:w].astype(F32)
    u, v = xx / w, yy / h
    T = [fbm(w, h, 3, 8, 0.56, seed) for seed in (11, 23, 37, 51, 64, 78)]
    amp = 135.0 * s
    qx, qy = sample(T[0], xx, yy) - 0.5, sample(T[1], xx, yy) - 0.5
    rx = sample(T[2], xx + amp * qx, yy + amp * qy) - 0.5
    ry = sample(T[3], xx + amp * qx + 90, yy + amp * qy + 40) - 0.5
    f = sample(T[4], xx + 1.4 * amp * rx, yy + 1.4 * amp * ry)          # the gas
    g = sample(T[5], xx + 1.2 * amp * ry + 300, yy - 1.2 * amp * rx + 100)  # its temperature
    fine = sample(T[1], xx * 1.0 + 2.2 * amp * rx + 700, yy + 2.2 * amp * ry + 200)

    aspect = w / h
    core = np.exp(-(((u - 0.5) * aspect) ** 2 + (v - 0.47) ** 2) / (2 * 0.24 ** 2))
    # the cloud sweeps from the lower left up to the upper right; the far corners fall away to open space
    band = np.exp(-((v - (0.86 - 0.62 * u)) / 0.36) ** 2)
    dens = smooth(f * 0.66 + band * 0.36 + core * 0.24, 0.34, 1.02)

    temp = np.clip(g * 0.55 + core * 0.42 + (u - 0.5) * 0.42 + 0.12, 0, 1)
    pal = ramp(temp, [(0.0, (8, 96, 150)), (0.28, (20, 150, 205)), (0.48, (58, 70, 220)), (0.66, (150, 64, 226)),
                      (0.83, (244, 72, 150)), (1.0, (255, 196, 150))]) / 255.0
    img = np.zeros((h, w, 3), F32)
    img += np.array([0.012, 0.016, 0.055], F32) * (1.2 - 0.6 * v)[..., None]             # deep space
    img += (smooth(T[0], 0.2, 0.9) * 0.05)[..., None] * np.array([0.35, 0.3, 1.0], F32)  # faint violet haze
    gas = (dens ** 1.7 * 1.5)[..., None] * pal
    img += gas * 0.8 + gaussian_filter(gas, (16 * s, 16 * s, 0)) * 0.55     # gas glows: soft light around every cloud
    # filaments: bright threads where the noise folds over
    ridge = gaussian_filter((1 - np.abs(2 * fine - 1)) ** 5, 1.2 * s) * dens ** 1.5
    img += (ridge * 0.32)[..., None] * (pal * 0.5 + np.array([0.6, 0.55, 0.7], F32))
    # dust lanes swallow the light; their edges catch it, warm
    dust = smooth(sample(T[3], xx + 1.6 * amp * qx + 500, yy + 1.6 * amp * qy), 0.46, 0.86) * smooth(band + core, 0.15, 0.7)
    dust *= 1 - 0.85 * smooth(core, 0.55, 0.95)                         # keep the heart clear
    gy, gx = np.gradient(gaussian_filter(dust, 9 * s))
    lit = np.clip(np.hypot(gx, gy) * 60 * s, 0, 1) * dens
    img *= (1 - 0.8 * dust)[..., None]
    img += (lit * 0.3)[..., None] * np.array([1.0, 0.62, 0.36], F32)
    # the heart of it, behind the orb
    img += (core ** 2.2 * 0.5)[..., None] * np.array([0.75, 0.5, 1.0], F32)

    # stars
    r = np.random.default_rng(7)
    clear = (1 - 0.75 * dens) * (1 - 0.8 * dust)
    stars = np.zeros((h, w, 3), F32)
    n = 5200
    sx, sy = (r.random(n) * w).astype(int), (r.random(n) * h).astype(int)
    b = 0.08 + 2.4 * r.random(n) ** 7
    tint = ramp(r.random(n), [(0, (170, 200, 255)), (0.6, (255, 250, 240)), (1, (255, 205, 170))]) / 255.0
    np.add.at(stars, (sy, sx), tint * (b * clear[sy, sx])[:, None])
    stars = stars + gaussian_filter(stars, (0.8 * s, 0.8 * s, 0)) * 3.0
    big = Image.new("RGB", (w, h), (0, 0, 0))
    bd = ImageDraw.Draw(big)
    spikes = Image.new("RGB", (w, h), (0, 0, 0))
    sd = ImageDraw.Draw(spikes)
    for i in range(46):
        x, y = r.random() * w, r.random() * h
        if ((x / w - 0.5) * aspect) ** 2 + (y / h - 0.47) ** 2 < 0.30 ** 2:   # none under the orb
            continue
        c = tuple(int(q) for q in ramp(np.array(r.random()), [(0, (190, 215, 255)), (0.6, (255, 255, 255)), (1, (255, 215, 190))]))
        rad = (0.9 + 2.0 * r.random() ** 2) * s
        bd.ellipse([x - rad, y - rad, x + rad, y + rad], fill=c)
        if i % 3 == 0:
            ln = rad * (7 + 9 * r.random())
            for ang in (0.0, 90.0, 45.0, 135.0):
                l2 = ln * (1.0 if ang in (0.0, 90.0) else 0.38)
                ca, sa = math.cos(math.radians(ang)), math.sin(math.radians(ang))
                sd.line([x - ca * l2, y - sa * l2, x + ca * l2, y + sa * l2], fill=tuple(q // 2 for q in c), width=1)
    bigf = np.asarray(big, F32) / 255.0
    spk = np.asarray(spikes.filter(ImageFilter.GaussianBlur(0.7 * s)), F32) / 255.0
    stars += bigf * 1.6 + gaussian_filter(bigf, (2.2 * s, 2.2 * s, 0)) * 5.0 + gaussian_filter(bigf, (7 * s, 7 * s, 0)) * 3.5 + spk * 1.3
    img += stars

    # bloom, tone map, a little more colour, vignette
    img += gaussian_filter(np.clip(img - 0.55, 0, None), (22 * s, 22 * s, 0)) * 0.55
    img = 1 - np.exp(-img * 1.55)
    img = img * img * (3 - 2 * img) * 0.4 + img * 0.6
    lum = img.mean(-1, keepdims=True)
    img = np.clip(lum + (img - lum) * 1.22, 0, 1)
    vig = 1 - 0.62 * smooth(np.hypot((u - 0.5) * 1.9, (v - 0.5) * 1.9), 0.62, 1.35)
    img *= vig[..., None]
    img = img.reshape(H, s, W, s, 3).mean((1, 3))
    img = img * 255 + (np.random.default_rng(3).random((H, W, 1)) - 0.5) * 1.4          # dither: no banding
    return np.clip(img, 0, 255).astype(np.uint8)


def nebula(field):
    im = Image.fromarray(field, "RGB").convert("RGBA")
    t = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    spaced(ImageDraw.Draw(t), (W / 2, 36), "RANDOMIZER", font(26, 500), (236, 232, 255, 190), 18)
    im = Image.alpha_composite(im, t.filter(ImageFilter.GaussianBlur(6)))
    im = Image.alpha_composite(im, t)
    gc_mark.stamp(im, 28, H - 84, 160, (236, 232, 255, 200))         # the Greasy.wtf mark, bottom left
    return im.convert("RGB")


# ---- the orb -----------------------------------------------------------------------------------------------------
def orb(on):
    """A glass world with a small galaxy turning inside it, a thin tilted ring and one moon."""
    S, R = 440, 148
    p = Paint(S, S, 2)
    c = S / 2
    dx, dy = p.x - c, p.y - c
    r = np.hypot(dx, dy)
    u, v = dx / R, dy / R
    rr = np.clip(r / R, 0, 1)
    z = np.sqrt(1 - rr * rr)
    inside = p.edge(R - r)
    side = smooth(u * 0.6 + v * 0.8, -0.7, 0.8)                         # 0 upper left ... 1 lower right
    gain = 1.0 if not on else 1.3

    # halo: the orb lights the gas around it
    fade = 1 - smooth(r, 176, 219)
    halo = np.exp(-np.maximum(r - R, 0) / (20.0 if not on else 34.0)) * fade
    hcol = np.array(VIOLET, F32) * (1 - side[..., None]) + np.array(PINK, F32) * side[..., None]
    p.add(hcol, halo * (0.5 if not on else 0.85) * (1 - inside))

    # the ring: a tilted ellipse; its far half goes behind the sphere
    tilt = math.radians(-8)
    xr = dx * math.cos(tilt) + dy * math.sin(tilt)
    yr = -dx * math.sin(tilt) + dy * math.cos(tilt)
    ra, rb = 208.0, 64.0
    e = np.hypot(xr / ra, yr / rb)
    ey, ex = np.gradient(e)
    dist = np.abs(e - 1) / np.maximum(np.hypot(ex, ey) * p.k, 1e-6)      # final pixels from the ring line
    ring = np.clip(1.15 - dist, 0, 1) * fade
    rglow = np.exp(-(dist / 5.0) ** 2) * fade
    rcol = ramp(smooth(xr / ra, -1, 1), LIGHTS)
    front = (yr > 0).astype(F32)
    ra_ = 0.55 if not on else 0.95

    def draw_ring(mask):
        p.add(rcol, rglow * mask * 0.35 * ra_)
        p.add((235, 240, 255), ring * mask * ra_)

    draw_ring(1 - front)

    # the sphere: looking into glass, the middle is magnified and the galaxy winds toward the core
    m = 0.5 + 0.5 * rr
    pu, pv = u * m, v * m
    rad = np.hypot(pu, pv)
    th = np.arctan2(pv, pu)
    tw = th + 2.6 * (1 - rad)
    n = S * p.k
    N1, N2 = fbm(n, n, 3, 6, 0.55, 91), fbm(n, n, 4, 6, 0.55, 5)
    sxn, syn = n / 2 + rad * np.cos(tw) * n * 0.46, n / 2 + rad * np.sin(tw) * n * 0.46
    n1, n2 = sample(N1, sxn, syn), sample(N2, sxn + 40, syn - 25)
    arm = 0.5 + 0.5 * np.cos(2 * th - 8.5 * rad + n2 * 3.2)
    dens = smooth(n1 * 0.62 + arm * 0.5, 0.42, 0.98)
    t = np.clip(n2 * 0.42 + (1 - rad) * 0.62, 0, 1)
    pal = ramp(t, [(0.0, (26, 30, 120)), (0.3, (40, 130, 220)), (0.52, (120, 64, 232)), (0.74, (242, 70, 168)),
                   (1.0, (255, 214, 200))])
    col = np.array([13, 9, 46], F32) + dens[..., None] ** 1.3 * pal * 1.05
    col += (np.exp(-rad * rad / 0.035) * 235 * gain)[..., None] * np.array([1.0, 0.9, 0.95], F32)   # the core
    col += (np.exp(-rad * rad / 0.2) * 70 * gain)[..., None] * np.array([1.0, 0.55, 0.85], F32)
    col *= ((0.42 + 0.58 * z) * gain)[..., None]                       # the glass darkens toward its edge
    fres = (1 - z) ** 2.4
    rim = np.array(PINK, F32) * (1 - side[..., None]) + np.array(CYAN, F32) * side[..., None]
    col += (fres * (1.05 if not on else 1.35))[..., None] * rim
    col += (np.exp(-(((u + 0.36) / 0.40) ** 2 + ((v + 0.50) / 0.22) ** 2)) * 62)[..., None]          # sky reflection
    col += (np.exp(-(((u + 0.47) / 0.06) ** 2 + ((v + 0.50) / 0.045) ** 2)) * 190)[..., None]        # glint
    if on:
        col = col + (255 - col) * 0.14
    p.over(np.clip(col, 0, 255), inside)

    draw_ring(front)
    # the moon, on the near side of the ring
    ma = math.radians(118)
    mx, my = ra * math.cos(ma), rb * math.sin(ma)
    mxx, myy = c + mx * math.cos(tilt) - my * math.sin(tilt), c + mx * math.sin(tilt) + my * math.cos(tilt)
    md = np.hypot(p.x - mxx, p.y - myy)
    p.add(PINK, np.exp(-(md / 9.0) ** 2) * 0.7)
    p.over((255, 250, 255), p.edge(4.2 - md))

    im = p.image()
    lab = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    spaced(ImageDraw.Draw(lab), (c, c - 8), "RANDOMIZE", font(31, 600), (255, 255, 255, 255), 9)
    shadow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    spaced(ImageDraw.Draw(shadow), (c, c - 6), "RANDOMIZE", font(31, 600), (10, 4, 40, 230), 9)
    im = Image.alpha_composite(im, shadow.filter(ImageFilter.GaussianBlur(7)))
    im = Image.alpha_composite(im, shadow.filter(ImageFilter.GaussianBlur(3)))
    return Image.alpha_composite(im, lab)


# ---- glass controls ----------------------------------------------------------------------------------------------
KNOB, FRAMES = 100, 127


def knob_strip(bipolar=False):
    """A lens of clear glass inside a ring of light. Nothing solid: the nebula shows through the glass, the ring
    fills cyan -> violet -> pink, and a small star rides its end. Bipolar: the ring grows both ways from the top."""
    p0 = Paint(KNOB, KNOB, 3)
    c = KNOB / 2
    dx, dy = p0.x - c, p0.y - c
    r = np.hypot(dx, dy)
    a = ((np.degrees(np.arctan2(dy, dx)) - 135) % 360) / 270.0          # 0..1 along the sweep, > 1 in the gap
    RA, RG = 42.0, 30.0
    acol = ramp(np.where(a > 1.166, 0, a), LIGHTS)                     # the gap's first half belongs to the start
    light = np.clip((-dx - dy) / np.maximum(r, 1e-3) * 0.35 + 0.5, 0, 1)   # lit from the upper left

    def cap(t, rad):
        ang = math.radians(135 + 270 * t)
        return rad - np.hypot(dx - RA * math.cos(ang), dy - RA * math.sin(ang))

    def band(r0, wd):
        return p0.edge(wd / 2 - np.abs(r - r0))

    track = np.maximum(band(RA, 2.0) * (a <= 1), np.maximum(p0.edge(cap(0, 1.0)), p0.edge(cap(1, 1.0))))
    glass = p0.edge(RG - r)
    frames = []
    for i in range(FRAMES):
        t = i / (FRAMES - 1)
        tc = tuple(float(q) for q in ramp(np.array(t), LIGHTS))
        p = Paint.__new__(Paint)
        p.w, p.h, p.k, p.x, p.y = KNOB, KNOB, 3, p0.x, p0.y
        p.rgb, p.a = np.zeros_like(p0.rgb), np.zeros_like(p0.a)
        # glass: barely there in the middle, a little denser at the edge, tinted by the value
        p.over((10, 8, 34), glass * (0.20 + 0.26 * (r / RG) ** 2))
        p.add(tc, glass * np.exp(-(r / 20.0) ** 2) * (0.05 + 0.20 * t))
        p.add((215, 225, 255), band(RG - 0.6, 1.3) * (0.16 + 0.50 * light ** 1.5))                     # rim of the lens
        p.add((255, 255, 255), glass * np.exp(-(((dx + 9) / 13.0) ** 2 + ((dy + 14) / 6.0) ** 2)) * 0.20)   # reflection
        p.add((225, 228, 255), track * 0.20)
        # the lit part of the ring
        S = 270 * math.pi / 180 * RA * p.k
        if bipolar:
            lo, hi = min(t, 0.5), max(t, 0.5)
            along = np.clip((hi - a) * S + 0.5, 0, 1) * np.clip((a - lo) * S + 0.5, 0, 1) * (a <= 1)
        else:
            along = np.clip((t - a) * S + 0.5, 0, 1) * (a <= 1)
        arc = np.maximum(band(RA, 4.6) * along, p.edge(cap(0.5 if bipolar else 0, 2.3)))
        arc = np.maximum(arc, p.edge(cap(t, 2.3)))
        p.add(acol, p.blur(arc, 3.6) * 0.95)
        p.over(acol, arc)
        p.add((255, 255, 255), np.maximum(band(RA, 1.3) * along, 0) * 0.55)
        # the star at the end of the ring, and its twin on the glass
        ang = math.radians(135 + 270 * t)
        for rad, core, glow in ((RA, 3.3, 7.0), (19.0, 2.4, 5.5)):
            d = np.hypot(dx - rad * math.cos(ang), dy - rad * math.sin(ang))
            p.add(tc, np.exp(-(d / glow) ** 2) * 0.8)
            p.over((255, 255, 255), p.edge(core - d))
        frames.append(p.image())
    return frames


def fader_strip():
    w, h = 248, 48
    p0 = Paint(w, h, 3)
    x0, x1, cy = 18.0, w - 18.0, h / 2
    dy = p0.y - cy
    xc = np.clip(p0.x, x0, x1)
    dline = np.hypot(p0.x - xc, dy)                                     # distance to the track line
    pos = (p0.x - x0) / (x1 - x0)
    lcol = ramp(pos, LIGHTS)
    frames = []
    for i in range(FRAMES):
        t = i / (FRAMES - 1)
        tc = tuple(float(q) for q in ramp(np.array(t), LIGHTS))
        hx = x0 + (x1 - x0) * t
        p = Paint.__new__(Paint)
        p.w, p.h, p.k, p.x, p.y = w, h, 3, p0.x, p0.y
        p.rgb, p.a = np.zeros_like(p0.rgb), np.zeros_like(p0.a)
        p.add((225, 228, 255), p.edge(1.1 - dline) * 0.22)
        xf = np.clip(p0.x, x0, hx)
        dfill = np.hypot(p0.x - xf, dy)
        fill = p.edge(2.3 - dfill)
        p.add(lcol, p.blur(fill, 3.2) * 0.9)
        p.over(lcol, fill)
        d = np.hypot(p0.x - hx, dy)
        p.add(tc, np.exp(-(d / 13.0) ** 2) * 0.75)
        p.over((14, 10, 44), p.edge(10.5 - d) * 0.55)                    # a small glass bead
        p.add((225, 232, 255), p.edge(1.3 / 2 - np.abs(d - 10.0)) * 0.85)
        p.over((255, 255, 255), p.edge(3.6 - d))
        frames.append(p.image())
    return frames


def toggle(on):
    w, h = 84, 68
    p = Paint(w, h, 3)
    pw, ph = 66.0, 34.0
    cx, cy = w / 2, h / 2
    xc = np.clip(p.x, cx - pw / 2 + ph / 2, cx + pw / 2 - ph / 2)
    d = np.hypot(p.x - xc, p.y - cy)
    body = p.edge(ph / 2 - d)
    lcol = ramp((p.x - (cx - pw / 2)) / pw, LIGHTS)
    if on:
        p.add(lcol, p.blur(body, 4.0) * 0.55)
        p.over(lcol * 0.62 + np.array([10, 8, 34], F32) * 0.38, body * 0.82)
    else:
        p.over((10, 8, 34), body * 0.34)
    p.add((225, 232, 255), p.edge(1.3 / 2 - np.abs(d - (ph / 2 - 0.7))) * (0.85 if on else 0.42))
    bx = cx + (pw / 2 - ph / 2) * (1 if on else -1)
    bd = np.hypot(p.x - bx, p.y - cy)
    if on:
        p.add((255, 255, 255), np.exp(-(bd / 14.0) ** 2) * 0.55)
    p.over((255, 255, 255) if on else (176, 180, 214), p.edge(11.0 - bd))
    return p.image()


def pill(label, on):
    w, h = 180, 58
    p = Paint(w, h, 3)
    pw, ph = 168.0, 46.0
    cx, cy = w / 2, h / 2
    xc = np.clip(p.x, cx - pw / 2 + ph / 2, cx + pw / 2 - ph / 2)
    d = np.hypot(p.x - xc, p.y - cy)
    body = p.edge(ph / 2 - d)
    lcol = ramp((p.x - (cx - pw / 2)) / pw, LIGHTS)
    p.add(lcol, p.blur(body, 4.0) * (0.25 if not on else 0.6) * (1 - body))
    if on:
        p.over(lcol * 0.5 + np.array([12, 9, 40], F32) * 0.5, body * 0.85)
    else:
        p.over((12, 9, 40), body * 0.5)
    p.add((255, 255, 255), body * np.clip((cy - p.y) / ph, 0, 1) * 0.16)       # light on the upper half
    edge = p.edge(1.5 / 2 - np.abs(d - (ph / 2 - 0.8)))
    p.over(lcol * 0.45 + 255 * 0.55, edge * (0.8 if not on else 1.0))
    im = p.image()
    lab = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    spaced(ImageDraw.Draw(lab), (cx + 1, cy), label, font(24, 700), (255, 255, 255, 255), 7)
    return Image.alpha_composite(im, lab)


# ---- the menu: the same sky, out of focus, behind panes of glass -------------------------------------------------
def veil(field, heads, last_rows):
    sky = Image.fromarray(field, "RGB").filter(ImageFilter.GaussianBlur(26))
    a = np.asarray(sky, F32) * 0.56 + np.array([5, 5, 18], F32)
    a += (np.random.default_rng(4).random((H, W, 1)) - 0.5) * 1.4
    im = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), "RGB").convert("RGBA")
    k = 3
    glass = Image.new("RGBA", (W * k, H * k), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glass)
    rects = []
    for col in range(4):
        x, y, w, h = A.column_rect(col, 0, last_rows[col])
        rects.append((x, y, w, h))
        box = [x * k, y * k, (x + w) * k, (y + h) * k]
        gd.rounded_rectangle(box, radius=24 * k, fill=(8, 6, 30, 78), outline=(200, 210, 255, 64), width=int(1.5 * k))
        # light catching the top edge of the pane
        gd.arc([box[0], box[1], box[0] + 48 * k, box[1] + 48 * k], 180, 270, fill=(255, 255, 255, 120), width=int(1.5 * k))
        gd.line([box[0] + 24 * k, box[1] + k * 0.75, box[2] - 24 * k, box[1] + k * 0.75], fill=(255, 255, 255, 120), width=int(1.5 * k))
    im = Image.alpha_composite(im, glass.resize((W, H), Image.LANCZOS))
    t = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    td = ImageDraw.Draw(t)
    for (x, y, w, h), head in zip(rects, heads):
        spaced(td, (x + w / 2, y - 16), head, font(22, 700), (226, 222, 255, 255), 6 if len(head) < 10 else 3)
    return Image.alpha_composite(im, t).convert("RGB")


# ---- TUI ---------------------------------------------------------------------------------------------------------
def bounds(rect, hw="No", handles=None):
    b = {"version": 2 if handles else 1, "acceptsHWFocus": hw, "showWhenDataModelInvalid": "Show",
         "whenVisible": "Always", "boundsType": "Absolute", "bounds": rect}
    if handles:
        b["additionalInvalidatingHandles"] = handles
    return b


def entry(name, ctype, data, rect, hw="No", handles=None):
    return {"version": 2, "componentData": {"version": 1, "name": name, "type": ctype, "data": data},
            "handle remapping": {"version": 1, "map": []}, "bounds": bounds(rect, hw, handles)}


def button(name, on, off, handle, rect, handles=None):
    d = {"version": 2, "onImage": on, "offImage": off, "buttonId": 1, "numButtonsInGroup": 1,
         "handleName": handle, "gestureBehaviour": "Instant"}
    return entry(name, "Button", d, rect, "Yes", handles)


def restyle(defs):
    """Point the kit's cell definitions at the glass controls and make room for the larger knob."""
    for d in defs:
        key, comps = d["key"], d["value"].get("componentsData") or []
        for ce in comps:
            cd, b = ce["componentData"], ce["bounds"]
            name, data = cd.get("name"), cd.get("data") or {}
            if name == "focus" and cd.get("type") == "Focus":
                data["backgroundColour"], data["outlineColour"] = "12ffffff", "88c9d6ff"
            if key in ("knobUni", "knobUniMenu", "knobBi"):
                if name == "knob":
                    data["filmStrip"] = "glass_knob_bi.png" if key == "knobBi" else "glass_knob.png"
                    data["numFrames"] = FRAMES
                    b["bounds"] = "4 3 %d %d" % (KNOB, KNOB)
                elif name == "name":
                    b["bounds"] = "114 14 158 36"
                elif name == "value":
                    b["bounds"] = "114 52 158 42"
            if key == "faderUni" and name == "fader":
                data["filmStrip"], data["numFrames"] = "glass_fader.png", FRAMES
            if key == "toggle" and name == "toggle":
                data["onImage"], data["offImage"] = "glass_toggle_on.png", "glass_toggle_off.png"
            if name == "name" and cd.get("type") == "Label" and key in ("knobUni", "knobUniMenu", "knobBi", "faderUni", "toggle", "radio3"):
                data["textStyle"]["colour"] = "ffc8ccf2"


def used_images(node, out):
    if isinstance(node, dict):
        for v in node.values():
            used_images(v, out)
    elif isinstance(node, list):
        for v in node:
            used_images(v, out)
    elif isinstance(node, str) and node.lower().endswith(".png"):
        out.add(node)


MENU_HEADS, MENU_ROWS = ["DELAY", "REVERB", "RECALL · KILL · POLY", "STYLE  ·  VOLUME"], [3, 3, 2, 1]
MIX_HEADS, MIX_ROWS = ["TRACK  A", "TRACK  B", "TRACK  C", "TRACK  D"], [3, 3, 3, 3]
OWN = {("nebula", "Image"), ("veil", "Image"), ("Randomize", "Button"), ("Menu", "Button")}


def main():
    src = OUT if os.path.isfile(os.path.join(OUT, "TUI.json")) else BASE
    if not os.path.isfile(os.path.join(src, "TUI.json")):
        sys.exit("run tools/build.py plugins/Randomizer first (it writes the base kit skin)")
    os.makedirs(OUT, exist_ok=True)
    if src != OUT:
        for f in os.listdir(BASE):                                   # the kit's PNGs and Q-Links.json
            if os.path.isdir(os.path.join(BASE, f)):                 # browser_images/ comes from the project, not here
                continue
            shutil.copy(os.path.join(BASE, f), os.path.join(OUT, f))

    field = nebula_field()
    nebula(field).save(os.path.join(OUT, "nebula.png"), optimize=True)
    veil(field, MENU_HEADS, MENU_ROWS).save(os.path.join(OUT, "menu_veil.png"), optimize=True)
    veil(field, MIX_HEADS, MIX_ROWS).save(os.path.join(OUT, "mix_veil.png"), optimize=True)
    orb(False).save(os.path.join(OUT, "orb_off.png"), optimize=True)
    orb(True).save(os.path.join(OUT, "orb_on.png"), optimize=True)
    A.film_strip(knob_strip(), os.path.join(OUT, "glass_knob.png"))
    A.film_strip(knob_strip(bipolar=True), os.path.join(OUT, "glass_knob_bi.png"))
    A.film_strip(fader_strip(), os.path.join(OUT, "glass_fader.png"))
    toggle(True).save(os.path.join(OUT, "glass_toggle_on.png"), optimize=True)
    toggle(False).save(os.path.join(OUT, "glass_toggle_off.png"), optimize=True)

    tui = json.load(open(os.path.join(src, "TUI.json")))
    restyle(tui["pageData"]["componentDefinitions"]["localComponentDefinitions"])
    tabs = tui["pageData"]["tabs"]
    if [t["tabName"] for t in tabs] != ["RAND", "MENU", "MIXER"]:
        sys.exit("expected tabs RAND / MENU / MIXER from ui.json, got %s: delete skins/ and rebuild first"
                 % [t["tabName"] for t in tabs])
    backdrops = ["nebula.png", "menu_veil.png", "mix_veil.png"]
    for n, (tab, img) in enumerate(zip(tabs, backdrops)):
        cdef = tab["componentDefinition"]
        # The source may already hold this script's own layers from an earlier run: drop them, or every run stacks
        # another orb / backdrop on the page. Older runs' menu-toggle handles go too.
        controls = [ce for ce in cdef["componentsData"]
                    if (ce["componentData"].get("name"), ce["componentData"].get("type")) not in OWN]
        for ce in controls:
            ce["bounds"].pop("additionalInvalidatingHandles", None)
        comps = [entry("nebula" if n == 0 else "veil", "Image",
                       {"version": 2, "imageType": "Regular", "colour": "0", "image": img}, "0 0 1280 628")] + controls
        if n == 0:
            comps.append(button("Randomize", "orb_on.png", "orb_off.png", "Parameter 1", "420 98 440 440"))
        cdef["componentsData"] = comps
        cdef["backgroundData"]["focussed"]["colour"] = "ff05061a"
        cdef["backgroundData"]["unfocussed"]["colour"] = "ff05061a"
        if n == 0:
            tab["qlinkBoundsData"] = []
    json.dump(tui, open(os.path.join(OUT, "TUI.json"), "w"), indent=2)

    used = set()
    used_images(tui, used)
    for f in os.listdir(OUT):                                        # kit graphics nothing points at any more
        if f.lower().endswith(".png") and f not in used:
            os.remove(os.path.join(OUT, f))
    print("wrote", OUT)


if __name__ == "__main__":
    main()
