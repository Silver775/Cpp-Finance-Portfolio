#include "risklens/rules.hpp"

#include <algorithm>
#include <string>

namespace risklens {

RiskRuleEngine::RiskRuleEngine(RuleSettings settings) : settings_(std::move(settings)) {}

RuleEvaluation RiskRuleEngine::evaluate(const EvaluationRequest& request, const CustomerHistory& history) const {
    RuleEvaluation evaluation;
    const RuleSettings& rules = settings_;
    const std::int64_t amount = request.amountMinor;

    if (amount >= rules.highAmountThresholdMinor) {
        evaluation.hits.push_back(RuleHit{kHighAmount, rules.highAmountPoints,
                                          "Amount " + std::to_string(amount)
                                                  + " is at or above the high-amount threshold "
                                                  + std::to_string(rules.highAmountThresholdMinor) + "."});
    }
    if (request.cardCountry != request.ipCountry) {
        evaluation.hits.push_back(RuleHit{kCrossBorder, rules.crossBorderPoints,
                                          "Card country " + request.cardCountry + " differs from IP country "
                                                  + request.ipCountry + "."});
    }
    if (history.totalPriorEvaluations == 0 && amount >= rules.newCustomerAmountThresholdMinor) {
        evaluation.hits.push_back(RuleHit{kNewCustomerHighAmount, rules.newCustomerPoints,
                                          "No prior evaluations for customer and amount " + std::to_string(amount)
                                                  + " is at or above "
                                                  + std::to_string(rules.newCustomerAmountThresholdMinor) + "."});
    }
    if (history.velocityWindowEvaluations >= rules.velocityPriorCountThreshold) {
        evaluation.hits.push_back(RuleHit{kVelocity24h, rules.velocityPoints,
                                          "Customer has " + std::to_string(history.velocityWindowEvaluations)
                                                  + " prior evaluations within "
                                                  + format_duration_iso(rules.velocityWindowSeconds)
                                                  + " (threshold "
                                                  + std::to_string(rules.velocityPriorCountThreshold) + ")."});
    }
    if (history.priorDeclineWindowDeclines >= rules.priorDeclineCountThreshold) {
        evaluation.hits.push_back(RuleHit{kPriorDecline24h, rules.priorDeclinePoints,
                                          "Customer has " + std::to_string(history.priorDeclineWindowDeclines)
                                                  + " prior DECLINE evaluations within "
                                                  + format_duration_iso(rules.priorDeclineWindowSeconds)
                                                  + " (threshold "
                                                  + std::to_string(rules.priorDeclineCountThreshold) + ")."});
    }

    int rawScore = 0;
    for (const RuleHit& hit : evaluation.hits) {
        rawScore += hit.points;
    }
    evaluation.rawScore = rawScore;
    evaluation.score = std::min(100, rawScore);
    if (evaluation.score >= rules.declineThreshold) {
        evaluation.decision = Decision::DECLINE;
    } else if (evaluation.score >= rules.reviewThreshold) {
        evaluation.decision = Decision::REVIEW;
    } else {
        evaluation.decision = Decision::ALLOW;
    }
    return evaluation;
}

}  // namespace risklens
