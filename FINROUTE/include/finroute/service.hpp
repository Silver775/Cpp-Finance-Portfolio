#pragma once

#include <cstdint>

#include "finroute/model.hpp"

namespace finroute {

/** Pure fee calculation using integer minor units only. */
class FeeCalculator {
public:
    /**
     * Returns clamp(fixed + round_half_up(amount * bps / 10000), minFee, maxFee).
     * Throws std::invalid_argument for non-positive amounts and std::overflow_error
     * when the intermediate arithmetic cannot be represented in int64.
     */
    static std::int64_t calculate(const Rail& rail, std::int64_t amountMinor);
};

/** Deterministic routing engine. */
class RoutingEngine {
public:
    RoutingReport route(const RailCatalog& catalog, const InstructionBatch& batch) const;
};

}  // namespace finroute
