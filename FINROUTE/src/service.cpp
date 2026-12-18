#include "finroute/service.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace finroute {

namespace {

constexpr std::int64_t kBpsDenominator = 10'000;
constexpr std::int64_t kRoundingHalf = kBpsDenominator / 2;

struct RailAccumulator {
    int count = 0;
    std::int64_t amountMinor = 0;
    std::int64_t feeMinor = 0;
};

bool is_eligible(const Rail& rail, const Instruction& instruction,
                 const std::unordered_map<std::string, std::int64_t>& remainingCapacity) {
    if (!rail.active || rail.currency != instruction.currency) {
        return false;
    }
    if (instruction.amountMinor < rail.minAmountMinor || instruction.amountMinor > rail.maxAmountMinor) {
        return false;
    }
    if (rail.dailyCapacityMinor <= 0) {
        return true;
    }
    const auto it = remainingCapacity.find(rail.id);
    return it != remainingCapacity.end() && it->second >= instruction.amountMinor;
}

bool is_better(const Rail& candidate, std::int64_t candidateFee, const Rail& current,
               std::int64_t currentFee) {
    if (candidateFee != currentFee) {
        return candidateFee < currentFee;
    }
    if (candidate.settlementMinutes != current.settlementMinutes) {
        return candidate.settlementMinutes < current.settlementMinutes;
    }
    return candidate.id < current.id;
}

}  // namespace

std::int64_t FeeCalculator::calculate(const Rail& rail, std::int64_t amountMinor) {
    if (amountMinor <= 0) {
        throw std::invalid_argument("amountMinor must be positive");
    }
    std::int64_t variable = 0;
    if (rail.variableBps != 0) {
        const std::int64_t bps = rail.variableBps;
        if (bps < 0 || amountMinor > (std::numeric_limits<std::int64_t>::max() - kRoundingHalf) / bps) {
            throw std::overflow_error("long overflow in variable fee");
        }
        variable = (amountMinor * bps + kRoundingHalf) / kBpsDenominator;
    }
    if (rail.fixedFeeMinor > std::numeric_limits<std::int64_t>::max() - variable) {
        throw std::overflow_error("long overflow in fee total");
    }
    const std::int64_t raw = rail.fixedFeeMinor + variable;
    const std::int64_t clampedLow = std::max(raw, rail.minFeeMinor);
    return std::min(clampedLow, rail.maxFeeMinor);
}

RoutingReport RoutingEngine::route(const RailCatalog& catalog, const InstructionBatch& batch) const {
    std::unordered_map<std::string, std::int64_t> remainingCapacity;
    std::unordered_map<std::string, Rail> railsById;
    for (const Rail& rail : catalog.rails) {
        railsById.emplace(rail.id, rail);
        if (rail.dailyCapacityMinor > 0) {
            remainingCapacity.emplace(rail.id, rail.dailyCapacityMinor);
        }
    }

    std::vector<Instruction> ordered = batch.valid;
    std::stable_sort(ordered.begin(), ordered.end(), [](const Instruction& left, const Instruction& right) {
        if (left.priority != right.priority) {
            return left.priority < right.priority;
        }
        return left.instructionId < right.instructionId;
    });

    std::vector<RouteDecision> routes;
    std::vector<RejectedInstruction> rejects = batch.rejected;
    std::map<std::string, RailAccumulator> usage;  // sorted by rail id

    for (const Instruction& instruction : ordered) {
        const Rail* selected = nullptr;
        std::int64_t selectedFee = 0;
        for (const Rail& rail : catalog.rails) {
            if (!is_eligible(rail, instruction, remainingCapacity)) {
                continue;
            }
            const std::int64_t fee = FeeCalculator::calculate(rail, instruction.amountMinor);
            if (selected == nullptr || is_better(rail, fee, *selected, selectedFee)) {
                selected = &rail;
                selectedFee = fee;
            }
        }
        if (selected == nullptr) {
            rejects.push_back(
                    RejectedInstruction{instruction.line, instruction.instructionId, RejectReason::NO_ELIGIBLE_RAIL});
            continue;
        }
        routes.push_back(RouteDecision{instruction, *selected, selectedFee});
        if (remainingCapacity.find(selected->id) != remainingCapacity.end()) {
            remainingCapacity[selected->id] -= instruction.amountMinor;
        }
        RailAccumulator& accumulator = usage[selected->id];
        accumulator.count += 1;
        accumulator.amountMinor += instruction.amountMinor;
        accumulator.feeMinor += selectedFee;
    }

    std::stable_sort(rejects.begin(), rejects.end(), [](const RejectedInstruction& left,
                                                        const RejectedInstruction& right) {
        return left.line < right.line;
    });

    RoutingReport report;
    report.routes = std::move(routes);
    report.rejects = std::move(rejects);
    for (const auto& [railId, accumulator] : usage) {
        const Rail& rail = railsById.at(railId);
        RailUsage railUsage;
        railUsage.railId = railId;
        railUsage.railName = rail.name;
        railUsage.currency = rail.currency;
        railUsage.routedCount = accumulator.count;
        railUsage.amountMinor = accumulator.amountMinor;
        railUsage.feeMinor = accumulator.feeMinor;
        if (rail.dailyCapacityMinor > 0) {
            railUsage.remainingCapacityMinor = remainingCapacity.at(railId);
        }
        report.railUsage.push_back(std::move(railUsage));
    }

    struct CurrencyAccumulator {
        int count = 0;
        std::int64_t amountMinor = 0;
        std::int64_t feeMinor = 0;
    };
    std::map<std::string, CurrencyAccumulator> totals;  // sorted by currency code
    for (const RouteDecision& decision : report.routes) {
        CurrencyAccumulator& total = totals[decision.instruction.currency];
        total.count += 1;
        total.amountMinor += decision.instruction.amountMinor;
        total.feeMinor += decision.feeMinor;
    }
    for (const auto& [currency, total] : totals) {
        report.summary.totalsByCurrency.push_back(
                CurrencyTotal{currency, total.count, total.amountMinor, total.feeMinor});
    }
    report.summary.routedCount = static_cast<int>(report.routes.size());
    report.summary.rejectedCount = static_cast<int>(report.rejects.size());
    return report;
}

}  // namespace finroute
