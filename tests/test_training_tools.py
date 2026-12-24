#!/usr/bin/env python3
"""Tests of the NNUE training tools. The PGN test needs python-chess and tqdm."""

import importlib.util
import io
import sys
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent / "tools" / "nnue_train"


def load(path):
    spec = importlib.util.spec_from_file_location(path.stem, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[path.stem] = module
    spec.loader.exec_module(module)
    return module


class TrainValidationSplit(unittest.TestCase):
    def setUp(self):
        self.split = load(TOOLS / "tce_nnue_train" / "split.py")

    def test_copies_and_mirrors_stay_together(self):
        fens = []
        for square in range(1, 7):
            row = f"{square}P{7 - square}"
            mirror = f"{square}p{7 - square}"
            fens += [f"4k3/8/8/8/8/8/{row}/4K3 w - - 0 1"] * 3
            fens += [f"4k3/{mirror}/8/8/8/8/8/4K3 b - - 0 1"]
        train, validation = self.split.grouped_split(fens, len(fens), 0.2, 1)
        self.assertEqual(sorted(train + validation), list(range(len(fens))))
        self.assertTrue(train and validation)
        key = self.split.position_key
        self.assertFalse({key(fens[i]) for i in train} & {key(fens[i]) for i in validation})

    def test_sizes(self):
        train, validation = self.split.grouped_split(None, 1000, 0.1, 1)
        self.assertEqual((len(train), len(validation)), (900, 100))
        self.assertEqual(self.split.grouped_split(None, 5, 0.0, 1)[1], [])
        train, _ = self.split.grouped_split(["8/8 w"] * 4, 4, 0.5, 1)
        self.assertEqual(len(train), 4)


@unittest.skipUnless(importlib.util.find_spec("chess") and importlib.util.find_spec("tqdm"),
                     "needs python-chess and tqdm")
class BlunderWindows(unittest.TestCase):
    def fens(self, comments):
        import chess.pgn

        tool = load(TOOLS / "extract_blunder_windows_from_pgn.py")
        moves = ["1. e4", "e5", "2. Nf3", "Nc6"]
        text = " ".join(f"{move} {{{comment}/9 1s}}" for move, comment in zip(moves, comments))
        found = []
        tool.process_game(chess.pgn.read_game(io.StringIO(text + " *")), 500, 0, set(), found)
        return found

    def test_steady_advantage_is_not_a_blunder(self):
        self.assertEqual(self.fens(["+4.00", "-4.00", "+4.10", "-4.05"]), [])

    def test_blunder_is_found(self):
        self.assertTrue(self.fens(["+0.10", "-0.10", "-6.00", "+6.10"]))
        # the advantage changes sides, its size stays the same
        self.assertTrue(self.fens(["+4.00", "-4.00", "-4.00", "+4.00"]))


if __name__ == "__main__":
    unittest.main(verbosity=2)
