"""Draws the app icon: VIGO logo over an emitter, an IR beam through a gas cell and a detector.

Run from this folder: python3 make_icon.py (needs Pillow). Writes icon/128.png, icon/256.png,
icon/512.png and icon.png (256 px). Plate, corner radius and edge shading as in
vigo_photonics/info/make_icon.py, so both VIGO icons look the same on the desktop.
"""

from PIL import Image, ImageDraw, ImageFilter

LOGO = "../img/vigo_logo.png"
NAVY = (3, 5, 94, 255)
WHITE = (255, 255, 255, 255)
BEAM = (143, 168, 255, 255)
CELL_FILL = (255, 255, 255, 18)
RADIUS_RATIO = 63.0 / 256.0  # same corner radius as the stock icons
SUPERSAMPLE = 4

# The design is drawn on a 256 x 256 grid; every coordinate below is in that grid.
LOGO_BOX = (56, 40, 144, 54)  # x, y, width, height
CELL = (62, 118, 194, 198)
CELL_RADIUS = 12
CELL_STROKE = 4.5
MOLECULE = ((110, 133, 5), (128, 133, 7), (146, 133, 5))
BOND = (114, 133, 142, 133, 2.5)
EMITTER = (38, 160, 12)
DETECTOR = (210, 142, 222, 178, 3)
BEAM_WIDTH = 6
# The beam as cubic Bezier segments (start, control 1, control 2, end).
BEAM_PATH = (
    ((52, 160), (65, 140), (78, 140), (91, 160)),
    ((91, 160), (104, 180), (117, 180), (130, 160)),
    ((130, 160), (143, 140), (156, 140), (169, 160)),
    ((169, 160), (182, 180), (195, 180), (206, 162)),
)


def bezier(p0, p1, p2, p3, steps=40):
    points = []
    for i in range(steps + 1):
        t = i / steps
        u = 1 - t
        x = u ** 3 * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t ** 3 * p3[0]
        y = u ** 3 * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t ** 3 * p3[1]
        points.append((x, y))
    return points


def logo_art():
    """The brand logo as drawn in the header: white artwork, no background."""
    logo = Image.open(LOGO).convert("RGBA")
    return logo.crop(logo.getbbox())


def draw_scene(plate, k):
    """Draws the symbol; k maps the 256 grid to the plate size."""
    layer = Image.new("RGBA", plate.size, (0, 0, 0, 0))
    draw = ImageDraw.Draw(layer)

    x0, y0, x1, y1 = (v * k for v in CELL)
    draw.rounded_rectangle([x0, y0, x1, y1], radius=CELL_RADIUS * k, fill=CELL_FILL,
                           outline=WHITE, width=max(1, round(CELL_STROKE * k)))

    bx0, by, bx1, _, bw = BOND
    draw.line([(bx0 * k, by * k), (bx1 * k, by * k)], fill=WHITE, width=max(1, round(bw * k)))
    for cx, cy, r in MOLECULE:
        draw.ellipse([(cx - r) * k, (cy - r) * k, (cx + r) * k, (cy + r) * k], fill=WHITE)

    ex, ey, er = EMITTER
    draw.ellipse([(ex - er) * k, (ey - er) * k, (ex + er) * k, (ey + er) * k], fill=WHITE)

    dx0, dy0, dx1, dy1, dr = DETECTOR
    draw.rounded_rectangle([dx0 * k, dy0 * k, dx1 * k, dy1 * k], radius=dr * k, fill=WHITE)

    beam = []
    for segment in BEAM_PATH:
        points = bezier(*segment)
        beam.extend(points if not beam else points[1:])
    width = max(1, round(BEAM_WIDTH * k))
    draw.line([(x * k, y * k) for x, y in beam], fill=BEAM, width=width, joint="curve")
    for x, y in (beam[0], beam[-1]):  # round caps
        draw.ellipse([x * k - width / 2, y * k - width / 2, x * k + width / 2, y * k + width / 2],
                     fill=BEAM)

    plate.alpha_composite(layer)

    lx, ly, lw, lh = LOGO_BOX
    art = logo_art()
    width = round(lw * k)
    height = max(1, round(width * art.size[1] / art.size[0]))
    art = art.resize((width, height), Image.LANCZOS)
    top = round((ly + (lh - height / k) / 2) * k)
    plate.alpha_composite(art, (round(lx * k), top))


def render(size):
    """Draws at a multiple of the target size, so the outline comes out smooth."""
    big_size = size * SUPERSAMPLE
    k = big_size / 256.0
    radius = int(round(big_size * RADIUS_RATIO))

    plate = Image.new("RGBA", (big_size, big_size), (0, 0, 0, 0))
    ImageDraw.Draw(plate).rounded_rectangle([0, 0, big_size - 1, big_size - 1], radius=radius,
                                            fill=NAVY)
    draw_scene(plate, k)

    # Edge shading following the outline, as on the stock icons.
    inner = Image.new("L", (big_size, big_size), 0)
    inset = max(2, int(big_size * 0.06))
    ImageDraw.Draw(inner).rounded_rectangle(
        [inset, inset, big_size - 1 - inset, big_size - 1 - inset],
        radius=max(1, radius - inset), fill=255)
    inner = inner.filter(ImageFilter.GaussianBlur(big_size * 0.075))

    shade = Image.new("RGBA", (big_size, big_size), (0, 0, 0, 255))
    shade.putalpha(Image.eval(inner, lambda v: int((255 - v) * 0.55)))
    plate.alpha_composite(shade)

    outline = Image.new("RGBA", (big_size, big_size), (0, 0, 0, 0))
    ImageDraw.Draw(outline).rounded_rectangle(
        [0, 0, big_size - 1, big_size - 1], radius=radius, outline=(0, 0, 30, 190),
        width=max(1, int(big_size * 0.012)))
    plate.alpha_composite(outline)

    mask = Image.new("L", (big_size, big_size), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, big_size - 1, big_size - 1], radius=radius,
                                           fill=255)
    plate.putalpha(Image.composite(plate.getchannel("A"),
                                   Image.new("L", (big_size, big_size), 0), mask))

    return plate.resize((size, size), Image.LANCZOS)


if __name__ == "__main__":
    for size in (128, 256, 512):
        render(size).save(f"icon/{size}.png")
    render(256).save("icon.png")
