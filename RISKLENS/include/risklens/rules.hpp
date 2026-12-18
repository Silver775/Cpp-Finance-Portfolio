#pragma once

#include <string>

#include "risklens/config.hpp"
#include "risklens/domain.hpp"

namespace risklens {

/** Pure, ordered rule engine. Every rule is always evaluated (there is no short-circuit). */
class RiskRuleEngine {
public:
    static constexpr const char* kHighAmount = "HIGH_AMOUNT";
    static constexpr const char* kCrossBorder = "CROSS_BORDER";
    static constexpr const char* kNewCustomerHighAmount = "NEW_CUSTOMER_HIGH_AMOUNT";
    static constexpr const char* kVelocity24h = "VELOCITY_24H";
    static constexpr const char* kPriorDecline24h = "PRIOR_DECLINE_24H";

    explicit RiskRuleEngine(RuleSettings settings);

    RuleEvaluation evaluate(const EvaluationRequest& request, const CustomerHistory& history) const;

private:
    RuleSettings settings_;
};

}  // namespace risklens
