#pragma once

// ps1Analyzer as a library (bring your own ROM: the player's device runs the
// analysis on its own disc before recompiling).

#include <cstdint>
#include <string>
#include <vector>

namespace ps1recomp {

/// Analyzes an ELF or PS-X EXE and, when output_path is not null, writes the
/// recompiler configuration there. Same output as the ps1Analyzer CLI.
bool analyzeExecutable(const std::string &input_path, const char *output_path,
                       const std::vector<uint32_t> &extraFuncs = {},
                       std::string *error = nullptr);

} // namespace ps1recomp
