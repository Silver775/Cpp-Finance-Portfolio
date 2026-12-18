#include <doctest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "finroute/cli.hpp"
#include "test_support.hpp"

using namespace finroute_test;

namespace {

struct RunResult {
    int exitCode = 0;
    std::string out;
    std::string err;
};

RunResult run(const std::vector<std::string>& args) {
    std::ostringstream out;
    std::ostringstream err;
    const int exitCode = finroute::execute(args, out, err);
    return RunResult{exitCode, out.str(), err.str()};
}

std::string rails_path() {
    return (source_dir() / "data" / "rails.csv").string();
}

std::string instructions_path() {
    return (source_dir() / "data" / "instructions.csv").string();
}

bool contains(const std::string& text, const std::string& fragment) {
    return text.find(fragment) != std::string::npos;
}

bool starts_with(const std::string& text, const std::string& prefix) {
    return text.rfind(prefix, 0) == 0;
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

}  // namespace

TEST_CASE("CLI routes sample data and exits with rejects by default") {
    const RunResult result = run({"--rails", rails_path(), "--instructions", instructions_path()});

    CHECK_EQ(result.exitCode, 4);
    CHECK(result.err.empty());
    CHECK(contains(result.out, "FINROUTE routing report"));
    CHECK(contains(result.out, "Summary: routed=10, rejected=7"));
    CHECK(contains(result.out, "1   2    INS-1001"));
    CHECK(contains(result.out, "EU-INSTANT   EUR      2      50.00       0.16       0.00"));
    CHECK(contains(result.out, "US-ACH       USD      1      200.00      0.18       unlimited"));
    CHECK(contains(result.out, "US-WIRE      USD      2      8600.00     2.40       unlimited"));
    CHECK(contains(result.out, "16   INS-1004          DUPLICATE_INSTRUCTION_ID"));
    CHECK(contains(result.out, "15   INS-1014          NO_ELIGIBLE_RAIL"));
    CHECK(contains(result.out, "18                     INVALID_INSTRUCTION_ID"));
    CHECK(contains(result.out, "EUR routed=6 amount=8175.00 fees=1.73"));
    CHECK(contains(result.out, "GBP routed=1 amount=500.00 fees=0.55"));
    CHECK(contains(result.out, "USD routed=3 amount=8800.00 fees=2.58"));
}

TEST_CASE("CLI fail-on never returns zero even with rejects") {
    const RunResult result = run(
            {"--rails", rails_path(), "--instructions", instructions_path(), "--fail-on", "never"});
    CHECK_EQ(result.exitCode, 0);
    CHECK(contains(result.out, "Summary: routed=10, rejected=7"));
}

TEST_CASE("CLI writes JSON report to a nested output file") {
    TempDir dir;
    const std::filesystem::path output = dir.path() / "nested" / "report.json";
    const RunResult result = run({"--rails", rails_path(), "--instructions", instructions_path(),
                                  "--format", "json", "--output", output.string(), "--fail-on", "never"});

    CHECK_EQ(result.exitCode, 0);
    CHECK(result.out.empty());
    CHECK(result.err.empty());
    const std::string content = read_file(output);
    CHECK(content.back() == '\n');
    CHECK(content.find('\r') == std::string::npos);
    const auto root = nlohmann::json::parse(content);
    CHECK_EQ(root["routes"].size(), 10U);
    CHECK_EQ(root["rejects"].size(), 7U);
    CHECK_EQ(root["summary"]["routedCount"].get<int>(), 10);
    CHECK_EQ(root["summary"]["rejectedCount"].get<int>(), 7);
    CHECK_EQ(root["summary"]["totalsByCurrency"]["EUR"]["amountMinor"].get<long long>(), 817'500);
    CHECK_EQ(root["summary"]["totalsByCurrency"]["GBP"]["feeMinor"].get<long long>(), 55);
    CHECK_EQ(root["summary"]["totalsByCurrency"]["USD"]["routedCount"].get<int>(), 3);
    CHECK_EQ(root["railUsage"][0]["railId"].get<std::string>(), "EU-BATCH");
}

TEST_CASE("CLI accepts equals-style options and returns zero when all instructions route") {
    TempDir dir;
    const auto rails = dir.write("rails.csv", rail_header() + "\n" + valid_rail_row() + "\n");
    const auto instructions = dir.write("instructions.csv", instruction_header() + "\n"
            + "INS-1,CLI-1,EUR,2500,1\n");
    const RunResult result = run({"--rails=" + rails.string(), "--instructions=" + instructions.string(),
                                  "--format=json"});
    CHECK_EQ(result.exitCode, 0);
    CHECK(result.err.empty());
    CHECK(contains(result.out, "\"routedCount\": 1"));
    CHECK(contains(result.out, "\"rejectedCount\": 0"));
}

TEST_CASE("CLI returns fatal exit code for missing and invalid inputs") {
    TempDir dir;
    const RunResult missing = run(
            {"--rails", (dir.path() / "missing.csv").string(), "--instructions", instructions_path()});
    CHECK_EQ(missing.exitCode, 12);
    CHECK(missing.out.empty());
    CHECK(starts_with(missing.err, "error: rails file not found:"));

    const RunResult missingInstructions = run({"--rails", rails_path(),
                                               "--instructions", (dir.path() / "missing.csv").string()});
    CHECK_EQ(missingInstructions.exitCode, 12);
    CHECK(starts_with(missingInstructions.err, "error: instructions file not found:"));

    const auto badRails = dir.write("bad-rails.csv",
                                    rail_header() + "\n" + rail_row_with_field(4, "-5") + "\n");
    const RunResult invalid = run({"--rails", badRails.string(), "--instructions", instructions_path()});
    CHECK_EQ(invalid.exitCode, 12);
    CHECK(invalid.out.empty());
    CHECK(contains(invalid.err, "error: invalid rails file: line 2: variable_fee_bps must be"));

    const RunResult unwritable = run({"--rails", rails_path(), "--instructions", instructions_path(),
                                      "--output", dir.path().string()});
    CHECK_EQ(unwritable.exitCode, 12);
    CHECK(unwritable.out.empty());
    CHECK(starts_with(unwritable.err, "error: cannot write report:"));
}

TEST_CASE("CLI returns usage exit code for invalid options") {
    const std::vector<std::vector<std::string>> invalid = {
            {"--rails", rails_path()},
            {"--rails", rails_path(), "--instructions", instructions_path(), "--format", "xml"},
            {"--rails", rails_path(), "--instructions", instructions_path(), "--fail-on", "always"},
            {"--unknown"},
            {"positional"},
            {"--rails"},
            {"--instructions"},
            {"--rails", "--instructions", instructions_path()},
            {"--output"},
            {"--format"},
            {"--fail-on"},
    };
    for (const auto& args : invalid) {
        const RunResult result = run(args);
        CHECK_MESSAGE(result.exitCode == 2, "args[0]=" << args[0]);
        CHECK(result.out.empty());
        CHECK(starts_with(result.err, "error: "));
        CHECK(contains(result.err, "Usage: finroute"));
    }
    const RunResult bothMissing = run({});
    CHECK_EQ(bothMissing.exitCode, 2);
    CHECK(contains(bothMissing.err, "'--rails=CSV'"));
    CHECK(contains(bothMissing.err, "'--instructions=CSV'"));
}

TEST_CASE("CLI accepts explicit default values for format and fail-on") {
    const RunResult result = run({"--rails", rails_path(), "--instructions", instructions_path(),
                                  "--format=text", "--fail-on=rejects"});
    CHECK_EQ(result.exitCode, 4);
    CHECK(contains(result.out, "FINROUTE routing report"));
    CHECK(result.err.empty());
}

TEST_CASE("CLI supports help and version options") {
    const RunResult help = run({"--help"});
    CHECK_EQ(help.exitCode, 0);
    CHECK(help.err.empty());
    CHECK(contains(help.out, "Usage: finroute"));
    CHECK(contains(help.out, "--rails"));
    CHECK(contains(help.out, "--fail-on"));
    CHECK_EQ(run({"-h"}).exitCode, 0);

    const RunResult version = run({"--version"});
    CHECK_EQ(version.exitCode, 0);
    CHECK(version.err.empty());
    CHECK_EQ(version.out, "finroute 1.0.0\n");
    CHECK_EQ(run({"-V"}).out, "finroute 1.0.0\n");

    const RunResult helpWithOther = run({"--rails", "x", "--help"});
    CHECK_EQ(helpWithOther.exitCode, 0);
    CHECK(contains(helpWithOther.out, "Usage: finroute"));
    const RunResult versionWithOther = run({"--format", "bad", "-V"});
    CHECK_EQ(versionWithOther.exitCode, 0);
    CHECK_EQ(versionWithOther.out, "finroute 1.0.0\n");
}

TEST_CASE("CLI prints errors instead of throwing when sample data breaks routing") {
    TempDir dir;
    const auto rails = dir.write("rails.csv", rail_header() + "\n" + valid_rail_row() + "\n");
    const auto instructions = dir.write("instructions.csv", instruction_header() + "\n"
            + "INS-1,CLI-1,JPY,2500,1\n");
    const RunResult result = run({"--rails", rails.string(), "--instructions", instructions.string()});
    CHECK_EQ(result.exitCode, 4);
    CHECK(contains(result.out, "Summary: routed=0, rejected=1"));
    CHECK(contains(result.out, "NO_ELIGIBLE_RAIL"));
}
