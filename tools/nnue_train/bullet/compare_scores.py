#!/usr/bin/env python3
"""Check that the engine and the trainer give the same scores with the same network.

They differ a little, because the engine calculates with whole numbers.
"""

from __future__ import annotations

import argparse
import struct
import subprocess
from pathlib import Path

POSITIONS = [
    "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
    "rnbqkbnr/pppp1ppp/8/4p3/4P3/8/PPPP1PPP/RNBQKBNR w KQkq - 0 2",
    "r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R b KQkq - 3 3",
    "r2q1rk1/ppp2ppp/2npbn2/2b1p3/4P3/2NPBN2/PPPQ1PPP/2KR1B1R w - - 0 9",
    "r1b2rk1/pp1nqppp/2p1pn2/3p4/2PP4/2NBPN2/PP3PPP/R2Q1RK1 b - - 0 10",
    "2r3k1/1p3ppp/p3p3/3pP3/3P4/1Q3N2/PP3PPP/6K1 w - - 0 25",
    "2r3k1/1p3ppp/p3p3/3pP3/3P4/1Q3N2/PP3PPP/6K1 b - - 0 25",
    "8/5pk1/6p1/3R4/1r5P/6P1/5PK1/8 w - - 0 40",
    "8/2k5/8/3KP3/8/8/8/8 w - - 0 60",
    "8/2k5/8/3KP3/8/8/8/8 b - - 0 60",
    "4k3/8/8/8/8/8/3PPP2/1K1R4 b - - 0 50",
    "1k1r4/pp1b1R2/3q2pp/4p3/2B5/4Q3/PPP2B2/2K5 b - - 0 1",
]


def scale_of(network: Path) -> float:
    with network.open("rb") as file:
        return struct.unpack("<f", file.read(28)[24:])[0]


def trainer_scores(trainer: str, checkpoint: str, scale: float) -> list[float]:
    result = subprocess.run([trainer, "scores", checkpoint, *POSITIONS], capture_output=True, text=True)
    if result.returncode:
        raise SystemExit(f"the trainer failed:\n{result.stderr}")
    found = {}
    for line in result.stdout.splitlines():
        number, tab, fen = line.partition("\t")
        if tab:
            found[fen] = float(number) * scale
    return [found[fen] for fen in POSITIONS]


def engine_scores(engine: str, network: Path) -> list[int]:
    commands = [f"setoption name EvalFile value {network.resolve()}"]
    for fen in POSITIONS:
        commands += [f"position fen {fen}", "eval"]
    # the engine looks for its own files in its folder
    result = subprocess.run([str(Path(engine).resolve())], input="\n".join([*commands, "quit", ""]),
                            capture_output=True, text=True, cwd=Path(engine).resolve().parent)
    if f"loaded network {network.resolve()}" not in result.stdout:
        raise SystemExit(f"the engine did not load the network:\n{result.stdout}{result.stderr}")
    return [int(line.split()[-1]) for line in result.stdout.splitlines() if line.startswith("info string eval ")]


def main() -> None:
    parser = argparse.ArgumentParser(description="Compare the scores of the engine and the trainer.")
    parser.add_argument("--engine", default="./tce")
    parser.add_argument("--trainer", required=True, help="The program toto_trainer.")
    parser.add_argument("--checkpoint", required=True, help="Folder toto-N of the trainer.")
    parser.add_argument("--network", required=True, type=Path, help="File that export_network.py made of it.")
    args = parser.parse_args()

    expected = trainer_scores(args.trainer, args.checkpoint, scale_of(args.network))
    measured = engine_scores(args.engine, args.network)
    if len(measured) != len(POSITIONS):
        raise SystemExit(f"the engine answered {len(measured)} of {len(POSITIONS)} positions")

    print("trainer  engine")
    wrong = 0
    for fen, a, b in zip(POSITIONS, expected, measured):
        differs = abs(a - b) > 20 + 0.05 * abs(a)
        wrong += differs
        print(f"{a:7.0f} {b:7}  {fen}{'   DIFFERENT' if differs else ''}")
    if wrong:
        raise SystemExit(f"{wrong} scores differ, so the engine reads this network wrongly")
    print("The scores agree")


if __name__ == "__main__":
    main()
