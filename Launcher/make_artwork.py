#!/usr/bin/env python3
"""Draws the background, logo and icon of the launcher and mod manager. Needs rsvg-convert, ImageMagick and the font Inter."""
import math, random, subprocess, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FIRE = '''<linearGradient id="fire" x1="0" y1="0" x2="0" y2="1">
<stop offset="0" stop-color="#ffe2a8"/><stop offset=".45" stop-color="#ff8a3c"/><stop offset="1" stop-color="#d4232b"/></linearGradient>'''


def ray(x, y, angle, near, far, width):
    """A thin spike that points away from (x, y)."""
    def at(distance, a):
        return f"{x + distance * math.cos(a):.1f},{y + distance * math.sin(a):.1f}"
    return f"{at(near, angle - width)} {at(far, angle)} {at(near, angle + width)}"


def burst(rng, x, y, near, far, count):
    return "".join(f'<polygon points="{ray(x, y, i * math.tau / count + rng.uniform(-.05, .05), near, near + (far - near) * rng.random() ** 2.2, rng.uniform(.006, .028))}" '
                   f'opacity="{rng.uniform(.12, .6):.2f}"/>' for i in range(count))


def background():
    rng, x, y = random.Random(2), 1330, 440
    embers = "".join(f'<circle cx="{x + rng.gauss(0, 420):.0f}" cy="{y + rng.gauss(0, 300):.0f}" r="{rng.uniform(.6, 2.8):.1f}" opacity="{rng.uniform(.2, .9):.2f}"/>' for _ in range(170))
    return f'''<svg xmlns="http://www.w3.org/2000/svg" width="1672" height="940"><defs>
<radialGradient id="glow" gradientUnits="userSpaceOnUse" cx="{x}" cy="{y}" r="820"><stop offset="0" stop-color="#ff6a2c" stop-opacity=".85"/>
<stop offset=".22" stop-color="#c81e26" stop-opacity=".55"/><stop offset=".6" stop-color="#4a0a16" stop-opacity=".45"/><stop offset="1" stop-color="#070306" stop-opacity="0"/></radialGradient>
<radialGradient id="core"><stop offset="0" stop-color="#fffbe8"/><stop offset=".35" stop-color="#ffc061"/><stop offset="1" stop-color="#ff5a24" stop-opacity="0"/></radialGradient>
<filter id="soft" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="5"/></filter></defs>
<rect width="1672" height="940" fill="#070306"/><rect width="1672" height="940" fill="url(#glow)"/>
<g fill="#ff5a2a" filter="url(#soft)">{burst(rng, x, y, 90, 760, 90)}</g><g fill="#ffb36b">{burst(rng, x, y, 70, 520, 110)}</g>
<g fill="none" stroke="#ff9a55"><ellipse cx="{x}" cy="{y}" rx="250" ry="62" stroke-width="3" opacity=".55" transform="rotate(-18 {x} {y})"/>
<ellipse cx="{x}" cy="{y}" rx="350" ry="88" stroke-width="1.5" opacity=".35" transform="rotate(-18 {x} {y})"/></g>
<circle cx="{x}" cy="{y}" r="150" fill="url(#core)"/><g fill="#ffb070">{embers}</g></svg>'''


def logo():
    text = 'font-family="Inter Display, Inter" font-weight="900" font-style="italic" paint-order="stroke" stroke="#1a0508" stroke-width="16" stroke-linejoin="round" fill="url(#fire)"'
    return f'''<svg xmlns="http://www.w3.org/2000/svg" width="900" height="356"><defs>{FIRE}</defs>
<text x="24" y="160" font-size="160" letter-spacing="-4" {text}>RAGING</text><text x="24" y="314" font-size="160" letter-spacing="-4" {text}>BLAST</text>
<text x="640" y="314" font-size="330" {text}>2</text></svg>'''


def icon():
    rng = random.Random(5)
    return f'''<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256"><defs>{FIRE}</defs>
<rect x="8" y="8" width="240" height="240" rx="52" fill="#1a0508" stroke="#d4232b" stroke-width="8"/><g fill="#ff5a2a">{burst(rng, 128, 128, 40, 118, 48)}</g>
<text x="122" y="204" text-anchor="middle" font-family="Inter Display, Inter" font-weight="900" font-style="italic" font-size="212" paint-order="stroke" stroke="#1a0508" stroke-width="18" stroke-linejoin="round" fill="url(#fire)">2</text></svg>'''


def png(svg, *files):
    for file in files:
        subprocess.run(["rsvg-convert", "-o", ROOT / file], input=svg.encode(), check=True)


png(background(), "Launcher/LauncherAssets/LauncherBackground.png", "ModManager/Assets/LauncherBackground.png")
png(logo(), "Launcher/LauncherAssets/GameLogo.png")
with tempfile.TemporaryDirectory() as folder:
    large = Path(folder, "icon.png")
    png(icon(), large)
    for file in ("Launcher/app.ico", "Launcher/LauncherAssets/AppIcon.ico", "ModManager/app.ico", "ModManager/Assets/AppIcon.ico"):
        subprocess.run(["magick", large, "-define", "icon:auto-resize=256,128,64,48,32,16", ROOT / file], check=True)
