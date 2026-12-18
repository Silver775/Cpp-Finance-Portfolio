#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <system_error>

namespace testsupport {

/** Unique temporary directory removed (best effort) when the object goes out of scope. */
class TempDir {
public:
    TempDir() {
        static std::atomic<unsigned long long> counter{0};
        std::random_device device;
        const auto stamp = std::chrono::high_resolution_clock::now().time_since_epoch().count();
        const std::string name = "risklens-test-" + std::to_string(stamp) + "-" + std::to_string(device())
                + "-" + std::to_string(++counter);
        path_ = std::filesystem::temp_directory_path() / name;
        std::error_code ec;
        std::filesystem::create_directories(path_, ec);
    }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const std::filesystem::path& path() const noexcept {
        return path_;
    }

    std::filesystem::path file(const std::string& name) const {
        return path_ / name;
    }

    static void write_file(const std::filesystem::path& target, const std::string& content) {
        std::filesystem::create_directories(target.parent_path());
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
    }

    static std::string read_file(const std::filesystem::path& source) {
        std::ifstream in(source, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }

private:
    std::filesystem::path path_;
};

inline std::int64_t epoch_millis(int year, int month, int day, int hour, int minute, int second) {
    using namespace std::chrono;
    const sys_days date = year_month_day{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(month)},
                                         std::chrono::day{static_cast<unsigned>(day)}};
    const sys_seconds instant = date + hours{hour} + minutes{minute} + seconds{second};
    return duration_cast<milliseconds>(instant.time_since_epoch()).count();
}

inline std::int64_t base_millis() {
    return epoch_millis(2026, 1, 15, 10, 0, 0);
}

}  // namespace testsupport
