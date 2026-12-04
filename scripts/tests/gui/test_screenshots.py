"""Compare reviewed HMI fixtures; never update the approved images automatically."""

import itertools
import json
import os
from pathlib import Path

import pytest
from PIL import Image, ImageChops, ImageDraw

BASELINE = Path(__file__).resolve().parents[3] / "src/ui/gui/tests/golden"
SPEC = json.loads((BASELINE / "regions.json").read_text())


@pytest.mark.parametrize("name", sorted(SPEC))
def test_reviewed_screen(name):
    directory = os.environ.get("HMI_CAPTURE_DIR")
    if not directory:
        pytest.skip("Run through CTest gui.screenshots to generate the presentation fixtures")
    directory = Path(directory)
    actual = Image.open(directory / f"{name}.bmp").convert("RGB")
    expected = Image.open(BASELINE / f"{name}.png").convert("RGB")
    assert actual.size == expected.size == (1024, 600)
    difference = ImageChops.difference(actual, expected)
    mask = Image.new("L", actual.size, 255)
    draw = ImageDraw.Draw(mask)
    for box in SPEC[name]["ignore"]:
        draw.rectangle(box, fill=0)
    for box in SPEC[name]["include"]:
        draw.rectangle(box, fill=255)
    difference = ImageChops.multiply(difference, mask.convert("RGB"))
    if difference.getbbox():
        difference.save(directory / f"{name}-difference.png")
        pytest.fail(f"Reviewed layout changed: {name}; inspect {name}-difference.png")


def caption_bounds(image, box, vertical_inset):
    x, y, width, height = box
    ink = []
    for yy in range(vertical_inset, height - vertical_inset):
        for xx in range(8, width - 8):
            pixel = image.getpixel((x + xx, y + yy))
            if min(pixel) > 150 and max(pixel) - min(pixel) < 60:
                ink.append((xx, yy))
    assert ink, f"Missing caption in {box}"
    xs, ys = zip(*ink)
    return min(xs), min(ys), max(xs), max(ys)


@pytest.mark.parametrize(
    "name,box",
    [
        ("page-axis-jog", (456, 160, 176, 56)),  # tab
        ("page-axis-jog", (820, 288, 92, 92)),  # large circular control
        ("gui-keypad", (230, 210, 120, 56)),
        ("page-cartesian", (456, 288, 120, 68)),
        ("page-home", (12, 12, 80, 92)),  # icon and caption centered as one group
        ("page-home", (12, 492, 80, 92)),
    ],
)
def test_caption_ink_is_centered(name, box):
    directory = os.environ.get("HMI_CAPTURE_DIR")
    if not directory:
        pytest.skip("Run through CTest gui.screenshots")
    image = Image.open(Path(directory) / f"{name}.bmp").convert("RGB")
    _, _, width, height = box
    left, top, right, bottom = caption_bounds(image, box, 8)
    # Font side bearings/descenders are not symmetric; allow three pixels
    # around the geometric centre while catching left-aligned or top-set text.
    assert abs((left + right) / 2 - width / 2) <= 3
    assert abs((top + bottom) / 2 - height / 2) <= 3


def test_numeric_caption_ink_and_value_are_centered():
    directory = os.environ.get("HMI_CAPTURE_DIR")
    if not directory:
        pytest.skip("Run through CTest gui.screenshots")
    image = Image.open(Path(directory) / "page-axis-move.bmp").convert("RGB")
    # The field uses a compact caption over a larger centered value. Testing
    # each line separately catches a missing line or an offset caption.
    x, y, width = 456, 292, 544
    caption = caption_bounds(image, (x, y, width, 24), 2)
    value = caption_bounds(image, (x, y + 24, width, 32), 2)
    for bounds, height in ((caption, 24), (value, 32)):
        left, top, right, bottom = bounds
        assert abs((left + right) / 2 - width / 2) <= 3
        assert abs((top + bottom) / 2 - height / 2) <= 3
    assert 24 + value[1] - caption[3] >= 4
    assert value[3] - value[1] > caption[3] - caption[1]


@pytest.mark.parametrize("name,lines", [("page-settings-general", 1), ("footer-wrapped", 2)])
def test_footer_notice_is_vertically_centered(name, lines):
    directory = os.environ.get("HMI_CAPTURE_DIR")
    if not directory:
        pytest.skip("Run through CTest gui.screenshots")
    image = Image.open(Path(directory) / f"{name}.bmp").convert("RGB")
    # White, blue and severity-colored type all stand out from the dark footer.
    ink_rows = [y for y in range(533, 591) if any(max(image.getpixel((x, y))) > 155 for x in range(231, 865))]
    assert ink_rows
    assert 1 + sum(b > a + 1 for a, b in itertools.pairwise(ink_rows)) == lines
    assert abs((ink_rows[0] + ink_rows[-1]) / 2 - 561.5) <= 3


def test_footer_button_faces_have_even_gutters():
    directory = os.environ.get("HMI_CAPTURE_DIR")
    if not directory:
        pytest.skip("Run through CTest gui.screenshots")
    image = Image.open(Path(directory) / "page-settings-general.bmp").convert("RGB")
    surface = image.getpixel((224, 561))
    for x in (136, 904):
        # Sample the flat part of the top and bottom edges, away from text.
        assert all(image.getpixel((x, y)) == surface for y in (*range(533, 540), *range(584, 591)))
        assert all(image.getpixel((x, y)) != surface for y in (540, 541, 582, 583))
    assert all(image.getpixel((x, 561)) == surface for x in (*range(105, 112), *range(1008, 1015)))
    assert all(image.getpixel((x, 561)) != surface for x in (112, 1007))


@pytest.mark.parametrize(
    "name",
    [
        "page-settings-general",
        "page-settings-io-stacks",
        "page-settings-network",
        "page-axis-jog",
        "page-cartesian",
        "page-io-digital",
        "page-io-drivers",
        "page-jobs",
        "messages-all",
        "page-home",
    ],
)
def test_page_has_an_even_outer_gutter(name):
    directory = os.environ.get("HMI_CAPTURE_DIR")
    if not directory:
        pytest.skip("Run through CTest gui.screenshots")
    image = Image.open(Path(directory) / f"{name}.bmp").convert("RGB")
    background = image.getpixel((0, 0))
    # The outer border accounts for the eighth pixel on each edge. Sample the
    # seven pixels inside its straight sections, clear of the rounded corners.
    for box in ((120, 81, 1000, 88), (120, 516, 1000, 523), (105, 96, 112, 508), (1008, 96, 1015, 508)):
        strip = image.crop(box)
        assert strip.getcolors() == [(strip.width * strip.height, background)], (name, box)
    if name == "page-settings-general":
        # Verify the selected tab, gap, and brightness card actually meet the
        # inset. An empty or overly padded page would also have clear edges.
        for point in ((210, 88), (560, 152), (560, 515), (112, 300), (1007, 300)):
            assert image.getpixel(point) != background, point
        assert all(image.getpixel((210, y)) == background for y in range(144, 152))
