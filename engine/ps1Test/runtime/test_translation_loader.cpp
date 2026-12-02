// The device path end to end: a C translation compiled by libtcc into a
// sealed object cache, relocated in memory and dispatched by the runtime.
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

#include <unistd.h>

#include <mgsbyo/translation_cache.h>
#include <runtime/cpu_context.h>
#include <runtime/memory.h>
#include <runtime/recomp_abi_bridge.h>
#include <runtime/recomp_module_dispatch.h>

extern "C" const recomp_abi_module *recomp_module_init(const recomp_rt_api *rt);

namespace fs = std::filesystem;
using namespace ps1;

namespace {

fs::path scratch(const char *name) {
  static std::atomic<int> counter{0};
  const fs::path dir = fs::temp_directory_path() /
                       ("mgs-byo-loader-" + std::to_string(::getpid()) + "-" +
                        std::to_string(counter++) + "-" + name);
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}

struct Harness {
  std::unique_ptr<Memory> mem = std::make_unique<Memory>();
  recomp_context ctx{};
  Harness() { ctx.mem = mem.get(); }
  uint8_t *rdram() { return mem->ramPtr(); }
};

// The test binary links test_stubs.cpp's recomp_dispatch, not the BYO stub;
// route both the test's calls and the translation's nested dispatches to the
// module dispatcher, as recompiled_out_stub.cpp does in the app.
struct ModuleScope {
  explicit ModuleScope(const recomp_abi_module *m) {
    ps1::abi::installModule(m);
    ps1::abi::setDispatchHandlers(&ps1::abi::moduleDispatch, &ps1::abi::moduleResumeDispatch);
  }
  ~ModuleScope() {
    ps1::abi::setDispatchHandlers(nullptr, nullptr);
    ps1::abi::installModule(nullptr);
  }
};

void dispatch(Harness &h, uint32_t addr) {
  ps1::abi::moduleDispatch(h.rdram(), &h.ctx, addr);
}

struct Compiled {
  fs::path dir;
  fs::path cache;
  std::string identity = "fixture";
  explicit Compiled(const char *name) : dir(scratch(name)), cache(dir / "cache") {
    mgsbyo::CompileOptions options;
    options.sources = {RECOMP_ABI_FIXTURE_SOURCE};
    options.cacheDir = cache;
    options.identity = identity;
    mgsbyo::compileTranslation(options);
  }
  ~Compiled() {
    std::error_code ignored;
    fs::remove_all(dir, ignored);
  }
};

} // namespace

TEST(TranslationLoader, CompilesSealsRelocatesAndDispatches) {
  Compiled compiled("dispatch");
  EXPECT_TRUE(mgsbyo::sealedCacheValid(compiled.cache, compiled.identity));
  EXPECT_FALSE(fs::exists(compiled.cache / "include")); // header written only to compile

  auto loaded = mgsbyo::loadTranslation(compiled.cache, compiled.identity,
                                        ps1::abi::runtimeApi());
  ASSERT_NE(loaded->module(), nullptr);
  EXPECT_EQ(ps1::abi::validateModule(loaded->module()), nullptr);
  EXPECT_EQ(loaded->module()->function_count, 5u);
  // Relocated copy, not the fixture linked into this test binary.
  EXPECT_NE(loaded->module(), recomp_module_init(&ps1::abi::runtimeApi()));

  ModuleScope scope(loaded->module());
  Harness h;
  h.mem->write32(0x80001000, 40);
  h.ctx.r[4] = 0x80001000;
  h.ctx.r[5] = 2;
  dispatch(h, 0x80010000);
  EXPECT_EQ(h.ctx.r[2], 42u);
  EXPECT_EQ(h.mem->read32(0x80001004), 42u);

  // KSEG1 mirror of the same function.
  h.ctx.r[5] = 8;
  dispatch(h, 0xA0010000);
  EXPECT_EQ(h.ctx.r[2], 48u);
}

TEST(TranslationLoader, ExceptionsCrossTheCompiledCode) {
  Compiled compiled("exceptions");
  auto loaded = mgsbyo::loadTranslation(compiled.cache, compiled.identity,
                                        ps1::abi::runtimeApi());
  ModuleScope scope(loaded->module());
  Harness h;
  h.ctx.callbackDrainBlockDepth = 2;
  h.ctx.r[25] = 0x80010100; // fx_guarded_indirect -> dispatch -> fx_break
  EXPECT_THROW(dispatch(h, 0x80010200), CpuException);
  EXPECT_EQ(h.ctx.callbackDrainBlockDepth, 2u);
  EXPECT_EQ(h.ctx.r[2], 0x1111u);

  // Still usable afterwards.
  h.ctx.r[25] = 0x80010000;
  h.mem->write32(0x80001000, 1);
  h.ctx.r[4] = 0x80001000;
  h.ctx.r[5] = 1;
  dispatch(h, 0x80010200);
  EXPECT_EQ(h.ctx.r[2], 0xDEADu);
}

TEST(TranslationLoader, RejectsATamperedCache) {
  Compiled compiled("tamper");
  const fs::path object = compiled.cache / "recomp_abi_fixture.o";
  ASSERT_TRUE(fs::exists(object));
  {
    std::fstream f(object, std::ios::in | std::ios::out | std::ios::binary);
    f.seekp(64);
    f.put(char(0x5A));
  }
  std::string reason;
  EXPECT_FALSE(mgsbyo::sealedCacheValid(compiled.cache, compiled.identity, &reason));
  EXPECT_NE(reason.find("does not match"), std::string::npos) << reason;
  EXPECT_THROW(mgsbyo::loadTranslation(compiled.cache, compiled.identity,
                                       ps1::abi::runtimeApi()),
               std::runtime_error);
  EXPECT_FALSE(mgsbyo::sealedCacheValid(compiled.cache, "another disc"));
}

TEST(TranslationLoader, CompileErrorsLeaveNoCache) {
  const fs::path dir = scratch("broken");
  const fs::path source = dir / "broken.c";
  std::ofstream(source) << "#include <runtime/recomp_abi.h>\nint x = ;\n";
  mgsbyo::CompileOptions options;
  options.sources = {source};
  options.cacheDir = dir / "cache";
  options.identity = "broken";
  try {
    mgsbyo::compileTranslation(options);
    FAIL() << "a syntax error compiled";
  } catch (const std::runtime_error &e) {
    EXPECT_NE(std::string(e.what()).find("broken.c"), std::string::npos) << e.what();
  }
  EXPECT_FALSE(fs::exists(options.cacheDir));
  EXPECT_FALSE(fs::exists(dir / "cache.staging"));
  fs::remove_all(dir);
}

// Dispatcher policy over hand-built tables (no compiler involved).
TEST(ModuleDispatch, AliasesResumePointsAndTrampolines) {
  const recomp_abi_module &fixture = *recomp_module_init(&ps1::abi::runtimeApi());
  const recomp_abi_fn resume = ps1::abi::findEntry(fixture.functions,
                                              fixture.function_count, 0x80010300);
  ASSERT_NE(resume, nullptr);
  EXPECT_EQ(ps1::abi::findEntry(fixture.functions, fixture.function_count, 0x80010304), nullptr);

  const recomp_abi_entry aliases[] = {{0x80010308u, resume}};
  const recomp_abi_entry resumes[] = {{0x8001030Cu, resume}};
  recomp_abi_module m = fixture;
  m.entry_aliases = aliases;
  m.entry_alias_count = 1;
  m.resume_points = resumes;
  m.resume_count = 1;
  ASSERT_EQ(ps1::abi::validateModule(&m), nullptr);
  ModuleScope scope(&m);

  Harness h;
  dispatch(h, 0x80010308);
  EXPECT_EQ(h.ctx.r[4], 0x80010308u); // nativeEntryPc set for the alias

  h.ctx.nativeResumePc = 0;
  ps1::abi::moduleResumeDispatch(h.rdram(), &h.ctx, 0x0001030C); // KUSEG spelling
  EXPECT_EQ(h.ctx.r[3], 0x8001030Cu);  // consumed resume token
  EXPECT_EQ(h.ctx.nativeResumePc, 0u);

  // Empty `jr ra; nop` in RAM is a no-op return.
  h.mem->write32(0x80030000, 0x03E00008u);
  h.mem->write32(0x80030004, 0u);
  h.ctx.r[2] = 7;
  dispatch(h, 0x80030000);
  EXPECT_EQ(h.ctx.r[2], 7u);

  dispatch(h, 0); // null guard
}

TEST(ModuleDispatch, ValidationAndNoModule) {
  const recomp_abi_module &fixture = *recomp_module_init(&ps1::abi::runtimeApi());
  std::vector<recomp_abi_entry> unsorted(fixture.functions,
                                         fixture.functions + fixture.function_count);
  std::swap(unsorted[0], unsorted[1]);
  recomp_abi_module m = fixture;
  m.functions = unsorted.data();
  EXPECT_NE(ps1::abi::validateModule(&m), nullptr);
  m = fixture;
  m.abi_version = RECOMP_ABI_VERSION + 1;
  EXPECT_NE(ps1::abi::validateModule(&m), nullptr);

  ps1::abi::installModule(nullptr);
  Harness h;
  h.ctx.r[2] = 9;
  dispatch(h, 0x80010000); // no translation: no-op
  EXPECT_EQ(h.ctx.r[2], 9u);
}

// Opt-in: a full translation of the player's own disc (never in the repo).
// MGS_BYO_TRANSLATION_DIR=<folder with recompiled_out*.c from mgsPrepare>.
TEST(TranslationLoader, PlayerTranslationLoadsAndValidates) {
  const char *dir = std::getenv("MGS_BYO_TRANSLATION_DIR");
  if (dir == nullptr || *dir == '\0')
    GTEST_SKIP() << "set MGS_BYO_TRANSLATION_DIR to run";
  std::vector<fs::path> sources;
  for (const auto &entry : fs::directory_iterator(dir))
    if (entry.path().extension() == ".c")
      sources.push_back(entry.path());
  std::sort(sources.begin(), sources.end());
  ASSERT_FALSE(sources.empty());

  const fs::path work = scratch("player");
  mgsbyo::CompileOptions options;
  options.sources = sources;
  options.cacheDir = work / "cache";
  options.identity = "player";
  const auto t0 = std::chrono::steady_clock::now();
  mgsbyo::compileTranslation(options);
  const auto t1 = std::chrono::steady_clock::now();
  auto loaded = mgsbyo::loadTranslation(options.cacheDir, options.identity,
                                        ps1::abi::runtimeApi());
  const auto t2 = std::chrono::steady_clock::now();
  using ms = std::chrono::milliseconds;
  std::printf("[byo] %zu units compiled+sealed in %lld ms, loaded in %lld ms, "
              "%u functions, %u resume points, %u aliases\n",
              sources.size(),
              (long long)std::chrono::duration_cast<ms>(t1 - t0).count(),
              (long long)std::chrono::duration_cast<ms>(t2 - t1).count(),
              loaded->module()->function_count, loaded->module()->resume_count,
              loaded->module()->entry_alias_count);
  EXPECT_EQ(ps1::abi::validateModule(loaded->module()), nullptr);
  loaded.reset();
  fs::remove_all(work);
}
