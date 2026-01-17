#include <gtest/gtest.h>

#include <optional>

#include "bench/report/baseline.hpp"
#include "bench/report/json.hpp"
#include "bench/report/report.hpp"
#include "bench/report/table.hpp"

namespace mosaic::bench {

namespace {

Report sample_report(std::optional<std::uint64_t> instructions) {
    Report report;
    report.files = 2;
    report.lines = 1000;
    report.bytes = 40000;
    report.counters = instructions.has_value();
    report.phases.push_back(
        PhaseReport{
            .name = "lex",
            .lines = 1000,
            .bytes = 40000,
            .seconds = 0.5,
            .instructions = instructions,
        }
    );
    report.phases.push_back(
        PhaseReport{
            .name = "parse",
            .lines = 1000,
            .bytes = 40000,
            .seconds = 0.25,
            .instructions =
                instructions.has_value() ? std::optional(*instructions * 2) : std::nullopt,
        }
    );
    return report;
}

Baseline load_baseline(const Report& report) {
    const auto parsed = parse_baseline(render_json(report));
    if (!parsed.has_value()) {
        return Baseline{};
    }
    return *parsed;
}

}

TEST(Baseline, RoundTripsThroughJson) {
    const Baseline baseline = load_baseline(sample_report(500000));

    EXPECT_EQ(baseline.corpus_lines, 1000U);
    ASSERT_EQ(baseline.phases.size(), 2U);
    EXPECT_EQ(baseline.phases[0].name, "lex");
    EXPECT_DOUBLE_EQ(baseline.phases[0].instructions_per_line.value_or(0.0), 500.0);
    EXPECT_DOUBLE_EQ(baseline.phases[1].instructions_per_line.value_or(0.0), 1000.0);
}

TEST(Baseline, MissingCountsParseAsNull) {
    const Baseline baseline = load_baseline(sample_report(std::nullopt));

    EXPECT_FALSE(baseline.phases[0].instructions_per_line.has_value());
}

TEST(Baseline, RejectsGarbage) {
    EXPECT_FALSE(parse_baseline("not json").has_value());
    EXPECT_FALSE(parse_baseline("{\"corpus_lines\": 3}").has_value());
}

TEST(Baseline, PassesWithinTolerance) {
    const Baseline baseline = load_baseline(sample_report(500000));

    const CheckResult result = check_against_baseline(baseline, sample_report(509000), 0.02);

    EXPECT_EQ(result.status, CheckStatus::Passed);
}

TEST(Baseline, FlagsRegressionAboveTolerance) {
    const Baseline baseline = load_baseline(sample_report(500000));

    const CheckResult result = check_against_baseline(baseline, sample_report(520000), 0.02);

    EXPECT_EQ(result.status, CheckStatus::Regressed);
    EXPECT_NE(result.message.find("REGRESSION"), std::string::npos);
}

TEST(Baseline, ImprovementsPass) {
    const Baseline baseline = load_baseline(sample_report(500000));

    EXPECT_EQ(
        check_against_baseline(baseline, sample_report(300000), 0.02).status,
        CheckStatus::Passed
    );
}

TEST(Baseline, UnavailableCountersNeverFail) {
    const Baseline baseline = load_baseline(sample_report(500000));

    const CheckResult result = check_against_baseline(baseline, sample_report(std::nullopt), 0.02);

    EXPECT_EQ(result.status, CheckStatus::Unavailable);
}

TEST(Baseline, CorpusChangeIsReported) {
    const Baseline baseline = load_baseline(sample_report(500000));

    Report changed = sample_report(500000);
    changed.lines = 2000;

    EXPECT_EQ(check_against_baseline(baseline, changed, 0.02).status, CheckStatus::CorpusChanged);
}

TEST(Table, MarksMissingCountersAsNotAvailable) {
    const std::string table = render_table(sample_report(std::nullopt));

    EXPECT_NE(table.find("n/a"), std::string::npos);
    EXPECT_NE(table.find("wall time only"), std::string::npos);
}

}
