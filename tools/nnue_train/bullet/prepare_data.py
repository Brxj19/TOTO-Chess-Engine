#!/usr/bin/env python3
"""Mix several .binpack files, from the disk or the web, into parts that the trainer reads.

A .binpack file is a row of blocks of about 1 MB. Each output block comes from a random source,
the larger a source the more often, so that every part holds positions of all sources. Each source
is read at several places at once, because its start can hold other positions than its end.
Nothing is stored twice: the sources are read while the parts are written.
"""

from __future__ import annotations

import argparse
import queue
import random
import struct
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path

MAGIC = b"BINP"
MAX_BLOCK = 100 * 1024 * 1024
TRIES = 8
DONE = "done.txt"


class Source:
    """Reads a file or an address from start to end. A lost connection goes on where it stopped."""

    def __init__(self, name: str, position: int = 0) -> None:
        self.name = name
        self.is_web = name.startswith(("https://", "http://"))
        self.position = position
        self.stream = None
        self.size = 0
        self.open()

    def open(self) -> None:
        if not self.is_web:
            self.stream = open(self.name, "rb")
            self.size = Path(self.name).stat().st_size
            self.stream.seek(self.position)
            return
        request = urllib.request.Request(self.name, headers={"Range": f"bytes={self.position}-"})
        self.stream = urllib.request.urlopen(request, timeout=60)
        if self.stream.status != 206:
            raise RuntimeError(f"{self.name}: the server can't send parts of the file")
        self.size = int(self.stream.headers["Content-Range"].rpartition("/")[2])

    def read(self, count: int) -> bytes:
        """Returns count bytes, fewer only at the end of the file."""
        data = bytearray()
        tries = 0
        while len(data) < count and self.position < self.size:
            try:
                if self.stream is None:
                    self.open()
                piece = self.stream.read(count - len(data))
                if not piece:
                    raise ConnectionError("the connection ended early")
                data += piece
                self.position += len(piece)
                tries = 0
            except (OSError, urllib.error.URLError) as error:
                tries += 1
                if not self.is_web or tries == TRIES:
                    raise
                print(f"{self.name}: {error}, trying again", flush=True)
                self.stream = None
                time.sleep(2 ** tries)
        return bytes(data)

    def close(self) -> None:
        if self.stream:
            self.stream.close()

    def blocks(self, end: float):
        """Blocks that begin before the byte end."""
        while self.position < end:
            head = self.read(8)
            if len(head) < 8 or head[:4] != MAGIC:
                raise RuntimeError(f"{self.name}: no block at byte {self.position - len(head)}")
            length = struct.unpack("<I", head[4:])[0]
            if length > MAX_BLOCK:
                raise RuntimeError(f"{self.name}: a block of {length} bytes is too large")
            data = self.read(length)
            if len(data) < length:
                raise RuntimeError(f"{self.name}: the last block is cut off")
            yield head + data


def is_block_start(name: str, position: int, size: int) -> bool:
    if position == size:
        return True
    source = Source(name, position)
    try:
        return source.read(4) == MAGIC
    finally:
        source.close()


def next_block_start(name: str, position: int, size: int) -> int:
    """The first block that begins at this byte or later, or the end of the file."""
    if position == 0:
        return 0
    source = Source(name, position)
    window = b""
    try:
        while len(window) < 2 * MAX_BLOCK:
            piece = source.read(1 << 20)
            window += piece
            found = window.find(MAGIC)
            while 0 <= found <= len(window) - 8:
                length = struct.unpack("<I", window[found + 4:found + 8])[0]
                following = position + found + 8 + length
                # the four letters can also be a part of the positions, then no block follows
                if length <= MAX_BLOCK and following <= size and is_block_start(name, following, size):
                    return position + found
                found = window.find(MAGIC, found + 1)
            if not piece:
                return size
    finally:
        source.close()
    raise RuntimeError(f"{name}: no block after byte {position}")


class Reader(threading.Thread):
    """Reads the blocks of one piece of a source ahead of time."""

    def __init__(self, source: Source, end: float) -> None:
        super().__init__(daemon=True)
        self.source, self.end = source, end
        self.left = max(0, end - source.position)
        self.queue: queue.Queue = queue.Queue(maxsize=6)
        self.start()

    def run(self) -> None:
        try:
            for block in self.source.blocks(self.end):
                self.queue.put(block)
            self.queue.put(None)
        except Exception as error:
            self.queue.put(error)

    def next(self) -> bytes | None:
        block = self.queue.get()
        if isinstance(block, Exception):
            raise block
        self.left = 0 if block is None else max(1, self.left - len(block))
        return block


def readers_of(name: str, pieces: int, share: float) -> list[Reader]:
    """Cuts a source into pieces, and reads the first share of each."""
    first = Source(name)
    size = first.size
    first.close()
    limits = [size * number // pieces for number in range(pieces + 1)]
    readers = []
    for start, end in zip(limits, limits[1:]):
        start = next_block_start(name, start, size)
        if start < end:
            readers.append(Reader(Source(name, start), start + (end - start) * share))
    return readers


def mix(sources: list[str], folder: Path, pieces: int, share: float, part_size: int, seed: int) -> int:
    """Returns the number of parts."""
    rng = random.Random(seed)
    readers = [reader for name in sources for reader in readers_of(name, pieces, share)]
    total = sum(reader.left for reader in readers)
    print(f"{total / 1e9:.1f} GB from {len(sources)} files", flush=True)

    start = time.time()
    written = parts = 0
    part, part_bytes = None, 0
    while any(reader.left for reader in readers):
        block = rng.choices(readers, [reader.left for reader in readers])[0].next()
        if block is None:
            continue
        if part is None:
            part, part_bytes = open(folder / f"part-{parts:03}.binpack", "wb"), 0
            parts += 1
        part.write(block)
        part_bytes += len(block)
        written += len(block)
        if part_bytes >= part_size:
            part.close()
            part = None
            print(f"{written / 1e9:.1f} GB, {written / 1e6 / (time.time() - start):.0f} MB per second", flush=True)
    if part:
        part.close()
    return parts


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Mix .binpack files into parts for the trainer.")
    parser.add_argument("sources", nargs="+", help="Files or web addresses.")
    parser.add_argument("--output-dir", required=True, type=Path)
    parser.add_argument("--share", type=float, default=1.0, help="How much of each file (0 to 1).")
    parser.add_argument("--pieces", type=int, default=8, help="Places in each file that are read at once.")
    parser.add_argument("--part-mb", type=int, default=1000)
    parser.add_argument("--seed", type=int, default=1)
    args = parser.parse_args()
    if not 0 < args.share <= 1 or args.part_mb < 1 or args.pieces < 1:
        parser.error("--share must be above 0 and at most 1, --part-mb and --pieces at least 1")
    return args


def main() -> None:
    args = parse_args()
    done = args.output_dir / DONE
    key = f"{args.pieces} {args.share} {args.part_mb} {args.seed} {' '.join(args.sources)}\n"
    if done.exists() and done.read_text() == key:
        print("The data is there already")
        return
    args.output_dir.mkdir(parents=True, exist_ok=True)
    done.unlink(missing_ok=True)
    for old in args.output_dir.glob("part-*.binpack"):
        old.unlink()
    parts = mix(args.sources, args.output_dir, args.pieces, args.share, args.part_mb * 1_000_000, args.seed)
    done.write_text(key)
    print(f"Done: {parts} parts in {args.output_dir}")


if __name__ == "__main__":
    main()
