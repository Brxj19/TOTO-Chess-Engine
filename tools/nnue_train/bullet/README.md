# Training TOTO's own network with bullet

[bullet](https://github.com/jw1912/bullet) trains networks for chess engines on a GPU. The easy way to use it is the
notebook [`notebooks/train_own_network.ipynb`](../../../notebooks/train_own_network.ipynb), which does all steps on
Google Colab. This folder has the parts:

| File | What it does |
|---|---|
| `prepare_data.py` | mixes several `.binpack` files, straight from the web, into parts of 1 GB |
| `src/main.rs` | the training program `toto_trainer`, it goes on from its last save by itself |
| `export_network.py` | makes a network file for the engine from a save (`setoption name EvalFile value ...`) |
| `compare_scores.py` | checks that the engine and the trainer give the same scores |

## By hand

This needs an NVIDIA GPU with CUDA, and [Rust](https://rustup.rs) 1.88 or newer.

```sh
cd tools/nnue_train/bullet
CUDA_PATH=/usr/local/cuda cargo build --release --features cuda

python3 prepare_data.py --output-dir data FILE_OR_ADDRESS...
TOTO_SUPERBATCHES=20 target/release/toto_trainer train run data/part-*.binpack

python3 export_network.py run/toto-20 toto.nnue
python3 compare_scores.py --engine ../../../tce --trainer target/release/toto_trainer \
    --checkpoint run/toto-20 --network toto.nnue
```

Without `--features cuda` the program builds on any computer, but then it can only read data
(`toto_trainer speed data/part-*.binpack`). The settings are at the top of `src/main.rs`.

## The network

- **Inputs:** 12 kinds of pieces on 64 squares, for each of 16 areas of the own king. The board is mirrored so that
  the own king stands on the files a to d.
- **Sums:** 1024 numbers for each side. The first 512 are multiplied by the other 512.
- **Layers:** one that goes straight from the products to the score, and beside it three small ones (15 numbers, 32
  numbers, score) for what depends on several things at once. There are 8 sets, chosen by the number of pieces.

`TOTO_START_FROM` starts with the weights of another save. One without the three small layers works too: they begin
with no effect, so the network first judges as before.

`src/nnue/nnue.c` describes the file and calculates the scores.

## The data

The notebook uses four files of
[official-stockfish/master-binpacks](https://huggingface.co/datasets/official-stockfish/master-binpacks), positions
from games of Stockfish with itself, scored by Stockfish. They are published by the Stockfish project under the
[Open Database License (ODbL) 1.0](https://opendatacommons.org/licenses/odbl/1-0/). A network trained with them should
name this source. Captures, checks and the first 16 half moves of a game are left out.
