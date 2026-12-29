# TOTO Chess Engine

TOTO is a chess engine implemented in C. This project aims to provide a robust and efficient representation of a chessboard, along with the necessary logic to play and evaluate chess games.

## Project Structure

```
TOTO-Chess-Engine
├── src
│   ├── engine       # the engine: board, moves, search, UCI (toto.c)
│   ├── nnue         # reads the network of Stockfish 15.1, and TOTO's own next one
│   ├── tce_nnue     # reads TOTO's own networks
│   ├── book         # reads the opening book
│   └── cli          # "toto": the commands for people
├── networks         # the network TOTO plays with (from Stockfish 15.1, free to use: CC0)
├── books            # the opening book
├── games            # saved games of TOTO
├── tests            # automated tests
├── tools
│   ├── nnue_train   # training of TOTO's own network
│   ├── book         # makes the opening book
│   └── lichess      # runs TOTO as a bot on Lichess
├── notebooks        # training on Google Colab
├── docs             # guides, plans and the bug list
├── makefile         # "make help" lists what it can do
└── README.md
```

`make` puts the two programs, `tce` and `toto`, into the main folder and everything else it makes into `build`.

## Setup Instructions

1. **Clone the repository:**
   ```
   git clone https://github.com/Brxj19/TOTO-Chess-Engine.git         
   cd TOTO-Chess-Engine
   ```

2. **Build the project using Make:**
   ```
   make
   ```

   `make help` lists everything else that `make` can do.

3. **Play:**
   ```
   ./toto play
   ```

The build makes two programs: `toto` is for people, `tce` is the engine that `toto` and chess apps talk to.
`toto` needs macOS or Linux.

To use `tce` somewhere else, copy the files from `networks` and `books` too. It looks for them in the current folder,
next to itself, and in the folders `networks` and `books` next to itself.

## Play and analyse in the terminal

```
./toto play --level 3              # play a game
./toto analyse --moves "e4 e5"     # find the best move
./toto analyse "FEN" --best        # print only the move, for scripts
./toto review game.pgn             # find the mistakes in a game
./toto show "FEN"                  # draw a position and list its legal moves
./toto bench                       # measure the speed of the engine
./toto help                        # everything else
```

For a real board, use [Tempo](https://github.com/Brxj19/Tempo). It is a chess app for the desktop, and `tempo_tui` is its
full screen app for the terminal. Add `tce` as an engine there.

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
   With `wtime` and `btime`, a difficult move gets up to four times the planned
   time. A clear move gets less, and a forced one is played at once.
7. **stop and quit commands** also work during a search
8. **d command** shows the board (not a part of UCI). To play a game
   use `./toto play`
   ```
   position startpos moves e2e4
   d
   ```
9. **commands for testing** (not a part of UCI)
   ```
   go perft 5
   eval
   see e4d5   (material won by a capture)
   bookkey    (key of the position in an opening book)
   ```

To let TOTO think on several processor cores at once, set `Threads`, for example `setoption name Threads value 4`.
The default is 1, and TOTO never uses more than the computer has cores. The threads share one hash table, so they
need little extra memory, and they step back when other programs need the processor. Not on Windows yet.

To see more than one good move, set `MultiPV`, for example `setoption name MultiPV value 3`. Each line of the
answer has its number then (`multipv 2`). This is for analysis: in a game it only takes time away from the best move.

Scores use the scale of today's Stockfish: `cp 100` is one pawn (TOTO showed about 2.4 times as much before).

## Opening book and Variety

Without them TOTO nearly always plays the same opening. Set them in your chess app, or with `setoption`:

| Option | Default | What it does |
|---|---|---|
| `OwnBook` | `true` | Plays the first moves from the opening book, at once |
| `BookFile` | `toto-book.bin` | Any opening book in the Polyglot format (`.bin`) |
| `Variety` | `0` (off) | How much worse than the best move a move may be, in the units of the search (240 is one pawn). TOTO chooses at random between the moves that are good enough, in the first 12 moves of a game. 10 to 20 is a good start, more makes TOTO weaker |

Both work only in games on the clock (`go wtime ... btime ...`) and in `./toto play`. Analysis always gets the
best move of a real search.

`books/toto-book.bin` is made from the [opening names of Lichess](https://github.com/lichess-org/chess-openings) (CC0),
and Stockfish took out the weak moves. `tools/book/make_book.py` makes it again.

## TOTO on Lichess

`tools/lichess/bot.sh` runs TOTO as a bot on Lichess. [docs/LICHESS_BOT.md](docs/LICHESS_BOT.md) explains it step by step.

## Build options

`make` builds for your own CPU. To build for another one, use `make ARCH=avx2` (any
x86-64 CPU with AVX2), `make ARCH=neon` (64 bit ARM, Apple Silicon included) or
`make ARCH=generic` (any CPU, evaluation is several times slower).

## Tests

```
make test            # needs Python 3
make test-sanitize   # the same tests with memory checks
```

[CHANGELOG.md](CHANGELOG.md) lists the versions of TOTO, what each one changed and how much stronger it got. `./tce --version` shows yours.

[docs/BUG_AUDIT.md](docs/BUG_AUDIT.md) lists the bugs the tests protect from.

## Contributing

Contributions are welcome! Please feel free to submit a pull request or open an issue for any suggestions or improvements.
