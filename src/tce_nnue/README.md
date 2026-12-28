# TCE NNUE Loader

This directory contains the C-side support for TCE-owned `.tcennue` files.

Current scope:

- read a `.tcennue` file;
- verify the magic bytes and supported format version;
- read the JSON metadata block;
- validate the expected tensor names, dtypes, offsets, and sizes;
- verify the trailing SHA256 checksum;
- expose `tce_nnue_load()` and `tce_nnue_free()`.
- run sparse inference (the dense layers are kept as floats, which the compiler vectorizes) with `tce_nnue_evaluate_sparse()`;
- support the optional engine evaluation backend selected by UCI `EvalBackend`.

The TCE-owned backend is integrated through `evaluate()`, but the Stockfish NNUE path is still present and remains the safe fallback. The UCI backend selector currently defaults to `tce`; a valid `.tcennue` must still be loaded through `EvalFile`, otherwise evaluation falls back to the Stockfish NNUE evaluator instead of crashing.

Current parity workflow:

```sh
python3 tools/nnue_train/dump_inference_vectors.py \
  --data data/nnue/lichess_2013_01_features.npz \
  --checkpoint data/nnue_runs/baseline/checkpoints/best.pt \
  --tcennue data/nnue_runs/baseline/tce_baseline.tcennue \
  --output tools/nnue_train/test_vectors/inference_sample.json \
  --samples 16

make check-tcennue-infer \
  FILE=data/nnue_runs/baseline/tce_baseline.tcennue \
  VECTORS=tools/nnue_train/test_vectors/inference_sample.json
```

How the engine keeps it fast:

- each accumulator is updated from the last one with the same king square, so only a few pieces change;
- inputs that are 0 after the limit to 0..1 are skipped in both hidden layers;
- `evaluate()` in `src/engine/toto.c` keeps the scores of 262,144 positions, because the search comes back to many of them. This helps
  the Stockfish network too.
