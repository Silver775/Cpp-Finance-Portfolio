#include "risklens/domain.hpp"

namespace risklens {

std::string to_string(Decision decision) {
    switch (decision) {
        case Decision::ALLOW:
            return "ALLOW";
        case Decision::REVIEW:
            return "REVIEW";
        case Decision::DECLINE:
            return "DECLINE";
    }
    return "ALLOW";
}

std::optional<Decision> parse_decision(const std::string& value) {
    if (value == "ALLOW") {
        return Decision::ALLOW;
    }
    if (value == "REVIEW") {
        return Decision::REVIEW;
    }
    if (value == "DECLINE") {
        return Decision::DECLINE;
    }
    return std::nullopt;
}

}  // namespace risklens
