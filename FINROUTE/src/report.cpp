#include "finroute/report.hpp"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <system_error>

#include <nlohmann/json.hpp>

#include "finroute/error.hpp"

namespace finroute {

std::string format_text_report(const RoutingReport& report) {
    std::ostringstream out;
    out << std::left;
    out << "FINROUTE routing report\n";
    out << "=======================\n";

    out << "Routed payments (" << report.routes.size() << "):\n";
    if (report.routes.empty()) {
        out << "  (none)\n";
    } else {
        out << std::setw(3) << "#" << ' ' << std::setw(4) << "Line" << ' ' << std::setw(17) << "Instruction"
            << ' ' << std::setw(12) << "Client" << ' ' << std::setw(8) << "Currency" << ' ' << std::setw(11)
            << "Amount" << ' ' << std::setw(12) << "Rail" << ' ' << std::setw(9) << "Fee" << ' '
            << "Settlement\n";
        int index = 1;
        for (const RouteDecision& route : report.routes) {
            out << std::setw(3) << index << ' ' << std::setw(4) << route.instruction.line << ' ' << std::setw(17)
                << route.instruction.instructionId << ' ' << std::setw(12) << route.instruction.clientId << ' '
                << std::setw(8) << route.instruction.currency << ' ' << std::setw(11)
                << format_money(route.instruction.amountMinor) << ' ' << std::setw(12) << route.rail.id << ' '
                << std::setw(9) << format_money(route.feeMinor) << ' ' << route.rail.settlementMinutes << " min\n";
            ++index;
        }
    }

    out << "Rejected instructions (" << report.rejects.size() << "):\n";
    if (report.rejects.empty()) {
        out << "  (none)\n";
    } else {
        out << std::setw(4) << "Line" << ' ' << std::setw(17) << "Instruction" << ' ' << "Reason\n";
        for (const RejectedInstruction& reject : report.rejects) {
            out << std::setw(4) << reject.line << ' ' << std::setw(17) << reject.instructionId << ' '
                << to_string(reject.reason) << '\n';
        }
    }

    out << "Rail usage (" << report.railUsage.size() << "):\n";
    if (report.railUsage.empty()) {
        out << "  (none)\n";
    } else {
        out << std::setw(12) << "Rail" << ' ' << std::setw(8) << "Currency" << ' ' << std::setw(6) << "Routed"
            << ' ' << std::setw(11) << "Amount" << ' ' << std::setw(10) << "Fees" << ' '
            << "Remaining capacity\n";
        for (const RailUsage& usage : report.railUsage) {
            const std::string remaining = usage.remainingCapacityMinor.has_value()
                                                  ? format_money(*usage.remainingCapacityMinor)
                                                  : "unlimited";
            out << std::setw(12) << usage.railId << ' ' << std::setw(8) << usage.currency << ' ' << std::setw(6)
                << usage.routedCount << ' ' << std::setw(11) << format_money(usage.amountMinor) << ' '
                << std::setw(10) << format_money(usage.feeMinor) << ' ' << remaining << '\n';
        }
    }

    out << "Totals by currency:\n";
    if (report.summary.totalsByCurrency.empty()) {
        out << "  (none)\n";
    } else {
        for (const CurrencyTotal& total : report.summary.totalsByCurrency) {
            out << std::setw(3) << total.currency << " routed=" << total.routedCount << " amount="
                << format_money(total.amountMinor) << " fees=" << format_money(total.feeMinor) << '\n';
        }
    }
    out << "Summary: routed=" << report.summary.routedCount << ", rejected=" << report.summary.rejectedCount
        << '\n';
    return out.str();
}

std::string format_json_report(const RoutingReport& report) {
    using ordered_json = nlohmann::ordered_json;
    ordered_json root;
    root["routes"] = ordered_json::array();
    for (const RouteDecision& route : report.routes) {
        ordered_json item;
        item["line"] = route.instruction.line;
        item["instructionId"] = route.instruction.instructionId;
        item["clientId"] = route.instruction.clientId;
        item["currency"] = route.instruction.currency;
        item["amountMinor"] = route.instruction.amountMinor;
        item["priority"] = route.instruction.priority;
        item["railId"] = route.rail.id;
        item["feeMinor"] = route.feeMinor;
        item["settlementMinutes"] = route.rail.settlementMinutes;
        root["routes"].push_back(std::move(item));
    }
    root["rejects"] = ordered_json::array();
    for (const RejectedInstruction& reject : report.rejects) {
        ordered_json item;
        item["line"] = reject.line;
        item["instructionId"] = reject.instructionId;
        item["reason"] = to_string(reject.reason);
        root["rejects"].push_back(std::move(item));
    }
    root["railUsage"] = ordered_json::array();
    for (const RailUsage& usage : report.railUsage) {
        ordered_json item;
        item["railId"] = usage.railId;
        item["currency"] = usage.currency;
        item["routedCount"] = usage.routedCount;
        item["amountMinor"] = usage.amountMinor;
        item["feeMinor"] = usage.feeMinor;
        if (usage.remainingCapacityMinor.has_value()) {
            item["remainingCapacityMinor"] = *usage.remainingCapacityMinor;
        } else {
            item["remainingCapacityMinor"] = nullptr;
        }
        root["railUsage"].push_back(std::move(item));
    }
    ordered_json summary;
    summary["routedCount"] = report.summary.routedCount;
    summary["rejectedCount"] = report.summary.rejectedCount;
    ordered_json totals = ordered_json::object();
    for (const CurrencyTotal& total : report.summary.totalsByCurrency) {
        ordered_json item;
        item["routedCount"] = total.routedCount;
        item["amountMinor"] = total.amountMinor;
        item["feeMinor"] = total.feeMinor;
        totals[total.currency] = std::move(item);
    }
    summary["totalsByCurrency"] = std::move(totals);
    root["summary"] = std::move(summary);
    return root.dump(2) + "\n";
}

void write_report(const std::filesystem::path& output, const std::string& content) {
    std::error_code ec;
    const std::filesystem::path absolute = std::filesystem::absolute(output, ec);
    if (ec) {
        throw FinRouteException("cannot write report: " + output.string() + " (" + ec.message() + ")");
    }
    const std::filesystem::path parent = absolute.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            throw FinRouteException("cannot write report: " + output.string() + " (" + ec.message() + ")");
        }
    }
    std::ofstream stream(absolute, std::ios::binary | std::ios::trunc);
    if (!stream) {
        throw FinRouteException("cannot write report: " + output.string() + " (open failed)");
    }
    stream.write(content.data(), static_cast<std::streamsize>(content.size()));
    stream.flush();
    if (!stream) {
        throw FinRouteException("cannot write report: " + output.string() + " (write failed)");
    }
}

}  // namespace finroute
