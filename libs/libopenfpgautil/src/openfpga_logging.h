#pragma once
#include <string>

namespace openfpga {

/**
 * @brief Configures VTR logging output destination and mode.
 *
 * @param log_file Path to the output log file. If empty, logs only to stdout.
 * @param log_mode Logging mode when log_file is specified:
 *                 - "both": Writes to both stdout and log_file.
 *                 - "file": Redirects stdout to log_file (console silent).
 * @return true if logging was configured successfully, false otherwise.
 */
bool setup_vtr_logging(const std::string& log_file, const std::string& log_mode);

} // namespace openfpga

