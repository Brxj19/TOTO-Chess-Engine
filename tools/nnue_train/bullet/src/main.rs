// Trains TOTO's own network with bullet (https://github.com/jw1912/bullet). README.md says how to use it.
//
//     toto_trainer train OUTPUT_FOLDER DATA...    train, or go on from the newest checkpoint in the folder
//     toto_trainer speed DATA...                  read the data without training, to see how fast that is
//     toto_trainer scores CHECKPOINT FEN...       what a checkpoint says about positions, to test the engine
//
// Settings are environment variables:
//     TOTO_SUPERBATCHES    how long to train, one is about 100 million positions (20)
//     TOTO_BATCHES         batches of 16384 positions in one superbatch (6104)
//     TOTO_FIRST_RATE      learning rate at the start (0.001)
//     TOTO_LAST_RATE       and at the end (0.00001)
//     TOTO_RESULT_SHARE    how much the result of the game counts against the score of the position (0.25)
//     TOTO_SAVE_EVERY      superbatches between two checkpoints (10)
//     TOTO_THREADS         processor threads that read the data (all)
//     TOTO_BUFFER_MB       memory for shuffling positions from .binpack files (1024)
//     TOTO_START_FROM      checkpoint whose weights a new training starts with, also one without the later layers

use bullet::{
    game::{inputs::ChessBucketsMirrored, outputs::MaterialCount},
    nn::{
        Affine, InitSettings, Shape,
        optimiser::{AdamW, AdamWOptimiser, AdamWParams},
    },
    trainer::{
        save::SavedFormat,
        schedule::{TrainingSchedule, TrainingSteps, lr, wdl},
        settings::LocalSettings,
    },
    value::{
        ValueTrainer, ValueTrainerBuilder,
        loader::{
            DirectSequentialDataLoader,
            sfbinpack::{MoveType, PieceType, SfBinpackLoader, TrainingDataEntry},
        },
    },
};
use std::{env, fs, str::FromStr};

const SUMS: usize = 1024;
const OUTPUTS: usize = 8;
const HIDDEN_1: usize = 15;
const HIDDEN_2: usize = 32;
const KING_AREAS: usize = 16;

// a score of 400 is a win chance of 73%
const SCORE_SCALE: f32 = 400.0;

// The area of the king on the files a to d, first line is rank 1. The export script has the same list.
#[rustfmt::skip]
const KING_AREA: [usize; 32] = [
     0,  1,  2,  3,
     4,  5,  6,  7,
     8,  8,  9,  9,
    10, 10, 11, 11,
    12, 12, 13, 13,
    12, 12, 13, 13,
    14, 14, 15, 15,
    14, 14, 15, 15,
];

type Trainer = ValueTrainer<AdamWOptimiser, ChessBucketsMirrored, MaterialCount<OUTPUTS>>;

fn setting<T: FromStr>(name: &str, default: T) -> T {
    match env::var(name) {
        Ok(text) => text.parse().unwrap_or_else(|_| panic!("{name} is not a number: {text}")),
        Err(_) => default,
    }
}

fn build_trainer() -> Trainer {
    let mut trainer = ValueTrainerBuilder::default()
        .dual_perspective()
        .optimiser(AdamW)
        .inputs(ChessBucketsMirrored::new(KING_AREA))
        .output_buckets(MaterialCount::<OUTPUTS>)
        // the order of the numbers in TOTO's file
        .save_format(&[
            SavedFormat::id("sumsb").round().quantise::<i16>(255),
            SavedFormat::id("sumsw")
                .transform(|store, weights| {
                    let shared = store.get("shared").values.f32().repeat(KING_AREAS);
                    weights.into_iter().zip(shared).map(|(a, b)| a + b).collect()
                })
                .round()
                .quantise::<i16>(255),
            SavedFormat::id("layerw").transpose().round().quantise::<i8>(64),
            SavedFormat::id("layerb"),
            SavedFormat::id("deep1w").transpose().round().quantise::<i8>(64),
            SavedFormat::id("deep1b"),
            SavedFormat::id("deep2w").transpose(),
            SavedFormat::id("deep2b"),
            SavedFormat::id("deep3w").transpose(),
            SavedFormat::id("deep3b"),
        ])
        .loss_fn(|output, target| output.sigmoid().squared_error(target))
        .build(|builder, own, their, output| {
            // weights that all king areas share, so that rare areas learn too
            let shared = builder.new_weights("shared", Shape::new(SUMS, 768), InitSettings::Zeroed);
            let mut sums = builder.new_affine("sums", 768 * KING_AREAS, SUMS);
            sums.init_with_effective_input_size(32);
            sums.weights = sums.weights + shared.repeat(KING_AREAS);

            let layer = builder.new_affine("layer", SUMS, OUTPUTS);
            let deep_1 = builder.new_affine("deep1", SUMS, OUTPUTS * HIDDEN_1);
            let deep_2 = builder.new_affine("deep2", 2 * HIDDEN_1, OUTPUTS * HIDDEN_2);
            // zeros, so that a training that starts with a network without these layers keeps its judgement
            let deep_3 = Affine {
                weights: builder.new_weights("deep3w", Shape::new(OUTPUTS, HIDDEN_2), InitSettings::Zeroed),
                bias: builder.new_weights("deep3b", Shape::new(OUTPUTS, 1), InitSettings::Zeroed),
            };

            // the first half of the sums times the second half
            let half = |input, start, end| sums.slice(start, end).forward(input).crelu();
            let own = half(own, 0, SUMS / 2) * half(own, SUMS / 2, SUMS);
            let their = half(their, 0, SUMS / 2) * half(their, SUMS / 2, SUMS);

            let input = own.concat(their);
            let hidden_1 = deep_1.forward(input).select(output);
            let hidden_1 = (hidden_1 * hidden_1).crelu().concat(hidden_1.crelu());
            let hidden_2 = deep_2.forward(hidden_1).select(output).screlu();

            // the single layer finds the simple things, the others what depends on several at once
            (layer.forward(input) + deep_3.forward(hidden_2)).select(output)
        });

    // the two add up, and the sum of 32 pieces has to fit into 16 bits
    let half_range = AdamWParams { max_weight: 0.99, min_weight: -0.99, ..Default::default() };
    trainer.optimiser.set_params_for_weight("sumsw", half_range);
    trainer.optimiser.set_params_for_weight("shared", half_range);

    trainer
}

// Quiet positions only: a capture or a check changes the score at once, the search handles those.
fn is_useful(entry: &TrainingDataEntry) -> bool {
    entry.ply >= 16
        && entry.score.unsigned_abs() <= 10000
        && entry.mv.mtype() == MoveType::Normal
        && entry.pos.piece_at(entry.mv.to()).piece_type() == PieceType::None
        && !entry.pos.is_checked(entry.pos.side_to_move())
}

// number of the newest complete checkpoint, 0 if there is none
fn newest_checkpoint(folder: &str) -> usize {
    let Ok(entries) = fs::read_dir(folder) else { return 0 };
    entries
        .filter_map(|entry| {
            let entry = entry.ok()?;
            let number = entry.file_name().to_str()?.strip_prefix("toto-")?.parse().ok()?;
            // the loss is written last
            entry.path().join("log.txt").exists().then_some(number)
        })
        .max()
        .unwrap_or(0)
}

// Loads the newest checkpoint and returns its number, 0 for a new training.
fn prepare(folder: &str, superbatches: usize, trainer: &mut Trainer) -> usize {
    fs::create_dir_all(folder).expect("can't create the output folder");
    let done = newest_checkpoint(folder);
    if done > 0 && done < superbatches {
        println!("Going on after superbatch {done}");
        trainer.load_from_checkpoint(&format!("{folder}/toto-{done}"));
    } else if done == 0 && let Ok(checkpoint) = env::var("TOTO_START_FROM") {
        println!("Starting with the weights of {checkpoint}");
        trainer
            .optimiser
            .load_weights_from_file(&format!("{checkpoint}/optimiser_state/weights.bin"))
            .expect("can't load the weights");
    }
    done
}

// With a folder it trains, without one it only reads the data.
fn run(folder: Option<&str>, data: &[&str]) {
    let superbatches = setting("TOTO_SUPERBATCHES", 20);
    let threads = setting("TOTO_THREADS", std::thread::available_parallelism().map_or(2, |count| count.get()));

    let mut trainer = build_trainer();
    let done = folder.map_or(0, |folder| prepare(folder, superbatches, &mut trainer));
    if done >= superbatches {
        println!("Superbatch {done} is there already, nothing to do.");
        return;
    }

    let schedule = TrainingSchedule {
        net_id: "toto".to_string(),
        eval_scale: SCORE_SCALE,
        steps: TrainingSteps {
            batch_size: 16_384,
            batches_per_superbatch: setting("TOTO_BATCHES", 6104),
            start_superbatch: done + 1,
            end_superbatch: superbatches,
        },
        wdl_scheduler: wdl::ConstantWDL { value: setting("TOTO_RESULT_SHARE", 0.25) },
        lr_scheduler: lr::CosineDecayLR {
            initial_lr: setting("TOTO_FIRST_RATE", 0.001),
            final_lr: setting("TOTO_LAST_RATE", 0.00001),
            final_superbatch: superbatches,
        },
        save_rate: setting("TOTO_SAVE_EVERY", 10),
    };
    let output_directory = folder.unwrap_or(".");
    let settings = LocalSettings { threads, test_set: None, output_directory, batch_queue_size: 32 };

    if data.iter().all(|path| path.ends_with(".binpack")) {
        let buffer_mb = setting("TOTO_BUFFER_MB", 1024);
        let loader = SfBinpackLoader::new_concat_multiple(data, buffer_mb, threads, is_useful);
        match folder {
            Some(_) => trainer.run(&schedule, &settings, &loader),
            None => trainer.measure_max_cpu_throughput(&schedule, &settings, &loader),
        }
    } else {
        // bullet's own format, shuffled already
        let loader = DirectSequentialDataLoader::new(data);
        match folder {
            Some(_) => trainer.run(&schedule, &settings, &loader),
            None => trainer.measure_max_cpu_throughput(&schedule, &settings, &loader),
        }
    }
}

fn main() {
    let arguments: Vec<String> = env::args().skip(1).collect();
    let arguments: Vec<&str> = arguments.iter().map(String::as_str).collect();

    match arguments.as_slice() {
        ["train", folder, data @ ..] if !data.is_empty() => run(Some(folder), data),
        ["speed", data @ ..] if !data.is_empty() => run(None, data),
        ["scores", checkpoint, fens @ ..] if !fens.is_empty() => {
            let mut trainer = build_trainer();
            trainer.load_from_checkpoint(checkpoint);
            for fen in fens {
                println!("{}\t{fen}", trainer.eval_raw_output(fen)[0]);
            }
        }
        _ => {
            eprintln!("usage: toto_trainer train OUTPUT_FOLDER DATA...\n       toto_trainer speed DATA...\n       toto_trainer scores CHECKPOINT FEN...");
            std::process::exit(2);
        }
    }
}
