#include "mgs_byo_prepare.h"

#include "mgs_embedded_translation.h"

#include <android/log.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>

#include <mgsbyo/pipeline.h>
#include <mgsbyo/prepare_native.h>
#include <mgsbyo/translation_cache.h>
#include <runtime/recomp_abi_bridge.h>
#include <runtime/recomp_module_dispatch.h>

#define LOG_TAG "MGSNative"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace fs = std::filesystem;

namespace {

// PsyQ library signatures the analyzer matches (engine/ps1Analyzer/data,
// packaged as APK assets by android/wear/build.gradle).
constexpr const char *kAnalyzerData[] = {"psyq_signatures.toml",
                                         "psyq_metadata.toml"};

struct Progress {
  std::mutex mutex;
  std::string stage = "disc";
  float fraction = 0.0f;
  std::string error;
  std::atomic<bool> finished{false};
};

// SDL's debug font is ASCII only: the copy avoids accented words.
const char *stageText(const std::string &stage) {
  if (stage == "disc") return "Lendo o disco";
  if (stage == "analysis") return "Analisando o jogo";
  if (stage == "translation") return "Traduzindo o jogo";
  if (stage == "bridges") return "Ajustando o jogo";
  if (stage == "compile") return "Compilando";
  if (stage == "load") return "Carregando";
  return "Quase pronto";
}

void centeredText(SDL_Renderer *r, float y, float scale, const std::string &text,
                  int w, uint8_t red, uint8_t green, uint8_t blue) {
  SDL_SetRenderScale(r, scale, scale);
  SDL_SetRenderDrawColor(r, red, green, blue, 255);
  const float glyph = float(SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE);
  const float x = (float(w) / scale - glyph * float(text.size())) / 2.0f;
  SDL_RenderDebugText(r, x, y / scale, text.c_str());
  SDL_SetRenderScale(r, 1.0f, 1.0f);
}

// Round watch faces: keep everything inside the central square.
void drawScreen(SDL_Renderer *r, const std::string &title, const std::string &line,
                float fraction, bool showBar, const std::string &footer) {
  int w = 480, h = 480;
  SDL_GetCurrentRenderOutputSize(r, &w, &h);
  SDL_SetRenderDrawColor(r, 10, 14, 13, 255);
  SDL_RenderClear(r);
  const float unit = float(std::min(w, h)) / 480.0f;
  // 8 px debug glyphs: 2x (16 px) on 384-480 px watch faces, 3x on larger.
  const float scale = std::max(2.0f, std::round(2.0f * unit));
  const float cy = float(h) / 2.0f;
  centeredText(r, cy - 70.0f * unit, scale, title, w, 232, 236, 234);
  centeredText(r, cy - 22.0f * unit, scale, line, w, 150, 162, 157);
  if (showBar) {
    const float barW = 240.0f * unit, barH = 8.0f * unit;
    const SDL_FRect track{(float(w) - barW) / 2.0f, cy + 14.0f * unit, barW, barH};
    SDL_SetRenderDrawColor(r, 38, 48, 44, 255);
    SDL_RenderFillRect(r, &track);
    SDL_FRect fill = track;
    fill.w = barW * std::clamp(fraction, 0.0f, 1.0f);
    SDL_SetRenderDrawColor(r, 111, 207, 151, 255);
    SDL_RenderFillRect(r, &fill);
    centeredText(r, cy + 36.0f * unit, scale,
                 std::to_string(int(fraction * 100.0f + 0.5f)) + "%", w, 150, 162, 157);
  }
  if (!footer.empty())
    centeredText(r, cy + 80.0f * unit, std::max(1.0f, scale - 0.5f), footer, w, 110, 120, 116);
  SDL_RenderPresent(r);
}

// Returns false when the player closed the app.
bool pumpEvents() {
  SDL_Event ev;
  while (SDL_PollEvent(&ev))
    if (ev.type == SDL_EVENT_QUIT)
      return false;
  return true;
}

void showError(SDL_Renderer *r, const std::string &line) {
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(8);
  while (std::chrono::steady_clock::now() < until && pumpEvents()) {
    drawScreen(r, "Nao deu para preparar", line, 0.0f, false,
               "Confira o disco 1 (USA)");
    SDL_Delay(100);
  }
}

bool copyAsset(const char *name, const fs::path &to) {
  size_t size = 0;
  void *data = SDL_LoadFile(name, &size); // APK assets on Android
  if (data == nullptr) {
    LOGE("asset %s: %s", name, SDL_GetError());
    return false;
  }
  std::ofstream out(to, std::ios::binary);
  out.write(static_cast<const char *>(data), std::streamsize(size));
  SDL_free(data);
  return bool(out);
}

// .cue as given; for a lone .bin, its sibling .cue or a one-track cue
// written in the work folder (the configuration records a cue path).
void discFiles(const fs::path &disc, const fs::path &workDir, fs::path &cue,
               fs::path &image) {
  std::string ext = disc.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
  if (ext == ".cue") {
    cue = disc;
    image = mgsbyo::cueImage(disc);
    return;
  }
  image = disc;
  fs::path sibling = disc;
  sibling.replace_extension(".cue");
  std::error_code ec;
  if (fs::exists(sibling, ec)) {
    cue = sibling;
    return;
  }
  fs::create_directories(workDir);
  cue = workDir / "disc1.cue";
  std::ofstream(cue) << "FILE \"" << disc.string() << "\" BINARY\n"
                     << "  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n";
}

} // namespace

MgsTranslation mgsPrepareTranslation(SDL_Renderer *renderer,
                                     const std::string &discPath) {
  const char *internal = SDL_GetAndroidInternalStoragePath();
  const fs::path filesDir = internal ? fs::path(internal) : fs::path(discPath).parent_path();
  const fs::path cacheDir = filesDir / "translation";
  const fs::path workDir = filesDir / "prepare";
  std::error_code ignored;

  mgsbyo::TranslateOptions options;
  std::string identity;
  try {
    fs::remove_all(workDir, ignored); // leftovers of an interrupted run
    discFiles(discPath, workDir, options.cue, options.image);
    options.workDir = workDir;
    // Boot overlays only, like the C++ builds that shipped: the campaign set
    // (73 overlays, ~51k functions) is ~194 MB of ARM code under TinyCC, far
    // beyond a 32-bit watch process and the +-32 MB reach of ARM calls.
    // Other stages run through the interpreter, as before.
    options.campaign = false;
    const std::string exeSha256 = mgsbyo::discExecutableDigest(options.image);
    std::string refused;
    if (const recomp_abi_module *embedded =
            mgsLoadEmbeddedTranslation(exeSha256, refused)) {
      ps1::abi::installModule(embedded);
      LOGI("BYO: embedded translation matches this disc (%u functions); nothing to prepare",
           embedded->function_count);
      return MgsTranslation(embedded, [](const recomp_abi_module *) {}); // never unloaded
    }
    if (!refused.empty())
      LOGI("BYO: embedded translation not used (%s); preparing on the device",
           refused.c_str());
    identity = mgsbyo::translationIdentity(exeSha256, options.campaign);
  } catch (const std::exception &e) {
    LOGE("BYO disc: %s", e.what());
    showError(renderer, e.what());
    return nullptr;
  }

  // Loading verifies the seal itself (hashing ~26 MB of objects takes about
  // half a second on a Cortex-A53/A55), so the usual launch checks it once.
  const auto load = [&](std::string &reason) -> MgsTranslation {
    try {
      const auto started = std::chrono::steady_clock::now();
      std::shared_ptr<mgsbyo::LoadedTranslation> loaded =
          mgsbyo::loadTranslation(cacheDir, identity, ps1::abi::runtimeApi());
      if (const char *invalid = ps1::abi::validateModule(loaded->module()))
        throw std::runtime_error(invalid);
      ps1::abi::installModule(loaded->module());
      LOGI("BYO: translation loaded in %lld ms (%u functions)",
           (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - started).count(),
           loaded->module()->function_count);
      return MgsTranslation(loaded, loaded->module());
    } catch (const std::exception &e) {
      reason = e.what();
      LOGE("BYO load: %s", reason.c_str());
      return nullptr;
    }
  };

  drawScreen(renderer, "Preparando o jogo", stageText("load"), 1.0f, false, "");
  std::string reason;
  if (auto loaded = load(reason))
    return loaded;
  {
    LOGI("BYO: preparing the translation (%s)", reason.c_str());
    Progress progress;
    std::thread worker([&] {
      try {
        const fs::path data = workDir / "psyq";
        fs::create_directories(data);
        for (const char *name : kAnalyzerData)
          if (!copyAsset(name, data / name))
            throw std::runtime_error(std::string("missing ") + name);
        setenv("PS1RECOMP_DATA_DIR", data.c_str(), 1);
        options.progress = [&](const std::string &stage, float fraction) {
          std::lock_guard lock(progress.mutex);
          progress.stage = stage;
          progress.fraction = fraction;
        };
        const auto started = std::chrono::steady_clock::now();
        mgsbyo::prepareGame(options, cacheDir);
        LOGI("BYO: translation compiled and sealed in %lld ms",
             (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
                 std::chrono::steady_clock::now() - started).count());
      } catch (const std::exception &e) {
        LOGE("BYO prepare: %s", e.what());
        std::lock_guard lock(progress.mutex);
        progress.error = e.what();
      }
      fs::remove_all(workDir, ignored);
      progress.finished.store(true, std::memory_order_release);
    });
    bool quit = false;
    while (!progress.finished.load(std::memory_order_acquire)) {
      if (!pumpEvents())
        quit = true; // keep drawing until the worker stops: it owns files
      std::string stage;
      float fraction = 0.0f;
      {
        std::lock_guard lock(progress.mutex);
        stage = progress.stage;
        fraction = progress.fraction;
      }
      drawScreen(renderer, "Preparando o jogo", stageText(stage), fraction, true,
                 "Apenas na primeira vez");
      SDL_Delay(50);
    }
    worker.join();
    if (quit)
      return nullptr;
    if (!progress.error.empty()) {
      showError(renderer, progress.error.substr(0, progress.error.find('\n')).substr(0, 26));
      return nullptr;
    }
  }

  drawScreen(renderer, "Preparando o jogo", stageText("load"), 1.0f, false, "");
  if (auto loaded = load(reason))
    return loaded;
  // A cache that does not load right after compiling is removed, so the
  // next launch prepares it again.
  fs::remove_all(cacheDir, ignored);
  showError(renderer, reason.substr(0, reason.find('\n')).substr(0, 26));
  return nullptr;
}
