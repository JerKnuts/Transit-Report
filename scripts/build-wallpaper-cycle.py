"""Combine three static wallpaper SWFs with ten-second holds and crossfades."""

import argparse
import struct

from artwork_swf import Bits, edges, matrix, place, read_swf, rect, write_swf


FPS = 30
HOLD_FRAMES = 10 * FPS
WALLPAPER_COUNT = 3
FADE_FRAMES = 3 * FPS // 2
SLOT_FRAMES = HOLD_FRAMES + FADE_FRAMES


def opacity(multiplier):
    """Encode the alpha multiplier in a SWF CXFORMWITHALPHA."""
    bits = Bits()
    bits.put(0, 1)  # No additive terms.
    bits.put(1, 1)
    bits.put(10, 4)
    for channel in (256, 256, 256, multiplier):
        bits.put(channel, 10)
    return bits.bytes()


def build(inputs, output):
    images = [
        next(data for code, data in read_swf(path)[2] if code == 36)
        for path in inputs
    ]
    width, height = struct.unpack_from('<HH', images[0], 3)
    if any(struct.unpack_from('<HH', image, 3) != (width, height) for image in images):
        raise ValueError('The wallpapers must have matching dimensions')

    bounds = rect(0, width * 20, 0, height * 20)
    records = [(69, struct.pack('<I', 8))]
    for bitmap_id, image in enumerate(images, 1):
        records.append((36, struct.pack('<H', bitmap_id) + image[2:]))
        shape = (struct.pack('<H', bitmap_id + WALLPAPER_COUNT) + bounds + b'\x01\x41'
                 + struct.pack('<H', bitmap_id) + matrix(20) + b'\x00'
                 + edges(width * 20, height * 20))
        records.append((32, shape))

    for index in range(WALLPAPER_COUNT):
        current = WALLPAPER_COUNT + index + 1
        upcoming = WALLPAPER_COUNT + (index + 1) % WALLPAPER_COUNT + 1
        if index:
            for depth in (2, 1):
                records.append((28, struct.pack('<H', depth)))
        records.extend([
            (26, place(current)),
            (26, b'\x0e' + struct.pack('<HH', 2, upcoming) + matrix() + opacity(0)),
        ])
        previous = 0
        for frame in range(SLOT_FRAMES):
            progress = max(0.0, (frame - HOLD_FRAMES + 1) / FADE_FRAMES)
            progress = progress * progress * (3 - 2 * progress)
            multiplier = round(256 * progress)
            if multiplier != previous:
                records.append((26, b'\x09' + struct.pack('<H', 2) + opacity(multiplier)))
                previous = multiplier
            records.append((1, b''))
    records.append((0, b''))
    header = bounds + struct.pack('<HH', FPS * 256, WALLPAPER_COUNT * SLOT_FRAMES)
    write_swf(output, 10, header, records)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('wallpapers', nargs=WALLPAPER_COUNT)
    parser.add_argument('output')
    args = parser.parse_args()
    build(args.wallpapers, args.output)
