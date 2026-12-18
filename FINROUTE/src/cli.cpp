#include "finroute/cli.hpp"

#include <filesystem>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "finroute/csv.hpp"
#include "finroute/error.hpp"
#include "finroute/report.hpp"
#include "finroute/service.hpp"

namespace finroute {

namespace {

constexpr const char* kVersion = "1.0.0";

const char* kUsage =
        "Usage: finroute [-hV] [--fail-on=rejects|never] [--format=text|json]\n"
        "                --instructions=CSV [--output=FILE] --rails=CSV\n"
        "Routes fictional payment instructions to the cheapest eligible rail.\n"
        "      --fail-on=rejects|never   Exit-code policy: rejects (default, exit 4 on rejects) or never.\n"
        "      --format=text|json        Report format: text or json (default: text).\n"
        "  -h, --help                    Show this help message and exit.\n"
        "      --instructions=CSV        Payment instructions CSV file.\n"
        "      --output=FILE             Write the report to FILE (UTF-8, LF) instead of standard output.\n"
        "      --rails=CSV               Rail tariff CSV file.\n"
        "  -V, --version                 Print version information and exit.\n";

enum class OutputFormat { TEXT, JSON };
enum class FailOn { REJECTS, NEVER };

struct Options {
    std::optional<std::filesystem::path> rails;
    std::optional<std::filesystem::path> instructions;
    std::optional<std::filesystem::path> output;
    OutputFormat format = OutputFormat::TEXT;
    FailOn failOn = FailOn::REJECTS;
};

struct UsageError : std::runtime_error {
    explicit UsageError(const std::string& message) : std::runtime_error(message) {}
};

bool starts_with(const std::string& value, const std::string& prefix) {
    return value.size() >= prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

/** Splits "--name=value" or consumes the next argument for "--name value". */
std::string option_value(const std::vector<std::string>& args, std::size_t& index, const std::string& arg,
                         const std::string& name) {
    const std::string prefix = name + "=";
    if (starts_with(arg, prefix)) {
        return arg.substr(prefix.size());
    }
    if (index + 1 >= args.size() || starts_with(args[index + 1], "--")) {
        throw UsageError("Missing value for option '" + name + "'.");
    }
    ++index;
    return args[index];
}

Options parse_options(const std::vector<std::string>& args) {
    Options options;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (arg == "--rails" || starts_with(arg, "--rails=")) {
            options.rails = std::filesystem::path(option_value(args, i, arg, "--rails"));
        } else if (arg == "--instructions" || starts_with(arg, "--instructions=")) {
            options.instructions = std::filesystem::path(option_value(args, i, arg, "--instructions"));
        } else if (arg == "--output" || starts_with(arg, "--output=")) {
            options.output = std::filesystem::path(option_value(args, i, arg, "--output"));
        } else if (arg == "--format" || starts_with(arg, "--format=")) {
            const std::string value = option_value(args, i, arg, "--format");
            if (value == "text") {
                options.format = OutputFormat::TEXT;
            } else if (value == "json") {
                options.format = OutputFormat::JSON;
            } else {
                throw UsageError("Invalid value for option '--format': must be text or json.");
            }
        } else if (arg == "--fail-on" || starts_with(arg, "--fail-on=")) {
            const std::string value = option_value(args, i, arg, "--fail-on");
            if (value == "rejects") {
                options.failOn = FailOn::REJECTS;
            } else if (value == "never") {
                options.failOn = FailOn::NEVER;
            } else {
                throw UsageError("Invalid value for option '--fail-on': must be rejects or never.");
            }
        } else if (!arg.empty() && arg[0] == '-') {
            throw UsageError("Unknown option: '" + arg + "'.");
        } else {
            throw UsageError("Unmatched argument: '" + arg + "'.");
        }
    }
    std::string missing;
    if (!options.rails.has_value()) {
        missing += " '--rails=CSV'";
    }
    if (!options.instructions.has_value()) {
        missing += " '--instructions=CSV'";
    }
    if (!missing.empty()) {
        throw UsageError("Missing required option(s):" + missing + ".");
    }
    return options;
}

}  // namespace

int execute(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
    // picocli-style help/version flags win over every other parse error.
    for (const std::string& arg : args) {
        if (arg == "--help" || arg == "-h") {
            out << kUsage;
            return kExitOk;
        }
    }
    for (const std::string& arg : args) {
        if (arg == "--version" || arg == "-V") {
            out << "finroute " << kVersion << '\n';
            return kExitOk;
        }
    }

    Options options;
    try {
        options = parse_options(args);
    } catch (const UsageError& ex) {
        err << "error: " << ex.what() << "\n\n" << kUsage;
        return kExitUsage;
    }

    try {
        const RailCatalog catalog = load_rails(options.rails);
        const InstructionBatch batch = load_instructions(options.instructions);
        const RoutingReport report = RoutingEngine{}.route(catalog, batch);
        const std::string rendered = options.format == OutputFormat::JSON ? format_json_report(report)
                                                                          : format_text_report(report);
        if (options.output.has_value()) {
            write_report(*options.output, rendered);
        } else {
            out << rendered;
            out.flush();
        }
        if (options.failOn == FailOn::REJECTS && report.summary.rejectedCount > 0) {
            return kExitRejects;
        }
        return kExitOk;
    } catch (const std::exception& ex) {
        err << "error: " << ex.what() << '\n';
        return kExitFatal;
    }
}

}  // namespace finroute
