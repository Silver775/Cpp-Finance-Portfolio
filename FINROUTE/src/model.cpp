#include "finroute/model.hpp"

#include <string>

namespace finroute {

std::string to_string(RejectReason reason) {
    switch (reason) {
        case RejectReason::INVALID_COLUMNS:
            return "INVALID_COLUMNS";
        case RejectReason::INVALID_INSTRUCTION_ID:
            return "INVALID_INSTRUCTION_ID";
        case RejectReason::INVALID_CLIENT_ID:
            return "INVALID_CLIENT_ID";
        case RejectReason::INVALID_CURRENCY:
            return "INVALID_CURRENCY";
        case RejectReason::INVALID_AMOUNT:
            return "INVALID_AMOUNT";
        case RejectReason::INVALID_PRIORITY:
            return "INVALID_PRIORITY";
        case RejectReason::DUPLICATE_INSTRUCTION_ID:
            return "DUPLICATE_INSTRUCTION_ID";
        case RejectReason::NO_ELIGIBLE_RAIL:
            return "NO_ELIGIBLE_RAIL";
    }
    return "UNKNOWN";
}

std::string format_money(std::int64_t minorUnits) {
    const bool negative = minorUnits < 0;
    const std::uint64_t magnitude =
            negative ? (0ULL - static_cast<std::uint64_t>(minorUnits)) : static_cast<std::uint64_t>(minorUnits);
    const std::uint64_t units = magnitude / 100;
    const unsigned int cents = static_cast<unsigned int>(magnitude % 100);
    std::string result = negative ? "-" : "";
    result += std::to_string(units);
    result += '.';
    result += static_cast<char>('0' + (cents / 10));
    result += static_cast<char>('0' + (cents % 10));
    return result;
}

}  // namespace finroute
