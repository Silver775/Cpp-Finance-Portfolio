#pragma once

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "finroute/csv.hpp"
#include "finroute/model.hpp"

namespace finroute_test {

inline std::filesystem::path source_dir() {
    return std::filesystem::path(FINROUTE_SOURCE_DIR);
}

/** Unique temporary directory removed on destruction. */
class TempDir {
public:
    TempDir() {
        static std::atomic<int> counter{0};
        const auto stamp = std::chrono::high_resolution_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path()
                / ("finroute_test_" + std::to_string(stamp) + "_" + std::to_string(counter++));
        std::filesystem::create_directories(path_);
    }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const std::filesystem::path& path() const {
        return path_;
    }

    std::filesystem::path write(const std::string& name, const std::string& content) const {
        const std::filesystem::path file = path_ / name;
        std::filesystem::create_directories(file.parent_path());
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        if (!out) {
            throw std::runtime_error("cannot create test file: " + file.string());
        }
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.close();
        if (!out) {
            throw std::runtime_error("cannot write test file: " + file.string());
        }
        return file;
    }

private:
    std::filesystem::path path_;
};

inline std::string rail_header() {
    std::string header;
    for (const std::string& name : finroute::rail_header()) {
        if (!header.empty()) {
            header += ',';
        }
        header += name;
    }
    return header;
}

inline std::string instruction_header() {
    std::string header;
    for (const std::string& name : finroute::instruction_header()) {
        if (!header.empty()) {
            header += ',';
        }
        header += name;
    }
    return header;
}

inline std::string valid_rail_row() {
    return "EU-TEST,EU Test,EUR,5,10,5,100,100,200000,5000,1,true";
}

inline std::string rail_row_with_field(std::size_t index, const std::string& value) {
    std::vector<std::string> fields;
    std::string row = valid_rail_row();
    std::size_t start = 0;
    while (true) {
        const std::size_t comma = row.find(',', start);
        if (comma == std::string::npos) {
            fields.push_back(row.substr(start));
            break;
        }
        fields.push_back(row.substr(start, comma - start));
        start = comma + 1;
    }
    fields.at(index) = value;
    std::string result;
    for (const std::string& field : fields) {
        if (!result.empty()) {
            result += ',';
        }
        result += field;
    }
    return result;
}

inline finroute::Rail rail(const std::string& id, const std::string& currency, std::int64_t feeMinor,
                           int settlementMinutes) {
    return finroute::Rail{id, "Rail " + id, currency, feeMinor, 0, feeMinor, feeMinor, 1,
                          1'000'000'000LL, 0, settlementMinutes, true};
}

inline finroute::Rail rail(const std::string& id, const std::string& currency, std::int64_t fixedFee, int bps,
                           std::int64_t minFee, std::int64_t maxFee, std::int64_t minAmount,
                           std::int64_t maxAmount, std::int64_t capacity, int settlementMinutes, bool active) {
    return finroute::Rail{id, "Rail " + id, currency, fixedFee, bps, minFee, maxFee, minAmount, maxAmount,
                          capacity, settlementMinutes, active};
}

inline finroute::Instruction instruction(int line, const std::string& id, const std::string& clientId,
                                         const std::string& currency, std::int64_t amountMinor, int priority) {
    return finroute::Instruction{line, id, clientId, currency, amountMinor, priority};
}

inline finroute::InstructionBatch batch(std::vector<finroute::Instruction> valid) {
    finroute::InstructionBatch result;
    result.valid = std::move(valid);
    return result;
}

}  // namespace finroute_test
