#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "finroute/model.hpp"

namespace finroute {

/** One parsed CSV data record (header excluded). Line counts the header as line 1. */
struct CsvRecord {
    std::vector<std::string> fields;
    int line = 0;
};

const std::vector<std::string>& rail_header();
const std::vector<std::string>& instruction_header();

/**
 * Reads a UTF-8 CSV file with strict header validation. Supports RFC 4180 quoting,
 * CRLF/LF line endings, trims surrounding whitespace and ignores blank lines.
 */
std::vector<CsvRecord> read_csv_records(const std::optional<std::filesystem::path>& path,
                                        const std::vector<std::string>& expectedHeader,
                                        const std::string& fileLabel);

/** Loads and strictly validates the rail tariff CSV. Any invalid row is fatal. */
RailCatalog load_rails(const std::optional<std::filesystem::path>& path);

/** Parses the instructions CSV and rejects invalid rows with stable reason codes. */
InstructionBatch load_instructions(const std::optional<std::filesystem::path>& path);

}  // namespace finroute
