#!/usr/bin/env python3
"""Generate the Android, iOS and tvOS icons, banners and top-shelf images.

Sources (both from the original game):
  packaging/MightyMike512.png   the medallion icon used on desktop
  Data/Images/titlepage.tga     the title screen (striped curtain + logo)

Requires Pillow:  python3 tools/make_platform_icons.py
"""

import os
import sys

from PIL import Image, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def path(*parts):
    return os.path.join(ROOT, *parts)


def save(img, *parts, **kwargs):
    out = path(*parts)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    img.save(out, **kwargs)
    print(f"  {os.path.relpath(out, ROOT)} {img.size[0]}x{img.size[1]}")


def load_icon():
    return Image.open(path("packaging", "MightyMike512.png")).convert("RGBA")


def load_title():
    return Image.open(path("Data", "Images", "titlepage.tga")).convert("RGB")


def cover(img, width, height, focus_y=0.5):
    """Scale `img` to cover width x height, then center-crop (focus_y picks the vertical anchor)."""
    scale = max(width / img.width, height / img.height)
    scaled = img.resize((round(img.width * scale), round(img.height * scale)), Image.LANCZOS)
    x = (scaled.width - width) // 2
    y = round((scaled.height - height) * focus_y)
    return scaled.crop((x, y, x + width, y + height))


def curtain_background(width, height):
    """The title screen's striped curtain, stretched and softened to fill any shape."""
    title = load_title()
    # Sample the curtain from the left and right edges, away from the logo
    strip = title.crop((0, 0, 120, 480))
    tiles = Image.new("RGB", (strip.width * 2, strip.height))
    tiles.paste(strip, (0, 0))
    tiles.paste(strip.transpose(Image.FLIP_LEFT_RIGHT), (strip.width, 0))
    bg = Image.new("RGB", (max(width, tiles.width), tiles.height))
    for x in range(0, bg.width, tiles.width):
        bg.paste(tiles, (x, 0))
    return cover(bg, width, height).filter(ImageFilter.GaussianBlur(max(1, height // 160)))


def curtain_band(width, height):
    """A logo-free band of the title screen's curtain, stretched and darkened to fill width x height."""
    title = load_title()
    # The band sits below the medallion; the stripes are vertical, so stretching keeps their look.
    band = title.crop((0, 362, title.width, 442))
    bg = band.resize((width, height), Image.LANCZOS).filter(ImageFilter.GaussianBlur(max(1, height // 90)))
    return Image.blend(bg, Image.new("RGB", bg.size, (0, 0, 0)), 0.25)


def title_on_curtain(width, height):
    """The full title screen centered on a curtain background (for wide aspect ratios)."""
    title = load_title()
    bg = curtain_band(width, height)
    scale = height / title.height
    title = title.resize((round(title.width * scale), height), Image.LANCZOS)

    # Feather the title's left/right edges into the background
    mask = Image.new("L", title.size, 255)
    feather = max(8, title.width // 10)
    for x in range(feather):
        a = round(255 * x / feather)
        for col in (x, title.width - 1 - x):
            mask.paste(a, (col, 0, col + 1, title.height))
    bg.paste(title, ((width - title.width) // 2, 0), mask)
    return bg


def icon_on_background(size, icon_fraction=0.9):
    bg = curtain_background(size, size)
    icon = load_icon()
    side = round(size * icon_fraction)
    icon = icon.resize((side, side), Image.LANCZOS)
    bg = bg.convert("RGBA")
    bg.alpha_composite(icon, ((size - side) // 2, (size - side) // 2))
    return bg.convert("RGB")


def android():
    print("Android")
    icon = load_icon()
    res = ("AndroidBuild", "app", "src", "main", "res")
    for density, size in (("mdpi", 48), ("hdpi", 72), ("xhdpi", 96), ("xxhdpi", 144), ("xxxhdpi", 192)):
        save(icon.resize((size, size), Image.LANCZOS), *res, f"mipmap-{density}", "ic_launcher.png", optimize=True)
    for density, size in (("mdpi", 80), ("hdpi", 120), ("xhdpi", 160), ("xxhdpi", 240), ("xxxhdpi", 320)):
        save(icon.resize((size, size), Image.LANCZOS), *res, f"mipmap-television-{density}", "ic_launcher.png", optimize=True)

    # Android TV banner (16:9), with the logo near the top of the crop
    title = load_title()
    for folder, size in (("drawable", (320, 180)), ("drawable-mdpi", (160, 90)), ("drawable-hdpi", (240, 135)),
                         ("drawable-xhdpi", (320, 180)), ("drawable-xxhdpi", (480, 270)), ("drawable-xxxhdpi", (640, 360))):
        save(cover(title, *size, focus_y=0.25), *res, folder, "banner.jpg", quality=92)


def ios():
    print("iOS")
    # App Store icons must be opaque
    save(icon_on_background(1024), "iOSBuild", "MightyMike", "Assets.xcassets", "AppIcon.appiconset", "Icon-1024.png",
         optimize=True)


def medallion_layer(width, height, icon_fraction=0.8):
    """The medallion centered on a transparent canvas: the front layer of a tvOS icon stack."""
    layer = Image.new("RGBA", (width, height), (0, 0, 0, 0))
    side = round(height * icon_fraction)
    icon = load_icon().resize((side, side), Image.LANCZOS)
    layer.alpha_composite(icon, ((width - side) // 2, (height - side) // 2))
    return layer


def tvos():
    print("tvOS")
    brand = ("tvOSBuild", "MightyMike", "Assets.xcassets", "App Icon & Top Shelf Image.brandassets")
    # tvOS icons are layered image stacks (at least two layers with content) that tvOS
    # moves in parallax on focus: an opaque curtain at the back, the medallion in front.
    for stack, (w, h) in (("App Icon.imagestack", (400, 240)), ("App Icon - App Store.imagestack", (1280, 768))):
        save(curtain_band(w, h), *brand, stack, "Back.imagestacklayer", "Content.imageset",
             f"Icon-{w}x{h}.png", optimize=True)
        save(medallion_layer(w, h), *brand, stack, "Front.imagestacklayer", "Content.imageset",
             f"Icon-{w}x{h}-Front.png", optimize=True)
    save(title_on_curtain(1920, 720), *brand, "Top Shelf Image.imageset", "TopShelf-1920x720.png", optimize=True)
    save(title_on_curtain(2320, 720), *brand, "Top Shelf Image Wide.imageset", "TopShelf-2320x720.png", optimize=True)


def main():
    android()
    ios()
    tvos()
    return 0


if __name__ == "__main__":
    sys.exit(main())
