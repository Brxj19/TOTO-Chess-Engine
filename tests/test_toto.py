#!/usr/bin/env python3
"""Automated tests of "toto", the terminal program for people. Needs only Python 3.

    make test                              build and run everything
    python3 tests/test_toto.py Commands    one group
"""

import os
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOTO = str(ROOT / "toto")
STARTPOS = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"


def run(*arguments, stdin="", code=0, **environment):
    result = subprocess.run(
        [TOTO, *arguments], input=stdin, capture_output=True, text=True, timeout=120,
        env={**os.environ, **environment},
    )
    if result.returncode != code:
        raise AssertionError(f"exit code {result.returncode}, not {code}:\n{result.stdout}\n{result.stderr}")
    return result.stdout if code == 0 else result.stderr


class Rules(unittest.TestCase):
    def test_move_counts(self):
        # known numbers: castling, en passant, promotions and pins all happen here
        for fen, depth, count in [
            (STARTPOS, 4, 197281),
            ("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 3, 97862),
            ("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 4, 43238),
            ("r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 3, 9467),
            ("rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 3, 62379),
        ]:
            with self.subTest(fen=fen):
                self.assertEqual(int(run("perft", str(depth), fen)), count)

    def moves(self, fen):
        return re.search(r"legal moves: (.*)", run("show", fen)).group(1).split()

    def test_notation(self):
        moves = self.moves("4k3/8/8/8/8/8/4K3/R6R w - - 0 1")
        self.assertIn("Rad1", moves)
        self.assertIn("Rhd1", moves)
        self.assertIn("Rh8+", moves)
        self.assertIn("R1a3", self.moves("4k3/8/8/R7/8/8/4K3/R7 w - - 0 1"))
        self.assertIn("Qa1b2", self.moves("6k1/8/8/8/8/Q7/8/Q1Q4K w - - 0 1"))
        self.assertIn("bxa8=N", self.moves("r6k/1P6/8/8/8/8/8/7K w - - 0 1"))
        self.assertIn("exd6", self.moves("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1"))
        self.assertIn("Ra8#", self.moves("6k1/5ppp/8/8/8/8/8/R6K w - - 0 1"))

    def test_typed_moves(self):
        for typed in ["e4 e5 Nf3 Nc6 Bc4 Bc5 O-O", "1.e4 e5 2.nf3 nc6 3.bc4 bc5 4.0-0", "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 e1g1"]:
            self.assertIn("r1bqk1nr/pppp1ppp/2n5/2b1p3/2B1P3/5N2/PPPP1PPP/RNBQ1RK1 b kq - 5 4", run("show", "--moves", typed))
        self.assertIn("not a legal move: Ke2", run("show", "--moves", "Ke2", code=2))

    def test_endings(self):
        self.assertIn("White wins by checkmate", run("show", "--moves", "e4 e5 Bc4 Nc6 Qh5 Nf6 Qxf7#"))
        self.assertIn("stalemate", run("show", "7k/5Q2/6K1/8/8/8/8/8 b - - 0 1"))
        self.assertIn("no side can checkmate", run("show", "7k/8/6K1/8/8/8/8/6N1 b - - 0 1"))
        self.assertIn("Draw by repetition", run("show", "--moves", "Nf3 Nf6 Ng1 Ng8 Nf3 Nf6 Ng1 Ng8"))
        self.assertNotIn("Draw", run("show", "--moves", "Nf3 Nf6 Ng1 Ng8 Nf3 Nf6 Ng1"))
        self.assertIn("fifty-move", run("show", "7k/8/6K1/8/8/8/8/R7 b - - 100 90"))

    def test_bad_positions(self):
        for fen in ["hello", "8/8/8/8/8/8/8/8 w - - 0 1", "k7/8/8/8/8/8/8/K6 w - -", "k7/8/8/8/8/8/8/K7/8 w - -",
                    "k6P/8/8/8/8/8/8/K7 w - -", "kR6/8/8/8/8/8/8/K7 w - -", "k7/8/8/8/8/8/8/K7 x - -", "9/8/8/8/8/8/8/8 w"]:
            with self.subTest(fen=fen):
                self.assertIn("bad position", run("show", fen, code=2))


class Commands(unittest.TestCase):
    def test_version(self):
        # the same number everywhere, and the change list knows it
        number = re.search(r'TOTO_VERSION "([\d.]+)"', (ROOT / "src/version.h").read_text())[1]
        text = run("version")
        self.assertRegex(text, rf"^TOTO {re.escape(number)} \(.+\)$")
        engine = ROOT / "tce"
        self.assertEqual(subprocess.check_output([engine, "--version"], text=True, timeout=10).strip(), text.strip())
        uci = subprocess.run([engine], input="uci\nquit\n", capture_output=True, text=True, timeout=20).stdout
        self.assertIn(f"id name TOTO {number}\n", uci)
        self.assertIn(f"\n## {number} (", (ROOT / "CHANGELOG.md").read_text())

    def test_help_and_mistakes(self):
        self.assertIn("toto play", run("help"))
        self.assertIn("toto play", run("play", "--help"))
        self.assertIn("unknown command dance", run("dance", code=2))
        self.assertIn("unknown option --fast", run("analyse", "--fast", code=2))
        self.assertIn("needs a value", run("analyse", "--time", code=2))
        self.assertIn("has to be a number", run("analyse", "--time", "soon", code=2))
        self.assertIn("has to be a number", run("play", "--level", "99", code=2))
        self.assertEqual(run(), run("help"))
        self.assertIn("can't read", run("review", "missing.pgn", code=1))
        self.assertIn("can't find the engine", run("analyse", code=1, TCE_ENGINE="/nowhere/tce"))
        self.assertIn("stopped unexpectedly", run("analyse", code=1, TCE_ENGINE="/bin/true" if os.path.exists("/bin/true") else "/usr/bin/true"))

    def test_analyse(self):
        mate = "6k1/5ppp/8/8/8/8/8/R6K w - - 0 1"
        self.assertEqual(run("analyse", mate, "--depth", "4", "--best"), "a1a8\n")
        self.assertRegex(run("analyse", mate, "--depth", "4"), r"Best move: Ra8#   score M1")
        # scores are from White's side, also when Black moves
        black = "r6k/8/8/8/8/8/5PPP/6K1 b - - 0 1"
        self.assertRegex(run("analyse", black, "--depth", "4"), r"Best move: Ra1#   score -M1")
        self.assertIn("the game is over", run("analyse", "--moves", "f3 e5 g4 Qh4", code=1))

    def test_review(self):
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "game.pgn")
            Path(path).write_text('[White "A \\"B\\""]\n[Black "C"]\n\n1. f3 {a (strange) move} e5 (1... d5 2. e4) 2. g4?? $4 Qh4# 0-1\n')
            output = run("review", path, "--depth", "5")
            self.assertIn('A "B" - C  0-1', output)
            self.assertRegex(output, r"2\. g4\?\?.*-M1   better:")
            self.assertRegex(output, r"2\.\.\. Qh4# ")
            Path(path).write_text("1. e4 e4\n")
            self.assertIn("move 1 of Black is not legal: e4", run("review", path, code=1))

    def test_all_saved_games_can_be_read(self):
        for path in sorted((ROOT / "games").glob("*.pgn")):
            with self.subTest(path=path.name):
                self.assertIn("inaccuracies", run("review", str(path), "--depth", "1"))

    def test_bench(self):
        self.assertRegex(run("bench", "--depth", "3"), r"[\d,]+ positions in [\d.]+ seconds, [\d,]+ per second")

    def test_text_game(self):
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "my game.pgn")
            output = run("play", "--level", "1", stdin=f"e5\ne4\nundo\nd4\nhint\nmoves\nresign\nNf3\nsave {path}\nsave {path}\nquit\n")
            self.assertIn('"e5" is not a legal move', output)
            self.assertEqual(output.count("TOTO plays 1..."), 2)
            self.assertIn("Try ", output)
            self.assertIn("Black wins, White resigned", output)
            self.assertIn("The game is over", output)
            self.assertIn("already exists", output)
            saved = Path(path).read_text()
            self.assertIn('[White "You"]', saved)
            self.assertRegex(saved, r"\n1\. d4 \S+ 0-1\n")
        self.assertIn("TOTO plays 1. ", run("play", "--black", "--depth", "1"))

    def test_text_game_ends_with_checkmate(self):
        output = run("play", "--level", "1", "--fen", "6k1/5ppp/8/8/8/8/8/R6K w - - 0 1", stdin="Ra8\n")
        self.assertIn("White wins by checkmate", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
