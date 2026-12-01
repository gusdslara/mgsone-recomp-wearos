#include <mgsbyo/pipeline.h>

#include <algorithm>
#include <stdexcept>

#include <mgsbyo/decomp_bridges.h>
#include <mgsbyo/disc.h>
#include <mgsbyo/prepare_native.h>
#include <ps1recomp/recompiler.h>

namespace mgsbyo {
namespace fs = std::filesystem;

Translation translateGame(const TranslateOptions &options) {
  const auto report = [&](const char *stage, float fraction) {
    if (options.progress)
      options.progress(stage, fraction);
  };
  fs::create_directories(options.workDir);
  const fs::path image = options.image.empty() ? cueImage(options.cue) : options.image;

  report("disc", 0.0f);
  const Disc disc(image);
  const auto files = disc.files();
  const auto boot = files.find("/SLUS_005.94");
  if (boot == files.end())
    throw std::runtime_error("this is not the USA disc 1 (no SLUS_005.94)");
  const fs::path exe = options.workDir / "SLUS_005.94";
  writeFile(exe, disc.read(boot->second.lba, boot->second.size));

  report("analysis", 0.1f);
  PrepareOptions prepare;
  prepare.exe = exe;
  prepare.cue = options.cue;
  prepare.disc2Cue = options.disc2Cue;
  prepare.image = image;
  prepare.campaign = options.campaign;
  prepare.dataDir = options.workDir;
  Translation result;
  result.config = prepareNative(prepare);
  result.overlayDirectory = options.workDir / "overlays" / "usa";

  report("translation", 0.4f);
  const fs::path sourceDir = options.workDir / "translation";
  fs::create_directories(sourceDir);
  if (!ps1recomp::recompile({result.config.string(),
                             (sourceDir / "recompiled_out.c").string(),
                             ps1recomp::TranslationLanguage::C}))
    throw std::runtime_error("the recompiler failed on this disc");

  report("bridges", 0.9f);
  installDecompBridges({sourceDir, exe, {}, result.overlayDirectory});
  for (const auto &entry : fs::directory_iterator(sourceDir))
    if (entry.path().extension() == ".c")
      result.sources.push_back(entry.path());
  std::sort(result.sources.begin(), result.sources.end());
  report("done", 1.0f);
  return result;
}

void removeIntermediates(const Translation &translation) {
  std::error_code ignored;
  const fs::path workDir = translation.config.parent_path();
  fs::remove_all(workDir / "translation", ignored);
  for (const char *name : {"mgs.usa.native.toml", "mgs.usa.analysis.toml", "SLUS_005.94"})
    fs::remove(workDir / name, ignored);
  fs::remove(translation.overlayDirectory / "campaign-catalog.json", ignored);
}

} // namespace mgsbyo
