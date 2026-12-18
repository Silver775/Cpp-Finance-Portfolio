#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace risklens {

inline constexpr const char* kVersion = "1.0.0";

/** Tunable rule thresholds, points and windows. Windows are expressed in seconds. */
struct RuleSettings {
    std::int64_t highAmountThresholdMinor = 100'000;
    int highAmountPoints = 30;
    int crossBorderPoints = 20;
    std::int64_t newCustomerAmountThresholdMinor = 50'000;
    int newCustomerPoints = 25;
    std::int64_t velocityWindowSeconds = 86'400;
    int velocityPriorCountThreshold = 3;
    int velocityPoints = 20;
    std::int64_t priorDeclineWindowSeconds = 86'400;
    int priorDeclineCountThreshold = 1;
    int priorDeclinePoints = 15;
    int reviewThreshold = 30;
    int declineThreshold = 70;
};

/** Externalized rule configuration. */
struct RiskConfig {
    std::string rulesVersion = "1";
    RuleSettings rules;
};

/** Invalid configuration or command-line usage. */
class ConfigError : public std::runtime_error {
public:
    explicit ConfigError(const std::string& message) : std::runtime_error(message) {}
};

/** Validates the rule configuration, joining every problem with "; ". */
void validate_config(const RiskConfig& config);

/** Formats a positive duration in seconds like java.time.Duration (for example PT24H). */
std::string format_duration_iso(std::int64_t seconds);

struct CliOptions {
    enum class Mode { Serve, Demo };
    Mode mode = Mode::Serve;
    std::string host = "127.0.0.1";
    int port = 8080;
    std::string storePath = "output/risklens-store.json";
    RiskConfig config;
};

/** Parses and validates serve/demo options. Throws ConfigError on invalid input. */
CliOptions parse_cli(const std::vector<std::string>& args);

/** Command-line help text. */
std::string usage_text();

}  // namespace risklens
