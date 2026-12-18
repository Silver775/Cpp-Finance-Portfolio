#include "risklens/demo.hpp"

#include <iomanip>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>

#include "risklens/errors.hpp"

namespace risklens {

namespace {

EvaluationRequest payment(const std::string& customerId, const std::string& merchantId, std::int64_t amountMinor,
                          const std::string& currency, const std::string& cardCountry,
                          const std::string& ipCountry) {
    return EvaluationRequest{customerId, merchantId, amountMinor, currency, cardCountry, ipCountry};
}

void print_step(std::ostream& out, int step, const std::string& label, const EvaluationResult& result) {
    std::string hits = "none";
    if (!result.record.ruleHits.empty()) {
        hits.clear();
        for (std::size_t i = 0; i < result.record.ruleHits.size(); ++i) {
            if (i > 0) {
                hits += '+';
            }
            hits += result.record.ruleHits[i].code;
        }
    }
    const int status = result.replayed ? 200 : 201;
    std::ostringstream line;
    line << "[" << std::setw(2) << std::setfill('0') << step << std::setfill(' ') << "] " << std::left
         << std::setw(44) << label << " -> " << std::right << status << " " << std::left << std::setw(7)
         << to_string(result.record.decision) << " score=" << std::setw(3) << result.record.score
         << std::right << " hits=" << hits << " id=" << result.record.id
         << (result.replayed ? " replayed=true" : "");
    out << line.str() << '\n';
}

}  // namespace

DemoRunner::DemoRunner(EvaluationService& service, const EvaluationStore& store, const RiskConfig& config)
    : service_(service), store_(store), config_(config) {}

void DemoRunner::run(std::ostream& out) const {
    out << "RISKLENS deterministic demo\n";
    out << "===========================\n";
    out << "Profile: demo (web server disabled, in-memory store, fixed clock 2026-01-15T10:00:00Z, "
           "sequential ids)\n\n";

    int step = 0;
    const auto create = [this](const EvaluationRequest& request, const std::string& key) {
        return service_.create(request, std::optional<std::string>(key));
    };

    print_step(out, ++step, "allow: low-value domestic payment",
               create(payment("CUST-DEMO-ALLOW", "MER-1001", 2500, "EUR", "DE", "DE"), "demo-allow-1"));

    for (int seed = 1; seed <= 3; ++seed) {
        print_step(out, ++step, "velocity seed " + std::to_string(seed),
                   create(payment("CUST-DEMO-VELOCITY", "MER-2001", 1000, "EUR", "DE", "DE"),
                          "demo-velocity-" + std::to_string(seed)));
    }
    print_step(out, ++step, "velocity trigger: 4th payment in 24h window",
               create(payment("CUST-DEMO-VELOCITY", "MER-2001", 100'000, "EUR", "DE", "DE"), "demo-velocity-4"));

    const EvaluationRequest crossRequest = payment("CUST-DEMO-CROSS", "MER-3001", 60'000, "EUR", "DE", "FR");
    print_step(out, ++step, "new customer + high amount + cross-border", create(crossRequest, "demo-cross-1"));
    print_step(out, ++step, "replay: same Idempotency-Key and payload", create(crossRequest, "demo-cross-1"));

    try {
        create(payment("CUST-DEMO-CROSS", "MER-3001", 65'000, "EUR", "DE", "FR"), "demo-cross-1");
        throw std::runtime_error("demo invariant failed: expected 409 IDEMPOTENCY_KEY_REUSED");
    } catch (const ApiException& ex) {
        if (ex.status() != 409 || ex.code() != "IDEMPOTENCY_KEY_REUSED") {
            throw std::runtime_error("demo invariant failed: expected 409 IDEMPOTENCY_KEY_REUSED");
        }
        std::ostringstream line;
        line << "[" << std::setw(2) << std::setfill('0') << ++step << std::setfill(' ') << "] " << std::left
             << std::setw(44) << "reuse Idempotency-Key with different amount" << " -> " << std::right
             << ex.status() << " " << ex.code();
        out << line.str() << '\n';
    }

    print_step(out, ++step, "decline: new customer + high amount + cross-border",
               create(payment("CUST-DEMO-DECLINE", "MER-4001", 150'000, "USD", "US", "NG"), "demo-decline-1"));
    print_step(out, ++step, "prior-decline review: cross-border after decline",
               create(payment("CUST-DEMO-DECLINE", "MER-4001", 1000, "EUR", "DE", "FR"), "demo-decline-2"));

    const HealthStatus health = build_health(store_, config_, kVersion);
    out << '\n';
    out << "[health] status=" << health.status << " version=" << health.version
        << " rulesVersion=" << health.rulesVersion << " counts=ALLOW:" << health.allow
        << " REVIEW:" << health.review << " DECLINE:" << health.decline << " total:" << health.total << '\n';
    out << "Demo completed successfully.\n";
    out.flush();
}

}  // namespace risklens
