#pragma once

// The translation compiled on the player's device with libtcc, kept as a
// sealed object cache: one relocatable object per C unit plus `seal.txt`
// listing each object's SHA-256 and size, the identity of what was
// translated and the compiler, closed by a SHA-256 over the whole list.
// Later launches check the seal and relocate the objects in memory; any
// mismatch means "prepare again", never "load anyway".

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <runtime/recomp_abi.h>

namespace mgsbyo {

/// Compiler, target and ABI the objects are built for. Part of the seal:
/// an app update with another libtcc or ABI rebuilds the cache.
std::string compilerIdentity();

struct CompileOptions {
  std::vector<std::filesystem::path> sources; // recompiled_out*.c
  std::filesystem::path cacheDir;             // replaced atomically
  /// What was translated (disc identity, translator build, options).
  std::string identity;
  /// Units compiled so far, of total.
  std::function<void(std::size_t done, std::size_t total)> progress;
};

/// Compiles every source to an object and seals the cache. Throws
/// std::runtime_error with the compiler's first messages on failure; the
/// previous cache, if any, is removed first and nothing partial remains.
void compileTranslation(const CompileOptions &options);

/// True when `cacheDir` holds a complete, intact seal for `identity`.
bool sealedCacheValid(const std::filesystem::path &cacheDir,
                      const std::string &identity,
                      std::string *reason = nullptr);

/// A relocated translation. Keeps libtcc's state (and so the executable
/// memory) alive; the module's tables stay valid for its lifetime.
class LoadedTranslation {
public:
  ~LoadedTranslation();
  LoadedTranslation(const LoadedTranslation &) = delete;
  LoadedTranslation &operator=(const LoadedTranslation &) = delete;

  const recomp_abi_module *module() const { return module_; }

private:
  friend std::unique_ptr<LoadedTranslation>
  loadTranslation(const std::filesystem::path &, const std::string &,
                  const recomp_rt_api &);
  LoadedTranslation() = default;
  void *state_ = nullptr;
  const recomp_abi_module *module_ = nullptr;
};

/// Verifies the seal, relocates the objects in memory and runs
/// recomp_module_init(rt). Throws std::runtime_error on any failure.
std::unique_ptr<LoadedTranslation>
loadTranslation(const std::filesystem::path &cacheDir,
                const std::string &identity, const recomp_rt_api &rt);

} // namespace mgsbyo
