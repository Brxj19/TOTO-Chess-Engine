#!/usr/bin/env python3
"""Automated tests of the TCE engine, run through UCI. Needs only Python 3.

    make test                 build the engine and run everything
    TCE_ENGINE=path/to/tce python3 tests/test_engine.py Search
"""

import hashlib
import itertools
import json
import os
import queue
import random
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ENGINE = str(Path(os.environ.get("TCE_ENGINE", ROOT / "tce")).resolve())
STARTPOS = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"
KIWIPETE = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1"
TIMEOUT = 60
# shared CI computers can pause a process for a while
TIME_ALLOWANCE = 1.0 if os.environ.get("CI") else 0.15


class Engine:
    def __init__(self, cwd=ROOT, command=ENGINE):
        self.process = subprocess.Popen(
            [command],
            cwd=cwd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            bufsize=1,
        )
        self.lines = queue.Queue()
        self.log = []
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def _read(self):
        for line in self.process.stdout:
            self.lines.put(line.rstrip("\n"))
        self.lines.put(None)

    def send(self, *commands):
        self.process.stdin.write("".join(command + "\n" for command in commands))
        self.process.stdin.flush()

    def wait_for(self, prefix, timeout=TIMEOUT):
        """Return all lines up to the first one starting with prefix."""
        output = []
        deadline = time.monotonic() + timeout
        while True:
            try:
                line = self.lines.get(timeout=max(0.01, deadline - time.monotonic()))
            except queue.Empty:
                raise AssertionError(f"no {prefix!r} within {timeout}s, got {output}")
            if line is None:
                raise AssertionError("engine exited:\n" + "\n".join(self.log[-40:]))
            self.log.append(line)
            output.append(line)
            if line.startswith(prefix):
                return output

    def ask(self, command, prefix, timeout=TIMEOUT):
        self.send(command)
        return self.wait_for(prefix, timeout)

    def go(self, arguments, timeout=TIMEOUT):
        """Search and return (best move, info lines)."""
        output = self.ask("go " + arguments, "bestmove", timeout)
        return output[-1].split()[1], [line for line in output if line.startswith("info score")]

    def perft(self, depth):
        return int(self.ask(f"go perft {depth}", "    Nodes:")[-1].split()[1])

    def sync(self):
        return self.ask("isready", "readyok")

    def close(self):
        try:
            self.send("quit")
        except (BrokenPipeError, ValueError):
            pass
        try:
            self.process.wait(10)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()
        self.reader.join(5)
        try:
            self.process.stdin.close()
        except BrokenPipeError:
            pass
        self.process.stdout.close()


class EngineTestCase(unittest.TestCase):
    def setUp(self):
        self.engine = Engine()
        self.addCleanup(self.engine.close)
        # these tests are about the search
        self.engine.send("setoption name OwnBook value false")

    def position(self, fen, moves=""):
        self.engine.send(f"position fen {fen}" + (f" moves {moves}" if moves else ""))


class MoveGenerator(EngineTestCase):
    # published node counts: https://www.chessprogramming.org/Perft_Results
    POSITIONS = [
        (STARTPOS, 5, 4865609),
        (KIWIPETE, 4, 4085603),
        ("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 5, 674624),
        ("r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 4, 422333),
        ("rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 4, 2103487),
        ("r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", 4, 3894594),
    ]

    def test_perft(self):
        for fen, depth, nodes in self.POSITIONS:
            with self.subTest(fen=fen):
                self.position(fen)
                self.assertEqual(self.engine.perft(depth), nodes)

    def test_enpassant_from_fen(self):
        self.position("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1")
        self.assertEqual(self.engine.perft(1), 7)
        self.position("4k3/8/8/3pP3/8/8/8/4K3 w - - 0 1")
        self.assertEqual(self.engine.perft(1), 6)


class Positions(EngineTestCase):
    def test_illegal_fens_are_rejected(self):
        fens = [
            "8/8/8/8/8/8/8/8 w - - 0 1",
            "8/8/8/8/8/8/8/8 w",
            "QQQQQQQQ/QQQQQQQQ/QQQQQQQQ/QQQQQQQQ/8/k7/8/7K b - - 0 1",
            "4k3/8/8/8/8/8/8/4K2P w - - 0 1",
            "4k3/4R3/8/8/8/8/8/4K3 w - - 0 1",
            "4k3/8/8/8/8/8/8/4K3 x - - 0 1",
            "4k3/8/8/8/8/8/4K3 w - - 0 1",
            "4k3/9/8/8/8/8/8/4K3 w - - 0 1",
            "garbage",
            "",
        ]
        self.engine.send("position startpos")
        for fen in fens:
            with self.subTest(fen=fen):
                self.position(fen)
                self.assertTrue(any("invalid FEN" in line for line in self.engine.sync()))
                # the previous position stays on the board
                self.assertEqual(self.engine.perft(2), 400)

    def test_short_fen(self):
        self.position("4k3/8/8/8/8/8/4P3/4K3 w")
        self.assertEqual(self.engine.perft(1), 6)

    def test_castling_needs_a_rook(self):
        self.position("4k3/8/8/8/8/8/8/4K3 w KQ - 0 1")
        self.assertEqual(self.engine.perft(1), 5)

    def test_spaces_and_illegal_moves(self):
        self.engine.send("position  startpos  moves e2e4  e7e5 ")
        self.assertEqual(self.engine.perft(1), 29)
        self.engine.send("position startpos moves e2e4 e7e5 e4e5 a7a6")
        self.assertTrue(any("illegal move" in line for line in self.engine.sync()))
        self.assertEqual(self.engine.perft(1), 29)
        for command in ("position", "position startpos moves e", "position startpos moves "):
            self.engine.send(command)
        self.assertEqual(self.engine.perft(1), 20)

    def test_very_long_game(self):
        moves = " ".join(["g1f3 g8f6 f3g1 f6g8"] * 800)
        self.engine.send("position startpos moves " + moves)
        self.assertEqual(self.engine.perft(1), 20)
        self.assertNotEqual(self.engine.go("depth 4")[0], "(none)")


class Search(EngineTestCase):
    def test_mate_scores(self):
        cases = [
            ("6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1", "mate 1 "),
            ("k7/8/1K6/8/8/8/8/7R b - - 0 1", "mate -1 "),
            ("7k/8/8/8/8/8/R7/1R4K1 w - - 0 1", "mate 2 "),
        ]
        for fen, score in cases:
            with self.subTest(fen=fen):
                self.position(fen)
                self.assertIn(score, self.engine.go("depth 6")[1][-1])

    def test_escapes_from_check_are_searched_at_the_end_of_a_line(self):
        # a search that answers these checks only with captures finds these mates only at depth 2
        for fen, depth, mate in (
            ("6rk/6pp/7N/8/8/8/1Q6/K7 w - - 0 1", 1, "mate 1 "),
            ("k7/1q6/8/8/8/7n/6PP/6RK b - - 0 1", 1, "mate 1 "),
        ):
            with self.subTest(fen=fen):
                self.position(fen)
                self.assertIn(mate, self.engine.go(f"depth {depth}")[1][-1])

    def test_pruning_does_not_hide_mates(self):
        for fen, moves in (
            ("r5rk/5p1p/5R2/4B3/8/8/7P/7K w - - 0 1", 3),
            ("6k1/pp4p1/2p5/2bp4/8/P5Pb/1P3rrP/2BRRN1K b - - 0 1", 2),
            ("1k5r/pP3ppp/3p2b1/1BN1n3/1Q2P3/P1B5/KP3P1P/7q w - - 1 0", 3),
            ("3r4/pR2N3/2pkb3/5p2/8/2B5/qP3PPP/4R1K1 w - - 1 0", 3),
        ):
            with self.subTest(fen=fen):
                self.position(fen)
                self.assertIn(f"mate {moves} ", self.engine.go("depth 9")[1][-1])

    def test_no_legal_moves(self):
        for fen in ("R5k1/5ppp/8/8/8/8/8/6K1 b - - 0 1", "k7/8/1Q6/8/8/8/8/7K b - - 0 1"):
            with self.subTest(fen=fen):
                self.position(fen)
                self.assertEqual(self.engine.go("depth 3")[0], "(none)")

    def test_every_depth_is_searched(self):
        # scores jump here, so the expected window is missed on some depths
        self.position("8/8/8/8/8/4k3/8/4K2R w K - 0 1")
        depths = [int(line.split("depth ")[1].split()[0]) for line in self.engine.go("depth 12")[1]]
        self.assertEqual(depths, list(range(1, 13)))

    def test_fifty_moves(self):
        shuffle = " ".join(["a2b2 h8g8 b2a2 g8h8"] * 25)
        self.position("7k/8/8/8/8/8/R7/K7 w - - 0 1", shuffle)
        self.assertNotEqual(self.engine.go("depth 4")[0], "(none)")
        # nothing but a mate or a draw is possible with the counter at 99
        self.position("7k/8/6K1/8/8/8/8/R7 w - - 99 100")
        best_move, info = self.engine.go("depth 5")
        self.assertEqual(best_move, "a1a8")
        self.assertIn("mate 1 ", info[-1])
        self.position("7k/8/8/8/8/8/R7/K7 w - - 99 100")
        self.assertIn("cp 0 ", self.engine.go("depth 5")[1][-1])

    def test_search_reaches_maximum_depth(self):
        self.position("8/8/8/8/4p3/4P3/4K3/7k w - - 0 1")
        self.assertNotEqual(self.engine.go("movetime 3000")[0], "(none)")
        self.engine.sync()


SHOWN_SCORES = [
    ("rnbqkbnr/1ppp1ppp/8/4p3/4P3/2N2N2/PPPP1PPP/R1BQKB1R w KQkq - 0 4", 346),
    ("6k1/pp3ppp/8/8/3P4/8/PP3PPP/6K1 w - - 0 1", 336),
    ("r4rk1/ppp2ppp/2n5/3q4/3P4/4BN2/PP3PPP/R2Q1RK1 w - - 0 14", 522),
    ("r1bq1rk1/pp2bppp/2n1pn2/2pp4/3P4/2PBPN2/PP1N1PPP/R1BQ1RK1 w - - 0 8", 5),
]


class ShownScore(EngineTestCase):
    def test_same_scale_as_stockfish(self):
        # Stockfish 16's score for each position, TOTO used to show 2.4 times as much
        for fen, stockfish in SHOWN_SCORES:
            with self.subTest(fen=fen):
                self.position(fen)
                score = int(self.engine.go("depth 10")[1][-1].split()[3])
                self.assertAlmostEqual(score, stockfish, delta=max(40, abs(stockfish) * 0.4))


class SeveralLines(EngineTestCase):
    def lines(self, fen, count, limit="depth 7"):
        """The lines of the last finished iteration: (number, score, moves)."""
        self.engine.send("ucinewgame", f"setoption name MultiPV value {count}")
        self.position(fen)
        output = self.engine.ask(f"go {limit}", "bestmove")
        found = {}
        for line in output:
            words = line.split()
            if line.startswith("info score") and "pv" in words:
                number = int(words[words.index("multipv") + 1]) if "multipv" in words else 0
                score = int(words[3]) + (0 if words[2] == "cp" else 100000 if int(words[3]) > 0 else -100000)
                found[number] = (score, words[words.index("pv") + 1:])
        return found, output[-1].split()[1]

    def test_lines_are_different_and_sorted(self):
        for fen in ("r1bqkbnr/pppp1ppp/8/4p3/2BnP3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4",
                    "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1"):
            lines, best = self.lines(fen, 4)
            self.assertEqual(sorted(lines), [1, 2, 3, 4])
            self.assertEqual(lines[1][1][0], best)
            self.assertEqual(len({moves[0] for _, moves in lines.values()}), 4)
            scores = [lines[number][0] for number in (1, 2, 3, 4)]
            self.assertEqual(scores, sorted(scores, reverse=True))

    def test_the_only_good_move_stands_out(self):
        lines, best = self.lines("r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4", 2)
        self.assertEqual(best, "h5f7")
        self.assertGreater(lines[1][0], 90000)
        self.assertLess(lines[2][0], 0)

    def test_no_more_lines_than_moves(self):
        # the king has two squares
        lines, _ = self.lines("7k/8/8/8/8/8/8/K6r w - - 0 1", 5)
        self.assertEqual(sorted(lines), [1, 2])
        self.assertEqual(self.lines("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1", 3), ({}, "(none)"))

    def test_one_line_is_the_default(self):
        fen = "r1bqkbnr/pppp1ppp/8/4p3/2BnP3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4"
        lines, _ = self.lines(fen, 1)
        self.assertEqual(list(lines), [0])

    def test_a_stopped_search_gives_the_best_line(self):
        # the best move has to be right wherever the search is cut off
        for nodes in range(20000, 320000, 20000):
            _, best = self.lines("6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1", 5, f"nodes {nodes}")
            self.assertEqual(best, "a1a8", nodes)


class Exchanges(EngineTestCase):
    # material won by the capture: P 100, N 320, B 330, R 500, Q 900
    CAPTURES = [
        ("4k3/8/8/3p4/4P3/8/8/4K3 w - - 0 1", "e4d5", 100),  # free pawn
        ("4k3/8/4p3/3p4/8/8/3Q4/4K3 w - - 0 1", "d2d5", -800),  # queen for a pawn
        ("4k3/8/4p3/3p4/8/2N5/8/4K3 w - - 0 1", "c3d5", -220),
        ("3rk3/8/8/3p4/8/8/3R4/3RK3 w - - 0 1", "d2d5", 100),  # second rook protects through the first
        ("3rk3/3r4/8/3p4/8/8/3R4/3RK3 w - - 0 1", "d2d5", -400),
        ("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1", "e5d6", 100),  # en passant
        ("3r3k/4P3/8/8/8/8/8/4K3 w - - 0 1", "e7d8q", 1300),  # capture with promotion
        ("2rr3k/4P3/8/8/8/8/8/4K3 w - - 0 1", "e7d8q", 400),
        ("8/8/4k3/3p4/8/8/3R4/4K3 w - - 0 1", "d2d5", -400),  # king recaptures
        ("8/8/4k3/3p4/8/8/3R4/3RK3 w - - 0 1", "d2d5", 100),  # king can't recapture
        ("4k3/2p5/3p4/8/8/8/3r4/K2R4 b - - 0 1", "d2d1", 500),
    ]

    def test_exchange_scores(self):
        for fen, move, score in self.CAPTURES:
            with self.subTest(fen=fen, move=move):
                self.position(fen)
                self.assertEqual(int(self.engine.ask("see " + move, "info string see")[-1].split()[-1]), score)

    def test_sacrifices_are_still_found(self):
        # Philidor's smothered mate gives up the queen
        for fen, best_move, score in [
            ("5r1k/6pp/7N/8/2Q5/8/8/6K1 w - - 0 1", "c4g8", "mate 2 "),
        ]:
            with self.subTest(fen=fen):
                self.position(fen)
                move, info = self.engine.go("depth 7")
                self.assertEqual(move, best_move)
                self.assertIn(score, info[-1])


class TimeControl(EngineTestCase):
    def search_time(self, arguments):
        self.engine.send("position startpos")
        self.engine.sync()
        start = time.monotonic()
        best_move, _ = self.engine.go(arguments)
        self.assertNotEqual(best_move, "(none)")
        return time.monotonic() - start

    def test_always_moves_in_time(self):
        for arguments, limit in [
            ("wtime 1400 btime 1400", 1.0),
            ("wtime 100 btime 100", 0.1),
            ("wtime 1 btime 1", 0.1),
            ("wtime -20 btime -20", 0.1),
            ("wtime 400 btime 400 winc 5000 binc 5000", 0.4),
            ("wtime 1000 btime 1000 movestogo 0", 0.9),
            ("wtime 500 btime 500 movestogo 1", 0.5),
            ("movetime 1", 0.1),
            ("movetime 300", 0.3),
        ]:
            with self.subTest(arguments=arguments):
                self.assertLess(self.search_time(arguments), limit + TIME_ALLOWANCE)

    def test_a_forced_move_is_played_at_once(self):
        # Kxg2 is the only legal move
        self.engine.send("position fen 7k/8/8/8/8/8/6q1/7K w - - 0 1")
        start = time.monotonic()
        move, _ = self.engine.go("wtime 600000 btime 600000")
        self.assertEqual(move, "h1g2")
        self.assertLess(time.monotonic() - start, 1)

    def test_a_clear_move_takes_less_time_than_an_open_position(self):
        def total_time(positions):
            total = 0
            for (fen, expected), clock in itertools.product(positions, (12000, 20000, 32000)):
                self.engine.ask("ucinewgame\nisready", "readyok")
                self.engine.send("position fen " + fen)
                start = time.monotonic()
                move, _ = self.engine.go(f"wtime {clock} btime {clock}")
                total += time.monotonic() - start
                if expected:
                    self.assertEqual(move, expected)
            return total

        # A search ends only after a whole depth, so the time for a single one is a matter of luck
        # A queen or a piece can be taken for nothing
        clear = total_time([
            ("4k3/pppppppp/8/3q4/4P3/8/PPPP1PPP/4K3 w - - 0 1", "e4d5"),
            ("r3k2r/ppp2ppp/2n2n2/3q4/3P4/2N2N2/PPP2PPP/R2QK2R w KQkq - 0 10", "c3d5"),
            ("rnb1kbnr/ppp1pppp/8/3q4/8/2N5/PPPP1PPP/R1BQKBNR w KQkq - 0 3", "c3d5"),
            ("2kr3r/ppp2ppp/2n1b3/4N3/3P2q1/2P1B2P/PP3PP1/R2Q1RK1 w - - 0 15", "e5g4"),
            ("r4rk1/ppp2ppp/2n1b3/3q4/3P4/2N1B3/PP3PPP/R2Q1RK1 w - - 0 14", "c3d5"),
            ("r1b1kbnr/pppp1ppp/2n5/4p1q1/4P3/3P1N2/PPP2PPP/RNBQKB1R w KQkq - 0 4", None),
        ])
        # Openings and middlegames with many good moves
        open_positions = total_time([
            ("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", None),
            ("r1bq1rk1/pp2bppp/2n1pn2/2pp4/3P4/2PBPN2/PP1N1PPP/R1BQ1RK1 w - - 0 8", None),
            ("r1bq1rk1/2p1bppp/p1np1n2/1p2p3/4P3/1BP2N2/PP1P1PPP/RNBQR1K1 w - - 0 9", None),
            ("rnbq1rk1/pp2ppbp/3p1np1/8/3NP3/2N1BP2/PPP3PP/R2QKB1R w KQ - 0 8", None),
            ("r1bqkb1r/1p3ppp/p1nppn2/8/3NP3/2N1B3/PPP1BPPP/R2QK2R w KQkq - 0 8", None),
            ("rnbqr1k1/pp3pbp/3p1np1/2pP4/4P3/2N2N2/PP2BPPP/R1BQ1RK1 w - - 0 10", None),
        ])
        self.assertLess(clear, open_positions)

    def test_the_clock_lasts_for_a_whole_game(self):
        left = 2.0
        moves = []
        for _ in range(60):
            self.engine.send("position startpos moves " + " ".join(moves) if moves else "position startpos")
            start = time.monotonic()
            milliseconds = int(left * 1000)
            move, _ = self.engine.go(f"wtime {milliseconds} btime {milliseconds}")
            left -= time.monotonic() - start
            self.assertGreater(left, 0)
            if move == "(none)":
                break
            moves.append(move)

    def test_node_limit(self):
        self.assertLess(self.search_time("nodes 20000"), 10)

    def test_depth_limits(self):
        for depth in ("0", "-3", "1"):
            self.search_time("depth " + depth)


@unittest.skipIf(os.name == "nt", "one thread only on Windows")
class Threads(EngineTestCase):
    def setUp(self):
        super().setUp()
        self.engine.send("setoption name Threads value 3")

    def helpers(self):
        """Process ids of the helper searches."""
        result = subprocess.run(["pgrep", "-P", str(self.engine.process.pid)], text=True, capture_output=True)
        return [int(line) for line in result.stdout.split()]

    def test_helpers_run_only_during_a_search(self):
        for _ in range(3):
            self.engine.send("position startpos", "go infinite")
            self.engine.wait_for("info score")
            self.assertEqual(len(self.helpers()), min(3, os.cpu_count()) - 1)
            self.engine.ask("stop", "bestmove")
            self.assertEqual(self.helpers(), [])

    def test_never_more_threads_than_cores(self):
        self.engine.send("setoption name Threads value 64", "position startpos", "go infinite")
        self.engine.wait_for("info score")
        self.assertLess(len(self.helpers()), os.cpu_count())
        self.engine.ask("stop", "bestmove")

    def test_helpers_end_with_the_engine(self):
        self.engine.send("position startpos", "go infinite")
        self.engine.wait_for("info score")
        helpers = self.helpers()
        self.engine.process.kill()
        self.engine.process.wait()
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline and any(self.is_running(helper) for helper in helpers):
            time.sleep(0.05)
        self.assertFalse([helper for helper in helpers if self.is_running(helper)])

    @staticmethod
    def is_running(process):
        state = subprocess.run(["ps", "-o", "stat=", "-p", str(process)], text=True, capture_output=True).stdout
        return bool(state.strip()) and not state.strip().startswith("Z")

    def test_results_stay_right(self):
        for hash_size in (4, 64):
            self.engine.send(f"setoption name Hash value {hash_size}")
            for fen, score in (("7k/8/8/8/8/8/R7/1R4K1 w - - 0 1", "mate 2 "),
                               ("k7/8/1K6/8/8/8/8/7R b - - 0 1", "mate -1 ")):
                with self.subTest(hash_size=hash_size, fen=fen):
                    self.position(fen)
                    # the helpers change the order of the search, so that the mate can come a depth or two later
                    self.assertIn(score, self.engine.go("depth 10")[1][-1])

    def test_helpers_print_nothing(self):
        # the first evaluation says which network is used, a helper once wrote that into another line
        line = re.compile(r"info string .*|info score (cp|mate) -?\d+ depth \d+ nodes \d+ time \d+ pv( \w+)* |bestmove \w+")
        for _ in range(40):
            engine = Engine()
            try:
                engine.send("setoption name OwnBook value false", "setoption name Threads value 3", "position startpos")
                output = engine.ask("go depth 6", "bestmove")
            finally:
                engine.close()
            for text in output:
                self.assertTrue(line.fullmatch(text), text)
                self.assertNotIn("info string", text[1:])

    def test_back_to_one_thread(self):
        self.engine.go("depth 8")
        self.engine.send("setoption name Threads value 1", "setoption name Hash value 64", "ucinewgame")
        one = self.engine.go("depth 8")
        self.engine.send("ucinewgame")
        nodes = [re.search(r"nodes (\d+)", info[-1])[1] for _, info in (one, self.engine.go("depth 8"))]
        self.assertEqual(nodes[0], nodes[1])


class Uci(EngineTestCase):
    def test_handshake(self):
        output = self.engine.ask("uci", "uciok")
        self.assertTrue(any(line.startswith("id name") for line in output))
        self.engine.sync()

    def test_board_display(self):
        self.engine.send("position startpos moves e2e4")
        board = "\n".join(self.engine.ask("d", "     Fifty move:"))
        self.assertIn("black", board)
        self.assertIn("a b c d e f g h", board)

    def test_hash_keys_are_independent(self):
        # XOR of a few keys must not give another one, or different positions count as the same
        basis = {}
        for square in range(64):
            for piece in "NB":
                if square in (0, 63):
                    continue
                cells = [""] * 64
                cells[0], cells[63], cells[square] = "k", "K", piece
                rows = ["".join(c or "1" for c in cells[i:i + 8]) for i in range(0, 64, 8)]
                self.engine.send(f"position fen {'/'.join(rows)} w - - 0 1")
                line = self.engine.ask("d", "     Hash key:")[-1]
                key = int(line.split()[-1], 16)
                while key and key.bit_length() in basis:
                    key ^= basis[key.bit_length()]
                if key:
                    basis[key.bit_length()] = key
        self.assertGreaterEqual(len(basis), 60)

    def test_go_without_position(self):
        self.assertNotEqual(self.engine.go("depth 3")[0], "(none)")

    def test_isready_does_not_stop_the_search(self):
        self.engine.send("position startpos", "go infinite")
        time.sleep(0.3)
        output = self.engine.ask("isready", "readyok", 5)
        self.assertFalse(any(line.startswith("bestmove") for line in output))
        time.sleep(0.3)
        self.engine.ask("stop", "bestmove", 5)

    def test_infinite_waits_for_stop(self):
        # mate is found at once, but bestmove may be sent only after "stop"
        self.position("6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1")
        self.engine.send("go infinite")
        with self.assertRaises(AssertionError):
            self.engine.wait_for("bestmove", 1)
        self.assertEqual(self.engine.ask("stop", "bestmove", 5)[-1], "bestmove a1a8")

    def test_commands_sent_during_search_are_kept(self):
        self.engine.send("position startpos", "go movetime 300", "position startpos moves e2e4", "isready")
        self.engine.wait_for("bestmove", 5)
        self.engine.wait_for("readyok", 5)
        moves = self.engine.ask("go perft 1", "    Nodes:")
        self.assertTrue(any("move: e7e5" in line for line in moves))

    def test_quit_during_search(self):
        self.engine.send("position startpos", "go infinite")
        time.sleep(0.3)
        self.engine.send("quit")
        self.engine.process.wait(5)

    def test_end_of_input(self):
        for commands, expected in (("position startpos\ngo infinite\n", "bestmove"),
                                   ("position startpos\ngo depth 6", "depth 6 "),
                                   ("", "")):
            with self.subTest(commands=commands):
                result = subprocess.run([ENGINE], input=commands, cwd=ROOT, text=True,
                                        capture_output=True, timeout=30)
                self.assertEqual(result.returncode, 0)
                self.assertIn(expected, result.stdout)

    def test_hash_option(self):
        for size in (4, 1, 128):
            self.engine.send(f"setoption name Hash value {size}")
            self.assertNotEqual(self.engine.go("depth 5")[0], "(none)")


# Small random network in the .tcennue format, with a plain Python evaluator to compare with.
FEATURES, HALF, HIDDEN1, HIDDEN2, TARGET_SCALE = 64 * 12 * 64, 9, 5, 3, 1000.0


class TinyNetwork:
    def __init__(self, seed=1, output_gain=1.0, version=1):
        self.version = version
        rng = random.Random(seed)
        values = lambda count, limit: [rng.randint(-limit, limit) for _ in range(count)]
        self.scales = {
            "ft_weight": 1e-3,
            "hidden1_weight": 1e-3,
            "hidden1_bias": 1e-6,
            "hidden2_weight": 1e-3,
            "hidden2_bias": 1e-6,
            "output_weight": 1e-3 * output_gain,
            "output_bias": 1e-6 * output_gain,
        }
        self.tensors = [
            ["ft_weight", "h", [FEATURES, HALF], values(FEATURES * HALF, 100)],
            ["hidden1_weight", "h", [HIDDEN1, 2 * HALF], values(HIDDEN1 * 2 * HALF, 900)],
            ["hidden1_bias", "i", [HIDDEN1], [400000] * HIDDEN1],
            ["hidden2_weight", "h", [HIDDEN2, HIDDEN1], values(HIDDEN2 * HIDDEN1, 900)],
            ["hidden2_bias", "i", [HIDDEN2], [400000] * HIDDEN2],
            ["output_weight", "h", [1, HIDDEN2], values(HIDDEN2, 900)],
            ["output_bias", "i", [1], [50000]],
        ]

    def write(self, path, corrupt_checksum=False, padding=""):
        payload, entries = b"", []
        for name, code, shape, values in self.tensors:
            data = struct.pack(f"<{len(values)}{code}", *values)
            entries.append({"name": name, "dtype": {"h": "int16", "i": "int32"}[code],
                            "shape": shape, "offset": len(payload), "size": len(data)})
            payload += data
        metadata = json.dumps({"padding": padding, "tensors": entries,
                               "weight_scales": self.scales}).encode()
        body = struct.pack("<8sIIIIIIdIQ", b"TCENNUE\0", self.version, FEATURES, HALF, HIDDEN1, HIDDEN2, 1,
                           TARGET_SCALE, len(entries), len(metadata)) + metadata + payload
        checksum = hashlib.sha256(body).digest()
        path.write_bytes(body + (bytes(32) if corrupt_checksum else checksum))

    def evaluate(self, fen):
        placement, side = fen.split()[:2]
        pieces = []
        for rank, row in enumerate(placement.split("/")):
            file = 0
            for char in row:
                if char.isdigit():
                    file += int(char)
                else:
                    pieces.append((char, (7 - rank) * 8 + file))
                    file += 1
        data = {name: values for name, _, _, values in self.tensors}

        def accumulator(white):
            flip = 0 if white else 63
            king = next(square for char, square in pieces if char == ("K" if white else "k")) ^ flip
            total = [0] * HALF
            for char, square in pieces:
                if char in "Kk" and self.version == 1:
                    continue
                kind = "pnbrqk".index(char.lower()) + (0 if char.isupper() == white else 6)
                feature = (king * 12 + kind) * 64 + (square ^ flip)
                for i in range(HALF):
                    total[i] += data["ft_weight"][feature * HALF + i]
            return [value * self.scales["ft_weight"] for value in total]

        def layer(name, inputs):
            size = len(inputs)
            return [bias * self.scales[name + "_bias"]
                    + sum(data[name + "_weight"][row * size + i] * self.scales[name + "_weight"] * value
                          for i, value in enumerate(inputs))
                    for row, bias in enumerate(data[name + "_bias"])]

        clip = lambda values: [min(1.0, max(0.0, value)) for value in values]
        x = accumulator(side == "w") + accumulator(side != "w")
        if self.version == 2:
            x = clip(x)
        x = clip(layer("hidden2", clip(layer("hidden1", x))))
        return layer("output", x)[0] * TARGET_SCALE


class OwnNetwork:
    """A file of the design that tools/nnue_train/bullet trains, with random numbers, and its scores"""

    SUMS, AREAS, OUTPUTS, SCALE = 1024, 16, 8, 400.0

    def __init__(self, seed=1, layers=False):
        rng = random.Random(seed)
        self.king_area = [rng.randrange(self.AREAS) for _ in range(32)]
        self.bias = [rng.randint(-50, 200) for _ in range(self.SUMS)]
        # 12288 rows would take long, so some of them repeat
        self.rows = [[rng.randint(-80, 80) for _ in range(self.SUMS)] for _ in range(251)]
        self.layer = [[rng.randint(-127, 127) for _ in range(self.SUMS)] for _ in range(self.OUTPUTS)]
        self.layer_bias = [rng.uniform(-0.5, 0.5) for _ in range(self.OUTPUTS)]
        self.deep = []
        if layers:
            def table(outputs, inputs, size):
                return [[[struct.unpack("<f", struct.pack("<f", rng.uniform(-size, size)))[0] for _ in range(inputs)]
                         for _ in range(outputs)] for _ in range(self.OUTPUTS)]

            weights = [[[rng.randint(-60, 60) for _ in range(self.SUMS)] for _ in range(15)]
                       for _ in range(self.OUTPUTS)]
            # in the order of the file; biases are tables with one column
            self.deep = [weights, table(15, 1, 0.5), table(32, 30, 0.6), table(32, 1, 0.3),
                         table(1, 32, 1.5), table(1, 1, 0.5)]

    @staticmethod
    def row(number):
        return number * 97 % 251

    def write(self, path, **header):
        rows = [struct.pack(f"<{self.SUMS}h", *row) for row in self.rows]
        data = (struct.pack(f"<{self.SUMS}h", *self.bias)
                + b"".join(rows[self.row(i)] for i in range(self.AREAS * 768))
                + b"".join(struct.pack(f"<{self.SUMS}b", *row) for row in self.layer)
                + struct.pack(f"<{self.OUTPUTS}f", *self.layer_bias))
        for number, part in enumerate(self.deep):
            values = [value for table in part for row in table for value in row]
            data += struct.pack(f"<{len(values)}{'f' if number else 'b'}", *values)
        head = {"version": 2 if self.deep else 1, "sums": self.SUMS, "areas": self.AREAS, "outputs": self.OUTPUTS,
                "scale": self.SCALE, "checksum": zlib.crc32(data), **header}
        path.write_bytes(struct.pack("<8s4If32BI", b"TOTONET", head["version"], head["sums"], head["areas"],
                                     head["outputs"], head["scale"], *self.king_area, head["checksum"]) + data)

    def evaluate(self, fen):
        placement, side = fen.split()[:2]
        pieces = []
        for rank, row in enumerate(placement.split("/")):
            file = 0
            for char in row:
                if char.isdigit():
                    file += int(char)
                else:
                    pieces.append((char, (7 - rank) * 8 + file))
                    file += 1

        def inputs(white):
            flip = 0 if white else 56
            king = next(square for char, square in pieces if char == ("K" if white else "k")) ^ flip
            if king % 8 > 3:
                flip ^= 7
                king ^= 7
            sums = list(self.bias)
            for char, square in pieces:
                kind = "pnbrqk".index(char.lower()) + (0 if char.isupper() == white else 6)
                area = self.king_area[king // 8 * 4 + king % 8]
                row = self.rows[self.row(area * 768 + kind * 64 + (square ^ flip))]
                sums = [a + b for a, b in zip(sums, row)]
            sums = [min(255, max(0, value)) for value in sums]
            return [a * b >> 9 for a, b in zip(sums[:512], sums[512:])]

        output = (len(pieces) - 2) // 4
        values = inputs(side == "w") + inputs(side != "w")

        def forward(vector, weights, bias, one=1.0):
            return [sum(a * b for a, b in zip(vector, row)) / one + add for row, add in zip(weights, bias)]

        one = 255 * 255 / 512 * 64
        score = forward(values, [self.layer[output]], [self.layer_bias[output]], one)[0]
        if self.deep:
            def cut(value):
                return min(1.0, max(0.0, value))

            weights_1, bias_1, weights_2, bias_2, weights_3, bias_3 = (
                part[output] if number % 2 == 0 else [row[0] for row in part[output]]
                for number, part in enumerate(self.deep))
            hidden = forward(values, weights_1, bias_1, one)
            hidden = [cut(value * value) for value in hidden] + [cut(value) for value in hidden]
            hidden = [cut(value) ** 2 for value in forward(hidden, weights_2, bias_2)]
            score += forward(hidden, weights_3, bias_3)[0]
        return score * self.SCALE


class Networks(EngineTestCase):
    def setUp(self):
        super().setUp()
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)

    def load(self, path):
        self.engine.send(f"setoption name EvalFile value {path}")
        return "\n".join(self.engine.sync())

    def static_eval(self, fen):
        self.position(fen)
        return int(self.engine.ask("eval", "info string eval")[-1].split()[-1])

    def test_stockfish_network_scores(self):
        # the same on every CPU: SIMD code must agree with the generic one
        self.engine.send("setoption name EvalBackend value stockfish")
        for fen, score in STOCKFISH_SCORES:
            with self.subTest(fen=fen):
                self.assertEqual(self.static_eval(fen), int(score * 9 / 10))

    def test_scores_do_not_depend_on_the_way_to_the_position(self):
        # the search updates the sums of the network move by move, a new engine adds them up once
        self.engine.send("setoption name EvalBackend value stockfish", "setoption name OwnBook value false")
        for start in (KIWIPETE, "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", "4k3/P6p/8/8/8/8/p6P/4K3 w - - 0 1"):
            for moves in ("", "e2e3", "a7a8q", "e1g1", "e1c1 e8g8", "e2a6 b4c3"):
                self.position(start, moves)
                self.engine.go("depth 7")
                # another key, so that the score isn't taken from the table
                self.engine.send("setoption name EvalBackend value stockfish")
                score = int(self.engine.ask("eval", "info string eval")[-1].split()[-1])
                fresh = Engine()
                try:
                    fresh.send("setoption name EvalBackend value stockfish",
                               f"position fen {start}" + (f" moves {moves}" if moves else ""))
                    self.assertEqual(int(fresh.ask("eval", "info string eval")[-1].split()[-1]), score, (start, moves))
                finally:
                    fresh.close()

    def test_new_own_network(self):
        self.engine.send("setoption name OwnBook value false")
        path = self.folder / "toto.nnue"
        for seed, layers in ((1, False), (2, True), (3, True)):
            network = OwnNetwork(seed, layers)
            network.write(path)
            self.assertIn("loaded network", self.load(path))
            scores = set()
            for fen, _ in STOCKFISH_SCORES:
                with self.subTest(fen=fen, seed=seed):
                    scores.add(self.static_eval(fen))
                    self.assertAlmostEqual(self.static_eval(fen), network.evaluate(fen), delta=1.01)
            self.assertGreater(len(scores), 3)
        # sums that the search updated move by move give the same scores
        for start in (KIWIPETE, "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1"):
            self.position(start)
            self.engine.go("depth 5")
            self.engine.send("setoption name EvalBackend value stockfish")
            self.assertAlmostEqual(self.static_eval(start), network.evaluate(start), delta=1.01)

    def test_broken_new_own_networks_are_refused(self):
        network, path = OwnNetwork(), self.folder / "broken.nnue"
        before = self.static_eval(KIWIPETE)
        for header in ({"version": 3}, {"version": 2}, {"sums": 512}, {"areas": 8}, {"outputs": 1}, {"scale": 0.0}, {"checksum": 1}):
            with self.subTest(header=header):
                network.write(path, **header)
                self.assertIn("failed to load network", self.load(path))
        network.write(path)
        data = path.read_bytes()
        for content in (data[:100], data[:-1], data + b"x"):
            path.write_bytes(content)
            self.assertIn("failed to load network", self.load(path))
        OwnNetwork(layers=True).write(path, version=1)
        self.assertIn("failed to load network", self.load(path))
        self.assertEqual(self.static_eval(KIWIPETE), before)

    def test_own_network_matches_reference(self):
        # the padding shifts the alignment of the tensors
        for version, padding in itertools.product((1, 2), ("", "x", "xx", "xxx")):
            network = TinyNetwork(seed=len(padding), version=version)
            path = self.folder / f"tiny network {len(padding)}.tcennue"
            network.write(path, padding=padding)
            self.assertIn("loaded TCE NNUE", self.load(path))
            scores = set()
            for fen, _ in STOCKFISH_SCORES:
                with self.subTest(fen=fen, padding=padding, version=version):
                    score = self.static_eval(fen)
                    scores.add(score)
                    self.assertAlmostEqual(score, network.evaluate(fen), delta=1)
            self.assertGreater(len(scores), 3)

    def test_broken_networks_are_rejected(self):
        bad = self.folder / "bad.tcennue"
        TinyNetwork().write(bad, corrupt_checksum=True)
        self.assertIn("failed to load", self.load(bad))
        network = TinyNetwork()
        network.tensors[1][3].pop()  # shorter than its shape
        network.write(bad)
        self.assertIn("failed to load", self.load(bad))
        network = TinyNetwork()
        network.tensors[1][2] = [HIDDEN1 + 1, 2 * HALF]
        network.write(bad)
        self.assertIn("failed to load", self.load(bad))
        network = TinyNetwork()
        del network.scales["hidden2_bias"]
        network.write(bad)
        self.assertIn("failed to load", self.load(bad))
        TinyNetwork(version=3).write(bad)
        self.assertIn("failed to load", self.load(bad))
        for data in (b"", b"TCENNUE\0", os.urandom(500)):
            bad.write_bytes(data)
            self.assertIn("failed to load", self.load(bad))
        self.engine.send("position startpos")
        self.assertNotEqual(self.engine.go("depth 3")[0], "(none)")

    def test_huge_network_output_is_not_a_mate(self):
        path = self.folder / "huge.tcennue"
        TinyNetwork(output_gain=1e9).write(path)
        self.load(path)
        self.engine.send("position startpos")
        for line in self.engine.go("depth 3")[1]:
            self.assertNotIn("mate", line)

    def test_missing_network_keeps_the_old_one(self):
        self.engine.send("setoption name EvalBackend value stockfish")
        score = self.static_eval(KIWIPETE)
        for name in ("missing.nnue", "missing2.nnue"):
            self.assertIn("failed to load", self.load(self.folder / name))
        self.assertEqual(self.static_eval(KIWIPETE), score)

    def test_switching_backends(self):
        self.engine.send("setoption name EvalBackend value stockfish")
        stockfish = self.static_eval(KIWIPETE)
        path = self.folder / "tiny.tcennue"
        TinyNetwork().write(path)
        self.load(path)
        self.assertEqual(self.static_eval(KIWIPETE), stockfish)
        self.engine.send("setoption name EvalBackend value tce")
        self.assertNotEqual(self.static_eval(KIWIPETE), stockfish)
        self.engine.send("setoption name EvalBackend value stockfish")
        self.assertEqual(self.static_eval(KIWIPETE), stockfish)

    def test_started_from_another_folder(self):
        self.engine.send("setoption name EvalBackend value stockfish")
        expected = self.static_eval(KIWIPETE)
        self.engine.close()
        self.engine = Engine(cwd=self.folder)
        self.addCleanup(self.engine.close)
        self.engine.send("setoption name EvalBackend value stockfish")
        self.assertEqual(self.static_eval(KIWIPETE), expected)


# What Stockfish 15.1 itself says with nn-ad9b42354671.nnue ("eval", NNUE evaluation), in its units
# for the side to move: 361 are a pawn. The search counts 9 for 10 of them.
STOCKFISH_SCORES = [
    (STARTPOS, 69),
    (KIWIPETE, -422),
    ("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1", -52),
    ("r3k2r/pp1n1pp1/1qp1p3/3pP2p/3P2b1/1PP1nN2/P2NBPPP/R2Q1RK1 w kq - 0 11", -191),
    ("8/3r1k2/R7/pP1P4/P2R1P2/3KP2r/8/8 w - - 0 65", 2025),
    ("8/5pk1/6p1/3p4/3P1P2/6P1/5K2/8 b - - 0 42", 155),
    ("4k3/8/8/3K4/8/8/3Q4/8 w - - 0 1", 2376),
]


class DataFiles(unittest.TestCase):
    """The network and the opening book are found in their folders and next to the engine."""

    NETWORK, BOOK = "nn-ad9b42354671.nnue", "toto-book.bin"

    def check(self, networks, books):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        place = Path(folder.name)
        for source, target in ((ROOT / "networks" / self.NETWORK, place / networks), (ROOT / "books" / self.BOOK, place / books)):
            target.mkdir(exist_ok=True)
            shutil.copy(source, target)
        shutil.copy(ENGINE, place / "tce")
        engine = Engine(cwd="/", command=str(place / "tce"))
        self.addCleanup(engine.close)
        engine.send("setoption name EvalBackend value stockfish", "position startpos")
        engine.ask("isready", "readyok")
        self.assertNotIn("ERROR", "\n".join(engine.log))
        self.assertIn("info string book move", engine.ask("go wtime 60000 btime 60000", "bestmove"))
        return engine

    def test_own_folders(self):
        self.check("networks", "books")

    def test_all_in_one_folder(self):
        self.check(".", ".")

    def test_back_to_the_default_by_name(self):
        engine = self.check("networks", "books")
        with tempfile.TemporaryDirectory() as folder:
            network, book = Path(folder) / "other.nnue", Path(folder) / "other.bin"
            shutil.copy(ROOT / "networks" / self.NETWORK, network)
            shutil.copy(ROOT / "books" / self.BOOK, book)
            engine.ask(f"setoption name EvalFile value {network}", "info string loaded network")
            engine.ask(f"setoption name BookFile value {book}", "info string loaded opening book")
        engine.ask(f"setoption name EvalFile value {self.NETWORK}", "info string loaded network")
        engine.ask(f"setoption name BookFile value {self.BOOK}", "info string loaded opening book")


class Openings(unittest.TestCase):
    """The opening book (Polyglot format) and Variety."""

    # keys from the description of the format, with the moves that lead to the position
    KEYS = [
        (0x463B96181691FC9C, "", "e2e4"),
        (0x823C9B50FD114196, "e2e4", "c7c5"),
        (0x0756B94461C50FB0, "e2e4 d7d5", "e4d5"),
        (0x22A48B5A8E47FF78, "e2e4 d7d5 e4e5 f7f5", "e5f6"),  # can capture en passant
        (0x00FDD303C946BDD9, "e2e4 d7d5 e4e5 f7f5 e1e2 e8f7", "g1f3"),  # no castling rights left
        (0x3C8123EA7B067637, "a2a4 b7b5 h2h4 b5b4 c2c4", "b4c3"),
        (0x5C3F9B829B279560, "a2a4 b7b5 h2h4 b5b4 c2c4 b4c3 a1a3", "g8f6"),
    ]

    @staticmethod
    def code(move):
        squares = [ord(move[at]) - ord("a") + 8 * (int(move[at + 1]) - 1) for at in (0, 2)]
        return "nbrq".index(move[4]) + 1 << 12 | squares[0] << 6 | squares[1] if move[4:] else squares[0] << 6 | squares[1]

    def engine_with_book(self, entries):
        """entries: (key, 16 bit code of the move, weight)"""
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        path = Path(folder.name) / "my book.bin"
        path.write_bytes(b"".join(struct.pack(">QHHI", *entry, 0) for entry in entries))
        engine = Engine()
        self.addCleanup(engine.close)
        engine.send(f"setoption name BookFile value {path}")
        engine.wait_for("info string loaded opening book")
        return engine

    def play(self, engine, moves="", go="wtime 400 btime 400"):
        engine.send("position startpos" + (" moves " + moves if moves else ""))
        return engine.go(go)[0]

    def test_positions_are_found(self):
        engine = self.engine_with_book([(key, self.code(move), 1) for key, _, move in self.KEYS])
        for _, moves, answer in self.KEYS:
            engine.send("position startpos" + (" moves " + moves if moves else ""))
            output = engine.ask("go wtime 60000 btime 60000", "bestmove")
            self.assertEqual(output, ["info string book move", "bestmove " + answer], moves)

    def test_analysis_never_uses_the_book(self):
        engine = self.engine_with_book([(self.KEYS[0][0], self.code("a2a3"), 1)])
        self.assertEqual(self.play(engine), "a2a3")
        self.assertEqual(self.play(engine, go="game depth 1"), "a2a3")
        for go in ("depth 4", "movetime 50", "nodes 2000"):
            self.assertNotEqual(self.play(engine, go=go), "a2a3", go)
        engine.send("position startpos", "go infinite")
        time.sleep(0.1)
        self.assertNotIn("a2a3", engine.ask("stop", "bestmove")[-1])

    def test_own_book_leaves_out_a_bad_line(self):
        # Black is a pawn behind after 5...Be7 6.dxe5 dxe5 7.Ng5, so the line may not even begin
        moves = "e2e4 e7e5 g1f3 d7d6 d2d4 b8d7 f1c4"
        engine = Engine()
        self.addCleanup(engine.close)
        engine.send("position startpos moves " + moves)
        self.assertNotIn("info string book move", engine.ask("go wtime 400 btime 400", "bestmove"))

    def test_book_can_be_switched_off(self):
        engine = self.engine_with_book([(self.KEYS[0][0], self.code("a2a3"), 1)])
        engine.send("setoption name OwnBook value false")
        self.assertNotEqual(self.play(engine), "a2a3")
        engine.send("setoption name OwnBook value true")
        self.assertEqual(self.play(engine), "a2a3")

    def test_weights_decide_how_often_a_move_is_played(self):
        key = self.KEYS[0][0]
        engine = self.engine_with_book(
            [(key, self.code("e2e4"), 300), (key, self.code("d2d4"), 100), (key, self.code("a2a3"), 0)])
        played = [self.play(engine) for _ in range(400)]
        self.assertEqual(set(played), {"e2e4", "d2d4"})
        self.assertTrue(240 < played.count("e2e4") < 360, played.count("e2e4"))

    def test_castling_and_illegal_book_moves(self):
        # the format writes castling as the king taking the rook: e1h1
        moves = "e2e4 e7e5 g1f3 b8c6 f1b5 a7a6"
        engine = Engine()
        self.addCleanup(engine.close)
        engine.send("position startpos moves " + moves)
        key = int(engine.ask("bookkey", "info string book key")[-1].split()[-1], 16)
        engine = self.engine_with_book([(key, self.code("e1h1"), 1), (self.KEYS[0][0], self.code("e2e5"), 1)])
        self.assertEqual(self.play(engine, moves), "e1g1")
        # a move that is not legal is ignored
        self.assertRegex(self.play(engine), "^[a-h][1-8][a-h][34]$")

    def test_broken_book_is_refused(self):
        engine = self.engine_with_book([(self.KEYS[0][0], self.code("a2a3"), 1)])
        with tempfile.TemporaryDirectory() as folder:
            for name, content in (("empty.bin", b""), ("cut.bin", b"x" * 40)):
                path = Path(folder) / name
                path.write_bytes(content)
                engine.send(f"setoption name BookFile value {path}")
                engine.wait_for("info string failed to load opening book")
            engine.send(f"setoption name BookFile value {folder}/missing.bin")
            engine.wait_for("info string failed to load opening book")
        self.assertEqual(self.play(engine), "a2a3")

    def test_the_book_of_toto_gives_different_games(self):
        engine = Engine()
        self.addCleanup(engine.close)
        for moves in ("", "e2e4", "d2d4", "g1f3", "c2c4"):
            # some moves are rare on purpose, after d2d4 all but two of them come only 7 times in 100
            played = set()
            for _ in range(500):
                if len(played) >= 3:
                    break
                engine.send("position startpos" + (" moves " + moves if moves else ""))
                output = engine.ask("go wtime 60000 btime 60000", "bestmove")
                self.assertIn("info string book move", output, moves)
                played.add(output[-1])
            self.assertGreaterEqual(len(played), 3, moves)

    def test_variety(self):
        engine = Engine()
        self.addCleanup(engine.close)
        engine.send("setoption name OwnBook value false")

        def moves(position, count=12, go="game depth 5"):
            played = set()
            for _ in range(count):
                engine.send("ucinewgame", "position " + position)
                played.add(engine.go(go)[0])
            return played

        self.assertEqual(len(moves("startpos")), 1)
        engine.send("setoption name Variety value 40")
        self.assertGreater(len(moves("startpos")), 1)
        # analysis, later moves and positions with one good move stay as they are
        self.assertEqual(len(moves("startpos", go="depth 5")), 1)
        self.assertEqual(len(moves("fen rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 13")), 1)
        self.assertEqual(moves("fen rnb1kbnr/pppp1ppp/8/4p3/4P2q/5N2/PPPP1PPP/RNBQKB1R w KQkq - 0 3"), {"f3h4"})


if __name__ == "__main__":
    if not Path(ENGINE).exists():
        sys.exit(f"{ENGINE} not found, run 'make' first")
    unittest.main(verbosity=2)
