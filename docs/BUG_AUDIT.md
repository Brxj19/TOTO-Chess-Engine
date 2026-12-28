# Bug audit

Result of an audit of the whole repository at commit `ebdf5e1`: reading the code, running
the engine with address and undefined behaviour checks on edge cases, and comparing it with
known results. Everything listed as fixed was fixed together with this document. Tests are in
`tests/` (`make test`).

## Loses games

| # | Bug | Effect |
|---|-----|--------|
| 1 | Time check tested `time` (a C library function) instead of `ttime` | Build error with gcc on Linux. Where it compiled, `bestmove (none)` with under 1.5 s left and no increment |
| 2 | Increment was spent before it was received | Loss on time when the increment is larger than the remaining time |
| 3 | Root position scored as a draw once the fifty move counter reached 100 | `bestmove (none)` |
| 4 | Network looked up only in the current folder | Started from another folder, the engine played with an empty network: `a2a3`, score 0 |
| 5 | A missed aspiration window moved on to the next depth | Depths were skipped, and the last one could be lost |
| 6 | History scores had no limit | In long searches quiet moves were tried before killer moves and captures |
| 7 | Null move pruning in pawn endgames | Zugzwang positions misjudged |
| 8 | Fifty move counter in FEN ignored | Draws missed in positions set up from FEN |
| 9 | Checkmate on the last move before the fifty move limit scored as a draw | Win missed |
| 10 | Hash table cleared before every move | Work from the previous move thrown away |
| 11 | En passant square stored even if no pawn can capture | Some repetitions detected too late |
| 12 | Static pruning condition was always true (`> -infinity + 100`) | Pruning near mate scores |

## Crashes and memory errors

| # | Bug | Effect |
|---|-----|--------|
| 13 | `go movestogo 0` | Division by zero |
| 14 | Games longer than 1000 plies overflowed the repetition table | Memory corruption |
| 15 | Incomplete or illegal FEN (no king, over 32 pieces, king can be captured) | Reads and writes outside arrays |
| 16 | Castling rights without a rook | Engine castled with a rook that does not exist |
| 17 | Search arrays one entry too short for the deepest ply | Memory corruption in very deep searches |
| 18 | Failed `EvalFile` load kept a freed pointer | Use after free |
| 19 | Capture branch of `make_move` returned no value | Undefined behaviour in quiescence search |
| 20 | Millisecond clock kept in 32 bits and tied to the wall clock | Wrong timing after an overflow or a clock change |

## UCI

| # | Bug | Effect |
|---|-----|--------|
| 21 | `quit` during search ignored | Engine process stays alive |
| 22 | `isready` during search stopped it and got no `readyok` | Search cut short, GUI may report a hang |
| 23 | Commands arriving during search lost | GUI and engine out of step |
| 24 | Endless loop after input is closed | 100% CPU after the GUI exits |
| 25 | Interrupted iteration reported | False `cp 0` |
| 26 | Mate against the engine reported one move too long | `mate -2` instead of `mate -1` |
| 27 | Two spaces between moves stopped move parsing | Wrong position, move for the wrong side |
| 28 | `go nodes` not supported | Search never ended |
| 29 | `go infinite` could end by itself | Against the protocol |

## Speed and build

| # | Bug | Effect |
|---|-----|--------|
| 30 | CPU vector instructions never turned on for the network | Evaluation several times slower |
| 31 | NEON code did not compile with gcc | No fast build on ARM Linux |
| 32 | Bit scans done with a loop | Slower move generation |
| 33 | Header changes did not rebuild objects | Stale builds |
| 34 | README said `make clear` | Command does not exist |

## TCE-owned network and training tools

| # | Bug | Effect |
|---|-----|--------|
| 35 | Tensor sizes not compared with their shapes | Reads outside the file with a faulty network |
| 36 | Misaligned tensors | Undefined behaviour, can crash on some CPUs |
| 37 | Metadata parsed again on every evaluation | Slow evaluation |
| 38 | Network output not limited | Large output looked like a mate score |
| 39 | Both backends shared one file name | Switching to `stockfish` after loading a `.tcennue` failed |
| 40 | File paths with spaces cut at the first space | Network not loaded |
| 41 | Oversampled and mirrored rows split at random between training and validation | Validation loss too good, wrong checkpoint picked |
| 42 | Blunder extraction dropped the minus sign of scores | Blunders that swap the advantage missed |
| 43 | Blunder extraction used `node.comment`, removed from current python-chess | Script crashed |
| 44 | `benchmark_positions.fen` had an illegal position | Meaningless benchmark row |

## Found later

| # | Bug | Effect |
|---|-----|--------|
| 45 | Hash keys made with a generator that has 32 bits of state and only uses XOR | Keys held 32 bits of information instead of 64, so different positions shared a key and got each other's scores |

## Known, not fixed

- `EvalBackend` defaults to `tce`, but there is no `.tcennue` network in the repository, so the
  engine always falls back to the Stockfish network.
- `tce.c` is an old copy of the engine that is not built, and `tce.exe` is an old build.
  Neither has these fixes.
- There is no license file, although `nnue/` contains Stockfish-derived code.
- The Windows code paths and a full training run were not tested.
- Quiescence search ignores checks and quiet promotions. That is a strength improvement to
  measure in matches, not a bug.
