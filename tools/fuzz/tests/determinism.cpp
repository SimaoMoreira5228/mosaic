#include <gtest/gtest.h>

#include "fuzz/gen/program.hpp"

namespace {

using mosaic::fuzz::generate_program;
using mosaic::fuzz::GeneratorSettings;

TEST(Generator, SameSeedGivesSameProgram) {
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        const auto first = generate_program(seed, GeneratorSettings{});
        const auto second = generate_program(seed, GeneratorSettings{});

        EXPECT_EQ(first.lines, second.lines);
        EXPECT_EQ(first.intended_valid, second.intended_valid);
    }
}

TEST(Generator, DifferentSeedsGiveDifferentPrograms) {
    const auto first = generate_program(1, GeneratorSettings{});
    const auto second = generate_program(2, GeneratorSettings{});

    EXPECT_NE(first.lines, second.lines);
}

TEST(Generator, EveryProgramHasAMainFunction) {
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        const auto program = generate_program(seed, GeneratorSettings{});
        const std::string text = mosaic::fuzz::join_lines(program.lines);

        EXPECT_NE(text.find("fn main() {"), std::string::npos);
    }
}

TEST(Generator, CleanProgramsAreMostOfTheMix) {
    int valid = 0;
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        valid += generate_program(seed, GeneratorSettings{}).intended_valid ? 1 : 0;
    }

    EXPECT_GT(valid, 30);
    EXPECT_LT(valid, 200);
}

TEST(Generator, ProgramsExerciseDetachedAndDeterministicJoins) {
    bool saw_thread = false;
    for (std::uint64_t seed = 0; seed < 100; ++seed) {
        const std::string text =
            mosaic::fuzz::join_lines(generate_program(seed, GeneratorSettings{}).lines);
        EXPECT_NE(text.find("fn detached_roundtrip<T: Detached>"), std::string::npos);
        EXPECT_NE(text.find("detached_roundtrip(1)"), std::string::npos);
        if (text.find("thread.spawn() move {") != std::string::npos) {
            saw_thread = true;
            EXPECT_NE(text.find("fuzz_handle.join()"), std::string::npos);
        }
    }
    EXPECT_TRUE(saw_thread);
}

}
