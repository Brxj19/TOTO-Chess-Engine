#!/usr/bin/env python3
"""Turn a checkpoint of the trainer into a network file for TOTO (option EvalFile)."""

from __future__ import annotations

import argparse
import struct
import zlib
from pathlib import Path

SUMS = 1024
KING_AREAS = 16
OUTPUTS = 8

# the same list as in src/main.rs
KING_AREA = [
    0, 1, 2, 3,
    4, 5, 6, 7,
    8, 8, 9, 9,
    10, 10, 11, 11,
    12, 12, 13, 13,
    12, 12, 13, 13,
    14, 14, 15, 15,
    14, 14, 15, 15,
]

HIDDEN_1 = 15
HIDDEN_2 = 32

# 16 bits for the sums, 8 bits for the weights of the layer, floats for its biases
SIMPLE_BYTES = 2 * SUMS + 2 * SUMS * KING_AREAS * 768 + SUMS * OUTPUTS + 4 * OUTPUTS
# the layers beside it: 8 bits for the weights of the first, floats for the rest
LAYER_BYTES = OUTPUTS * (SUMS * HIDDEN_1 + 4 * (HIDDEN_1 + (2 * HIDDEN_1 + 1) * HIDDEN_2 + HIDDEN_2 + 1))

# version of the file for each size
VERSIONS = {SIMPLE_BYTES: 1, SIMPLE_BYTES + LAYER_BYTES: 2}


def network_file(quantised: bytes, scale: float) -> bytes:
    # the trainer fills its file up to a multiple of 64 bytes
    size = next((size for size in VERSIONS if len(quantised) == (size + 63) // 64 * 64), None)
    if size is None:
        raise ValueError(f"the checkpoint has {len(quantised)} bytes, it is of another design")
    data = quantised[:size]
    if not any(data):
        raise ValueError("the checkpoint holds only zeros")
    head = struct.pack("<8s4If32BI", b"TOTONET", VERSIONS[size], SUMS, KING_AREAS, OUTPUTS, scale,
                       *KING_AREA, zlib.crc32(data))
    return head + data


def main() -> None:
    parser = argparse.ArgumentParser(description="Write a network file for TOTO.")
    parser.add_argument("checkpoint", type=Path, help="Folder toto-N of the trainer.")
    parser.add_argument("output", type=Path, help="Network file, usually with the ending .nnue.")
    parser.add_argument("--scale", type=float, default=400.0,
                        help="Score for an output of 1.0; 400 gives the scores of the training data.")
    args = parser.parse_args()
    try:
        contents = network_file((args.checkpoint / "quantised.bin").read_bytes(), args.scale)
    except (OSError, ValueError) as error:
        raise SystemExit(f"error: {error}")
    args.output.write_bytes(contents)
    print(f"Done: {args.output} ({len(contents) / 1e6:.0f} MB)")


if __name__ == "__main__":
    main()
