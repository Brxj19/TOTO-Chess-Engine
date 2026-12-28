#!/usr/bin/env python3
"""Tries TOTO with the settings of the bot. Needs no Lichess account and no internet.

    python3 check.py config.yml
"""

import sys
from pathlib import Path

import chess
import chess.engine
import chess.polyglot
import yaml


def main():
    settings = yaml.safe_load(Path(sys.argv[1]).read_text())["engine"]
    program = Path(settings["dir"]) / settings["name"]
    with chess.engine.SimpleEngine.popen_uci(str(program), cwd=settings["working_dir"]) as engine:
        # An option that TOTO doesn't know is an error here, as it would be in the bot.
        engine.configure(settings["uci_options"])
        board = chess.Board()
        # After a move that is in no book
        board.push_san("a4")
        clock = chess.engine.Limit(white_clock=10, black_clock=10, white_inc=0.1, black_inc=0.1)
        played = engine.play(board, clock, info=chess.engine.INFO_ALL)
        print(f"Engine: {engine.id['name']}")
        print(f"Move:   {board.san(played.move)} (depth {played.info['depth']})")
    for book in settings["polyglot"]["book"]["standard"]:
        with chess.polyglot.open_reader(book) as reader:
            moves = [chess.Board().san(entry.move) for entry in reader.find_all(chess.Board())]
        print(f"Book:   {len(moves)} first moves, such as {', '.join(moves[:4])}")
        if not moves:
            sys.exit("The opening book has no first move")


if __name__ == "__main__":
    main()
