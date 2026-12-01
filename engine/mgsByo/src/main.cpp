// mgsPrepare: the device-side bring-your-own-ROM pipeline on the desktop, for
// parity tests against scripts/prepare_native.py and install_decomp_bridges.py.
#include <cstdio>
#include <cstring>
#include <exception>
#include <fmt/format.h>
#include <string>
#include <vector>

#include <mgsbyo/decomp_bridges.h>
#include <mgsbyo/pipeline.h>
#include <mgsbyo/prepare_native.h>

namespace {

int usage() {
  std::fputs(
      "Usage:\n"
      "  mgsPrepare native --cue DISC1.cue --exe SLUS_005.94 --data-dir DIR\n"
      "             [--disc2-cue DISC2.cue] [--image DISC1.bin] [--campaign]\n"
      "             [--accept-unverified-overlays]   (synthetic test discs only)\n"
      "  mgsPrepare bridges --directory SRC --executable SLUS_005.94 --overlay-dir DIR\n"
      "             [--change-overlay change.bin]\n"
      "  mgsPrepare translate --cue DISC1.cue --work-dir DIR [--disc2-cue DISC2.cue]\n"
      "             [--boot-only]\n",
      stderr);
  return 2;
}

} // namespace

int main(int argc, char **argv) {
  if (argc < 2)
    return usage();
  const std::string command = argv[1];
  std::vector<std::string> args(argv + 2, argv + argc);
  const auto value = [&](size_t &i) -> std::string {
    if (i + 1 >= args.size())
      throw std::runtime_error("missing value for " + args[i]);
    return args[++i];
  };
  try {
    if (command == "native") {
      mgsbyo::PrepareOptions o;
      for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--cue") o.cue = value(i);
        else if (args[i] == "--exe") o.exe = value(i);
        else if (args[i] == "--data-dir") o.dataDir = value(i);
        else if (args[i] == "--disc2-cue") o.disc2Cue = value(i);
        else if (args[i] == "--image") o.image = value(i);
        else if (args[i] == "--campaign") o.campaign = true;
        else if (args[i] == "--accept-unverified-overlays") o.verifyOverlayDigests = false;
        else return usage();
      }
      if (o.cue.empty() || o.exe.empty() || o.dataDir.empty())
        return usage();
      fmt::print("{}\n", mgsbyo::prepareNative(o).string());
      return 0;
    }
    if (command == "bridges") {
      mgsbyo::BridgeOptions o;
      for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--directory") o.directory = value(i);
        else if (args[i] == "--executable") o.executable = value(i);
        else if (args[i] == "--overlay-dir") o.overlayDirectory = value(i);
        else if (args[i] == "--change-overlay") o.changeOverlay = value(i);
        else return usage();
      }
      if (o.directory.empty() || o.executable.empty())
        return usage();
      fmt::print("Installed verified decomp, disc and SDK boundaries; changed {} files\n",
                 mgsbyo::installDecompBridges(o));
      return 0;
    }
    if (command == "translate") {
      mgsbyo::TranslateOptions o;
      for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--cue") o.cue = value(i);
        else if (args[i] == "--work-dir") o.workDir = value(i);
        else if (args[i] == "--disc2-cue") o.disc2Cue = value(i);
        else if (args[i] == "--boot-only") o.campaign = false;
        else return usage();
      }
      if (o.cue.empty() || o.workDir.empty())
        return usage();
      o.progress = [](const std::string &stage, float fraction) {
        fmt::print(stderr, "[mgsPrepare] {} {:.0f}%\n", stage, fraction * 100);
      };
      const auto translation = mgsbyo::translateGame(o);
      for (const auto &source : translation.sources)
        fmt::print("{}\n", source.string());
      return 0;
    }
  } catch (const std::exception &e) {
    fmt::print(stderr, "mgsPrepare: {}\n", e.what());
    return 1;
  }
  return usage();
}
