#!/usr/bin/env python3
"""Mix several .binpack files, from the disk or the web, into parts that the trainer reads.

A .binpack file is a row of blocks of about 1 MB. Each output block comes from a random source,
the larger a source the more often, so that every part holds positions of all sources.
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

    def __init__(self, name: str) -> None:
        self.name = name
        self.is_web = name.startswith(("https://", "http://"))
        self.position = 0
        self.stream = None
        self.size = 0
        self.open()

    def open(self) -> None:
        if not self.is_web:
            self.stream = open(self.name, "rb")
            self.size = Path(self.name).stat().st_size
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

    def blocks(self, share: float):
        while self.position < self.size * share:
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


class Reader(threading.Thread):
    """Reads the blocks of one source ahead of time."""

    def __init__(self, source: Source, share: float) -> None:
        super().__init__(daemon=True)
        self.source, self.share = source, share
        self.left = source.size * share
        self.queue: queue.Queue = queue.Queue(maxsize=32)
        self.start()

    def run(self) -> None:
        try:
            for block in self.source.blocks(self.share):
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


def mix(sources: list[str], folder: Path, share: float, part_size: int, seed: int) -> int:
    """Returns the number of parts."""
    rng = random.Random(seed)
    readers = [Reader(Source(name), share) for name in sources]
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
    parser.add_argument("--share", type=float, default=1.0, help="How much of each file, from its start (0 to 1).")
    parser.add_argument("--part-mb", type=int, default=1000)
    parser.add_argument("--seed", type=int, default=1)
    args = parser.parse_args()
    if not 0 < args.share <= 1 or args.part_mb < 1:
        parser.error("--share must be above 0 and at most 1, --part-mb at least 1")
    return args


def main() -> None:
    args = parse_args()
    done = args.output_dir / DONE
    key = f"{args.share} {args.part_mb} {args.seed} {' '.join(args.sources)}\n"
    if done.exists() and done.read_text() == key:
        print("The data is there already")
        return
    args.output_dir.mkdir(parents=True, exist_ok=True)
    done.unlink(missing_ok=True)
    for old in args.output_dir.glob("part-*.binpack"):
        old.unlink()
    parts = mix(args.sources, args.output_dir, args.share, args.part_mb * 1_000_000, args.seed)
    done.write_text(key)
    print(f"Done: {parts} parts in {args.output_dir}")


if __name__ == "__main__":
    main()
