#pragma once

// ps1Recomp as a library. The player's device runs it on its own disc (bring
// your own ROM): the C translation it writes is compiled there by libtcc.

#include <string>

namespace ps1recomp {

enum class TranslationLanguage {
  Inferred, // from the output extension: .c is C, anything else C++
  Cpp,
  C,
};

struct RecompileRequest {
  std::string configPath;
  std::string outputPath;
  TranslationLanguage language = TranslationLanguage::Inferred;
};

/// Translates the configured binary and overlays. Writes outputPath, or its
/// shards (outputPath stem + .partNNN + extension) when the configuration
/// asks for several translation units. Same behavior as the ps1Recomp CLI.
bool recompile(const RecompileRequest &request);

/// The ps1Recomp command line: <config.toml> [output] [--lang=c|cpp].
int runRecompilerCli(int argc, const char *const argv[]);

} // namespace ps1recomp
