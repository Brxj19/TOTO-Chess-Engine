#!/usr/bin/env python3
"""Tests of the NNUE training tools. The PGN test needs python-chess and tqdm."""

import csv
import importlib.util
import io
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent / "tools" / "nnue_train"
ENGINE = Path(os.environ.get("TCE_ENGINE", TOOLS.parents[1] / "tce")).resolve()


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


@unittest.skipUnless(importlib.util.find_spec("torch") and importlib.util.find_spec("chess"),
                     "needs PyTorch and python-chess")
class SharedFeatures(unittest.TestCase):
    def test_exported_weights_give_the_same_output(self):
        import torch

        sys.path.insert(0, str(TOOLS))
        self.addCleanup(sys.path.remove, str(TOOLS))
        from tce_nnue_train.model import TceNnueModel

        trained = TceNnueModel(half_dim=8, shared_features=True)
        exported = TceNnueModel(half_dim=8)
        exported.load_state_dict(trained.exported_state_dict())
        features = torch.tensor([5, 900, 49151, 768, 12345])
        offsets = torch.tensor([0, 2, 5])
        batch = (features, offsets, features.flip(0), offsets, torch.tensor([0, 1]))
        torch.testing.assert_close(trained(*batch), exported(*batch))


@unittest.skipUnless(importlib.util.find_spec("chess"), "needs python-chess")
@unittest.skipUnless(ENGINE.exists(), "needs the engine, run make first")
class SelfPlay(unittest.TestCase):
    def test_saves_quiet_labelled_positions(self):
        import chess

        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder) / "positions.csv"
            subprocess.run([sys.executable, TOOLS / "generate_selfplay.py", "--engine", ENGINE, "--output", output,
                            "--positions", "40", "--nodes", "200", "--workers", "1"],
                           cwd=ENGINE.parent, check=True, capture_output=True, timeout=60)
            with output.open(newline="") as csv_file:
                rows = list(csv.DictReader(csv_file))
        self.assertEqual(len(rows), 40)
        for row in rows:
            board = chess.Board(row["fen"])
            move = chess.Move.from_uci(row["best_move"])
            self.assertTrue(board.is_valid())
            self.assertIn(move, board.legal_moves)
            self.assertFalse(board.is_check() or board.is_capture(move))
            self.assertLess(abs(int(row["eval_cp"])), 30001)


if __name__ == "__main__":
    unittest.main(verbosity=2)
