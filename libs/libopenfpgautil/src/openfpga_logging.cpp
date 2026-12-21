#include "openfpga_logging.h"

#include <cstdio>
#include <iostream>
#include "vtr_log.h"

namespace openfpga {

enum class LogMode {
    Both,
    File
};

static void set_vpr_log_env(const std::string& value) {
#ifdef _WIN32
    _putenv_s("VPR_LOG_FILE", value.c_str());
#else
    setenv("VPR_LOG_FILE", value.c_str(), 1);
#endif
}

static bool set_log_file(const std::string& log_file, const LogMode& log_mode) {
    // If no log_file is specified, keep default stdout-only behavior
    if (log_file.empty()) {
        set_vpr_log_env(""); // Prevent vpr_init() from creating vpr_stdout.log
        vtr::set_log_file(nullptr);
        return true;
    }

    if (log_mode == LogMode::Both) {
        set_vpr_log_env(log_file); // Keep VPR logging to the same file
        // VTR's built-in tee behavior: writes to both stdout and log_file
        vtr::set_log_file(log_file.c_str());
        return true;
    } else if (log_mode == LogMode::File) {
        set_vpr_log_env(""); // Disable VPR's internal file logger; stdout is already redirected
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
    return false;
}

bool setup_logging(const std::string& log_file, const std::string& log_mode) {
    if (log_mode == "both") {
        return set_log_file(log_file, LogMode::Both);
    } else if (log_mode == "file") {
        return set_log_file(log_file, LogMode::File);
    }

    std::cerr << "Error: Invalid log_mode '" << log_mode
              << "'. Expected 'both' or 'file'.\n";
    return false;
}

} // namespace openfpga
