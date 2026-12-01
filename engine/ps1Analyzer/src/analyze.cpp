// ps1Analyzer as a library: the same analysis the CLI runs, callable from
// the player's device (bring your own ROM) to configure the recompiler.
#include <ps1recomp/analyze.h>

#include <fmt/format.h>
#include <ps1recomp/config_generator.h>
#include <ps1recomp/elf_parser.h>
#include <ps1recomp/function_finder.h>
#include <ps1recomp/psyq_signatures.h>

namespace ps1recomp {

bool analyzeExecutable(const std::string &input_path, const char *output_path,
                       const std::vector<uint32_t> &extraFuncs,
                       std::string *error) {
  std::string lastError;
  const auto fail = [&] {
    if (error)
      *error = lastError;
    return false;
  };
  // Load ELF or PS-EXE

  ps1recomp::ElfParser parser;
  if (!parser.load(input_path)) {
    lastError = parser.getError();
    fmt::print(stderr, "Error: {}\n", lastError);
    return fail();
  }

  fmt::print("PS1 binary loaded: {}\n", input_path);
  fmt::print("  Entry point: 0x{:08X}\n", parser.getEntryPoint());
  fmt::print("  Sections:    {}\n", parser.getSections().size());
  fmt::print("  Symbols:     {}\n", parser.getSymbols().size());
  fmt::print("  Code size:   {} bytes\n", parser.getTotalCodeSize());
  fmt::print("  Data size:   {} bytes\n", parser.getTotalDataSize());

  fmt::print("\nSections:\n");
  for (const auto &section : parser.getSections()) {
    const char *type_str;
    switch (section.type) {
    case ps1recomp::SectionType::Text:
      type_str = "TEXT";
      break;
    case ps1recomp::SectionType::Data:
      type_str = "DATA";
      break;
    case ps1recomp::SectionType::Bss:
      type_str = "BSS ";
      break;
    default:
      type_str = "    ";
      break;
    }
    fmt::print("  {:16s}  addr=0x{:08X}  size={:8d}  [{}]\n", section.name,
               section.vaddr, section.size, type_str);
  }

  // 1. Find functions
  ps1recomp::FunctionFinder finder;
  finder.findFunctions(parser);

  for (uint32_t addr : extraFuncs) {
    std::string name = fmt::format("func_added_{:08X}", addr);
    finder.addFunction(addr, name, ps1recomp::FunctionSource::Symbol);
  }
  if (!extraFuncs.empty()) {
    finder.recomputeBoundaries(parser);
  }

  // 2. Classify against PsyQ
  ps1recomp::PsyQMatcher matcher;
  matcher.matchFunctions(parser, finder);

  fmt::print("\nFunction stats:\n");
  fmt::print("  Total functions:   {}\n", finder.getFunctionCount());
  fmt::print("  PsyQ matches:      {}\n", matcher.getMatchCount());
  fmt::print("  Loaded signatures: {}\n", matcher.getSignatureCount());

  const auto lc = matcher.getLibraryCounts();
  fmt::print(stderr,
             "[PSYQ] Detected {} PsyQ functions in {} "
             "(libgpu={}, libetc={}, libapi={}, libcd={}, libgte={}, libgs={}, other={})\n",
             matcher.getMatchCount(), input_path,
             lc.libgpu, lc.libetc, lc.libapi, lc.libcd, lc.libgte, lc.libgs, lc.other);

  // 3. Generate config
  if (output_path) {
    ps1recomp::ConfigGenerator generator;
    if (generator.generate(parser, finder, matcher, input_path.c_str(),
                           output_path)) {
      fmt::print("\nSuccess! Generated config at: {}\n", output_path);
    } else {
      lastError = generator.getError();
      fmt::print(stderr, "\nFailed to generate config: {}\n",
                 lastError);
      return fail();
    }
  } else {
    fmt::print("\nNo output_config.toml specified. Skipping generation.\n");
  }

  return true;
}

} // namespace ps1recomp
