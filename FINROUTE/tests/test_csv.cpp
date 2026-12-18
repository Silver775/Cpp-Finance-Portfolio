#include <doctest.h>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "finroute/csv.hpp"
#include "finroute/error.hpp"
#include "test_support.hpp"

namespace {

using finroute_test::TempDir;
using finroute_test::instruction_header;
using finroute_test::rail_header;
using finroute_test::rail_row_with_field;
using finroute_test::valid_rail_row;

template <typename Fn>
std::string rails_error(Fn&& fn) {
    try {
        fn();
    } catch (const finroute::FinRouteException& ex) {
        return ex.what();
    }
    return "<no exception>";
}

bool contains(const std::string& text, const std::string& fragment) {
    return text.find(fragment) != std::string::npos;
}

}  // namespace

TEST_CASE("load_rails parses valid rows and active flag") {
    TempDir dir;
    const std::string content = rail_header() + "\n"
            + "EU-INSTANT,EU Instant,EUR,5,10,5,100,100,200000,5000,1,TRUE\n"
            + "EU-BATCH,EU Batch,EUR,0,2,0,150,5000,3000000,0,1440,false\n";
    const auto catalog = finroute::load_rails(dir.write("rails.csv", content));

    REQUIRE_EQ(catalog.rails.size(), 2U);
    const auto& instant = catalog.rails[0];
    CHECK_EQ(instant.id, "EU-INSTANT");
    CHECK_EQ(instant.name, "EU Instant");
    CHECK_EQ(instant.currency, "EUR");
    CHECK_EQ(instant.fixedFeeMinor, 5);
    CHECK_EQ(instant.variableBps, 10);
    CHECK_EQ(instant.minFeeMinor, 5);
    CHECK_EQ(instant.maxFeeMinor, 100);
    CHECK_EQ(instant.minAmountMinor, 100);
    CHECK_EQ(instant.maxAmountMinor, 200'000);
    CHECK_EQ(instant.dailyCapacityMinor, 5'000);
    CHECK_EQ(instant.settlementMinutes, 1);
    CHECK(instant.active);
    CHECK_FALSE(catalog.rails[1].active);
}

TEST_CASE("load_rails accepts header-only files, blank lines, CRLF and trimmed fields") {
    TempDir dir;
    const auto onlyHeader = dir.write("empty.csv", rail_header() + "\n");
    CHECK(finroute::load_rails(onlyHeader).rails.empty());

    const std::string content = rail_header() + "\r\n\r\n"
            + "  EU-TEST , EU Test , EUR , 5 , 10 , 5 , 100 , 100 , 200000 , 5000 , 1 , true \r\n";
    const auto catalog = finroute::load_rails(dir.write("trimmed.csv", content));
    REQUIRE_EQ(catalog.rails.size(), 1U);
    CHECK_EQ(catalog.rails[0].name, "EU Test");
    CHECK_EQ(catalog.rails[0].id, "EU-TEST");
}

TEST_CASE("load_rails supports quoted fields with commas, escaped quotes and plus signs") {
    TempDir dir;
    const std::string row = "EU-TEST,\"EU, \"\"Fast\"\" Rail\",EUR,+5,+10,+5,+100,+100,+200000,+5000,+1,TrUe";
    const auto catalog = finroute::load_rails(dir.write("quoted.csv", rail_header() + "\n" + row + "\n"));
    REQUIRE_EQ(catalog.rails.size(), 1U);
    CHECK_EQ(catalog.rails[0].name, "EU, \"Fast\" Rail");
    CHECK_EQ(catalog.rails[0].fixedFeeMinor, 5);
    CHECK_EQ(catalog.rails[0].variableBps, 10);
    CHECK_EQ(catalog.rails[0].settlementMinutes, 1);
    CHECK(catalog.rails[0].active);
}

TEST_CASE("csv parser handles quoted headers, trailing spaces, multiline fields and lone CR") {
    TempDir dir;
    const std::string quotedHeader = "\"rail_id\",\"name\",\"currency\",\"fixed_fee_minor\","
            "\"variable_fee_bps\",\"min_fee_minor\",\"max_fee_minor\",\"min_amount_minor\","
            "\"max_amount_minor\",\"daily_capacity_minor\",\"settlement_minutes\",\"active\"";
    const std::string spacedQuoteRow = "EU-TEST,\"EU\"   ,EUR,5,10,5,100,100,200000,5000,1,true";
    const auto quoted = finroute::load_rails(dir.write("quoted-header.csv", quotedHeader + "\n"
            + spacedQuoteRow + "\r\n"));
    REQUIRE_EQ(quoted.rails.size(), 1U);
    CHECK_EQ(quoted.rails[0].name, "EU");

    const std::string multilineRow = "EU-MULTI,\"EU\nFast\",EUR,5,10,5,100,100,200000,5000,1,false";
    const auto multiline = finroute::load_rails(dir.write("multiline.csv", rail_header() + "\n"
            + multilineRow + "\n"));
    REQUIRE_EQ(multiline.rails.size(), 1U);
    CHECK_EQ(multiline.rails[0].name, "EU\nFast");

    const auto crOnly = finroute::load_rails(dir.write("cr.csv", rail_header() + "\r" + valid_rail_row() + "\r"));
    REQUIRE_EQ(crOnly.rails.size(), 1U);
    CHECK_EQ(crOnly.rails[0].id, "EU-TEST");

    const auto emptyQuoted = finroute::load_instructions(dir.write("empty-quoted.csv", instruction_header()
            + "\n\"\"\nINS-1,CLI-1,EUR,100,2,\n"));
    REQUIRE_EQ(emptyQuoted.rejected.size(), 2U);
    CHECK(emptyQuoted.rejected[0].reason == finroute::RejectReason::INVALID_COLUMNS);
    CHECK_EQ(emptyQuoted.rejected[0].instructionId, "");
    CHECK(emptyQuoted.rejected[1].reason == finroute::RejectReason::INVALID_COLUMNS);
    CHECK_EQ(emptyQuoted.rejected[1].instructionId, "INS-1");
    CHECK_EQ(emptyQuoted.rejected[1].line, 3);
}

TEST_CASE("load_rails rejects null, missing and directory paths") {
    TempDir dir;
    CHECK_EQ(rails_error([] { finroute::load_rails(std::nullopt); }), "rails file path is required");
    CHECK(contains(rails_error([&dir] { finroute::load_rails(dir.path() / "missing.csv"); }),
                   "rails file not found"));
    CHECK(contains(rails_error([&dir] { finroute::load_rails(dir.path()); }), "rails file not found"));
}

TEST_CASE("load_rails rejects invalid headers and structural problems") {
    TempDir dir;
    CHECK(contains(rails_error([&] {
                       finroute::load_rails(dir.write("bad-header.csv", "rail_id,name\nEU-TEST,EU Test\n"));
                   }),
                   "rails file: invalid header; expected rail_id,name,currency"));
    CHECK(contains(rails_error([&] {
                       finroute::load_rails(dir.write("empty.csv", ""));
                   }),
                   "rails file: invalid header; expected"));
    CHECK(contains(rails_error([&] {
                       finroute::load_rails(dir.write("cols.csv", rail_header()
                               + "\nEU-TEST,EU Test,EUR,5,10,5,100,100,200000,5000,1\n"));
                   }),
                   "invalid rails file: line 2: expected 12 columns but found 11"));
    CHECK(contains(rails_error([&] {
                       finroute::load_rails(dir.write("dup.csv", rail_header() + "\n" + valid_rail_row() + "\n"
                               + valid_rail_row() + "\n"));
                   }),
                   "invalid rails file: line 3: duplicate rail_id EU-TEST"));
}

TEST_CASE("load_rails reports malformed CSV syntax") {
    TempDir dir;
    CHECK(contains(rails_error([&] {
                       finroute::load_rails(dir.write("unterminated.csv", rail_header() + "\n"
                               + "EU-TEST,\"unterminated,EUR,5,10,5,100,100,200000,5000,1,true\n"));
                   }),
                   "invalid CSV in rails file:"));
    CHECK(contains(rails_error([&] {
                       finroute::load_rails(dir.write("tail.csv", rail_header() + "\n"
                               + "EU-TEST,\"EU\"x,EUR,5,10,5,100,100,200000,5000,1,true\n"));
                   }),
                   "unexpected character after closing quote"));
    CHECK(contains(rails_error([&] {
                       finroute::load_rails(dir.write("header-quote.csv", "\"rail_id,name\nEU-TEST,EU Test\n"));
                   }),
                   "invalid CSV in rails file:"));
}

TEST_CASE("load_rails rejects invalid field values with precise messages") {
    TempDir dir;
    struct Case {
        std::size_t index;
        std::string value;
        std::string fragment;
    };
    const std::string tooLongName(61, 'x');
    const std::vector<Case> cases = {
            {0, "eu-bad", "rail_id must match"},
            {0, "E", "rail_id must match"},
            {0, "EUR_1", "rail_id must match"},
            {1, "", "name must be 1-60 characters"},
            {1, tooLongName, "name must be 1-60 characters"},
            {2, "eur", "currency must be 3 uppercase letters"},
            {3, "abc", "fixed_fee_minor must be an integer"},
            {3, "-1", "fixed_fee_minor must be between 0"},
            {3, "1000000000001", "fixed_fee_minor must be between 0"},
            {4, "abc", "variable_fee_bps must be an integer"},
            {4, "-1", "variable_fee_bps must be between 0 and 10000"},
            {4, "10001", "variable_fee_bps must be between 0 and 10000"},
            {4, "99999999999999999999999", "variable_fee_bps must be an integer"},
            {5, "-1", "min_fee_minor must be between 0"},
            {5, "1000000000001", "min_fee_minor must be between 0"},
            {6, "4", "max_fee_minor must be >= min_fee_minor"},
            {6, "1000000000001", "max_fee_minor must be >= min_fee_minor"},
            {7, "0", "min_amount_minor must be between 1"},
            {7, "1000000000001", "min_amount_minor must be between 1"},
            {8, "99", "max_amount_minor must be >= min_amount_minor"},
            {8, "1000000000001", "max_amount_minor must be >= min_amount_minor"},
            {9, "-1", "daily_capacity_minor must be between 0"},
            {9, "1000000000000001", "daily_capacity_minor must be between 0"},
            {10, "-1", "settlement_minutes must be between 0 and 10080"},
            {10, "10081", "settlement_minutes must be between 0 and 10080"},
            {11, "yes", "active must be true or false"},
    };
    int row = 0;
    for (const Case& item : cases) {
        const std::string name = "rails-" + std::to_string(row++) + ".csv";
        const std::string content = rail_header() + "\n" + rail_row_with_field(item.index, item.value) + "\n";
        const std::string message = rails_error([&] { finroute::load_rails(dir.write(name, content)); });
        CHECK_MESSAGE(contains(message, "invalid rails file: line 2: " + item.fragment),
                      "value='" << item.value << "' message='" << message << "'");
    }
}

TEST_CASE("load_instructions keeps valid rows and line numbers ignoring blank lines") {
    TempDir dir;
    const std::string content = instruction_header() + "\n"
            + "INS-1001,CLI-001,EUR,2500,1\n"
            + "\n"
            + "INS_1002,CLI_002,GBP,50000,9\n";
    const auto batch = finroute::load_instructions(dir.write("instructions.csv", content));

    CHECK(batch.rejected.empty());
    REQUIRE_EQ(batch.valid.size(), 2U);
    CHECK_EQ(batch.valid[0].line, 2);
    CHECK_EQ(batch.valid[0].instructionId, "INS-1001");
    CHECK_EQ(batch.valid[0].clientId, "CLI-001");
    CHECK_EQ(batch.valid[0].currency, "EUR");
    CHECK_EQ(batch.valid[0].amountMinor, 2500);
    CHECK_EQ(batch.valid[0].priority, 1);
    CHECK_EQ(batch.valid[1].line, 3);
    CHECK_EQ(batch.valid[1].instructionId, "INS_1002");
    CHECK_EQ(batch.valid[1].amountMinor, 50'000);
}

TEST_CASE("load_instructions rejects invalid rows with stable reasons") {
    TempDir dir;
    const std::string content = instruction_header() + "\n"
            + "INS-BAD,CLI-1,EUR,100,2,EXTRA\n"
            + ",CLI-1,EUR,100,2\n"
            + "-INS,CLI-1,EUR,100,2\n"
            + "INS-2,-CLI,EUR,100,2\n"
            + "INS-3,CLI-1,euro,100,2\n"
            + "INS-4,CLI-1,EUR,abc,2\n"
            + "INS-5,CLI-1,EUR,0,2\n"
            + "INS-6,CLI-1,EUR,1000000000001,2\n"
            + "INS-7,CLI-1,EUR,100,x\n"
            + "INS-8,CLI-1,EUR,100,0\n"
            + "INS-9,CLI-1,EUR,100,10\n"
            + "INS-10,CLI-1,EUR,100,2\n"
            + "INS-10,CLI-2,EUR,200,2\n"
            + "INS-11,CLI-3,USD,300,3\n";
    const auto batch = finroute::load_instructions(dir.write("instructions.csv", content));

    REQUIRE_EQ(batch.valid.size(), 2U);
    CHECK_EQ(batch.valid[0].instructionId, "INS-10");
    CHECK_EQ(batch.valid[1].instructionId, "INS-11");

    const std::vector<std::string> expected = {
            "2:INS-BAD:INVALID_COLUMNS",
            "3::INVALID_INSTRUCTION_ID",
            "4:-INS:INVALID_INSTRUCTION_ID",
            "5:INS-2:INVALID_CLIENT_ID",
            "6:INS-3:INVALID_CURRENCY",
            "7:INS-4:INVALID_AMOUNT",
            "8:INS-5:INVALID_AMOUNT",
            "9:INS-6:INVALID_AMOUNT",
            "10:INS-7:INVALID_PRIORITY",
            "11:INS-8:INVALID_PRIORITY",
            "12:INS-9:INVALID_PRIORITY",
            "14:INS-10:DUPLICATE_INSTRUCTION_ID",
    };
    REQUIRE_EQ(batch.rejected.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const auto& reject = batch.rejected[i];
        const std::string rendered =
                std::to_string(reject.line) + ":" + reject.instructionId + ":" + finroute::to_string(reject.reason);
        CHECK_EQ(rendered, expected[i]);
    }
    CHECK(batch.rejected[0].reason == finroute::RejectReason::INVALID_COLUMNS);
}

TEST_CASE("load_instructions handles overflow and an invalid first row without reserving ids") {
    TempDir dir;
    const std::string content = instruction_header() + "\n"
            + "INS-1,CLI-1,EUR,99999999999999999999999,2\n"
            + "INS-1,CLI-2,EUR,100,2\n"
            + "INS-2,CLI-1,EUR,100,99999999999999999999\n"
            + "INS-3,CLI-1,EUR,+100,+1\n";
    const auto batch = finroute::load_instructions(dir.write("overflow.csv", content));
    REQUIRE_EQ(batch.rejected.size(), 2U);
    CHECK(batch.rejected[0].reason == finroute::RejectReason::INVALID_AMOUNT);
    CHECK(batch.rejected[1].reason == finroute::RejectReason::INVALID_PRIORITY);
    REQUIRE_EQ(batch.valid.size(), 2U);
    CHECK_EQ(batch.valid[0].instructionId, "INS-1");
    CHECK_EQ(batch.valid[1].instructionId, "INS-3");
    CHECK_EQ(batch.valid[1].amountMinor, 100);
    CHECK_EQ(batch.valid[1].priority, 1);
}

TEST_CASE("load_instructions validates paths, headers and CSV syntax") {
    TempDir dir;
    CHECK_EQ(rails_error([] { finroute::load_instructions(std::nullopt); }),
             "instructions file path is required");
    CHECK(contains(rails_error([&dir] { finroute::load_instructions(dir.path() / "missing.csv"); }),
                   "instructions file not found"));
    CHECK(contains(rails_error([&] {
                       finroute::load_instructions(dir.write("bad.csv", "id,client,currency,amount,priority\n"));
                   }),
                   "instructions file: invalid header"));
    const auto headerOnly = finroute::load_instructions(dir.write("empty.csv", instruction_header() + "\n"));
    CHECK(headerOnly.valid.empty());
    CHECK(headerOnly.rejected.empty());

    CHECK(contains(rails_error([&] {
                       finroute::load_instructions(dir.write("swapped.csv",
                               "client_id,instruction_id,currency,amount_minor,priority\n"
                               "CLI-1,INS-1,EUR,100,2\n"));
                   }),
                   "invalid header"));
    CHECK(contains(rails_error([&] {
                       finroute::load_instructions(dir.write("broken.csv", instruction_header() + "\n"
                               + "INS-1,\"unterminated,EUR,100,2\n"));
                   }),
                   "invalid CSV in instructions file:"));
}
