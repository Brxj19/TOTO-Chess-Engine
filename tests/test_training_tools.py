#!/usr/bin/env python3
"""Tests of the NNUE training tools. The PGN test needs python-chess and tqdm."""

import csv
import http.server
import importlib.util
import io
import os
import random
import re
import struct
import subprocess
import sys
import tempfile
import threading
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

        for clipped in (False, True):
            trained = TceNnueModel(half_dim=8, shared_features=True, clipped_accumulator=clipped)
            exported = TceNnueModel(half_dim=8, clipped_accumulator=clipped)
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


@unittest.skipUnless(importlib.util.find_spec("pyarrow") and importlib.util.find_spec("numpy"), "needs PyArrow")
class PackedPositions(unittest.TestCase):
    ROWS = [
        # position, best line, depth, score for White, mate
        ("4k3/8/8/8/8/8/P7/4K2R w - -", "a2a4 e8e7", 30, 600, None),       # the best line of the deepest search
        ("4k3/8/8/8/8/8/P7/4K2R w - -", "a2a3 e8e7", 30, 590, None),
        ("4k3/8/8/8/8/8/P7/4K2R w - -", "e1e2 e8e7", 20, 900, None),
        ("r3k3/p7/8/8/8/8/8/4K3 b - -", "a7a6 e1e2", 30, -580, None),
        ("r3k3/p7/8/8/8/8/8/4K3 b - -", "a7a5 e1e2", 30, -610, None),
        ("4k3/8/8/3p4/4P3/8/8/4K3 w - -", "e4d5 e8e7", 30, 400, None),     # a capture
        ("4k3/8/8/3pP3/8/8/8/4K3 w - d6", "e5d6 e8d7", 30, 50, None),      # en passant
        ("4k3/P7/8/8/8/8/8/4K3 w - -", "a7a8q e8e7", 30, 900, None),       # a promotion
        ("4k3/8/8/8/8/8/8/4K2R w K -", "e1h1 e8e7", 30, 600, None),        # castling
        ("4k3/8/8/8/8/8/8/R3K2R w - -", "a1b1 e8f8", 30, None, 2),           # a mate counts as the highest score
        ("4k3/8/8/8/8/8/8/3QK3 w - -", "d1d4 e8e7", 30, 5000, None),       # so does a very high score
        ("4k3/8/8/8/8/8/8/4K1N1 w - -", "g1f3 e8e7", 5, 10, None),         # not searched deeply
    ]

    def setUp(self):
        sys.path.insert(0, str(TOOLS))
        self.addCleanup(sys.path.remove, str(TOOLS))

    def pack(self):
        import packed_positions
        import pyarrow as pa

        columns = [list(column) for column in zip(*self.ROWS)]
        types = [pa.string(), pa.string(), pa.uint8(), pa.int16(), pa.int8()]
        table = pa.table({name: pa.array(values, kind) for name, values, kind
                          in zip(packed_positions.COLUMNS, columns, types)})
        return packed_positions.pack_table(packed_positions.load_library(), table, 16, 2000)

    def test_keeps_quiet_positions_with_the_best_line(self):
        positions = self.pack()
        self.assertEqual(positions.scores.tolist(), [600, 610, 2000, 2000])
        self.assertEqual(positions.black_to_move.tolist(), [0, 1, 0, 0])

    def test_scores_from_the_wrong_side_are_noticed(self):
        import numpy as np
        import packed_positions

        positions = self.pack()
        many = packed_positions.PackedPositions(
            np.repeat(positions.boards, 400, axis=0), np.repeat(positions.scores, 400),
            np.repeat(positions.black_to_move, 400))
        many.scores[::2] = 0  # draws
        packed_positions.check_scores(many)
        many.scores[many.black_to_move == 1] *= -1
        with self.assertRaises(ValueError):
            packed_positions.check_scores(many)

    @unittest.skipUnless(importlib.util.find_spec("torch") and importlib.util.find_spec("chess"),
                         "needs PyTorch and python-chess")
    def test_features_are_those_of_the_engine(self):
        import chess
        import torch
        import train_packed
        from tce_nnue_train.features import extract_features

        boards = torch.from_numpy(self.pack().boards)
        for with_kings in (False, True):
            white, black, starts = train_packed.features_of(boards, with_kings)
            for number, fen in enumerate((self.ROWS[0][0], self.ROWS[3][0])):
                expected = extract_features(chess.Board(fen + " 0 1"), include_kings=with_kings)
                part = slice(starts[number], starts[number + 1])
                self.assertEqual(sorted(white[part].tolist()), sorted(expected.white))
                self.assertEqual(sorted(black[part].tolist()), sorted(expected.black))

    @unittest.skipUnless(importlib.util.find_spec("torch"), "needs PyTorch")
    def test_training_goes_on_after_an_interruption(self):
        import numpy as np
        import packed_positions
        import torch

        positions = self.pack()
        with tempfile.TemporaryDirectory() as folder:
            data = Path(folder) / "data.npz"
            packed_positions.PackedPositions(
                np.repeat(positions.boards, 50, axis=0), np.repeat(positions.scores, 50),
                np.repeat(positions.black_to_move, 50)).save(data)
            command = [sys.executable, TOOLS / "train_packed.py", "--data", data, "--device", "cpu", "--half-dim", "8",
                       "--batch-size", "10", "--validation", "20", "--epochs", "2", "--save-every", "8"]
            stop = Path(folder) / "stop.py"
            # Ends the program right after its first save
            stop.write_text("import os, sys\nsys.argv.pop(0)\nsys.path.insert(0, os.path.dirname(sys.argv[0]))\n"
                            "import train_packed\nsave = train_packed.save\n"
                            "def save_and_stop(path, content):\n    save(path, content)\n"
                            "    if path.name == 'resume.pt':\n        os._exit(7)\n"
                            "train_packed.save = save_and_stop\ntrain_packed.main()\n")
            weights = []
            for name, interrupted in (("whole", False), ("broken", True)):
                output = ["--output-dir", Path(folder) / name]
                if interrupted:
                    stopped = subprocess.run([command[0], stop, *command[1:], *output], capture_output=True)
                    self.assertEqual(stopped.returncode, 7, stopped.stderr)
                done = subprocess.run([*command, *output], capture_output=True, text=True, check=True)
                self.assertEqual("Going on after batch 8 of 36" in done.stdout, interrupted)
                saved = torch.load(Path(folder) / name / "network.pt", weights_only=True)
                weights.append(saved["model_state_dict"])
        for key, value in weights[0].items():
            torch.testing.assert_close(weights[1][key], value)


class OwnNetworkTraining(unittest.TestCase):
    """The scripts around the trainer in tools/nnue_train/bullet"""

    BULLET = TOOLS / "bullet"

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)

    def run_tool(self, name, *arguments):
        return subprocess.run([sys.executable, str(self.BULLET / name), *map(str, arguments)],
                              capture_output=True, text=True)

    def write_blocks(self, name, count):
        """Blocks say which source they are from and which number they have."""
        rng = random.Random(name)
        blocks = [f"{name} {number} ".encode() + rng.randbytes(rng.randrange(1000, 3000)) for number in range(count)]
        path = self.folder / name
        path.write_bytes(b"".join(b"BINP" + struct.pack("<I", len(block)) + block for block in blocks))
        return path, blocks

    def read_blocks(self, folder):
        blocks = []
        for path in sorted(folder.glob("part-*.binpack")):
            data = path.read_bytes()
            while data:
                self.assertEqual(data[:4], b"BINP")
                length = struct.unpack("<I", data[4:8])[0]
                blocks.append(data[8:8 + length])
                self.assertEqual(len(blocks[-1]), length)
                data = data[8 + length:]
        return blocks

    def test_mixing_keeps_every_block(self):
        large, large_blocks = self.write_blocks("large", 900)
        small, small_blocks = self.write_blocks("small", 300)
        output = self.folder / "mixed"
        result = self.run_tool("prepare_data.py", large, small, "--output-dir", output, "--part-mb", 1)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertGreater(len(list(output.glob("part-*.binpack"))), 1)

        blocks = self.read_blocks(output)
        self.assertEqual(sorted(blocks), sorted(large_blocks + small_blocks))
        # each quarter has its share of the small file
        for start in range(0, 1200, 300):
            count = sum(block.startswith(b"small") for block in blocks[start:start + 300])
            self.assertTrue(40 < count < 115, count)
        # and blocks from the start and the end of the large one
        numbers = [int(block.split()[1]) for block in blocks[:300] if block.startswith(b"large")]
        self.assertTrue(min(numbers) < 100 and max(numbers) > 800)

        again = self.run_tool("prepare_data.py", large, small, "--output-dir", output, "--part-mb", 1)
        self.assertIn("there already", again.stdout)

        # half of each file, in a folder with parts of an earlier run
        result = self.run_tool("prepare_data.py", large, small, "--output-dir", output, "--share", 0.5)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(560 < len(self.read_blocks(output)) < 640)

    def test_letters_of_a_block_start_inside_a_block(self):
        fake = b"BINP" + struct.pack("<I", 20)
        blocks = [f"{number} ".encode() + fake * 100 for number in range(50)]
        path = self.folder / "tricky"
        path.write_bytes(b"".join(b"BINP" + struct.pack("<I", len(block)) + block for block in blocks))
        output = self.folder / "mixed"
        result = self.run_tool("prepare_data.py", path, "--output-dir", output)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(sorted(self.read_blocks(output)), sorted(blocks))

    def test_broken_data_is_refused(self):
        path, _ = self.write_blocks("whole", 20)
        data = path.read_bytes()
        for name, contents in {"cut": data[:-10], "other": b"PK34" + data}.items():
            broken = self.folder / name
            broken.write_bytes(contents)
            output = self.folder / f"{name}-mixed"
            result = self.run_tool("prepare_data.py", path, broken, "--output-dir", output)
            self.assertNotEqual(result.returncode, 0)
            self.assertFalse((output / "done.txt").exists())

    def test_download_goes_on_after_a_lost_connection(self):
        path, blocks = self.write_blocks("web", 200)
        data = path.read_bytes()
        starts = []

        class Server(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                start = int(re.fullmatch(r"bytes=(\d+)-", self.headers["Range"]).group(1))
                starts.append(start)
                self.send_response(206)
                self.send_header("Content-Range", f"bytes {start}-{len(data) - 1}/{len(data)}")
                self.send_header("Content-Length", str(len(data) - start))
                self.end_headers()
                # the first answer stops in the middle of a block
                self.wfile.write(data[start:150_001] if len(starts) == 2 else data[start:])

            def log_message(self, *_):
                pass

        server = http.server.HTTPServer(("127.0.0.1", 0), Server)
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        threading.Thread(target=server.serve_forever, daemon=True).start()

        output = self.folder / "mixed"
        environment = {**os.environ, "no_proxy": "127.0.0.1"}
        result = subprocess.run([sys.executable, str(self.BULLET / "prepare_data.py"), "--output-dir", str(output),
                                 "--pieces", "1",
                                 f"http://127.0.0.1:{server.server_port}/web.binpack"],
                                capture_output=True, text=True, env=environment)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(starts, [0, 0, 150_001])
        self.assertEqual(self.read_blocks(output), blocks)

    def write_checkpoint(self, layers):
        """A network with random numbers as the trainer saves it"""
        network = load(TOOLS.parents[1] / "tests" / "test_engine.py").OwnNetwork(layers=layers)
        network.king_area = load(self.BULLET / "export_network.py").KING_AREA
        whole = self.folder / "whole.nnue"
        network.write(whole)
        checkpoint = self.folder / "toto-1"
        checkpoint.mkdir(exist_ok=True)
        data = whole.read_bytes()[64:]
        # the trainer fills the file up to a multiple of 64 bytes
        (checkpoint / "quantised.bin").write_bytes(data + (b"bullet" * 11)[:-len(data) % 64])
        return network, whole, checkpoint

    def test_king_areas_are_the_same_in_both_programs(self):
        source = (self.BULLET / "src" / "main.rs").read_text()
        numbers = re.search(r"const KING_AREA: \[usize; 32\] = \[(.*?)\];", source, re.DOTALL).group(1)
        self.assertEqual([int(number) for number in re.findall(r"\d+", numbers)],
                         load(self.BULLET / "export_network.py").KING_AREA)

    @unittest.skipUnless(ENGINE.exists(), "needs the engine")
    def test_export_and_comparison(self):
        for layers in (False, True):
            with self.subTest(layers=layers):
                self.check_export_and_comparison(layers)

    def check_export_and_comparison(self, layers):
        network, whole, checkpoint = self.write_checkpoint(layers)
        exported = self.folder / "exported.nnue"
        result = self.run_tool("export_network.py", checkpoint, exported)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(exported.read_bytes(), whole.read_bytes())

        # stands in for the trainer, which needs a GPU for this
        positions = load(self.BULLET / "compare_scores.py").POSITIONS
        scores = [network.evaluate(fen) / network.SCALE for fen in positions]
        trainer = self.folder / "trainer"

        def compare(numbers):
            lines = [f"{number}\t{fen}" for number, fen in zip(numbers, positions)]
            trainer.write_text(f"#!{sys.executable}\nprint({chr(10).join(lines)!r})\n")
            trainer.chmod(0o755)
            return self.run_tool("compare_scores.py", "--engine", ENGINE, "--trainer", trainer,
                                 "--checkpoint", checkpoint, "--network", exported)

        result = compare(scores)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("agree", result.stdout)
        result = compare([scores[0] + 1, *scores[1:]])
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("1 scores differ", result.stderr)

    def test_export_refuses_other_designs(self):
        checkpoint = self.folder / "toto-1"
        checkpoint.mkdir()
        for contents in (b"x" * 1000, bytes(25176128)):
            (checkpoint / "quantised.bin").write_bytes(contents)
            result = self.run_tool("export_network.py", checkpoint, self.folder / "bad.nnue")
            self.assertIn("error:", result.stderr)
            self.assertFalse((self.folder / "bad.nnue").exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
