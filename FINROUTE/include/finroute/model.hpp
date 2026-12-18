#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace finroute {

/** A fictional payment rail with its tariff schedule and limits. */
struct Rail {
    std::string id;
    std::string name;
    std::string currency;
    std::int64_t fixedFeeMinor = 0;
    int variableBps = 0;
    std::int64_t minFeeMinor = 0;
    std::int64_t maxFeeMinor = 0;
    std::int64_t minAmountMinor = 0;
    std::int64_t maxAmountMinor = 0;
    std::int64_t dailyCapacityMinor = 0;  // 0 means unlimited
    int settlementMinutes = 0;
    bool active = false;
};

/** Validated rail configuration in file order. */
struct RailCatalog {
    std::vector<Rail> rails;
};

/** A validated payment instruction. Line counts the header as line 1. */
struct Instruction {
    int line = 0;
    std::string instructionId;
    std::string clientId;
    std::string currency;
    std::int64_t amountMinor = 0;
    int priority = 0;
};

/** Stable reason codes for rejected instructions. */
enum class RejectReason {
    INVALID_COLUMNS,
    INVALID_INSTRUCTION_ID,
    INVALID_CLIENT_ID,
    INVALID_CURRENCY,
    INVALID_AMOUNT,
    INVALID_PRIORITY,
    DUPLICATE_INSTRUCTION_ID,
    NO_ELIGIBLE_RAIL
};

std::string to_string(RejectReason reason);

/** An instruction row that could not be routed, with its stable reason. */
struct RejectedInstruction {
    int line = 0;
    std::string instructionId;
    RejectReason reason = RejectReason::INVALID_COLUMNS;
};

/** Result of parsing an instructions CSV file: valid rows and row-level rejects. */
struct InstructionBatch {
    std::vector<Instruction> valid;
    std::vector<RejectedInstruction> rejected;
};

/** Routing decision for one instruction: selected rail and fee in minor units. */
struct RouteDecision {
    Instruction instruction;
    Rail rail;
    std::int64_t feeMinor = 0;
};

/** Accumulated usage of a rail that routed at least one instruction. */
struct RailUsage {
    std::string railId;
    std::string railName;
    std::string currency;
    int routedCount = 0;
    std::int64_t amountMinor = 0;
    std::int64_t feeMinor = 0;
    std::optional<std::int64_t> remainingCapacityMinor;  // nullopt means unlimited
};

/** Routed count, amount and fees for one currency. */
struct CurrencyTotal {
    std::string currency;
    int routedCount = 0;
    std::int64_t amountMinor = 0;
    std::int64_t feeMinor = 0;
};

/** Totals of a routing run. Per-currency totals are sorted by currency code. */
struct RoutingSummary {
    int routedCount = 0;
    int rejectedCount = 0;
    std::vector<CurrencyTotal> totalsByCurrency;
};

/**
 * Complete routing report. Routes keep processing order, rejects are sorted by
 * CSV line and rail usage is sorted by rail id.
 */
struct RoutingReport {
    std::vector<RouteDecision> routes;
    std::vector<RejectedInstruction> rejects;
    std::vector<RailUsage> railUsage;
    RoutingSummary summary;
};

/** Formats integer minor units as decimal text with two fractional digits. */
std::string format_money(std::int64_t minorUnits);

}  // namespace finroute
