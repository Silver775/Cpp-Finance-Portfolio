#include "risklens/config.hpp"

#include <charconv>
#include <cstdint>
#include <limits>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace risklens {

namespace {

bool is_blank(const std::string& value) {
    for (const char ch : value) {
        if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') {
            return false;
        }
    }
    return true;
}

std::string join(const std::vector<std::string>& parts, const std::string& separator) {
    std::string result;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            result += separator;
        }
        result += parts[i];
    }
    return result;
}

bool parse_i64(const std::string& raw, std::int64_t& out) {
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

std::int64_t integer_value(const std::string& name, const std::string& raw) {
    std::int64_t value = 0;
    if (!parse_i64(raw, value)) {
        throw ConfigError("invalid integer for " + name + ": " + raw);
    }
    return value;
}

int int_value(const std::string& name, const std::string& raw) {
    const std::int64_t value = integer_value(name, raw);
    if (value < std::numeric_limits<int>::min() || value > std::numeric_limits<int>::max()) {
        throw ConfigError("invalid integer for " + name + ": " + raw);
    }
    return static_cast<int>(value);
}

std::string take_value(const std::vector<std::string>& args, std::size_t& index, const std::string& name,
                       bool hasInline, const std::string& inlineValue) {
    if (hasInline) {
        return inlineValue;
    }
    if (index + 1 >= args.size()) {
        throw ConfigError("Missing value for option '" + name + "'.");
    }
    ++index;
    return args[index];
}

void check_range(const std::string& name, std::int64_t value, std::int64_t low, std::int64_t high,
                 std::vector<std::string>& errors) {
    if (value < low || value > high) {
        errors.push_back(name + " must be between " + std::to_string(low) + " and " + std::to_string(high));
    }
}

}  // namespace

void validate_config(const RiskConfig& config) {
    std::vector<std::string> errors;
    const RuleSettings& r = config.rules;
    if (is_blank(config.rulesVersion) || config.rulesVersion.size() > 20) {
        errors.push_back("rulesVersion must be 1-20 non-blank characters");
    }
    if (r.highAmountThresholdMinor < 1) {
        errors.push_back("highAmountThresholdMinor must be greater than or equal to 1");
    }
    check_range("highAmountPoints", r.highAmountPoints, 0, 100, errors);
    check_range("crossBorderPoints", r.crossBorderPoints, 0, 100, errors);
    if (r.newCustomerAmountThresholdMinor < 1) {
        errors.push_back("newCustomerAmountThresholdMinor must be greater than or equal to 1");
    }
    check_range("newCustomerPoints", r.newCustomerPoints, 0, 100, errors);
    if (r.velocityWindowSeconds <= 0 || r.priorDeclineWindowSeconds <= 0) {
        errors.push_back("velocityWindowSeconds and priorDeclineWindowSeconds must be positive durations");
    }
    if (r.velocityPriorCountThreshold < 1) {
        errors.push_back("velocityPriorCountThreshold must be greater than or equal to 1");
    }
    check_range("velocityPoints", r.velocityPoints, 0, 100, errors);
    if (r.priorDeclineCountThreshold < 1) {
        errors.push_back("priorDeclineCountThreshold must be greater than or equal to 1");
    }
    check_range("priorDeclinePoints", r.priorDeclinePoints, 0, 100, errors);
    check_range("reviewThreshold", r.reviewThreshold, 1, 100, errors);
    check_range("declineThreshold", r.declineThreshold, 1, 100, errors);
    if (r.reviewThreshold > r.declineThreshold) {
        errors.push_back("reviewThreshold must be less than or equal to declineThreshold");
    }
    if (!errors.empty()) {
        throw ConfigError(join(errors, "; "));
    }
}

std::string format_duration_iso(std::int64_t seconds) {
    if (seconds < 0) {
        return "-" + format_duration_iso(-seconds);
    }
    if (seconds == 0) {
        return "PT0S";
    }
    const std::int64_t hours = seconds / 3600;
    const std::int64_t minutes = (seconds % 3600) / 60;
    const std::int64_t secs = seconds % 60;
    std::string result = "PT";
    if (hours > 0) {
        result += std::to_string(hours) + "H";
    }
    if (minutes > 0) {
        result += std::to_string(minutes) + "M";
    }
    if (secs > 0) {
        result += std::to_string(secs) + "S";
    }
    return result;
}

CliOptions parse_cli(const std::vector<std::string>& args) {
    CliOptions options;
    bool modeSet = false;
    bool serveOnlyUsed = false;
    std::string serveOnlyOption;

    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (arg.empty() || arg[0] != '-') {
            if (modeSet) {
                throw ConfigError("Unexpected argument: '" + arg + "'.");
            }
            if (arg == "demo") {
                options.mode = CliOptions::Mode::Demo;
            } else if (arg == "serve") {
                options.mode = CliOptions::Mode::Serve;
            } else {
                throw ConfigError("Unknown mode or argument: '" + arg + "'.");
            }
            modeSet = true;
            continue;
        }
        const std::size_t equals = arg.find('=');
        const bool hasInline = equals != std::string::npos;
        const std::string name = hasInline ? arg.substr(0, equals) : arg;
        const std::string inlineValue = hasInline ? arg.substr(equals + 1) : std::string();

        auto value = [&]() { return take_value(args, i, name, hasInline, inlineValue); };
        RuleSettings& r = options.config.rules;
        if (name == "--rules-version") {
            options.config.rulesVersion = value();
        } else if (name == "--high-amount-threshold-minor") {
            r.highAmountThresholdMinor = integer_value(name, value());
        } else if (name == "--high-amount-points") {
            r.highAmountPoints = int_value(name, value());
        } else if (name == "--cross-border-points") {
            r.crossBorderPoints = int_value(name, value());
        } else if (name == "--new-customer-amount-threshold-minor") {
            r.newCustomerAmountThresholdMinor = integer_value(name, value());
        } else if (name == "--new-customer-points") {
            r.newCustomerPoints = int_value(name, value());
        } else if (name == "--velocity-window-seconds") {
            r.velocityWindowSeconds = integer_value(name, value());
        } else if (name == "--velocity-prior-count-threshold") {
            r.velocityPriorCountThreshold = int_value(name, value());
        } else if (name == "--velocity-points") {
            r.velocityPoints = int_value(name, value());
        } else if (name == "--prior-decline-window-seconds") {
            r.priorDeclineWindowSeconds = integer_value(name, value());
        } else if (name == "--prior-decline-count-threshold") {
            r.priorDeclineCountThreshold = int_value(name, value());
        } else if (name == "--prior-decline-points") {
            r.priorDeclinePoints = int_value(name, value());
        } else if (name == "--review-threshold") {
            r.reviewThreshold = int_value(name, value());
        } else if (name == "--decline-threshold") {
            r.declineThreshold = int_value(name, value());
        } else if (name == "--host") {
            options.host = value();
            serveOnlyUsed = true;
            serveOnlyOption = name;
        } else if (name == "--port") {
            const std::int64_t port = integer_value(name, value());
            if (port < 0 || port > 65'535) {
                throw ConfigError("port must be between 0 and 65535");
            }
            options.port = static_cast<int>(port);
            serveOnlyUsed = true;
            serveOnlyOption = name;
        } else if (name == "--store") {
            options.storePath = value();
            serveOnlyUsed = true;
            serveOnlyOption = name;
        } else {
            throw ConfigError("Unknown option: '" + name + "'.");
        }
    }
    if (options.mode == CliOptions::Mode::Demo && serveOnlyUsed) {
        throw ConfigError("option " + serveOnlyOption + " is only valid in serve mode");
    }
    validate_config(options.config);
    return options;
}

std::string usage_text() {
    return "Usage: risklens [serve] [OPTIONS]\n"
           "       risklens demo [OPTIONS]\n"
           "Payment risk decision API (serve, default) and deterministic walkthrough (demo).\n"
           "\n"
           "Server options (serve only):\n"
           "  --host=HOST                       Bind address (default: 127.0.0.1).\n"
           "  --port=PORT                       TCP port, 0 picks a free port (default: 8080).\n"
           "  --store=FILE                      JSON snapshot file (default: output/risklens-store.json).\n"
           "\n"
           "Rule options (serve and demo):\n"
           "  --rules-version=VERSION           Rules version reported by /health (default: 1).\n"
           "  --high-amount-threshold-minor=N   Default: 100000.\n"
           "  --high-amount-points=N            Default: 30.\n"
           "  --cross-border-points=N           Default: 20.\n"
           "  --new-customer-amount-threshold-minor=N  Default: 50000.\n"
           "  --new-customer-points=N           Default: 25.\n"
           "  --velocity-window-seconds=N       Default: 86400.\n"
           "  --velocity-prior-count-threshold=N  Default: 3.\n"
           "  --velocity-points=N               Default: 20.\n"
           "  --prior-decline-window-seconds=N  Default: 86400.\n"
           "  --prior-decline-count-threshold=N Default: 1.\n"
           "  --prior-decline-points=N          Default: 15.\n"
           "  --review-threshold=N              Default: 30.\n"
           "  --decline-threshold=N             Default: 70.\n"
           "\n"
           "Other options:\n"
           "  -h, --help                        Show this help message and exit.\n"
           "  -V, --version                     Print version information and exit.\n";
}

}  // namespace risklens
