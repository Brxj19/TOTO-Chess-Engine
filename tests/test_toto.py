#!/usr/bin/env python3
"""Automated tests of "toto", the terminal program for people. Needs only Python 3.

    make test                              build and run everything
    python3 tests/test_toto.py FullScreen  one group
"""

import base64
import fcntl
import os
import pty
import re
import select
import signal
import struct
import subprocess
import tempfile
import termios
import time
import unittest
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOTO = str(ROOT / "toto")
STARTPOS = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"
SAVED_GAME = str(ROOT / "saved_games" / "tce_lose1.pgn")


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
    def test_help_and_mistakes(self):
        self.assertIn("toto play", run("help"))
        self.assertIn("toto play", run("play", "--help"))
        self.assertIn("unknown command dance", run("dance", code=2))
        self.assertIn("unknown option --fast", run("analyse", "--fast", code=2))
        self.assertIn("needs a value", run("analyse", "--time", code=2))
        self.assertIn("has to be a number", run("analyse", "--time", "soon", code=2))
        self.assertIn("has to be a number", run("play", "--level", "99", code=2))
        self.assertIn("needs a terminal", run(code=1))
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
        for path in sorted((ROOT / "saved_games").glob("*.pgn")):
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


class Window:
    """Runs the full screen app in a pseudo-terminal and keeps what it shows."""

    def __init__(self, *arguments, width=100, height=32, **environment):
        self.grid = {}
        self.width, self.height = width, height
        self.x = self.y = 0
        self.style = {"fore": None, "back": None, "bold": False}
        self.unread = b""
        self.everything = b""
        self.images = []
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            environment = {**os.environ, "TERM": "xterm-256color", "COLORTERM": "truecolor", "TOTO_IMAGES": "off", **environment}
            time.sleep(0.1)  # until the size below is set
            os.execve(TOTO, [TOTO, *arguments], environment)
        self.resize(width, height)

    def resize(self, width, height):
        self.width, self.height = width, height
        self.grid = {}
        fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack("HHHH", height, width, 0, 0))

    def read(self, seconds):
        """Take in what arrives. False when the app has ended."""
        end = time.monotonic() + seconds
        while True:
            if not select.select([self.fd], [], [], max(0, end - time.monotonic()))[0]:
                return True
            try:
                data = os.read(self.fd, 65536)
            except OSError:
                data = b""
            if not data:
                return False
            self.everything += data
            self.unread += data
            self.interpret()

    def interpret(self):
        token = re.compile(rb"\x1b\[([?0-9;]*)([a-zA-Z])|([\x00-\x1a\x1c-\x7f]|[\xc0-\xff][\x80-\xbf]+)")
        # images: what the app sends for them (kitty, iTerm2, sixel) ends with ESC \ or BEL
        parts = re.split(rb"(\x1b_G.*?\x1b\\|\x1b\]1337;.*?\x07|\x1bP.*?\x1b\\)", self.unread, flags=re.S)
        if len(parts) > 1:
            self.images += parts[1::2]
            self.unread = b"".join(parts[0::2])
        at = 0
        while match := token.match(self.unread, at):
            # the last character may still miss some bytes
            if match.group(3) and match.end() == len(self.unread) and match.group(3)[0] >= 0xC0:
                lead = match.group(3)[0]
                if len(match.group(3)) < (4 if lead >= 0xF0 else 3 if lead >= 0xE0 else 2):
                    break
            at = match.end()
            if match.group(3):
                character = match.group(3).decode()
                if character != "\ufe0e":
                    self.grid[self.x, self.y] = (character, dict(self.style))
                    self.x += 1
                continue
            values = match.group(1).decode()
            if match.group(2) == b"H":
                self.y, self.x = (int(value) - 1 for value in values.split(";"))
            elif match.group(2) == b"m":
                parts = values.split(";")
                if parts[0] in ("38", "48"):
                    self.style["fore" if parts[0] == "38" else "back"] = tuple(parts[1:])
                elif parts[0] in ("1", "22"):
                    self.style["bold"] = parts[0] == "1"
        self.unread = self.unread[at:]

    def text(self):
        return "\n".join("".join(self.grid.get((x, y), " ")[0] for x in range(self.width)).rstrip() for y in range(self.height))

    def wait(self, wanted, seconds=30):
        check = wanted if callable(wanted) else lambda: wanted in self.text()
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if check():
                return
            if not self.read(0.05):
                break
        if not check():
            raise AssertionError(f"never saw {wanted!r}:\n{self.text()}")

    def type(self, *keys):
        for key in keys:
            os.write(self.fd, key.encode())
            self.read(0.06)

    def click(self, x, y):
        self.type(f"\x1b[<0;{x + 1};{y + 1}M", f"\x1b[<0;{x + 1};{y + 1}m")

    def click_text(self, text):
        for y, line in enumerate(self.text().split("\n")):
            if text in line:
                return self.click(line.index(text), y)
        raise AssertionError(f"{text!r} is not shown:\n{self.text()}")

    def square(self, name, flipped=False):
        """Middle of a square, found from the labels around the board."""
        lines = self.text().split("\n")
        files = "h g f e d c b a" if flipped else "a b c d e f g h"
        y, line = next((y, line) for y, line in enumerate(lines) if " ".join(line[30:].split()).endswith(files))
        x = line.index(name[0], line.index(files[0] + " ", 30))
        start = line.index(files[0] + " ", 30)
        labels = [(re.search(r"[1-8]", lines[row][start - 8 : start]), row) for row in range(y)]
        ranks = {found.group(): row for found, row in labels if found}
        return x, ranks[name[1]]

    def click_square(self, name, flipped=False):
        self.click(*self.square(name, flipped))

    def piece(self, name):
        return self.grid[self.square(name)][0]

    def wait_for_end(self, seconds=10):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            self.read(0.02)
            pid, status = os.waitpid(self.pid, os.WNOHANG)
            if pid:
                self.pid = 0
                return os.waitstatus_to_exitcode(status)
        raise AssertionError("the app did not end:\n" + self.text())

    def close(self):
        if self.pid:
            os.kill(self.pid, signal.SIGKILL)
            os.waitpid(self.pid, 0)
        os.close(self.fd)


class FullScreen(unittest.TestCase):
    def open(self, *arguments, **options):
        window = Window(*arguments, **options)
        self.addCleanup(window.close)
        window.wait("ENGINE")
        return window

    def start_game(self, window, side=0, level=0):
        """side: 0 White, 1 Black, 2 random, 3 both. level: 0 to 6"""
        window.type("n", *["\x1b[C"] * side, "\x1b[B", *["\x1b[D"] * 7, *["\x1b[C"] * level, "\r")

    def test_play_with_the_mouse_undo_and_quit(self):
        window = self.open()
        self.start_game(window)
        window.wait("Your move")
        window.click_square("e2")
        self.assertEqual(window.grid[window.square("e4")][0], "●")
        window.click_square("e4")
        window.wait("2/2")
        window.wait("Your move")
        self.assertEqual(window.piece("e4"), "♟")
        self.assertEqual(window.piece("e2"), " ")
        window.type("u")
        window.wait("0/0")
        self.assertEqual(window.piece("e2"), "♟")
        window.type("q")
        self.assertEqual(window.wait_for_end(), 0)
        # the terminal is left as it was found
        self.assertTrue(window.everything.endswith(b"\x1b[?25h\x1b[?1049l"))

    def test_play_with_the_keyboard(self):
        window = self.open()
        self.start_game(window, side=3)
        # the cursor starts on e2: show it, pick the pawn, go up twice
        window.type("\x1b[A", "\r", "\x1b[A", "\x1b[A", "\r")
        window.wait("1/1")
        window.type("m", "c5", "\r")
        window.wait("2/2")
        window.type("m", "Ke3", "\r")
        window.wait("not a legal move")
        window.type("\x1b")
        window.wait(lambda: "not a legal move" not in window.text())
        window.type("q")
        window.wait("not saved")
        window.type("q")
        self.assertEqual(window.wait_for_end(), 0)

    def test_computer_opens_when_you_are_black(self):
        window = self.open()
        self.start_game(window, side=1)
        window.wait("1/1")
        window.wait("Your move")
        window.click_square("e7", flipped=True)
        window.click_square("e5", flipped=True)
        window.wait("3/3")

    def test_promotion_and_checkmate(self):
        window = self.open()
        window.type("p", "7k/P7/6K1/8/8/8/8/8 w - - 0 1", "\r")
        window.wait("White to move")
        window.click_square("a7")
        window.click_square("a8")
        window.wait("Turn the pawn into a")
        window.click_text("Rook")
        window.wait("White wins by checkmate")
        self.assertEqual(window.piece("a8"), "♜")
        window.type("u")
        window.wait("0/0")
        window.type("m", "a8=N", "\r")
        window.wait("a8=N")
        window.wait("no side can checkmate")

    def test_analysis_and_replaced_moves(self):
        window = self.open()
        window.type("2")
        for move in ["e4", "e5", "Nf3"]:
            window.type("m", move, "\r")
        window.wait("3/3")
        window.wait(lambda: re.search(r"analysing", window.text()) and re.search(r"depth \d", window.text()))
        window.wait("2... ")
        window.type("[", "[")
        window.wait("Move 1 of 3")
        window.type("m", "c5", "\r")
        window.wait("2/2")
        window.wait("later moves were replaced")
        window.type("u")
        window.wait("1/3")
        window.type("]")
        window.wait("2/3")

    def test_hint_and_level(self):
        window = self.open()
        window.type("h")
        window.wait("Hint: ")
        window.type("+")
        window.wait("Level 6")
        window.type("-", "-")
        window.wait("Level 4")

    def test_review_save_and_open(self):
        window = self.open(SAVED_GAME)
        window.type("v")
        window.wait("reviewing")
        window.type("\x1b")
        window.wait("stopped")
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "short.pgn")
            Path(path).write_text("1. f3 e5 2. g4 Qh4# 0-1\n")
            window.type("o", path, "\r")
            window.wait("0/4")
            window.type("v")
            window.wait("The review is done")
            window.wait("g4??")
            window.click_text("g4??")
            window.wait("g4 was a blunder, better was")
            window.type("s", "\x15", path, "\r")
            window.wait("This file exists")
            self.assertNotIn("TOTO game", Path(path).read_text())
            window.type("\r")
            window.wait("Saved to")
            self.assertRegex(Path(path).read_text(), r"1\. f3 e5 2\. g4 Qh4# 0-1")
            window.type("o", "\x15", "/nowhere.pgn", "\r")
            window.wait("can't read /nowhere.pgn")

    def test_commands_and_help(self):
        window = self.open()
        window.type("\x10", "flip")
        window.wait("No command")
        window.type("\x15", "turn the")
        window.wait("Turn the board around")
        window.type("\r")
        window.wait(lambda: "Commands ─" not in window.text())
        window.square("e2", flipped=True)
        window.type("?")
        window.wait("The mouse works everywhere too")
        window.type("\x1b")
        before = window.grid[0, 5][1]["back"]
        window.type("t")
        window.wait("Catppuccin Mocha")
        self.assertNotEqual(window.grid[0, 5][1]["back"], before)

    def check_png(self, data, transparent):
        self.assertTrue(data.startswith(b"\x89PNG\r\n\x1a\n"))
        chunks, at = {}, 8
        while at < len(data):
            length = int.from_bytes(data[at : at + 4], "big")
            kind, content = data[at + 4 : at + 8], data[at + 8 : at + 8 + length]
            self.assertEqual(zlib.crc32(kind + content), int.from_bytes(data[at + 8 + length : at + 12 + length], "big"))
            chunks[kind] = content
            at += length + 12
        width, height = struct.unpack(">II", chunks[b"IHDR"][:8])
        self.assertEqual(len(zlib.decompress(chunks[b"IDAT"])), (width + 1) * height)
        self.assertEqual(b"tRNS" in chunks, transparent)

    def test_piece_images_for_kitty(self):
        window = self.open(TOTO_IMAGES="kitty")
        window.wait(lambda: sum(b"a=p" in image for image in window.images) == 32)
        # each of the 12 pieces is sent once, in parts of at most 4096 characters
        starts = [i for i, image in enumerate(window.images) if b"a=t" in image]
        self.assertEqual(len(starts), 12)
        data = b""
        for image in window.images[starts[0] :]:
            control, part = image[3:-2].split(b";")
            self.assertLessEqual(len(part), 4096)
            data += part
            if b"m=0" in control:
                break
        self.check_png(base64.b64decode(data), transparent=True)
        self.assertEqual(window.piece("e2"), " ")

        # a move takes one image away and puts one down
        window.images.clear()
        window.type("2", "m", "e4", "\r")
        window.wait("1/1")
        self.assertTrue(any(b"a=d,d=i,i=80," in image for image in window.images))  # 80 is "P"
        self.assertFalse(any(b"a=t" in image for image in window.images))
        # "b" shows characters instead
        window.type("b")
        window.wait(lambda: window.piece("e4") == "♟")
        window.type("q", "q")
        self.assertEqual(window.wait_for_end(), 0)
        self.assertIn(b"a=d,d=A", window.images[-1])

    def test_piece_images_for_iterm(self):
        window = self.open(TOTO_IMAGES="", TERM_PROGRAM="iTerm.app")
        window.wait(lambda: len(window.images) == 32)
        control, data = window.images[0][:-1].split(b":")
        self.assertIn(b"width=7;height=3;", control)
        data = base64.b64decode(data)
        self.assertIn(b"size=%d;" % len(data), control)
        self.check_png(data, transparent=False)
        # images replace characters, so the squares are written again without them
        window.type("b")
        window.wait(lambda: window.piece("e1") == "♚")

    def test_asks_the_terminal_for_images(self):
        window = self.open(TOTO_IMAGES="", TERM_PROGRAM="ghostty", LC_TERMINAL="", TMUX_PANE="")
        if "TMUX" in os.environ:
            self.skipTest("tmux passes no images on")
        self.assertIn(b"a=q", window.images[0])
        self.assertEqual(window.piece("e1"), "♚")
        window.type("\x1b_Gi=31;OK\x1b\\")
        window.wait(lambda: sum(b"a=p" in image for image in window.images) == 32)

    def test_piece_images_in_vscode(self):
        window = self.open(TOTO_IMAGES="", TERM_PROGRAM="vscode", LC_TERMINAL="")
        if "TMUX" in os.environ:
            self.skipTest("tmux passes no images on")
        self.assertEqual(window.images, [])  # not asked about kitty images, which it shows only once each
        window.type("\x1b[?62;4;9;22c")
        window.wait(lambda: sum(b"]1337;File=" in image for image in window.images) == 32)

    def test_vscode_with_images_turned_off(self):
        window = self.open(TOTO_IMAGES="", TERM_PROGRAM="vscode", LC_TERMINAL="", width=130)
        if "TMUX" in os.environ:
            self.skipTest("tmux passes no images on")
        window.type("\x1b[?1;2c")
        window.wait("turn on terminal.integrated.enableImages")
        self.assertEqual(window.images, [])

    def test_piece_images_as_sixel(self):
        window = self.open(TOTO_IMAGES="", TERM_PROGRAM="", LC_TERMINAL="")
        if "TMUX" in os.environ:
            self.skipTest("tmux passes no images on")
        window.type("\x1b[6;18;9t", "\x1b[?62;4c")
        sixels = lambda: [image for image in window.images if image.startswith(b"\x1bP")]
        window.wait(lambda: len(sixels()) == 32)
        for image in sixels():
            # 7 x 3 characters of 9 x 18 dots, in rows of 6 dots that never leave the square
            self.assertTrue(image.startswith(b'\x1bP0;1;0q"1;1;63;54#'))
            rows = image[:-2].split(b'"', 1)[1].split(b"-")
            self.assertEqual(len(rows), 9)
            for line in b"-".join(rows[1:]).replace(b"-", b"$").split(b"$"):
                drawn = re.sub(rb"!(\d+)(.)", lambda match: match.group(2) * int(match.group(1)), re.sub(rb"#\d+", b"", line))
                self.assertLessEqual(len(drawn), 63)
        # a dialog makes the board darker, which wipes the pieces away: they are drawn again, and once more after it
        window.images.clear()
        window.type("m")
        window.wait(lambda: len(sixels()) > 10)
        window.images.clear()
        window.type("\x1b")
        window.wait(lambda: len(sixels()) == 32)

    def test_pieces_keep_their_color(self):
        """Some terminals recolor text that is hard to read, so white pieces need a white tile."""
        for width, height in [(70, 24), (80, 24), (100, 32), (160, 48)]:
            with self.subTest(width=width):
                window = self.open(width=width, height=height)
                tiles = {name: window.grid[window.square(name)][1] for name in ("a1", "b1", "a8", "b8")}
                for name, style in tiles.items():
                    white = ("2", "255", "255", "255")
                    self.assertEqual(style["back" if name[1] == "1" else "fore"], white)
                self.assertEqual(tiles["a1"], {**tiles["b1"]})

    def test_no_images_in_apple_terminal(self):
        window = self.open(TOTO_IMAGES="", TERM_PROGRAM="Apple_Terminal", LC_TERMINAL="")
        window.type("b")
        window.wait("This terminal can't show pictures")
        self.assertEqual(window.images, [])
        self.assertEqual(window.piece("e1"), "♚")

    def test_board_grows_with_the_window(self):
        # four rows have no middle for a character, so only pictures use them
        for images, width, height, rows in [
            ("off", 80, 24, 2), ("off", 100, 32, 3), ("off", 120, 40, 3), ("off", 160, 48, 5),
            ("kitty", 80, 24, 2), ("kitty", 120, 40, 4), ("kitty", 150, 40, 4), ("kitty", 160, 48, 5),
        ]:  # fmt: skip
            with self.subTest(images=images, width=width):
                window = self.open(width=width, height=height, TOTO_IMAGES=images)
                self.assertEqual(window.square("e1")[1] - window.square("e2")[1], rows)

    def test_pasted_text_is_no_shortcut(self):
        window = self.open()
        window.type("\x1b[200~quit\x1b[201~")
        window.type("p", "\x1b[200~8/8/8/4k3/8/8/4P3/4K3 w - - 0 1\n\x1b[201~", "\r")
        window.wait("White to move")
        self.assertEqual(window.piece("e5"), "♚")

    def test_window_sizes(self):
        window = self.open(width=160, height=45)
        for width, height in [(120, 32), (80, 24), (60, 20), (50, 18), (100, 12), (20, 5), (1, 1), (200, 60)]:
            window.resize(width, height)
            window.wait("Please make" [:width] if width < 40 or height < 15 else "a", 10)
            window.type("?", "\x1b", "n", "\x1b", "\x10", "\x1b")
            window.read(0.1)
        window.wait("ENGINE")

    def test_engine_problems(self):
        window = Window(TCE_ENGINE="/nowhere/tce")
        self.addCleanup(window.close)
        window.wait("MOVES")
        window.type("m", "e4", "\r")
        window.wait("can't find the engine")
        window.wait("not running")
        window.type("q", "q")
        self.assertEqual(window.wait_for_end(), 0)

    def test_leaves_cleanly_when_asked_to_stop(self):
        window = self.open()
        window.type("2")
        window.wait("analysing")
        os.kill(window.pid, signal.SIGTERM)
        self.assertEqual(window.wait_for_end(), 0)
        self.assertTrue(window.everything.endswith(b"\x1b[?1049l"))


if __name__ == "__main__":
    unittest.main(verbosity=2)
