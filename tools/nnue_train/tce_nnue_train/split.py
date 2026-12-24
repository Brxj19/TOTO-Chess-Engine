"""Train/validation split that keeps copies of a position on one side.

Oversampled rows and color-swapped mirrors are the same position for the
network. If they land in both splits, validation loss looks better than it is
and early stopping picks the wrong checkpoint.
"""

from __future__ import annotations

import random
from collections.abc import Sequence


def position_key(fen: str) -> str:
    """Key shared by a position, its repeats, and its color-swapped mirror."""

    placement, side = (fen.split() + ["w"])[:2]
    if side == "b":
        placement = "/".join(reversed(placement.split("/"))).swapcase()
    return placement


def grouped_split(
    fens: Sequence[str] | None,
    row_count: int,
    val_ratio: float,
    seed: int,
) -> tuple[list[int], list[int]]:
    """Return (train, validation) row indices. Rows are independent without FENs."""

    if not 0.0 <= val_ratio < 1.0:
        raise ValueError("validation ratio must be in [0.0, 1.0)")
    if row_count < 1:
        raise ValueError("dataset is empty")

    groups: dict[object, list[int]] = {}
    for index in range(row_count):
        key = index if fens is None else position_key(str(fens[index]))
        groups.setdefault(key, []).append(index)

    val_size = int(row_count * val_ratio)
    if val_ratio > 0 and val_size == 0 and row_count > 1:
        val_size = 1

    shuffled = list(groups.values())
    random.Random(seed).shuffle(shuffled)

    train: list[int] = []
    validation: list[int] = []
    for position, group in enumerate(shuffled):
        is_last = position == len(shuffled) - 1
        if len(validation) < val_size and not (is_last and not train):
            validation.extend(group)
        else:
            train.extend(group)

    return train, validation
