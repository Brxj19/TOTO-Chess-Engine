# TCE NNUE Training Improvement Plan

## Baseline Result

The TCE-owned NNUE backend is integrated and stable enough to play games, but the first match result was poor: TCE-OwnedNNUE lost against TCE-StockfishBackend. There were no crashes or illegal moves, so the integration is healthy, but the trained network is weak.

The main observed weakness is material and tactical blindness. One concrete example was allowing `Qxf6` followed by `Nxf6`, where the model did not punish queen loss strongly enough.

## Training From Self-Play

The engine can create its own training data. The scores come from the evaluation it uses at that time, so with the
default network the new one learns from Stockfish's.

```sh
python3 tools/nnue_train/generate_selfplay.py --output data/selfplay.csv --positions 400000 --nodes 3000
python3 tools/nnue_train/build_features.py --input data/selfplay.csv --output data/selfplay.npz --clamp-cp 2000
python3 tools/nnue_train/train_tce_nnue.py --data data/selfplay.npz --output-dir data/run --epochs 12 --batch-size 1024
python3 tools/nnue_train/export_tcennue.py --checkpoint data/run/checkpoints/best.pt --output data/run/net.tcennue
```

`--add-mirrors` is not needed: the network sees a position and its color-swapped mirror as the same input.

A trial on 2026-12-27 with 400,000 positions (about 15 minutes of self-play and 5 minutes of training on 4 cores).
All matches had 100 games and 20,000 nodes per move:

| Training | Validation error (cp) | Against counting material | Against the Stockfish network |
| --- | --- | --- | --- |
| Before: separate weights for each king square, centipawn loss | 183 | not measured | not measured |
| `--shared-features` | 160 | +44 =8 -48 | +1 =6 -93 |
| `--shared-features`, `--loss win-rate` (now the default) | 158 | +52 =10 -38 | +0 =8 -92 |

The second network beat the first by +98 =0 -2. The error on positions the network has seen is much smaller (97 cp), so
more positions are the next step.

## Training On A Google GPU

`notebooks/train_network.ipynb` does the whole job on Google Colab:
[open it there](https://colab.research.google.com/github/Brxj19/TOTO-Chess-Engine/blob/main/notebooks/train_network.ipynb),
choose a T4 GPU and run all cells. It takes positions from Lichess's free collection (416 million, scored by Stockfish),
packs them, trains, and saves two networks in Google Drive. After a disconnect it goes on from the last save.

The two steps also work on their own:

```sh
python3 tools/nnue_train/packed_positions.py --input data_0000.parquet --output-dir data/packed
python3 tools/nnue_train/train_packed.py --data data/packed/*.npz --output-dir data/run
```

`packed_positions.py` keeps quiet positions only: no captures or promotions as best move, and at least depth 16. Mates
and very high scores count as 20 pawns. It stops when the scores do not fit the pieces on the board.

The first run on 2026-12-28 used 110 million positions, 25 minutes on a T4 and less than 1 compute unit. Matches with
20,000 nodes per move:

| Opponent | Result |
| --- | --- |
| Counting material | +53 =3 -4 |
| The trial network with 400,000 positions | +52 =1 -7 |
| The Stockfish network | +7 =5 -88 |
| The Stockfish network, with all scores multiplied by 2.4 | +14 =9 -77 |

So `train_packed.py` now multiplies Lichess's scores by 2.4: today's Stockfish calls 100 what TOTO's search, made for an
older one, knows as about 240. The first run also left out mates and decided positions, so it scored a queen against a
king as only about 6 pawns.

There is also a second design, `--design clipped` (format version 2): 256 values for each side instead of 128, each
limited to 0..1 like the other neurons, and the kings are features. The engine reads both. With only 400,000 positions it
predicted scores of new games better (error 0.0228 against 0.0247) but did not play better than `plain`: +12 =7 -21. So
the notebook trains both, to compare them with much more data.

The second run on 2026-12-28 did that with 14 files. Matches of 100 games against the Stockfish network:

| Network | Validation error | 20,000 nodes per move | 0.1 seconds per move |
| --- | --- | --- | --- |
| `clipped` | 0.0169 | +17 =32 -51 | +9 =13 -78 |
| `plain` | 0.0217 | +9 =16 -75 | not measured |

`clipped` is the better design. With equal time it loses more, partly because it looks at only about 70% as many positions
per second as the Stockfish network. Its training error (0.0135) is well below the validation error, so more positions
should help more than longer training. The Stockfish network stays the default.

After the engine learned to remember scores and to work out the network faster, both networks look at more positions per
second. `clipped` then scored +19 =18 -63 with 0.1 seconds per move, 28% of the points instead of 15.5%.

## Why Opening Suites Matter

The Cute Chess match repeated very similar games because no opening suite or book was used. Deterministic engines starting from the same position often choose the same moves, so repeated games do not give enough variety.

Build an opening suite:

```sh
python3 tools/nnue_train/build_opening_suite.py \
  --pgn data/pgn/lichess_db_standard_rated_2013-01.pgn \
  --output data/openings/tce_openings_50.epd \
  --max-games 10000 \
  --min-elo 1600 \
  --min-ply 8 \
  --max-ply 24 \
  --every-n-plies 4 \
  --limit 50 \
  --seed 1
```

In Cute Chess GUI:

```text
Opening suite -> PGN/EPD file -> data/openings/tce_openings_50.epd
Opening order -> Sequential
Swap sides -> ON
```

Run 10 games for smoke, 20 games for a stability check, and 50 games before drawing strength conclusions.

## Tactical Sanity Data

The network needs explicit material/tactical examples: hanging queen, hanging rook, forks, pins, skewers, queen trades, promotion races, pawn endgames, and mate threats.

Generate curated FENs:

```sh
python3 tools/nnue_train/generate_tactical_sanity_fens.py \
  --output data/fens/tactical_material_sanity_v2.fen \
  --metadata-output data/fens/tactical_material_sanity_v2_meta.csv
```

The expanded generator creates a few hundred deterministic tactical/material positions and a metadata CSV with categories such as `queen_up`, `queen_down`, `simple_capture`, `promotion_race`, `queen_trade`, and pawn endgames.

Label them with deeper Stockfish:

```sh
python3 tools/nnue_train/label_positions.py \
  --engine-path stockfish \
  --input data/fens/tactical_material_sanity_v2.fen \
  --output data/labels/tactical_material_sanity_v2_depth14.csv \
  --depth 14 \
  --threads 4 \
  --hash 512 \
  --clamp-cp 3000
```

## Blunder Windows From Matches

Extract positions around big eval swings from TCE's own losing games:

```sh
python3 tools/nnue_train/extract_blunder_windows_from_pgn.py \
  --pgn data/matches/tce_owned_vs_stockfish_20games.pgn \
  --output data/fens/tce_blunder_windows.fen \
  --swing-threshold 500 \
  --window 1
```

Then label:

```sh
python3 tools/nnue_train/label_positions.py \
  --engine-path stockfish \
  --input data/fens/tce_blunder_windows.fen \
  --output data/labels/tce_blunder_windows_depth14.csv \
  --depth 14 \
  --threads 4 \
  --hash 512 \
  --clamp-cp 3000
```

## Merge, Retrain, Export

Merge the base and tactical datasets, oversampling the tactical labels:

```sh
python3 tools/nnue_train/merge_labelled_datasets.py \
  --inputs data/labels/lichess_2013_01.csv \
           data/labels/tactical_material_sanity_v2_depth14.csv \
           data/labels/tce_owned_vs_stockfish_blunder_windows_depth14.csv \
  --oversample data/labels/tactical_material_sanity_v2_depth14.csv:10 \
  --oversample data/labels/tce_owned_vs_stockfish_blunder_windows_depth14.csv:5 \
  --output data/labels/tce_nnue_improved_v2.csv \
  --seed 11 \
  --add-mirrors
```

Use `--add-mirrors` to add color-swapped mirrored positions. This fixes the earlier dataset imbalance where almost all examples were white-to-move.

Build features:

```sh
python3 tools/nnue_train/build_features.py \
  --input data/labels/tce_nnue_improved_v2.csv \
  --output data/nnue/tce_nnue_improved_v2_features.npz \
  --clamp-cp 2000 \
  --keep-duplicates
```

Use `--keep-duplicates` when the merged CSV intentionally oversamples tactical or blunder-window rows. Without it, feature building deduplicates FENs and removes the extra tactical weighting.

Retrain with validation and early stopping:

```sh
python3 tools/nnue_train/train_tce_nnue.py \
  --data data/nnue/tce_nnue_improved_v2_features.npz \
  --output-dir data/nnue_runs/improved_v2 \
  --epochs 10 \
  --batch-size 512 \
  --lr 0.001 \
  --val-ratio 0.1 \
  --target-scale 1000 \
  --half-dim 128 \
  --device auto \
  --seed 11 \
  --num-workers 0 \
  --patience 4 \
  --min-delta 0.0001
```

Export:

```sh
python3 tools/nnue_train/export_tcennue.py \
  --checkpoint data/nnue_runs/improved_v2/checkpoints/best.pt \
  --output data/nnue_runs/improved_v2/tce_improved_v2.tcennue
```

## Tactical Sanity Validation

Validation should include tactical sanity pass rates, not just overall validation MAE:

```sh
python3 tools/nnue_train/validate_tactical_sanity.py \
  --checkpoint data/nnue_runs/improved_v2/checkpoints/best.pt \
  --labels data/labels/tactical_material_sanity_v2_depth14.csv \
  --metadata data/fens/tactical_material_sanity_v2_meta.csv \
  --output data/nnue_runs/improved_v2/tactical_sanity_v2_validation.csv \
  --device auto \
  --report-cap-cp 3000
```

The validator prints target centipawns, predicted centipawns, absolute error, sign correctness, material pass/fail, and per-category summaries. Mate labels are still preserved as raw values, but reporting can cap them so normal material cases remain visible.

## Export Checks

After export, run loader, inference parity, backend regression, and benchmark checks:

```sh
python3 tools/nnue_train/dump_inference_vectors.py \
  --data data/nnue/tce_nnue_improved_v2_features.npz \
  --checkpoint data/nnue_runs/improved_v2/checkpoints/best.pt \
  --tcennue data/nnue_runs/improved_v2/tce_improved_v2.tcennue \
  --output tools/nnue_train/test_vectors/inference_improved_v2_sample.json \
  --samples 16

make check-tcennue FILE=data/nnue_runs/improved_v2/tce_improved_v2.tcennue

make check-tcennue-infer \
  FILE=data/nnue_runs/improved_v2/tce_improved_v2.tcennue \
  VECTORS=tools/nnue_train/test_vectors/inference_improved_v2_sample.json

python3 tools/nnue_train/test_eval_backends.py \
  --engine ./tce \
  --tcennue data/nnue_runs/improved_v2/tce_improved_v2.tcennue \
  --depth 2

python3 tools/nnue_train/benchmark_eval_backends.py \
  --engine ./tce \
  --tcennue data/nnue_runs/improved_v2/tce_improved_v2.tcennue \
  --depth 4 \
  --output data/nnue_runs/improved_v2/backend_benchmark.csv
```

## Cute Chess Match Harness

Rerun Cute Chess with the opening suite and compare against TCE-StockfishBackend and the previous TCE-owned network. If `cutechess-cli` is installed, use:

```sh
GAMES=10 tools/nnue_train/run_cutechess_opening_match.sh
GAMES=20 tools/nnue_train/run_cutechess_opening_match.sh
GAMES=50 tools/nnue_train/run_cutechess_opening_match.sh
```

The script uses `data/openings/tce_openings_50.epd`, sequential opening order, and repeat/swap sides behavior. If using the Cute Chess GUI instead, load `data/openings/tce_openings_50.epd`, set opening order to sequential, and turn swap sides on.

## The Next Network

These networks learned from too few positions. The next design is larger and is trained with bullet on billions of
positions from the Stockfish project: see [`tools/nnue_train/bullet`](../tools/nnue_train/bullet/README.md) and
`notebooks/train_own_network.ipynb`.

Matches against the network of Stockfish 15.1, with the same search and 3 seconds + 0.03 a move:

| Network | Training | Result |
| --- | --- | --- |
| Trial, one layer | 2 billion positions, 38 minutes on a T4 | +2 =29 -69 |
| `toto-3`, one layer | 24 billion positions, 8 hours on a T4 | +23 =103 -74 |

The training error rose a little in the last quarter of the second run, but its end beat its save from step 170 of 240
by +200 =107 -93. The next network, `toto-4`, starts from `toto-3` and gets three small layers beside the single one.
