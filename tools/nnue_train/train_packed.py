#!/usr/bin/env python3
"""Train the TCE network on packed positions. Made for a GPU: all positions are kept in its memory.

Run it again with the same --output-dir to go on after an interruption.
"""

from __future__ import annotations

import argparse
import math
import sys
import time
from pathlib import Path

import torch

SCRIPT_DIR = Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

from packed_positions import PackedPositions, packed_size  # noqa: E402
from tce_nnue_train.model import TceNnueModel  # noqa: E402
from tce_nnue_train.train import resolve_device  # noqa: E402

TARGET_SCALE = 1000.0
# Lichess's Stockfish calls 100 what the engine's search, made for an older Stockfish, knows as about 240
SCORE_FACTOR = 2.4
# centipawns that turn an even game into about 73% of the points
WIN_RATE_CP = 400.0
WHITE_KING, BLACK_KING = 6, 12
# Values for each side, and neurons in the first layer
DESIGNS = {"clipped": (256, 32), "plain": (128, 64)}


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Train the TCE network on packed positions.")
    parser.add_argument("--data", required=True, nargs="+", type=Path, help="Files of packed_positions.py.")
    parser.add_argument("--output-dir", required=True, type=Path)
    parser.add_argument("--epochs", type=float, default=10, help="How often each position is used.")
    parser.add_argument("--batch-size", type=int, default=16384)
    parser.add_argument("--lr", type=float, default=0.001)
    parser.add_argument("--design", choices=DESIGNS, default="clipped",
                        help="clipped: file format version 2, wide. plain: version 1, half as wide.")
    parser.add_argument("--half-dim", type=int, default=None, help="Default: that of the design.")
    parser.add_argument("--hidden1-dim", type=int, default=None, help="Default: that of the design.")
    parser.add_argument("--score-factor", type=float, default=SCORE_FACTOR, 
                        help="From the scores in the data to the engine's.")
    parser.add_argument("--validation", type=int, default=200_000, help="Positions kept back to measure the error.")
    parser.add_argument("--save-every", type=int, default=2000, help="Batches between two saves.")
    parser.add_argument("--max-positions", type=int, default=None)
    parser.add_argument("--device", default="auto")
    parser.add_argument("--seed", type=int, default=1)
    args = parser.parse_args()
    half_dim, hidden1_dim = DESIGNS[args.design]
    args.half_dim = args.half_dim or half_dim
    args.hidden1_dim = args.hidden1_dim or hidden1_dim
    return args


def features_of(boards: torch.Tensor, with_kings: bool = True) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor]:
    """The features of build_features.py for whole batches: for White, for Black, and where each board starts."""
    squares = torch.stack((boards & 15, boards >> 4), dim=2).flatten(1).long()
    white_king = (squares == WHITE_KING).int().argmax(dim=1)
    black_king = (squares == BLACK_KING).int().argmax(dim=1) ^ 63
    is_piece = squares != 0
    if not with_kings:
        is_piece &= (squares != WHITE_KING) & (squares != BLACK_KING)
    row, square = is_piece.nonzero(as_tuple=True)
    piece = squares[row, square] - 1
    white = (white_king[row] * 12 + piece) * 64 + square
    black = (black_king[row] * 12 + (piece + 6) % 12) * 64 + (square ^ 63)
    starts = torch.cat((is_piece.new_zeros(1, dtype=torch.long), is_piece.sum(dim=1).cumsum(0)))
    return white, black, starts


class Positions:
    """Positions in the memory of the device, loaded file by file because the computer may have less."""

    def __init__(self, paths: list[Path], limit: int | None, score_factor: float, device: torch.device) -> None:
        sizes = [packed_size(path) for path in paths]
        total = min(sum(sizes), limit or sum(sizes))
        self.score_factor = score_factor
        self.boards = torch.empty((total, 32), dtype=torch.uint8, device=device)
        self.scores = torch.empty(total, dtype=torch.int16, device=device)
        self.black_to_move = torch.empty(total, dtype=torch.uint8, device=device)
        end = 0
        for path in paths:
            packed = PackedPositions.load(path)
            count = min(len(packed), total - end)
            rows = slice(end, end + count)
            self.boards[rows] = torch.from_numpy(packed.boards[:count]).to(device)
            self.scores[rows] = torch.from_numpy(packed.scores[:count]).to(device)
            self.black_to_move[rows] = torch.from_numpy(packed.black_to_move[:count]).to(device)
            end += count

    def __len__(self) -> int:
        return len(self.scores)

    def loss(self, model: TceNnueModel, rows: torch.Tensor) -> torch.Tensor:
        """Squared error of the expected result, so that an error counts most in an even position."""
        rows = rows.long()
        white, black, starts = features_of(self.boards[rows], model.clipped_accumulator)
        output = model(white, starts, black, starts, self.black_to_move[rows].long())
        expected = torch.sigmoid(self.scores[rows].float() * (self.score_factor / WIN_RATE_CP))
        return torch.mean((torch.sigmoid(output * (TARGET_SCALE / WIN_RATE_CP)) - expected) ** 2)


@torch.no_grad()
def validation_loss(model: TceNnueModel, positions: Positions, rows: torch.Tensor, batch_size: int) -> float:
    total = sum(float(positions.loss(model, part)) * len(part) for part in rows.split(batch_size))
    return total / len(rows)


def learning_rate(step: int, steps: int, highest: float) -> float:
    """A short warm-up, then slowly down to almost nothing."""
    warm_up = min(1000, steps // 20 + 1)
    if step < warm_up:
        return highest * (step + 1) / warm_up
    done = (step - warm_up) / max(1, steps - warm_up)
    return highest * (0.01 + 0.99 * 0.5 * (1 + math.cos(math.pi * min(1.0, done))))


def save(path: Path, content: dict[str, object]) -> None:
    # An interruption while saving must not destroy the last good file
    partial = path.with_name("partial-" + path.name)
    torch.save(content, partial)
    partial.replace(path)


def random_order(count: int, seed: int, device: torch.device) -> torch.Tensor:
    """Made on the CPU, so that it is the same after an interruption. 32 bits save memory."""
    return torch.randperm(count, generator=torch.Generator().manual_seed(seed)).int().to(device)


def main() -> None:
    args = parse_args()
    device = resolve_device(args.device)
    args.output_dir.mkdir(parents=True, exist_ok=True)
    resume_path = args.output_dir / "resume.pt"

    positions = Positions(sorted(args.data), args.max_positions, args.score_factor, device)
    if len(positions) <= args.validation:
        raise ValueError(f"only {len(positions)} positions, but {args.validation} are kept back to measure the error")
    order = random_order(len(positions), args.seed, device)
    validation = order[:args.validation]
    training = order[args.validation:]
    batches = max(1, len(training) // args.batch_size)
    steps = max(1, round(args.epochs * batches))
    settings = {"positions": len(positions), "steps": steps, "batch_size": args.batch_size,
                "half_dim": args.half_dim, "hidden1_dim": args.hidden1_dim,
                "design": args.design, "score_factor": args.score_factor, "seed": args.seed, "lr": args.lr}

    torch.manual_seed(args.seed)
    model = TceNnueModel(half_dim=args.half_dim, hidden1_dim=args.hidden1_dim, shared_features=True,
                         clipped_accumulator=args.design == "clipped").to(device)
    optimizer = torch.optim.AdamW(model.parameters(), lr=args.lr)
    step = 0
    if resume_path.exists():
        state = torch.load(resume_path, map_location=device, weights_only=True)
        if state["settings"] != settings:
            raise ValueError(f"{resume_path} belongs to a training with other settings: {state['settings']}")
        model.load_state_dict(state["model"])
        optimizer.load_state_dict(state["optimizer"])
        step = state["step"]
        print(f"Going on after batch {step} of {steps}")

    print(f"Training on {device}: {len(training):,} positions, {steps:,} batches of {args.batch_size:,}", flush=True)
    summed = torch.zeros((), device=device)
    counted = 0
    started = time.monotonic()
    epoch = -1
    while step < steps:
        if step // batches != epoch:
            epoch = step // batches
            shuffle = None  # gives its memory back before the next one is made
            shuffle = random_order(len(training), args.seed + 1 + epoch, device)
        first = (step % batches) * args.batch_size
        for group in optimizer.param_groups:
            group["lr"] = learning_rate(step, steps, args.lr)
        optimizer.zero_grad(set_to_none=True)
        loss = positions.loss(model, training[shuffle[first:first + args.batch_size]])
        loss.backward()
        optimizer.step()
        summed += loss.detach()
        counted += 1
        step += 1

        if step % args.save_every == 0 or step == steps:
            measured = validation_loss(model, positions, validation, args.batch_size)
            speed = counted * args.batch_size / (time.monotonic() - started)
            print(f"batch {step:,}/{steps:,}  training error {float(summed) / counted:.6f}  "
                  f"validation error {measured:.6f}  {speed:,.0f} positions/s  "
                  f"{(steps - step) * args.batch_size / speed / 60:.0f} minutes left", flush=True)
            save(args.output_dir / "network.pt", {
                "model_state_dict": model.exported_state_dict(),
                "model_config": model.config(),
                "config": {"target_scale": TARGET_SCALE, **settings},
                "metrics": {"step": step, "validation_loss": measured},
            })
            save(resume_path, {"settings": settings, "step": step, "model": model.state_dict(),
                               "optimizer": optimizer.state_dict()})
            summed.zero_()
            counted = 0
            started = time.monotonic()
    print("Finished")


if __name__ == "__main__":
    main()
