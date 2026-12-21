#include "openfpga_logging.h"

#include <cstdio>
#include <iostream>
#include "vtr_log.h"

namespace openfpga {

bool setup_vtr_logging(const std::string& log_file, const std::string& log_mode) {
    // If no log_file is specified, keep default stdout-only behavior
    if (log_file.empty()) {
        vtr::set_log_file(nullptr);
        return true;
    }

    if (log_mode == "both") {
        // VTR's built-in tee behavior: writes to both stdout and log_file
        vtr::set_log_file(log_file.c_str());
        return true;
    } else if (log_mode == "file") {
        // Redirect stdout directly to the file so VTR_LOG() writes only there
        if (std::freopen(log_file.c_str(), "w", stdout) == nullptr) {
            std::cerr << "Error: Failed to open log file: " << log_file << "\n";
            return false;
        }
        std::ios::sync_with_stdio(true);

        // Explicitly ensure vtr::set_log_file is disabled to prevent duplicate writes
        vtr::set_log_file(nullptr);
        return true;
    }

    std::cerr << "Error: Invalid log_mode '" << log_mode
              << "'. Expected 'both' or 'file'.\n";
    return false;
}

} // namespace openfpga
