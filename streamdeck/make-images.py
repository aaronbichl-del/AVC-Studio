#!/usr/bin/env python3
# AVC Studio – Bilder für das Stream-Deck-Plugin erzeugen (braucht ImageMagick „convert“ und resources/icon.png)
# Aufruf aus dem Repo-Wurzelordner: python3 streamdeck/make-images.py
import os, subprocess, tempfile

ROOT = os.path.dirname (os.path.abspath (__file__))
PLUGIN = os.path.join (ROOT, "de.avcstudio.streamdeck.sdPlugin", "imgs")
ACCENT, RED, BLUE, GREEN, TEXT, BG = "#ff8a1f", "#d22c2c", "#60a5fa", "#4ade80", "#ededed", "#1b1b1c"

# Glyphen im 100er-Raster (werden skaliert)
GLYPHS = {
    "go":       lambda c: f'<text x="50" y="66" font-family="Arial" font-weight="bold" font-size="44" fill="{c}" text-anchor="middle">GO</text>',
    "stop":     lambda c: f'<rect x="22" y="22" width="56" height="56" rx="8" fill="{c}"/>',
    "hardstop": lambda c: f'<rect x="24" y="24" width="52" height="52" rx="8" fill="none" stroke="{c}" stroke-width="10"/>',
    "pause":    lambda c: f'<rect x="24" y="20" width="18" height="60" rx="4" fill="{c}"/><rect x="58" y="20" width="18" height="60" rx="4" fill="{c}"/>',
    "resume":   lambda c: f'<path d="M30 18 L82 50 L30 82 Z" fill="{c}"/>',
    "previous": lambda c: f'<path d="M50 16 L84 56 L62 56 L62 84 L38 84 L38 56 L16 56 Z" fill="{c}"/>',
    "next":     lambda c: f'<path d="M50 84 L84 44 L62 44 L62 16 L38 16 L38 44 L16 44 Z" fill="{c}"/>',
    "cuestart": lambda c: f'<rect x="10" y="20" width="80" height="60" rx="10" fill="none" stroke="{c}" stroke-width="7"/><path d="M40 34 L66 50 L40 66 Z" fill="{c}"/>',
    "cuestop":  lambda c: f'<rect x="10" y="20" width="80" height="60" rx="10" fill="none" stroke="{c}" stroke-width="7"/><rect x="38" y="38" width="24" height="24" fill="{c}"/>',
    "cuepause": lambda c: f'<rect x="10" y="20" width="80" height="60" rx="10" fill="none" stroke="{c}" stroke-width="7"/><rect x="36" y="36" width="10" height="28" fill="{c}"/><rect x="54" y="36" width="10" height="28" fill="{c}"/>',
    "osc":      lambda c: f'<text x="50" y="62" font-family="Courier" font-weight="bold" font-size="34" fill="{c}" text-anchor="middle">OSC</text>',
    "playhead": lambda c: f'<circle cx="50" cy="50" r="34" fill="none" stroke="{c}" stroke-width="8"/><path d="M42 34 L66 50 L42 66 Z" fill="{c}"/>',
    "param":    lambda c: f'<circle cx="50" cy="50" r="34" fill="none" stroke="{c}" stroke-width="8" stroke-dasharray="160 60" transform="rotate(130 50 50)"/><line x1="50" y1="50" x2="70" y2="28" stroke="{c}" stroke-width="8" stroke-linecap="round"/>',
}
KEY_COLOURS = { "go": ACCENT, "stop": RED, "hardstop": RED, "pause": BLUE, "resume": GREEN, "osc": ACCENT, "playhead": ACCENT, "param": ACCENT }

def render (svg, path, size):
    with tempfile.NamedTemporaryFile ("w", suffix = ".svg", delete = False) as f:
        f.write (svg)
    subprocess.run (["convert", "-background", "none", "-density", "300", f.name, "-resize", f"{size}x{size}", path], check = True)
    os.unlink (f.name)

def svg (body, bg = None):
    back = f'<rect width="100" height="100" fill="{bg}"/>' if bg else ""
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="100" height="100" viewBox="0 0 100 100">{back}{body}</svg>'

os.makedirs (os.path.join (PLUGIN, "actions"), exist_ok = True)
for name, glyph in GLYPHS.items():
    base = os.path.join (PLUGIN, "actions", name)
    # Symbol in der Aktionsliste: weiß auf transparent (20/40 px)
    render (svg (f'<g transform="translate(10 10) scale(0.8)">{glyph ("#ffffff")}</g>'), base + ".png", 20)
    render (svg (f'<g transform="translate(10 10) scale(0.8)">{glyph ("#ffffff")}</g>'), base + "@2x.png", 40)
    # Tastenbild bis zur ersten Aktualisierung durch das Plugin (72/144 px)
    key = svg (f'<g transform="translate(15 12) scale(0.7)">{glyph (KEY_COLOURS.get (name, TEXT))}</g>', BG)
    render (key, base + "-key.png", 72)
    render (key, base + "-key@2x.png", 144)

# Kategorie (weiß) und Plugin-Symbol (Logo)
render (svg (GLYPHS["playhead"] ("#ffffff")), os.path.join (PLUGIN, "category.png"), 28)
render (svg (GLYPHS["playhead"] ("#ffffff")), os.path.join (PLUGIN, "category@2x.png"), 56)
icon = os.path.join (ROOT, "..", "resources", "icon.png")
subprocess.run (["convert", icon, "-resize", "256x256", os.path.join (PLUGIN, "plugin.png")], check = True)
subprocess.run (["convert", icon, "-resize", "512x512", os.path.join (PLUGIN, "plugin@2x.png")], check = True)
print ("Bilder erzeugt in", PLUGIN)
