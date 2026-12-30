# Versions of TOTO

`./tce --version` and `./toto version` show the version and the commit. The number is in `src/version.h`.

- First number: a big step.
- Second number: TOTO plays differently (search, evaluation, time or opening book).
- Third number: it plays the same (fixes and new commands).

The bot keeps its Lichess games in a folder for each version, for example `data/lichess-games/1.0.0`, and
`data/lichess-games/starts.txt` says when it was started with which version, commit and number of threads.

"Elo" is the gain over the version before in a match of the two, with the range that is 95% likely. The matches were
very fast (0.05 to 0.1 seconds a move, or 3 to 8 seconds a game), so gains at longer times can differ.

## 1.2.1 (2026-12-29)

Plays the same. Can load networks of TOTO's own new design with `EvalFile`, and has the tools and the notebook to train
one (`tools/nnue_train/bullet`). The first one, trained with 24 billion positions, is weaker than Stockfish 15.1's:
23 wins, 103 draws, 74 losses at 3 seconds and 0.03 a move. So Stockfish's stays the default.

## 1.2.0 (2026-12-29)

Elo: +51 (28 to 73), 400 games at 3 seconds and 0.03 a move: 117 wins, 224 draws, 59 losses.
With 8 seconds and 0.08 a move: +30 (0 to 60), 200 games: 47 wins, 123 draws, 30 losses.

A more modern search:

- Looks one move further when only one move is good (singular extensions).
- Gives up earlier on moves that lose material and on positions that are clearly decided.
- Looks at more moves when the position is getting better, and at fewer when it is getting worse.
- Remembers which moves were good from one move of the game to the next.

Tried and left out, no gain: correction history, and even less depth for late moves.

## 1.1.0 (2026-12-29)

Elo: +230 (190 to 276), 200 games at 4 seconds and 0.04 a move: 126 wins, 64 draws, 10 losses.

- Judges positions with the network of Stockfish 15.1 (December 2022) instead of one from 2020. `EvalFile` takes only
  networks of that type now.

## 1.0.0 (2026-12-29)

The first version with a number. It plays the same moves as 0.9.0.

- `./tce --version` and `./toto version`. Chess apps show the version in the engine's name.
- The bot keeps its games for each version.

## Before 1.0.0

These numbers were given later, to tell which TOTO played an older game. Times are Indian time (IST), when the change
reached the main branch. A program played with it only after the next `make`.

| Version | Since | Pull requests | What changed | Elo |
|---|---|---|---|---|
| 0.9.0 | 29 Dec, 17:10 | 18, 19 | thinks on several processor cores (the bot on 3) | +134 (73 to 203) with 3 cores |
| 0.8.0 | 29 Dec, 16:57 | 17 | looks at every escape from check at the end of a line | +24 (9 to 40) |
| 0.7.0 | 29 Dec, 15:41 | 16 | smarter null move, Lichess's endgame tables for the bot | +47 (23 to 72) |
| 0.6.1 | 29 Dec, 14:49 | 15 | shows scores in real pawns | plays the same |
| 0.6.0 | 29 Dec, 11:55 | 14 | skips hopeless moves, plans the clock for 40 moves, stricter opening book | +61 (27 to 97) |
| 0.5.1 | 28 Dec, 17:14 | 10 to 13 | opening book, several lines in analysis, new folders, Lichess bot | not measured |
| 0.5.0 | 28 Dec, 14:33 | 8, 9 | faster evaluation, better hash keys | +117 (78 to 160) |
| 0.4.0 | 27 Dec, 20:16 | 7 | smarter use of time | +127 (93 to 163) |
| 0.3.0 | 26 Dec, 22:31 | 5 | searches late moves less deeply, learns from moves that failed | +23 (4 to 43) |
| 0.2.0 | 25 Dec, 20:46 | 2 | skips captures that lose material | +127 (99 to 157) |
| 0.1.0 | 24 Dec, 23:42 | 1 | 44 bugs fixed, faster code for modern processors | +109 (71 to 151), without the faster code |
