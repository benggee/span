"""Generate transparent app assets and platform icons from the approved logo."""

from collections import deque
from pathlib import Path
from PIL import Image


ROOT = Path(__file__).resolve().parents[1]
BRANDING = ROOT / "assets" / "branding"
SOURCE = BRANDING / "span-logo-source.jpg"


def remove_connected_white_background(source: Image.Image) -> Image.Image:
    """Clear neutral light pixels reachable from the image boundary."""
    rgb = source.convert("RGB")
    width, height = rgb.size
    pixels = rgb.load()
    background = bytearray(width * height)
    queue: deque[tuple[int, int]] = deque()

    def is_background(x: int, y: int) -> bool:
        red, green, blue = pixels[x, y]
        spread = max(red, green, blue) - min(red, green, blue)
        return min(red, green, blue) >= 155 and spread <= 46

    def enqueue(x: int, y: int) -> None:
        index = y * width + x
        if not background[index] and is_background(x, y):
            background[index] = 1
            queue.append((x, y))

    for x in range(width):
        enqueue(x, 0)
        enqueue(x, height - 1)
    for y in range(height):
        enqueue(0, y)
        enqueue(width - 1, y)

    while queue:
        x, y = queue.popleft()
        if x > 0:
            enqueue(x - 1, y)
        if x + 1 < width:
            enqueue(x + 1, y)
        if y > 0:
            enqueue(x, y - 1)
        if y + 1 < height:
            enqueue(x, y + 1)

    rgba = rgb.convert("RGBA")
    output = rgba.load()
    for y in range(height):
        for x in range(width):
            if background[y * width + x]:
                red, green, blue, _ = output[x, y]
                output[x, y] = (red, green, blue, 0)
    return rgba


def square_with_padding(image: Image.Image, size: int, padding_ratio: float) -> Image.Image:
    """Fit a transparent crop into a square canvas with breathing room."""
    bbox = image.getbbox()
    cropped = image.crop(bbox)
    target = round(size * (1.0 - 2.0 * padding_ratio))
    scale = min(target / cropped.width, target / cropped.height)
    resized = cropped.resize((round(cropped.width * scale), round(cropped.height * scale)), Image.Resampling.LANCZOS)
    canvas = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    canvas.alpha_composite(resized, ((size - resized.width) // 2, (size - resized.height) // 2))
    return canvas


def main() -> None:
    source = Image.open(SOURCE)
    transparent = remove_connected_white_background(source)
    transparent.save(BRANDING / "span-logo-transparent.png", optimize=True)

    # The header uses a little more padding so the cyan back card never touches the edge.
    square_with_padding(transparent, 128, 0.055).save(BRANDING / "span-logo-128.png", optimize=True)
    icon_sizes = [16, 24, 32, 48, 64, 128, 256, 512]
    icons = [square_with_padding(transparent, size, 0.075) for size in icon_sizes]
    icons[-1].save(BRANDING / "span-icon.png", optimize=True)

    icons_for_windows = [square_with_padding(transparent, size, 0.06) for size in [16, 24, 32, 48, 64, 128, 256]]
    icons_for_windows[-1].save(
        BRANDING / "span.ico",
        format="ICO",
        sizes=[(size, size) for size in [16, 24, 32, 48, 64, 128, 256]],
        append_images=icons_for_windows[:-1],
    )

    # ICNS stores fixed icon classes; use the nearest larger source for each slot.
    icns_images = [square_with_padding(transparent, size, 0.075) for size in [16, 32, 64, 128, 256, 512, 1024]]
    icns_images[-1].save(
        BRANDING / "span.icns",
        format="ICNS",
        append_images=icns_images[:-1],
    )


if __name__ == "__main__":
    main()
