#include "finroute/csv.hpp"

#include <cctype>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <regex>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>

#include "finroute/error.hpp"

namespace finroute {

namespace {

constexpr std::size_t kRailColumns = 12;
constexpr std::size_t kInstructionColumns = 5;
constexpr std::int64_t kMaxUnits = 1'000'000'000'000LL;
constexpr std::int64_t kMaxCapacity = 1'000'000'000'000'000LL;
constexpr int kMaxSettlementMinutes = 10'080;

class CsvParseError : public std::runtime_error {
public:
    explicit CsvParseError(const std::string& message) : std::runtime_error(message) {}
};

std::string trim(const std::string& value) {
    std::size_t begin = 0;
    while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin])) != 0) {
        ++begin;
    }
    std::size_t end = value.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1])) != 0) {
        --end;
    }
    return value.substr(begin, end - begin);
}

bool is_line_break(char ch) {
    return ch == '\n' || ch == '\r';
}

void consume_line_break(const std::string& content, std::size_t& pos) {
    if (pos >= content.size() || !is_line_break(content[pos])) {
        return;
    }
    if (content[pos] == '\r') {
        ++pos;
        if (pos < content.size() && content[pos] == '\n') {
            ++pos;
        }
    } else {
        ++pos;
    }
}

std::vector<CsvRecord> parse_csv(const std::string& content) {
    std::vector<CsvRecord> records;
    std::size_t pos = 0;
    int recordNumber = 0;
    bool headerSeen = false;
    while (pos < content.size()) {
        if (is_line_break(content[pos])) {
            consume_line_break(content, pos);
            continue;
        }
        std::vector<std::string> fields;
        bool anyQuoted = false;
        while (true) {
            if (pos < content.size() && content[pos] == '"') {
                anyQuoted = true;
                ++pos;
                std::string value;
                bool closed = false;
                while (pos < content.size()) {
                    const char ch = content[pos];
                    if (ch == '"') {
                        if (pos + 1 < content.size() && content[pos + 1] == '"') {
                            value += '"';
                            pos += 2;
                        } else {
                            ++pos;
                            closed = true;
                            break;
                        }
                    } else {
                        value += ch;
                        ++pos;
                    }
                }
                if (!closed) {
                    throw CsvParseError("unterminated quoted field");
                }
                while (pos < content.size() && (content[pos] == ' ' || content[pos] == '\t')) {
                    ++pos;
                }
                if (pos < content.size() && content[pos] != ',' && !is_line_break(content[pos])) {
                    throw CsvParseError("unexpected character after closing quote");
                }
                fields.push_back(trim(value));
            } else {
                const std::size_t start = pos;
                while (pos < content.size() && content[pos] != ',' && !is_line_break(content[pos])) {
                    ++pos;
                }
                fields.push_back(trim(content.substr(start, pos - start)));
            }
            if (pos < content.size() && content[pos] == ',') {
                ++pos;
                continue;
            }
            break;
        }
        consume_line_break(content, pos);
        if (fields.size() == 1 && fields[0].empty() && !anyQuoted) {
            continue;  // blank line
        }
        if (!headerSeen) {
            headerSeen = true;
            continue;  // header, validated by read_csv_records
        }
        ++recordNumber;
        records.push_back(CsvRecord{std::move(fields), recordNumber + 1});
    }
    return records;
}

std::vector<std::string> parse_header(const std::string& content) {
    std::size_t pos = 0;
    while (pos < content.size() && is_line_break(content[pos])) {
        consume_line_break(content, pos);
    }
    std::vector<std::string> fields;
    if (pos >= content.size()) {
        return fields;
    }
    while (true) {
        std::string value;
        if (content[pos] == '"') {
            ++pos;
            bool closed = false;
            while (pos < content.size()) {
                const char ch = content[pos];
                if (ch == '"') {
                    if (pos + 1 < content.size() && content[pos + 1] == '"') {
                        value += '"';
                        pos += 2;
                    } else {
                        ++pos;
                        closed = true;
                        break;
                    }
                } else {
                    value += ch;
                    ++pos;
                }
            }
            if (!closed) {
                throw CsvParseError("unterminated quoted field in header");
            }
            while (pos < content.size() && (content[pos] == ' ' || content[pos] == '\t')) {
                ++pos;
            }
            if (pos < content.size() && content[pos] != ',' && !is_line_break(content[pos])) {
                throw CsvParseError("unexpected character after closing quote in header");
            }
            fields.push_back(trim(value));
        } else {
            const std::size_t start = pos;
            while (pos < content.size() && content[pos] != ',' && !is_line_break(content[pos])) {
                ++pos;
            }
            fields.push_back(trim(content.substr(start, pos - start)));
        }
        if (pos < content.size() && content[pos] == ',') {
            ++pos;
            continue;
        }
        break;
    }
    return fields;
}

std::string join(const std::vector<std::string>& values) {
    std::string result;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i > 0) {
            result += ',';
        }
        result += values[i];
    }
    return result;
}

bool parse_int64(const std::string& raw, std::int64_t& out) {
    if (raw.empty()) {
        return false;
    }
    std::string text = raw;
    if (text.front() == '+') {
        text.erase(text.begin());
        if (text.empty()) {
            return false;
        }
    }
    std::int64_t value = 0;
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, value);
    if (result.ec != std::errc{} || result.ptr != last) {
        return false;
    }
    out = value;
    return true;
}

bool parse_int(const std::string& raw, int& out) {
    std::int64_t value = 0;
    if (!parse_int64(raw, value) || value < std::numeric_limits<int>::min()
            || value > std::numeric_limits<int>::max()) {
        return false;
    }
    out = static_cast<int>(value);
    return true;
}

bool matches(const std::regex& pattern, const std::string& value) {
    return std::regex_match(value, pattern);
}

FinRouteException invalid_rail(int line, const std::string& message) {
    return FinRouteException("invalid rails file: line " + std::to_string(line) + ": " + message);
}

std::int64_t parse_rail_int64(const std::vector<std::string>& fields, std::size_t index, int line,
                              const std::string& field) {
    std::int64_t value = 0;
    if (!parse_int64(fields[index], value)) {
        throw invalid_rail(line, field + " must be an integer");
    }
    return value;
}

int parse_rail_int(const std::vector<std::string>& fields, std::size_t index, int line,
                   const std::string& field) {
    int value = 0;
    if (!parse_int(fields[index], value)) {
        throw invalid_rail(line, field + " must be an integer");
    }
    return value;
}

void validate_rail_ranges(int line, std::int64_t fixedFee, int variableBps, std::int64_t minFee,
                          std::int64_t maxFee, std::int64_t minAmount, std::int64_t maxAmount,
                          std::int64_t capacity, int settlement) {
    const std::string maxUnits = std::to_string(kMaxUnits);
    if (fixedFee < 0 || fixedFee > kMaxUnits) {
        throw invalid_rail(line, "fixed_fee_minor must be between 0 and " + maxUnits);
    }
    if (variableBps < 0 || variableBps > 10'000) {
        throw invalid_rail(line, "variable_fee_bps must be between 0 and 10000");
    }
    if (minFee < 0 || minFee > kMaxUnits) {
        throw invalid_rail(line, "min_fee_minor must be between 0 and " + maxUnits);
    }
    if (maxFee < minFee || maxFee > kMaxUnits) {
        throw invalid_rail(line, "max_fee_minor must be >= min_fee_minor and <= " + maxUnits);
    }
    if (minAmount < 1 || minAmount > kMaxUnits) {
        throw invalid_rail(line, "min_amount_minor must be between 1 and " + maxUnits);
    }
    if (maxAmount < minAmount || maxAmount > kMaxUnits) {
        throw invalid_rail(line, "max_amount_minor must be >= min_amount_minor and <= " + maxUnits);
    }
    if (capacity < 0 || capacity > kMaxCapacity) {
        throw invalid_rail(line, "daily_capacity_minor must be between 0 and " + std::to_string(kMaxCapacity));
    }
    if (settlement < 0 || settlement > kMaxSettlementMinutes) {
        throw invalid_rail(line, "settlement_minutes must be between 0 and " + std::to_string(kMaxSettlementMinutes));
    }
}

bool parse_active(const std::string& raw, int line) {
    std::string lower;
    lower.reserve(raw.size());
    for (const char ch : raw) {
        lower += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    if (lower == "true") {
        return true;
    }
    if (lower == "false") {
        return false;
    }
    throw invalid_rail(line, "active must be true or false");
}

}  // namespace

const std::vector<std::string>& rail_header() {
    static const std::vector<std::string> header = {
            "rail_id", "name", "currency", "fixed_fee_minor", "variable_fee_bps",
            "min_fee_minor", "max_fee_minor", "min_amount_minor", "max_amount_minor",
            "daily_capacity_minor", "settlement_minutes", "active"};
    return header;
}

const std::vector<std::string>& instruction_header() {
    static const std::vector<std::string> header = {
            "instruction_id", "client_id", "currency", "amount_minor", "priority"};
    return header;
}

std::vector<CsvRecord> read_csv_records(const std::optional<std::filesystem::path>& path,
                                        const std::vector<std::string>& expectedHeader,
                                        const std::string& fileLabel) {
    if (!path.has_value()) {
        throw FinRouteException(fileLabel + " path is required");
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(*path, ec)) {
        throw FinRouteException(fileLabel + " not found: " + path->string());
    }
    std::ifstream input(*path, std::ios::binary);
    if (!input) {
        throw FinRouteException("cannot read " + fileLabel + ": " + path->string() + " (open failed)");
    }
    const std::string content((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (input.bad()) {
        throw FinRouteException("cannot read " + fileLabel + ": " + path->string() + " (read failed)");
    }
    try {
        const std::vector<std::string> actualHeader = parse_header(content);
        if (actualHeader != expectedHeader) {
            throw FinRouteException(fileLabel + ": invalid header; expected " + join(expectedHeader));
        }
        return parse_csv(content);
    } catch (const CsvParseError& ex) {
        throw FinRouteException("invalid CSV in " + fileLabel + ": " + path->string() + " (" + ex.what() + ")");
    }
}

RailCatalog load_rails(const std::optional<std::filesystem::path>& path) {
    static const std::regex railIdPattern("^[A-Z][A-Z0-9-]{1,23}$");
    static const std::regex currencyPattern("^[A-Z]{3}$");
    const std::vector<CsvRecord> records = read_csv_records(path, rail_header(), "rails file");
    RailCatalog catalog;
    std::set<std::string> seenIds;
    for (const CsvRecord& record : records) {
        const int line = record.line;
        const std::vector<std::string>& f = record.fields;
        if (f.size() != kRailColumns) {
            throw invalid_rail(line, "expected " + std::to_string(kRailColumns) + " columns but found "
                    + std::to_string(f.size()));
        }
        const std::string& railId = f[0];
        if (!matches(railIdPattern, railId)) {
            throw invalid_rail(line, "rail_id must match ^[A-Z][A-Z0-9-]{1,23}$");
        }
        if (!seenIds.insert(railId).second) {
            throw invalid_rail(line, "duplicate rail_id " + railId);
        }
        const std::string& name = f[1];
        if (name.empty() || name.size() > 60) {
            throw invalid_rail(line, "name must be 1-60 characters");
        }
        const std::string& currency = f[2];
        if (!matches(currencyPattern, currency)) {
            throw invalid_rail(line, "currency must be 3 uppercase letters");
        }
        const std::int64_t fixedFee = parse_rail_int64(f, 3, line, "fixed_fee_minor");
        const int variableBps = parse_rail_int(f, 4, line, "variable_fee_bps");
        const std::int64_t minFee = parse_rail_int64(f, 5, line, "min_fee_minor");
        const std::int64_t maxFee = parse_rail_int64(f, 6, line, "max_fee_minor");
        const std::int64_t minAmount = parse_rail_int64(f, 7, line, "min_amount_minor");
        const std::int64_t maxAmount = parse_rail_int64(f, 8, line, "max_amount_minor");
        const std::int64_t capacity = parse_rail_int64(f, 9, line, "daily_capacity_minor");
        const int settlement = parse_rail_int(f, 10, line, "settlement_minutes");
        const bool active = parse_active(f[11], line);
        validate_rail_ranges(line, fixedFee, variableBps, minFee, maxFee, minAmount, maxAmount,
                             capacity, settlement);
        catalog.rails.push_back(Rail{railId, name, currency, fixedFee, variableBps, minFee, maxFee,
                                     minAmount, maxAmount, capacity, settlement, active});
    }
    return catalog;
}

InstructionBatch load_instructions(const std::optional<std::filesystem::path>& path) {
    static const std::regex identifierPattern("^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$");
    static const std::regex currencyPattern("^[A-Z]{3}$");
    const std::vector<CsvRecord> records = read_csv_records(path, instruction_header(), "instructions file");
    InstructionBatch batch;
    std::set<std::string> seenIds;
    for (const CsvRecord& record : records) {
        const int line = record.line;
        const std::vector<std::string>& f = record.fields;
        auto reject = [&batch, line](const std::string& id, RejectReason reason) {
            batch.rejected.push_back(RejectedInstruction{line, id, reason});
        };
        if (f.size() != kInstructionColumns) {
            reject(f.empty() ? std::string() : f[0], RejectReason::INVALID_COLUMNS);
            continue;
        }
        const std::string& instructionId = f[0];
        if (!matches(identifierPattern, instructionId)) {
            reject(instructionId, RejectReason::INVALID_INSTRUCTION_ID);
            continue;
        }
        const std::string& clientId = f[1];
        if (!matches(identifierPattern, clientId)) {
            reject(instructionId, RejectReason::INVALID_CLIENT_ID);
            continue;
        }
        const std::string& currency = f[2];
        if (!matches(currencyPattern, currency)) {
            reject(instructionId, RejectReason::INVALID_CURRENCY);
            continue;
        }
        std::int64_t amount = 0;
        if (!parse_int64(f[3], amount) || amount <= 0 || amount > kMaxUnits) {
            reject(instructionId, RejectReason::INVALID_AMOUNT);
            continue;
        }
        int priority = 0;
        if (!parse_int(f[4], priority) || priority < 1 || priority > 9) {
            reject(instructionId, RejectReason::INVALID_PRIORITY);
            continue;
        }
        if (!seenIds.insert(instructionId).second) {
            reject(instructionId, RejectReason::DUPLICATE_INSTRUCTION_ID);
            continue;
        }
        batch.valid.push_back(Instruction{line, instructionId, clientId, currency, amount, priority});
    }
    return batch;
}

}  // namespace finroute
