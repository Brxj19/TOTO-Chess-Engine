#!/usr/bin/env python3
"""Let the engine play quick games against itself and save labelled positions.

The output has the columns of label_positions.py, so build_features.py can read it.
Scores are from the side to move and come from the evaluation the engine uses now.
"""

from __future__ import annotations

import argparse
import csv
import multiprocessing
import random
import subprocess
from pathlib import Path

import chess

CSV_COLUMNS = ["fen", "eval_cp", "best_move", "nodes", "result"]
MAX_PLIES = 240
# a game this one-sided teaches nothing new after a few moves
DECIDED_CP = 1000
# the engine shows 100 for a pawn, but its networks are trained in the units of its search (see train_packed.py)
SEARCH_UNITS = 2.4
DECIDED_PLIES = 4


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Create training positions from self-play.")
    parser.add_argument("--engine", default="./tce", help="Engine command path.")
    parser.add_argument("--output", required=True, type=Path, help="Output CSV file.")
    parser.add_argument("--positions", required=True, type=int, help="Number of positions to save.")
    parser.add_argument("--nodes", type=int, default=5000, help="Search effort for each move.")
    parser.add_argument("--random-plies", type=int, default=8, help="Random moves at the start of a game.")
    parser.add_argument("--random-move-rate", type=float, default=0.02,
                        help="Share of random moves later on, so that lost pieces are seen too.")
    parser.add_argument("--workers", type=int, default=multiprocessing.cpu_count())
    parser.add_argument("--seed", type=int, default=1)
    args = parser.parse_args()
    if args.positions < 1 or args.nodes < 1 or args.workers < 1:
        parser.error("--positions, --nodes and --workers must be at least 1")
    if args.random_plies < 0 or not 0.0 <= args.random_move_rate <= 1.0:
        parser.error("--random-plies must not be negative, --random-move-rate must be in [0, 1]")
    return args


class Engine:
    def __init__(self, path: str) -> None:
        self.process = subprocess.Popen([path], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)

    def search(self, fen: str, nodes: int) -> tuple[chess.Move, int | None]:
        """Returns the best move and the score, or None for a mate score."""
        self.process.stdin.write(f"position fen {fen}\ngo nodes {nodes}\n")
        self.process.stdin.flush()
        score = None
        for line in self.process.stdout:
            words = line.split()
            if words[:3] == ["info", "score", "cp"]:
                score = round(int(words[3]) * SEARCH_UNITS)
            elif words[:3] == ["info", "score", "mate"]:
                score = None
            elif words[:1] == ["bestmove"]:
                return chess.Move.from_uci(words[1]), score
        raise RuntimeError("the engine stopped")


def random_opening(rng: random.Random, plies: int) -> chess.Board:
    while True:
        board = chess.Board()
        for _ in range(plies):
            moves = list(board.legal_moves)
            if not moves:
                break
            board.push(rng.choice(moves))
        if not board.is_game_over():
            return board


def is_quiet(board: chess.Board, best_move: chess.Move) -> bool:
    """The network judges positions in which no exchange is going on."""
    return not board.is_check() and not board.is_capture(best_move) and best_move.promotion is None


def play_game(engine: Engine, rng: random.Random, args: argparse.Namespace) -> list[dict[str, object]]:
    board = random_opening(rng, args.random_plies)
    rows = []
    decided = 0
    while not board.is_game_over(claim_draw=False) and board.ply() < MAX_PLIES:
        if board.is_repetition(3) or board.halfmove_clock >= 100:
            break
        best_move, score = engine.search(board.fen(), args.nodes)
        if score is not None and is_quiet(board, best_move):
            rows.append({"fen": board.fen(), "eval_cp": score, "best_move": best_move.uci(), "nodes": args.nodes})
        decided = decided + 1 if score is None or abs(score) >= DECIDED_CP else 0
        if decided >= DECIDED_PLIES:
            break
        random_move = rng.random() < args.random_move_rate
        board.push(rng.choice(list(board.legal_moves)) if random_move else best_move)

    result = board.result(claim_draw=True)
    for row in rows:
        row["result"] = result
    return rows


def run_worker(worker: int, args: argparse.Namespace, queue: multiprocessing.Queue) -> None:
    rng = random.Random(f"{args.seed}-{worker}")
    # The engine ends by itself when this process is stopped
    engine = Engine(args.engine)
    while True:
        queue.put(play_game(engine, rng, args))


def main() -> None:
    args = parse_args()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    queue: multiprocessing.Queue = multiprocessing.Queue(maxsize=args.workers * 4)
    workers = [
        multiprocessing.Process(target=run_worker, args=(worker, args, queue), daemon=True)
        for worker in range(args.workers)
    ]
    for worker in workers:
        worker.start()

    seen: set[str] = set()
    games = 0
    with args.output.open("w", encoding="utf-8", newline="") as csv_file:
        writer = csv.DictWriter(csv_file, fieldnames=CSV_COLUMNS)
        writer.writeheader()
        while len(seen) < args.positions:
            rows = queue.get(timeout=300)
            games += 1
            for row in rows:
                key = " ".join(str(row["fen"]).split()[:4])
                if key not in seen and len(seen) < args.positions:
                    seen.add(key)
                    writer.writerow(row)
            if games % 200 == 0:
                print(f"{games} games, {len(seen)} positions", flush=True)
    for worker in workers:
        worker.terminate()
    print(f"Done: {len(seen)} positions from {games} games in {args.output}")


if __name__ == "__main__":
    main()
