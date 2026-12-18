#pragma once

#include <stdexcept>
#include <string>

namespace finroute {

/** Expected fatal error with a message that is safe to show to the CLI user. */
class FinRouteException : public std::runtime_error {
public:
    explicit FinRouteException(const std::string& message) : std::runtime_error(message) {}
};

}  // namespace finroute
