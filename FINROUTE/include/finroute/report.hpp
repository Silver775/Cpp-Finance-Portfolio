#pragma once

#include <filesystem>
#include <string>

#include "finroute/model.hpp"

namespace finroute {

/** Renders a routing report as fixed-column plain text with LF line endings. */
std::string format_text_report(const RoutingReport& report);

/** Renders a routing report as deterministic pretty-printed JSON with LF line endings. */
std::string format_json_report(const RoutingReport& report);

/** Writes a rendered report as UTF-8 without altering LF line endings. */
void write_report(const std::filesystem::path& output, const std::string& content);

}  // namespace finroute
