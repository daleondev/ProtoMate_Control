"""Compare reviewed HMI fixtures; never update the approved images automatically."""
import json
import os
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw
import pytest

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


@pytest.mark.parametrize("name,box", [
    ("page-axis-jog", (456, 156, 176, 56)),  # tab
    ("page-axis-jog", (824, 284, 104, 104)),  # large circular control
    ("gui-keypad", (200, 210, 120, 56)),
    ("page-cartesian", (456, 292, 120, 64)),
    ("page-home", (12, 12, 80, 92)),  # icon and caption centered as one group
    ("page-home", (12, 492, 80, 92)),
])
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
