#pragma once

#include <ostream>
#include <string>
#include <vector>

namespace finroute {

inline constexpr int kExitOk = 0;
inline constexpr int kExitUsage = 2;
inline constexpr int kExitRejects = 4;
inline constexpr int kExitFatal = 12;

/** Executes the CLI with already-split arguments and captured streams. */
int execute(const std::vector<std::string>& args, std::ostream& out, std::ostream& err);

}  // namespace finroute
