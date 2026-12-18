#include <doctest.h>

#include <string>
#include <vector>

#include "risklens/config.hpp"

using risklens::CliOptions;
using risklens::ConfigError;
using risklens::RiskConfig;
using risklens::RuleSettings;

namespace {

template <typename Mutation>
std::string config_error(Mutation mutation) {
    RiskConfig config;
    mutation(config);
    try {
        risklens::validate_config(config);
    } catch (const ConfigError& ex) {
        return ex.what();
    }
    return {};
}

template <typename Mutation>
std::string cli_error(Mutation mutation) {
    std::vector<std::string> args;
    mutation(args);
    try {
        risklens::parse_cli(args);
    } catch (const ConfigError& ex) {
        return ex.what();
    }
    return {};
}

bool contains(const std::string& text, const std::string& needle) {
    return text.find(needle) != std::string::npos;
}

}  // namespace

TEST_CASE("default configuration is valid and has rules version 1") {
    const RiskConfig config;
    CHECK_EQ(config.rulesVersion, "1");
    CHECK_NOTHROW(risklens::validate_config(config));
}

TEST_CASE("configuration rejects blank, whitespace-only and too long rules versions") {
    CHECK(contains(config_error([](RiskConfig& c) { c.rulesVersion = ""; }), "rulesVersion must be 1-20"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rulesVersion = " \t"; }), "rulesVersion must be 1-20"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rulesVersion = std::string(21, 'v'); }),
                   "rulesVersion must be 1-20"));
    CHECK(config_error([](RiskConfig& c) { c.rulesVersion = std::string(20, 'v'); }).empty());
}

TEST_CASE("configuration rejects out-of-range thresholds and points and reports every error") {
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.highAmountThresholdMinor = 0; }),
                   "highAmountThresholdMinor must be greater than or equal to 1"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.highAmountPoints = -1; }),
                   "highAmountPoints must be between 0 and 100"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.highAmountPoints = 101; }),
                   "highAmountPoints must be between 0 and 100"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.crossBorderPoints = -1; }),
                   "crossBorderPoints must be between 0 and 100"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.crossBorderPoints = 101; }),
                   "crossBorderPoints must be between 0 and 100"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.newCustomerAmountThresholdMinor = 0; }),
                   "newCustomerAmountThresholdMinor must be greater than or equal to 1"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.newCustomerPoints = -1; }),
                   "newCustomerPoints must be between 0 and 100"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.newCustomerPoints = 101; }),
                   "newCustomerPoints must be between 0 and 100"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.velocityPriorCountThreshold = 0; }),
                   "velocityPriorCountThreshold must be greater than or equal to 1"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.velocityPoints = -1; }),
                   "velocityPoints must be between 0 and 100"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.velocityPoints = 101; }),
                   "velocityPoints must be between 0 and 100"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.priorDeclineCountThreshold = 0; }),
                   "priorDeclineCountThreshold must be greater than or equal to 1"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.priorDeclinePoints = -1; }),
                   "priorDeclinePoints must be between 0 and 100"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.priorDeclinePoints = 101; }),
                   "priorDeclinePoints must be between 0 and 100"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.reviewThreshold = 0; }),
                   "reviewThreshold must be between 1 and 100"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.reviewThreshold = 101; }),
                   "reviewThreshold must be between 1 and 100"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.declineThreshold = 0; }),
                   "declineThreshold must be between 1 and 100"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.declineThreshold = 101; }),
                   "declineThreshold must be between 1 and 100"));

    const std::string many = config_error([](RiskConfig& c) {
        c.rules.highAmountThresholdMinor = 0;
        c.rules.highAmountPoints = 500;
    });
    CHECK(contains(many, "highAmountThresholdMinor"));
    CHECK(contains(many, "; "));
    CHECK(contains(many, "highAmountPoints"));
}

TEST_CASE("configuration rejects unordered thresholds") {
    const std::string error = config_error([](RiskConfig& c) {
        c.rules.reviewThreshold = 80;
        c.rules.declineThreshold = 70;
    });
    CHECK_EQ(error, "reviewThreshold must be less than or equal to declineThreshold");
    CHECK(config_error([](RiskConfig& c) {
        c.rules.reviewThreshold = 70;
        c.rules.declineThreshold = 70;
    }).empty());
}

TEST_CASE("configuration rejects non-positive windows") {
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.velocityWindowSeconds = 0; }),
                   "velocityWindowSeconds and priorDeclineWindowSeconds must be positive durations"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.velocityWindowSeconds = -1; }),
                   "velocityWindowSeconds and priorDeclineWindowSeconds must be positive durations"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.priorDeclineWindowSeconds = 0; }),
                   "velocityWindowSeconds and priorDeclineWindowSeconds must be positive durations"));
    CHECK(contains(config_error([](RiskConfig& c) { c.rules.priorDeclineWindowSeconds = -300; }),
                   "velocityWindowSeconds and priorDeclineWindowSeconds must be positive durations"));
    CHECK(config_error([](RiskConfig& c) { c.rules.velocityWindowSeconds = 60; }).empty());
}

TEST_CASE("duration formatting matches ISO-8601 style used in rule descriptions") {
    CHECK_EQ(risklens::format_duration_iso(86'400), "PT24H");
    CHECK_EQ(risklens::format_duration_iso(1'800), "PT30M");
    CHECK_EQ(risklens::format_duration_iso(21'600), "PT6H");
    CHECK_EQ(risklens::format_duration_iso(90), "PT1M30S");
    CHECK_EQ(risklens::format_duration_iso(3'661), "PT1H1M1S");
    CHECK_EQ(risklens::format_duration_iso(0), "PT0S");
    CHECK_EQ(risklens::format_duration_iso(-60), "-PT1M");
    CHECK_EQ(risklens::format_duration_iso(-86'400), "-PT24H");
}

TEST_CASE("CLI defaults to serve mode with documented host, port and store") {
    const CliOptions options = risklens::parse_cli({});
    CHECK(options.mode == CliOptions::Mode::Serve);
    CHECK_EQ(options.host, "127.0.0.1");
    CHECK_EQ(options.port, 8080);
    CHECK_EQ(options.storePath, "output/risklens-store.json");
    CHECK_EQ(options.config.rulesVersion, "1");
    CHECK_EQ(options.config.rules.highAmountThresholdMinor, 100'000);
}

TEST_CASE("CLI parses serve and demo modes, inline and separate option values") {
    const CliOptions serve = risklens::parse_cli({"serve", "--host=0.0.0.0", "--port", "9000",
                                                  "--store=var/store.json", "--rules-version=v2",
                                                  "--high-amount-threshold-minor=200000",
                                                  "--high-amount-points", "40",
                                                  "--cross-border-points=10",
                                                  "--new-customer-amount-threshold-minor=80000",
                                                  "--new-customer-points=5",
                                                  "--velocity-window-seconds=1800",
                                                  "--velocity-prior-count-threshold=2",
                                                  "--velocity-points=15",
                                                  "--prior-decline-window-seconds=21600",
                                                  "--prior-decline-count-threshold=2",
                                                  "--prior-decline-points=50",
                                                  "--review-threshold=25",
                                                  "--decline-threshold=90"});
    CHECK(serve.mode == CliOptions::Mode::Serve);
    CHECK_EQ(serve.host, "0.0.0.0");
    CHECK_EQ(serve.port, 9000);
    CHECK_EQ(serve.storePath, "var/store.json");
    CHECK_EQ(serve.config.rulesVersion, "v2");
    CHECK_EQ(serve.config.rules.highAmountThresholdMinor, 200'000);
    CHECK_EQ(serve.config.rules.highAmountPoints, 40);
    CHECK_EQ(serve.config.rules.crossBorderPoints, 10);
    CHECK_EQ(serve.config.rules.newCustomerAmountThresholdMinor, 80'000);
    CHECK_EQ(serve.config.rules.newCustomerPoints, 5);
    CHECK_EQ(serve.config.rules.velocityWindowSeconds, 1'800);
    CHECK_EQ(serve.config.rules.velocityPriorCountThreshold, 2);
    CHECK_EQ(serve.config.rules.velocityPoints, 15);
    CHECK_EQ(serve.config.rules.priorDeclineWindowSeconds, 21'600);
    CHECK_EQ(serve.config.rules.priorDeclineCountThreshold, 2);
    CHECK_EQ(serve.config.rules.priorDeclinePoints, 50);
    CHECK_EQ(serve.config.rules.reviewThreshold, 25);
    CHECK_EQ(serve.config.rules.declineThreshold, 90);

    const CliOptions demo = risklens::parse_cli({"demo", "--review-threshold", "10", "--decline-threshold", "20"});
    CHECK(demo.mode == CliOptions::Mode::Demo);
    CHECK_EQ(demo.config.rules.reviewThreshold, 10);
    CHECK_EQ(demo.config.rules.declineThreshold, 20);

    const CliOptions portZero = risklens::parse_cli({"--port=0", "--high-amount-threshold-minor=+5"});
    CHECK_EQ(portZero.port, 0);
    CHECK_EQ(portZero.config.rules.highAmountThresholdMinor, 5);
}

TEST_CASE("CLI reports usage and configuration errors") {
    CHECK_EQ(cli_error([](std::vector<std::string>& a) { a = {"--risklens.rules.decline-threshold=10"}; }),
             "Unknown option: '--risklens.rules.decline-threshold'.");
    CHECK_EQ(cli_error([](std::vector<std::string>& a) { a = {"bogus"}; }),
             "Unknown mode or argument: 'bogus'.");
    CHECK_EQ(cli_error([](std::vector<std::string>& a) { a = {"demo", "serve"}; }),
             "Unexpected argument: 'serve'.");
    CHECK_EQ(cli_error([](std::vector<std::string>& a) { a = {"--port"}; }),
             "Missing value for option '--port'.");
    CHECK_EQ(cli_error([](std::vector<std::string>& a) { a = {"--port=abc"}; }),
             "invalid integer for --port: abc");
    CHECK_EQ(cli_error([](std::vector<std::string>& a) { a = {"--port=-1"}; }),
             "port must be between 0 and 65535");
    CHECK_EQ(cli_error([](std::vector<std::string>& a) { a = {"--port=65536"}; }),
             "port must be between 0 and 65535");
    CHECK_EQ(cli_error([](std::vector<std::string>& a) { a = {"--port=+"}; }),
             "invalid integer for --port: +");
    CHECK_EQ(cli_error([](std::vector<std::string>& a) { a = {"--high-amount-points=1.5"}; }),
             "invalid integer for --high-amount-points: 1.5");
    CHECK_EQ(cli_error([](std::vector<std::string>& a) { a = {"--high-amount-points=99999999999999"}; }),
             "invalid integer for --high-amount-points: 99999999999999");
    CHECK_EQ(cli_error([](std::vector<std::string>& a) { a = {"--high-amount-points=--5"}; }),
             "invalid integer for --high-amount-points: --5");
    CHECK_EQ(cli_error([](std::vector<std::string>& a) { a = {"--review-threshold=80", "--decline-threshold=70"}; }),
             "reviewThreshold must be less than or equal to declineThreshold");
    CHECK_EQ(cli_error([](std::vector<std::string>& a) { a = {"demo", "--port=8080"}; }),
             "option --port is only valid in serve mode");
    CHECK_EQ(cli_error([](std::vector<std::string>& a) { a = {"demo", "--host=localhost"}; }),
             "option --host is only valid in serve mode");
    CHECK_EQ(cli_error([](std::vector<std::string>& a) { a = {"demo", "--store=x.json"}; }),
             "option --store is only valid in serve mode");
    CHECK(contains(risklens::usage_text(), "Usage: risklens [serve] [OPTIONS]"));
    CHECK(contains(risklens::usage_text(), "--store=FILE"));
}
