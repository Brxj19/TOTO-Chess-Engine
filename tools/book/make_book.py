#!/usr/bin/env python3
"""Makes toto-book.bin from named openings that an engine has checked.

    pip install chess
    git clone https://github.com/lichess-org/chess-openings    (CC0, public domain)
    python3 tools/book/make_book.py chess-openings/*.tsv --engine stockfish --scores scores.json --out books/toto-book.bin

The more named lines go through a move, the more often it is played. The engine takes out the moves that are
clearly worse than the best one, or that lead to a bad position. Scores are kept in a file, so a second run needs no engine.
"""

import argparse
import collections
import json
import math
import struct
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import chess
import chess.engine
import chess.polyglot


def read_lines(paths):
    """Return {position: {move: number of named lines that play it}}, positions as EPD."""
    moves = collections.defaultdict(collections.Counter)
    for path in paths:
        for row in Path(path).read_text(encoding="utf-8").splitlines()[1:]:
            board = chess.Board()
            for word in row.split("\t")[2].split():
                if not word.endswith("."):
                    move = board.parse_san(word)
                    moves[board.epd()][move.uci()] += 1
                    board.push(move)
    return moves


def after(position, move):
    board = chess.Board()
    board.set_epd(position)
    board.push_uci(move)
    return board.epd()


def score_positions(positions, engine_path, nodes, workers):
    """Yield {position: centipawns for the side to move} for one part of the positions after the other."""

    def work(part):
        scores = {}
        with chess.engine.SimpleEngine.popen_uci(engine_path) as engine:
            for position in part:
                board = chess.Board()
                board.set_epd(position)
                info = engine.analyse(board, chess.engine.Limit(nodes=nodes))
                scores[position] = info["score"].relative.score(mate_score=10000)
        return scores

    with ThreadPoolExecutor(workers) as pool:
        yield from pool.map(work, [positions[start:start + 100] for start in range(0, len(positions), 100)])


def look_ahead(moves, scores):
    """Return the scores with refutations: a position is at least as good as its best known move."""
    values = {}

    def value(position, path):
        if position not in values:
            best = scores[position]
            for move in moves.get(position, ()):
                child = after(position, move)
                if child not in path:
                    best = max(best, -value(child, path | {child}))
            values[position] = best
        return values[position]

    for position in moves:
        value(position, {position})
    return values


def choose_moves(moves, scores, max_loss, max_behind):
    """Return {position: {move: weight from 1 to 65535}}."""
    book = {}
    scores = {**scores, **look_ahead(moves, scores)}
    for position, known in moves.items():
        # the best move may be one that no named line plays
        values = {move: -scores[after(position, move)] for move in known}
        best = max(scores[position], max(values.values()))
        good = {}
        for move, lines in known.items():
            loss = best - values[move]
            if loss <= max_loss and values[move] >= -max_behind:
                # the square root keeps rare openings in play, and a worse move is played less often
                good[move] = math.sqrt(lines) * math.exp(-loss / 20)
        if good:
            top = max(good.values())
            book[position] = {move: max(1, round(1000 * value / top)) for move, value in good.items()}
    return book


def encode(position, move):
    """The 16 bits of a move: castling is the king taking its rook."""
    board = chess.Board()
    board.set_epd(position)
    move = chess.Move.from_uci(move)
    target = move.to_square
    if board.is_castling(move):
        rank = chess.square_rank(target)
        target = chess.square(7 if chess.square_file(target) == 6 else 0, rank)
    promotion = move.promotion - 1 if move.promotion else 0
    return chess.polyglot.zobrist_hash(board), promotion << 12 | move.from_square << 6 | target


def write_book(book, path):
    entries = []
    for position, moves in book.items():
        for move, weight in moves.items():
            key, code = encode(position, move)
            entries.append((key, code, weight))
    entries.sort(key=lambda entry: (entry[0], -entry[2], entry[1]))
    Path(path).write_bytes(b"".join(struct.pack(">QHHI", key, code, weight, 0) for key, code, weight in entries))
    return len(entries)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("lines", nargs="+", help="the .tsv files of lichess-org/chess-openings")
    parser.add_argument("--engine", help="UCI engine that checks the moves")
    parser.add_argument("--nodes", type=int, default=250000, help="how long it thinks about a position")
    parser.add_argument("--workers", type=int, default=4)
    parser.add_argument("--scores", default="scores.json", help="where the scores are kept")
    parser.add_argument("--max-loss", type=int, default=45, help="centipawns a move may be worse than the best one")
    parser.add_argument("--max-behind", type=int, default=60, help="centipawns the side that moves may be behind")
    parser.add_argument("--out", default="books/toto-book.bin")
    options = parser.parse_args()

    moves = read_lines(options.lines)
    positions = set(moves) | {after(position, move) for position, known in moves.items() for move in known}
    scores = json.loads(Path(options.scores).read_text()) if Path(options.scores).exists() else {}
    missing = sorted(positions - set(scores))
    if missing:
        if not options.engine:
            parser.error(f"{len(missing)} positions have no score, --engine is needed")
        for part in score_positions(missing, options.engine, options.nodes, options.workers):
            scores.update(part)
            Path(options.scores).write_text(json.dumps(scores))
    book = choose_moves(moves, scores, options.max_loss, options.max_behind)
    print(f"{write_book(book, options.out)} moves in {len(book)} positions")


if __name__ == "__main__":
    main()
