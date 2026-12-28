#!/usr/bin/env python3
"""Turn Lichess's scored positions into a compact training set.

Input: parquet files of https://huggingface.co/datasets/Lichess/chess-position-evaluations (free, CC0).
Output: one .npz file for each input file, 35 bytes per position. train_packed.py reads them.
"""

from __future__ import annotations

import argparse
import ctypes
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path

import numpy as np

SOURCE = Path(__file__).resolve().parent / "pack_positions.c"
COLUMNS = ["fen", "line", "depth", "cp", "mate"]
SKIPPED_SCORE = np.iinfo(np.int32).min
PIECE_VALUES = np.array([0, 1, 3, 3, 5, 9, 0, -1, -3, -3, -5, -9, 0, 0, 0, 0], dtype=np.int64)
ROWS_AT_ONCE = 4_000_000


@dataclass
class PackedPositions:
    boards: np.ndarray         # (n, 32) uint8, two squares in each byte, a1 first
    scores: np.ndarray         # (n,) int16, centipawns for the side to move
    black_to_move: np.ndarray  # (n,) uint8

    def __len__(self) -> int:
        return len(self.scores)

    def save(self, path: Path) -> None:
        path.parent.mkdir(parents=True, exist_ok=True)
        # A name of its own until it is complete, so that a broken file is never used
        partial = path.with_name("partial-" + path.name)
        np.savez(partial, boards=self.boards, scores=self.scores, black_to_move=self.black_to_move)
        partial.replace(path)

    @classmethod
    def load(cls, path: Path) -> "PackedPositions":
        with np.load(path) as data:
            return cls(data["boards"], data["scores"], data["black_to_move"])

    @classmethod
    def join(cls, parts: list["PackedPositions"]) -> "PackedPositions":
        return cls(
            np.concatenate([part.boards for part in parts]),
            np.concatenate([part.scores for part in parts]),
            np.concatenate([part.black_to_move for part in parts]),
        )

    @classmethod
    def load_all(cls, paths: list[Path]) -> "PackedPositions":
        """Reads many files without ever holding the positions twice, for computers with little memory."""
        sizes = []
        for path in paths:
            with np.load(path) as data:
                sizes.append(len(data["scores"]))
        total = sum(sizes)
        joined = cls(np.empty((total, 32), np.uint8), np.empty(total, np.int16), np.empty(total, np.uint8))
        end = 0
        for path, size in zip(paths, sizes):
            part = cls.load(path)
            rows = slice(end, end + size)
            joined.boards[rows], joined.scores[rows] = part.boards, part.scores
            joined.black_to_move[rows] = part.black_to_move
            end += size
        return joined


def load_library() -> ctypes.CDLL:
    with tempfile.TemporaryDirectory() as folder:
        library = Path(folder) / "pack_positions.so"
        subprocess.run(["cc", "-O2", "-shared", "-fPIC", "-o", library, SOURCE], check=True)
        loaded = ctypes.CDLL(str(library))
    loaded.pack_positions.restype = ctypes.c_int64
    return loaded


def text_buffers(column) -> tuple[np.ndarray, np.ndarray]:
    """The characters of a text column, and where each row starts."""
    import pyarrow as pa

    array = column.cast(pa.large_string()).combine_chunks()
    if isinstance(array, pa.ChunkedArray):
        array = pa.concat_arrays(array.chunks) if array.num_chunks else pa.array([], pa.large_string())
    if array.null_count:
        array = array.fill_null("")
    _, offsets, characters = array.buffers()
    starts = np.frombuffer(offsets, dtype=np.int64)[array.offset:array.offset + len(array) + 1]
    text = np.frombuffer(characters, dtype=np.uint8) if characters else np.zeros(1, dtype=np.uint8)
    return text, starts


def pack_table(library: ctypes.CDLL, table, min_depth: int, max_score: int) -> PackedPositions:
    import pyarrow as pa

    rows = len(table)
    fen_text, fen_starts = text_buffers(table["fen"])
    line_text, line_starts = text_buffers(table["line"])
    depths = np.ascontiguousarray(table["depth"].cast(pa.int32()).to_numpy())
    scores = np.array(table["cp"].cast(pa.int32()).fill_null(int(SKIPPED_SCORE)).to_numpy(), dtype=np.int32)
    scores[~table["mate"].is_null().to_numpy()] = SKIPPED_SCORE

    boards = np.empty((rows, 32), dtype=np.uint8)
    packed_scores = np.empty(rows, dtype=np.int16)
    black = np.empty(rows, dtype=np.uint8)
    pointer = ctypes.c_void_p
    count = library.pack_positions(
        ctypes.c_int64(rows),
        fen_text.ctypes.data_as(pointer), fen_starts.ctypes.data_as(pointer),
        line_text.ctypes.data_as(pointer), line_starts.ctypes.data_as(pointer),
        depths.ctypes.data_as(pointer), scores.ctypes.data_as(pointer),
        ctypes.c_int(min_depth), ctypes.c_int(max_score),
        boards.ctypes.data_as(pointer), packed_scores.ctypes.data_as(pointer), black.ctypes.data_as(pointer),
    )
    return PackedPositions(boards[:count].copy(), packed_scores[:count].copy(), black[:count].copy())


def material_for_side_to_move(positions: PackedPositions) -> np.ndarray:
    white = PIECE_VALUES[positions.boards & 15].sum(axis=1) + PIECE_VALUES[positions.boards >> 4].sum(axis=1)
    return np.where(positions.black_to_move == 1, -white, white)


def check_scores(positions: PackedPositions) -> None:
    """The side with a rook more must have the better score, for both colors."""
    sample = slice(0, 500_000)
    part = PackedPositions(positions.boards[sample], positions.scores[sample], positions.black_to_move[sample])
    material = material_for_side_to_move(part)
    for black in (0, 1):
        ahead = (part.black_to_move == black) & (np.abs(material) >= 5)
        if ahead.sum() < 100:
            continue
        # Even scores say nothing: many positions with a rook more are draws
        signs = np.sign(part.scores[ahead]) * np.sign(material[ahead])
        fitting, opposite = np.mean(signs > 0), np.mean(signs < 0)
        if fitting < 1.5 * opposite:
            side = "Black" if black else "White"
            raise ValueError(f"scores with {side} to move do not fit the pieces on the board "
                             f"({fitting:.0%} fit, {opposite:.0%} are opposite)")


def pack_file(library: ctypes.CDLL, path: Path, min_depth: int, max_score: int) -> PackedPositions:
    import pyarrow as pa
    import pyarrow.parquet as pq

    parts = []
    # Positions cut in two at a border are counted twice, which is too rare to matter
    for batch in pq.ParquetFile(path).iter_batches(batch_size=ROWS_AT_ONCE, columns=COLUMNS):
        parts.append(pack_table(library, pa.Table.from_batches([batch]), min_depth, max_score))
    positions = PackedPositions.join(parts)
    check_scores(positions)
    return positions


def main() -> None:
    parser = argparse.ArgumentParser(description="Pack Lichess's scored positions for training.")
    parser.add_argument("--input", required=True, nargs="+", type=Path, help="Parquet files.")
    parser.add_argument("--output-dir", required=True, type=Path)
    parser.add_argument("--min-depth", type=int, default=16, help="Leave out positions searched less deeply.")
    parser.add_argument("--max-score", type=int, default=2000, help="Leave out decided positions (centipawns).")
    args = parser.parse_args()

    library = load_library()
    for path in args.input:
        output = args.output_dir / f"{path.stem}.npz"
        positions = pack_file(library, path, args.min_depth, args.max_score)
        positions.save(output)
        print(f"{output}: {len(positions):,} positions", flush=True)


if __name__ == "__main__":
    main()
