#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "fuzz/cli/options.hpp"
#include "fuzz/oracle/oracle.hpp"

namespace mosaic::fuzz {

struct CampaignReport {
    std::uint64_t programs = 0;
    std::uint64_t accepted = 0;
    std::uint64_t intended_valid = 0;
    std::uint64_t intended_valid_rejected = 0;
    std::uint64_t misuse_accepted = 0;
    std::uint64_t c_runs = 0;
    std::map<std::string, std::uint64_t> rejected_by_code;
    std::map<std::string, std::uint64_t> false_positive_by_code;
    std::map<std::string, std::uint64_t> findings;
    std::vector<std::string> saved;
};

class Campaign {
  public:
    explicit Campaign(const Options& options) : options_(options) {
    }

    [[nodiscard]] CampaignReport run();

  private:
    void work(unsigned worker);
    void process_seed(unsigned worker, std::uint64_t seed);
    void handle_finding(
        unsigned worker,
        std::uint64_t seed,
        const OracleConfig& config,
        const std::vector<std::string>& lines,
        std::size_t prelude_lines,
        Finding finding
    );

    Options options_;
    std::mutex mutex_;
    std::uint64_t next_seed_ = 0;
    std::map<Finding, std::size_t> saved_per_class_;
    CampaignReport report_;
};

}
