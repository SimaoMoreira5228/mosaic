#include "bench/corpus/corpus.hpp"

#include <string>
#include <utility>
#include <vector>

#include "bench/corpus/examples.hpp"
#include "bench/corpus/prng.hpp"
#include "bench/corpus/synthetic.hpp"

namespace mosaic::bench {

namespace {

void add_file(Corpus& corpus, std::string path, std::string text) {
    corpus.lines += count_lines(text);
    corpus.bytes += text.size();
    corpus.files.push_back(SourceText{.path = std::move(path), .text = std::move(text)});
}

std::vector<SourceText> clean_examples(const CorpusConfig& config) {
    std::vector<SourceText> kept;

    for (const std::filesystem::path& directory : config.example_directories) {
        for (SourceText& source : load_examples(directory)) {
            if (compiles_cleanly(source)) {
                kept.push_back(std::move(source));
            }
        }
    }
    return kept;
}

}

Corpus build_corpus(const CorpusConfig& config) {
    Corpus corpus;
    Prng prng(config.seed);

    std::size_t index = 0;
    while (corpus.lines < config.synthetic_lines) {
        add_file(
            corpus,
            "synthetic/synth" + std::to_string(index) + ".mos",
            synthetic_module(prng, index, config.module_lines)
        );
        ++index;
    }

    const std::vector<SourceText> examples = clean_examples(config);
    corpus.examples = examples.size();

    for (std::size_t repeat = 0; repeat < config.example_repeats; ++repeat) {
        for (std::size_t slot = 0; slot < examples.size(); ++slot) {
            const SourceText& example = examples[slot];
            const std::string suffix = "_e" + std::to_string(slot) + "_r" + std::to_string(repeat);

            add_file(
                corpus,
                "examples/" + example.path + suffix,
                with_module_suffix(example.text, suffix)
            );
        }
    }
    return corpus;
}

}
