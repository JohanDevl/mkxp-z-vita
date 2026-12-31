#!/usr/bin/env python3
"""Draws placeholder graphics and sounds for the Essentials test project.

Everything is synthetic: coloured shapes with the file's name on them.
Usage: make_assets.py <project dir>   (needs Pillow and ffmpeg)
"""
import hashlib, math, re, struct, subprocess, sys, wave
from pathlib import Path
from PIL import Image, ImageDraw

ROOT = Path(sys.argv[1])
SCRIPTS = "\n".join(p.read_text("utf-8-sig") for p in (ROOT / "Data/Scripts").rglob("*.rb"))
G = ROOT / "Graphics"


def colour(name, a=255):
    h = hashlib.md5(name.encode()).digest()
    return (60 + h[0] % 170, 60 + h[1] % 170, 60 + h[2] % 170, a)


def save(path, img):
    p = G / path
    p = p if p.suffix == ".png" else p.with_name(p.name + ".png")
    if p.exists():
        return
    p.parent.mkdir(parents=True, exist_ok=True)
    img.save(p)


def plain(path, w, h, cells=(1, 1), full=False):
    """An image of w x h cells with a shape in each one."""
    cw, ch = w // cells[0], h // cells[1]
    img = Image.new("RGBA", (w, h), colour(path) if full else (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    for cx in range(cells[0]):
        for cy in range(cells[1]):
            x, y = cx * cw, cy * ch
            c = colour(f"{path}{cy}")
            if full:
                d.rectangle([x, y, x + cw - 1, y + ch - 1], fill=c, outline=(255, 255, 255, 255))
            else:
                d.ellipse([x + cw // 8, y + ch // 8 + cx % 2, x + cw - cw // 8, y + ch - 1], fill=c, outline=(0, 0, 0, 255))
    if w >= 48:
        d.text((4, 2), Path(path).name[:w // 6], fill=(255, 255, 255, 255) if full else (0, 0, 0, 255))
    save(path, img)


def pbs(name):
    text = (ROOT / "PBS" / name).read_text("utf-8-sig")
    return re.findall(r"^\[([^\]]+)\]", text, re.M)


species = pbs("pokemon.txt") + [s.replace(",", "_") for s in pbs("pokemon_forms.txt")]
for s in species + ["000"]:
    plain(f"Pokemon/Front/{s}", 192, 192)
    plain(f"Pokemon/Back/{s}", 192, 192)
    plain(f"Pokemon/Icons/{s}", 128, 64, (2, 1))
for n in ("000", "000_icon", "000_cracks"):
    plain(f"Pokemon/Eggs/{n}", 128 if "icon" in n else 192, 64 if "icon" in n else 192, (2, 1) if "icon" in n else (1, 1))
for s in (1, 2, 3):
    plain(f"Pokemon/Shadow/{s}", 96 * s, 32)
for i in pbs("items.txt") + ["000", "back"]:
    plain(f"Items/{i}", 48, 48)
types = pbs("types.txt")
for t in types:
    plain(f"Items/machine_{t}", 48, 48)
    plain(f"UI/Bag/{t}", 48, 48)
for t in pbs("trainer_types.txt"):
    plain(f"Trainers/{t}", 160, 160)
    plain(f"Trainers/{t}_back", 800, 160, (5, 1))
    plain(f"Characters/trainer_{t}", 128, 192, (4, 4))
for c in ("NPC 01", "NPC 02", "NPC 03", "boy_run", "boy_bike", "boy_surf", "boy_fish_offset", "girl_run", "girl_bike",
          "girl_surf", "girl_fish_offset", "base_surf", "base_dive", "berrytreewet", "berrytreedry", "berrytreedamp"):
    plain(f"Characters/{c}", 128, 192, (4, 4))

# Tileset: 8 x 500 tiles, 256 x 16000, over the texture limit like many real ones
ts = Image.new("RGBA", (256, 32 * 500), (0, 0, 0, 0))
d = ImageDraw.Draw(ts)
for n, c in enumerate([(120, 200, 100), (210, 190, 130), (30, 110, 50), (60, 160, 60)]):
    d.rectangle([n * 32, 0, n * 32 + 31, 31], fill=c + (255,))
    for k in range(4):
        d.line([n * 32 + k * 8, 31, n * 32 + k * 8 + 4, 20], fill=tuple(v - 25 for v in c) + (255,))
save("Tilesets/Outside", ts)
plain("Autotiles/Sea", 96 * 8, 128, (8, 1), True)
plain("Autotiles/Flowers1", 96 * 8, 128, (8, 1), True)


def skin(path, fill, dark):
    img = Image.new("RGBA", (192, 128), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, 127, 127], fill=fill)
    d.rounded_rectangle([128, 0, 191, 63], 10, outline=dark, width=6)
    d.rectangle([128, 64, 159, 95], outline=dark, width=2)
    save(path, img)


for m in re.findall(r"_WINDOWSKINS = \[(.*?)\]", SCRIPTS, re.S):
    for n in re.findall(r'"([^"]+)"', m):
        skin(f"Windowskins/{n}", (250, 250, 255, 255), (90, 110, 170, 255))
skin("Windowskins/goldskin", (250, 250, 220, 255), (170, 140, 60, 255))
skin("Windowskins/001-Blue01", (60, 80, 170, 255), (230, 230, 255, 255))

for n, h in (("splash1", 384), ("splash2", 384), ("title", 384), ("start", 62)):
    plain(f"Titles/{n}", 512, h, full=True)
for b in ("indoor1", "indoor2", "indoor3", "field", "city", "cave1", "cave2", "cave3", "rocky", "forest", "water", "underwater", "elite1", "champion1"):
    for suffix in ("", "_eve", "_night"):
        plain(f"Battlebacks/{b}{suffix}_bg", 512, 288, full=True)
        plain(f"Battlebacks/{b}{suffix}_base0", 512, 64)
        plain(f"Battlebacks/{b}{suffix}_base1", 256, 128)
        plain(f"Battlebacks/{b}{suffix}_message", 512, 96, full=True)
for g in ("grass", "sand", "water", "ice", "puddle"):
    for f in ("field", "city", "rocky", "forest", "cave1", "indoor1", "water"):
        plain(f"Battlebacks/{f}_{g}_base0", 512, 64)
        plain(f"Battlebacks/{f}_{g}_base1", 256, 128)

# UI: (cells) x (rows) for sprite sheets, else a guess from the name
nt = 20
SIZES = {
    "UI/types": (64, 28 * nt, (1, nt)), "UI/category": (64, 28 * 3, (1, 3)), "UI/statuses": (44, 16 * 8, (1, 8)),
    "UI/up_arrow": (28 * 8, 40, (8, 1)), "UI/down_arrow": (28 * 8, 40, (8, 1)), "UI/left_arrow": (40 * 8, 28, (8, 1)),
    "UI/right_arrow": (40 * 8, 28, (8, 1)), "UI/pause_arrow": (20 * 4, 28, (4, 1)), "UI/shiny": (16, 16, (1, 1)),
    "UI/sel_arrow": (12, 28, (1, 1)), "UI/sel_arrow_white": (12, 28, (1, 1)), "UI/minimap_tiles": (64, 64, (4, 4)),
    "UI/Load/panels": (408, 222 + 222 + 46 * 2, (1, 2)), "UI/Battle/cursor_command": (260, 46 * 11, (2, 11)),
    "UI/Battle/cursor_fight": (384, 46 * nt, (2, nt)), "UI/Battle/cursor_target": (508, 46 * 9, (2, 9)),
    "UI/Battle/cursor_mega": (148, 92, (1, 2)), "UI/Battle/cursor_shift": (148, 46, (1, 1)),
    "UI/Battle/databox_normal": (260, 104, (1, 1)), "UI/Battle/databox_normal_foe": (260, 74, (1, 1)),
    "UI/Battle/databox_thin": (260, 62, (1, 1)), "UI/Battle/databox_thin_foe": (260, 62, (1, 1)),
    "UI/Battle/databox_safari": (260, 84, (1, 1)), "UI/Battle/icon_numbers": (16 * 11, 14, (11, 1)),
    "UI/Battle/icon_statuses": (44, 16 * 8, (1, 8)), "UI/Battle/overlay_hp": (96, 18, (1, 3)), "UI/Battle/overlay_exp": (192, 2, (1, 1)),
    "UI/Battle/overlay_lv": (22, 14, (1, 1)), "UI/Battle/overlay_message": (512, 96, (1, 1)), "UI/Battle/overlay_command": (512, 96, (1, 1)),
    "UI/Battle/overlay_fight": (512, 96, (1, 1)), "UI/Battle/overlay_lineup": (220, 30, (1, 1)), "UI/Battle/ability_bar": (240, 56, (1, 2)),
    "UI/Party/overlay_hp": (96, 24, (1, 3)), "UI/Party/overlay_hp_back": (138, 14, (1, 1)), "UI/Party/overlay_lv": (22, 14, (1, 1)),
    "UI/Bag/icon_pocket": (28 * 10, 56, (10, 2)), "UI/Bag/cursor": (290, 96, (1, 3)), "UI/Bag/icon_slider": (36, 96, (1, 3)),
    "UI/Pokegear/icon_button": (400, 92, (1, 2)), "UI/Summary/overlay_hp": (96, 24, (1, 3)), "UI/Summary/cursor_move": (252, 148, (1, 2)),
    "UI/Pokedex/icon_types": (96, 32 * nt, (1, nt)), "UI/Naming/icon_shadow": (128, 32, (1, 1)), "UI/Naming/overlay_controls": (512, 80, (1, 1)),
}
FULL = re.compile(r"(^|/)(bg|title|overlay_info|overlay_main|help_)|_bg$")


def ui(name):
    name = name.removesuffix(".png")
    if name in SIZES:
        w, h, cells = SIZES[name]
        return plain(name, w, h, cells, full=True)
    if FULL.search(name):
        return plain(name, 512, 384, full=True)
    if "/Party/panel" in name:
        return plain(name, 256, 98, full=True)
    if "icon_cancel" in name:
        return plain(name, 112, 48, full=True)
    if "/Storage/box_" in name:
        return plain(name, 324, 296, full=True)
    if "icon" in name or "cursor" in name:
        return plain(name, 64, 64)
    plain(name, 128, 64, full=True)


for n in set(re.findall(r'"Graphics/(UI/[^"]+)"', SCRIPTS)) | {"UI/" + n for n in re.findall(r'RPG::Cache\.ui\("([^"]+)"', SCRIPTS)}:
    if n.endswith("/") or n.endswith("_"):
        continue
    if "%" in n:
        for v in ("0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "POKEBALL"):
            ui(re.sub(r"%\d?\w", v, n))
    elif "#{" in n:
        for v in ("info", "skills", "memo", "moves", "ribbons", "0", "1", "2", "3"):
            ui(re.sub(r"#\{[^}]+\}", v, n))
    else:
        ui(n)
for n in ("map", "phone", "jukebox"):
    plain(f"UI/Pokegear/icon_{n}", 32, 32)
for n in set(re.findall(r'"(?:pictures|Pictures|Graphics/Pictures)/([^"#%]+)"', SCRIPTS)):
    plain(f"Pictures/{n}", 128, 64, full=True)
for n in set(re.findall(r'"Graphics/(Battle animations/[^"#%]+)"', SCRIPTS)):
    plain(n, 64, 64)
for n in set(re.findall(r'RPG::Cache\.transition\("([^"#]+)"', SCRIPTS)):
    plain(f"Transitions/{n}", 512 if n.startswith("black") else 128, 384 if n.startswith("black") else 128, full=True)
for n in set(re.findall(r'"(?:Graphics/)?Transitions/([^"#%]+)"', SCRIPTS)):
    # A map for Graphics.transition: which pixels change first
    save(f"Transitions/{n}", Image.linear_gradient("L").resize((512, 384)).convert("RGB"))
for b in ("POKEBALL", "GREATBALL"):
    plain(f"Battle animations/ball_{b}", 256, 64, (8, 1))
    plain(f"Battle animations/ball_{b}_open", 32, 64)
for n in range(16):
    plain(f"UI/Town Map/player_{n}", 32, 32)
plain("UI/Town Map/mapRegion0", 480, 320, full=True)


def tone(path, secs, freqs):
    p = ROOT / "Audio" / path
    if p.with_suffix(".ogg").exists():
        return
    p.parent.mkdir(parents=True, exist_ok=True)
    rate = 44100
    step = secs / len(freqs)
    data = b"".join(struct.pack("<hh", v, v) for v in (int(7000 * math.sin(2 * math.pi * freqs[int(i / rate / step) % len(freqs)] * i / rate)) for i in range(int(rate * secs))))
    wav = p.with_suffix(".wav")
    with wave.open(str(wav), "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(rate); w.writeframes(data)
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", str(wav), "-c:a", "libvorbis", str(p.with_suffix(".ogg"))], check=True)
    wav.unlink()


for n in ("Title", "Field", "Battle wild", "Battle trainer", "Battle victory wild", "Battle victory trainer", "Surfing", "Bicycle"):
    tone(f"BGM/{n}", 12, [262, 330, 392, 523, 392, 330])
for n in ("GUI sel cursor", "GUI sel decision", "GUI sel cancel", "GUI sel buzzer", "GUI menu open", "GUI menu close", "GUI save choice",
          "Battle throw", "Battle recall", "Battle damage normal", "Battle damage super", "Battle damage weak", "Battle ball drop", "Pkmn faint",
          "Pkmn exp gain", "Pkmn exp full", "Pkmn level up", "Door enter", "Player bump", "Player jump", "Exclaim", "Battle flee"):
    tone(f"SE/{n}", 0.15, [880, 660])
print(sum(1 for _ in G.rglob("*.png")), "images")
