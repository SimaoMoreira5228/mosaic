#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "bench/corpus/corpus.hpp"
#include "bench/runner/phases.hpp"
#include "bench/runner/staged.hpp"

namespace mosaic::bench {

namespace {

CorpusConfig small_config() {
    CorpusConfig config;
    config.synthetic_lines = 3000;
    config.example_repeats = 2;
    config.example_directories = {
        MOSAIC_BENCH_FRONT_GOLDEN_DIR,
        MOSAIC_BENCH_SEMA_GOLDEN_DIR,
    };
    return config;
}

std::vector<std::uint64_t> digests(Staged& staged) {
    std::vector<std::uint64_t> result;

    for (const auto& phase : make_phases(staged)) {
        phase->run();
        EXPECT_EQ(phase->errors(), 0U) << phase->name();
        result.push_back(phase->digest());
        phase->release();
    }
    return result;
}

}

TEST(Determinism, CorpusIsIdenticalAcrossBuilds) {
    const Corpus first = build_corpus(small_config());
    const Corpus second = build_corpus(small_config());

    ASSERT_EQ(first.files.size(), second.files.size());
    for (std::size_t i = 0; i < first.files.size(); ++i) {
        EXPECT_EQ(first.files[i].path, second.files[i].path);
        EXPECT_EQ(first.files[i].text, second.files[i].text);
    }
    EXPECT_GT(first.lines, 3000U);
    EXPECT_GT(first.examples, 0U);
}

TEST(Determinism, SeedChangesTheCorpus) {
    CorpusConfig other = small_config();
    other.seed += 1;

    const Corpus first = build_corpus(small_config());
    const Corpus second = build_corpus(other);

    EXPECT_NE(first.files.front().text, second.files.front().text);
}

TEST(Determinism, PipelineIsCleanAndRepeatable) {
    const Corpus corpus = build_corpus(small_config());

    auto first = stage(corpus);
    auto second = stage(corpus);
    ASSERT_TRUE(first.has_value()) << first.error();
    ASSERT_TRUE(second.has_value()) << second.error();

    const std::vector<std::uint64_t> a = digests(**first);
    const std::vector<std::uint64_t> b = digests(**second);
    const std::vector<std::uint64_t> again = digests(**first);

    EXPECT_EQ(a.size(), 10U);
    EXPECT_EQ(a, b);
    EXPECT_EQ(a, again);
}

TEST(Determinism, FormattingTheCorpusIsIdempotent) {
    const Corpus corpus = build_corpus(small_config());

    auto staged = stage(corpus);
    ASSERT_TRUE(staged.has_value()) << staged.error();

    const std::vector<std::string> once = format_outputs(**staged);
    EXPECT_EQ(once, format_outputs(**staged));

    Corpus formatted;
    for (std::size_t i = 0; i < corpus.files.size(); ++i) {
        ASSERT_FALSE(once[i].empty()) << corpus.files[i].path;
        formatted.files.push_back(SourceText{.path = corpus.files[i].path, .text = once[i]});
    }

    auto restaged = stage(formatted);
    ASSERT_TRUE(restaged.has_value()) << restaged.error();

    const std::vector<std::string> twice = format_outputs(**restaged);
    ASSERT_EQ(twice.size(), once.size());
    for (std::size_t i = 0; i < twice.size(); ++i) {
        EXPECT_EQ(twice[i], once[i]) << corpus.files[i].path;
    }
}

}
