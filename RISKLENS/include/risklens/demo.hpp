#pragma once

#include <ostream>

#include "risklens/config.hpp"
#include "risklens/repository.hpp"
#include "risklens/service.hpp"

namespace risklens {

/** Deterministic scripted walkthrough used by {@code risklens demo}. */
class DemoRunner {
public:
    DemoRunner(EvaluationService& service, const EvaluationStore& store, const RiskConfig& config);

    /** Runs the ten scripted steps plus health summary and writes the transcript to out. */
    void run(std::ostream& out) const;

private:
    EvaluationService& service_;
    const EvaluationStore& store_;
    const RiskConfig& config_;
};

}  // namespace risklens
