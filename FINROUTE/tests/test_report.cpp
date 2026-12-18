#include <doctest.h>

#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "finroute/error.hpp"
#include "finroute/report.hpp"
#include "finroute/service.hpp"
#include "test_support.hpp"

using namespace finroute_test;
using nlohmann::ordered_json;

namespace {

finroute::RoutingReport sample_report() {
    const finroute::Rail eur = rail("EU-INSTANT", "EUR", 5, 10, 5, 100, 100, 200'000, 500'000, 1, true);
    const finroute::Rail usd = rail("US-WIRE", "USD", 120, 0, 120, 120, 100, 99'999'999, 0, 30, true);
    finroute::InstructionBatch input;
    input.valid = {instruction(2, "INS-1001", "CLI-001", "EUR", 2500, 1),
                   instruction(3, "INS-1002", "CLI-002", "USD", 50'000, 2),
                   instruction(4, "INS-1003", "CLI-003", "EUR", 150'000, 1)};
    return finroute::RoutingEngine{}.route(finroute::RailCatalog{{eur, usd}}, input);
}

bool contains(const std::string& text, const std::string& fragment) {
    return text.find(fragment) != std::string::npos;
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

}  // namespace

TEST_CASE("text report contains every section with fixed columns") {
    const std::string text = finroute::format_text_report(sample_report());

    CHECK(text.rfind("FINROUTE routing report\n=======================\n", 0) == 0);
    CHECK(contains(text, "Routed payments (3):\n"));
    CHECK(contains(text, "1   2    INS-1001          CLI-001      EUR      25.00       EU-INSTANT   "
                         "0.08      1 min\n"));
    CHECK(contains(text, "2   4    INS-1003          CLI-003      EUR      1500.00     EU-INSTANT   "
                         "1.00      1 min\n"));
    CHECK(contains(text, "3   3    INS-1002          CLI-002      USD      500.00      US-WIRE      "
                         "1.20      30 min\n"));
    CHECK(contains(text, "Rejected instructions (0):\n  (none)\n"));
    CHECK(contains(text, "Rail usage (2):\n"));
    CHECK(contains(text, "EU-INSTANT   EUR      2      1525.00     1.08       3475.00\n"));
    CHECK(contains(text, "US-WIRE      USD      1      500.00      1.20       unlimited\n"));
    CHECK(contains(text, "Totals by currency:\n"));
    CHECK(contains(text, "EUR routed=2 amount=1525.00 fees=1.08\n"));
    CHECK(contains(text, "USD routed=1 amount=500.00 fees=1.20\n"));
    CHECK(contains(text, "Summary: routed=3, rejected=0\n"));
    CHECK(text.find('\r') == std::string::npos);
}

TEST_CASE("text report renders empty sections as none") {
    finroute::RoutingReport empty;
    const std::string text = finroute::format_text_report(empty);
    CHECK(contains(text, "Routed payments (0):\n  (none)\n"));
    CHECK(contains(text, "Rejected instructions (0):\n  (none)\n"));
    CHECK(contains(text, "Rail usage (0):\n  (none)\n"));
    CHECK(contains(text, "Totals by currency:\n  (none)\n"));
    CHECK(contains(text, "Summary: routed=0, rejected=0\n"));
}

TEST_CASE("text report lists rejected rows in line order") {
    finroute::RoutingReport report;
    report.rejects = {finroute::RejectedInstruction{2, "INS-2", finroute::RejectReason::INVALID_AMOUNT},
                      finroute::RejectedInstruction{5, "INS-9", finroute::RejectReason::INVALID_COLUMNS}};
    report.summary.rejectedCount = 2;
    const std::string text = finroute::format_text_report(report);
    CHECK(contains(text, "Rejected instructions (2):\nLine Instruction       Reason\n"));
    CHECK(contains(text, "2    INS-2             INVALID_AMOUNT\n"));
    CHECK(contains(text, "5    INS-9             INVALID_COLUMNS\n"));
    CHECK(contains(text, "Summary: routed=0, rejected=2\n"));
}

TEST_CASE("json report has stable shape, order and values") {
    const std::string json = finroute::format_json_report(sample_report());
    CHECK(json.back() == '\n');
    CHECK(json.find('\r') == std::string::npos);

    const ordered_json root = ordered_json::parse(json);
    std::vector<std::string> names;
    for (auto it = root.begin(); it != root.end(); ++it) {
        names.push_back(it.key());
    }
    CHECK_EQ(names, std::vector<std::string>({"routes", "rejects", "railUsage", "summary"}));
    REQUIRE_EQ(root["routes"].size(), 3U);
    const auto& first = root["routes"][0];
    CHECK_EQ(first["line"].get<int>(), 2);
    CHECK_EQ(first["instructionId"].get<std::string>(), "INS-1001");
    CHECK_EQ(first["clientId"].get<std::string>(), "CLI-001");
    CHECK_EQ(first["currency"].get<std::string>(), "EUR");
    CHECK_EQ(first["amountMinor"].get<long long>(), 2500);
    CHECK_EQ(first["priority"].get<int>(), 1);
    CHECK_EQ(first["railId"].get<std::string>(), "EU-INSTANT");
    CHECK_EQ(first["feeMinor"].get<long long>(), 8);
    CHECK_EQ(first["settlementMinutes"].get<int>(), 1);
    const auto& second = root["routes"][1];
    CHECK_EQ(second["instructionId"].get<std::string>(), "INS-1003");
    CHECK_EQ(second["amountMinor"].get<long long>(), 150'000);
    CHECK_EQ(second["feeMinor"].get<long long>(), 100);
    CHECK(root["rejects"].empty());

    REQUIRE_EQ(root["railUsage"].size(), 2U);
    const auto& instant = root["railUsage"][0];
    CHECK_EQ(instant["railId"].get<std::string>(), "EU-INSTANT");
    CHECK_EQ(instant["currency"].get<std::string>(), "EUR");
    CHECK_EQ(instant["routedCount"].get<int>(), 2);
    CHECK_EQ(instant["amountMinor"].get<long long>(), 152'500);
    CHECK_EQ(instant["feeMinor"].get<long long>(), 108);
    CHECK_EQ(instant["remainingCapacityMinor"].get<long long>(), 347'500);
    const auto& wire = root["railUsage"][1];
    CHECK(wire["remainingCapacityMinor"].is_null());
    CHECK_EQ(root["summary"]["routedCount"].get<int>(), 3);
    CHECK_EQ(root["summary"]["rejectedCount"].get<int>(), 0);
    const auto& eur = root["summary"]["totalsByCurrency"]["EUR"];
    CHECK_EQ(eur["routedCount"].get<int>(), 2);
    CHECK_EQ(eur["amountMinor"].get<long long>(), 152'500);
    CHECK_EQ(eur["feeMinor"].get<long long>(), 108);
}

TEST_CASE("json report renders rejects and empty arrays") {
    finroute::RoutingReport report;
    report.rejects = {finroute::RejectedInstruction{7, "INS-7", finroute::RejectReason::NO_ELIGIBLE_RAIL}};
    report.summary.rejectedCount = 1;
    const ordered_json root = ordered_json::parse(finroute::format_json_report(report));
    CHECK(root["routes"].empty());
    CHECK(root["railUsage"].empty());
    REQUIRE_EQ(root["rejects"].size(), 1U);
    CHECK_EQ(root["rejects"][0]["line"].get<int>(), 7);
    CHECK_EQ(root["rejects"][0]["instructionId"].get<std::string>(), "INS-7");
    CHECK_EQ(root["rejects"][0]["reason"].get<std::string>(), "NO_ELIGIBLE_RAIL");
    CHECK(root["summary"]["totalsByCurrency"].empty());
}

TEST_CASE("money formatter uses two decimals and sign") {
    CHECK_EQ(finroute::format_money(0), "0.00");
    CHECK_EQ(finroute::format_money(5), "0.05");
    CHECK_EQ(finroute::format_money(2500), "25.00");
    CHECK_EQ(finroute::format_money(-7), "-0.07");
    CHECK_EQ(finroute::format_money(-1234), "-12.34");
    CHECK_EQ(finroute::format_money(std::numeric_limits<std::int64_t>::min()), "-92233720368547758.08");
}

TEST_CASE("report writer creates parent directories and preserves LF content") {
    TempDir dir;
    const std::filesystem::path output = dir.path() / "a" / "b" / "report.txt";
    finroute::write_report(output, "line1\nline2\n");
    CHECK_EQ(read_file(output), "line1\nline2\n");
}

TEST_CASE("report writer reports unwritable targets") {
    TempDir dir;
    CHECK_THROWS_AS(finroute::write_report(dir.path(), "data"), finroute::FinRouteException);
    try {
        finroute::write_report(dir.path(), "data");
        FAIL("expected write failure");
    } catch (const finroute::FinRouteException& ex) {
        CHECK(std::string(ex.what()).rfind("cannot write report:", 0) == 0);
    }
}
