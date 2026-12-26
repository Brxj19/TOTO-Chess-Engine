# TOTO Chess Engine

TOTO is a chess engine implemented in C. This project aims to provide a robust and efficient representation of a chessboard, along with the necessary logic to play and evaluate chess games.

## Project Structure

```
TOTO
├── nnue
│   ├── misc.cpp              #stockfish nnue utils implementations
│   ├── nnue.cpp              #stockfish nnue evaluation implementations
│   ├── misc.h                #stockfish nnue utils header
│   ├── nnue.h                #stockfish nnue evaluation header
├── makefile                  # Make configuration file
├── toto.c                    # toto chess engine file
├── nnue_eval.c               #stockfish nnue wrapper implementations
├── nnue_eval.h               #stockfish nnue wrapper header
├── nn-eba324f53044.nnue      #stockfish nnue file
├── cli                       #"toto": the full screen app and the commands for people
├── tce_nnue                  #TCE-owned nnue evaluation
├── tools/nnue_train          #TCE-owned nnue training tools
├── tools/pieces              #draws the pictures of the chess pieces
├── tests                     #automated tests
└── README.md                 # Documentation for the project
```

## Setup Instructions

1. **Clone the repository:**
   ```
   git clone https://github.com/Brxj19/TOTO-Chess-Engine.git         
   cd TOTO-Chess-Engine
   ```

2. **Build the project using Make:**
   ```
   make clean
   make
   ```

3. **Play:**
   ```
   ./toto
   ```

The build makes two programs: `toto` is for people, `tce` is the engine that `toto` and chess apps talk to.
`toto` needs macOS or Linux.

## Play and analyse in the terminal

`./toto` opens a full screen app:

![A game against TOTO](docs/toto-play.png)

![A reviewed game in analysis](docs/toto-analysis.png)

- **Play** (`1`) is a game against the computer at one of 7 levels, or between two people.
- **Analysis** (`2`) shows the engine's score and best line for any position while you move for both sides.
- Move by clicking a piece and its square, with the arrows and `Enter`, or by typing (`m`, then `Nf3`).
- `v` reviews the whole game and marks the mistakes, `h` gives a hint, `u` takes a move back.
- `s` and `o` save and open PGN files. `./toto game.pgn` opens one directly.
- `Ctrl+P` finds every command, `?` lists the keys, `t` changes the colors.
- The board grows with the window, and the pieces are smooth pictures where the terminal can show them:

  | Terminal | Pieces |
  | --- | --- |
  | iTerm2, WezTerm, kitty, Ghostty, Konsole | pictures |
  | foot, Windows Terminal (WSL) and others with sixel images | pictures |
  | VS Code and editors made from it | pictures, once `terminal.integrated.enableImages` is on (it is in this folder) |
  | Apple's Terminal, tmux and all others | characters on white and black tiles |

  `b` switches between the two. If the pictures look wrong, start with `TOTO_IMAGES=off ./toto`; `kitty`, `iterm` and
  `sixel` choose a kind of image.

The same things work as plain commands:

```
./toto play --level 3              # play in plain text
./toto analyse --moves "e4 e5"     # find the best move
./toto analyse "FEN" --best        # print only the move, for scripts
./toto review game.pgn             # find the mistakes in a game
./toto show "FEN"                  # draw a position and list its legal moves
./toto bench                       # measure the speed of the engine
./toto help                        # everything else
```

## Engine commands (UCI)

`./tce` speaks UCI, the language of chess apps. These commands also work when you type them:

1. **uci command**
   ```
   uci
   ```
2. **isready command**
   ```
   isready
   ```
3. **ucinewgame command**
   ```
   ucinewgame
   ```
4. **position command**
   ```
   position startpos
   ```
5. **moves command**
   ```
   position startpos moves e2e4
   position startpos moves e2e4 e7e5
   ```
6. **go command**
   ```
   go depth 8
   go movetime 1000
   go wtime 60000 btime 60000 winc 1000 binc 1000
   go nodes 100000
   go infinite
   ```
7. **stop and quit commands** also work during a search
8. **d command** shows the board (not a part of UCI). To play on a real
   board use `./toto`
   ```
   position startpos moves e2e4
   d
   ```
9. **commands for testing** (not a part of UCI)
   ```
   go perft 5
   eval
   see e4d5   (material won by a capture)
   ```

## Build options

`make` builds for your own CPU. To build for another one, use `make ARCH=avx2` (any
x86-64 CPU with AVX2), `make ARCH=neon` (64 bit ARM, Apple Silicon included) or
`make ARCH=generic` (any CPU, evaluation is several times slower).

## Tests

```
make test            # needs Python 3
make test-sanitize   # the same tests with memory checks
```

[docs/BUG_AUDIT.md](docs/BUG_AUDIT.md) lists the bugs the tests protect from.

## Contributing

Contributions are welcome! Please feel free to submit a pull request or open an issue for any suggestions or improvements.
