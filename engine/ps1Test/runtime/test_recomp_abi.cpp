// The C ABI used by translations generated on the player's device.
#include <gtest/gtest.h>

#include <cstring>
#include <memory>

#include <runtime/cpu_context.h>
#include <runtime/gte.h>
#include <runtime/memory.h>
#include <runtime/recomp_abi_bridge.h>

extern "C" const recomp_abi_module *recomp_module_init(const recomp_rt_api *rt);

using namespace ps1;

namespace {

const recomp_abi_module &module() {
  static const recomp_abi_module *m = recomp_module_init(&ps1::abi::runtimeApi());
  return *m;
}

recomp_abi_fn fn(uint32_t addr) {
  const recomp_abi_module &m = module();
  for (uint32_t i = 0; i < m.function_count; ++i)
    if (m.functions[i].addr == addr)
      return m.functions[i].fn;
  return nullptr;
}

struct Harness {
  std::unique_ptr<Memory> mem = std::make_unique<Memory>();
  recomp_context ctx{};
  Harness() { ctx.mem = mem.get(); }
  uint8_t *rdram() { return mem->ramPtr(); }
};

// Test dispatcher: runs fixture functions through the same boundary the
// loader uses, so nested C -> C++ -> C transitions are exercised.
void fixtureDispatch(uint8_t *rdram, recomp_context *ctx, uint32_t addr) {
  recomp_abi_fn target = fn(addr);
  ASSERT_NE(target, nullptr);
  ps1::abi::invoke(target, rdram, ctx);
}

struct DispatchScope {
  DispatchScope() { ps1::abi::setDispatchHandlers(&fixtureDispatch, nullptr); }
  ~DispatchScope() { ps1::abi::setDispatchHandlers(nullptr, nullptr); }
};

} // namespace

TEST(RecompAbi, ModuleHandshake) {
  const recomp_rt_api &api = ps1::abi::runtimeApi();
  EXPECT_EQ(api.abi_version, RECOMP_ABI_VERSION);
  EXPECT_EQ(api.struct_size, sizeof(recomp_rt_api));
  ASSERT_NE(&module(), nullptr);
  EXPECT_EQ(module().abi_version, RECOMP_ABI_VERSION);
  EXPECT_EQ(module().function_count, 5u);

  recomp_rt_api old = api;
  old.abi_version = RECOMP_ABI_VERSION + 1;
  EXPECT_EQ(recomp_module_init(&old), nullptr);
  ASSERT_NE(recomp_module_init(&api), nullptr); // restore the module's table
}

TEST(RecompAbi, ContextViewSharesTheArchitecturalPrefix) {
  Harness h;
  recomp_abi_ctx *view = ps1::abi::toAbi(&h.ctx);
  EXPECT_EQ(static_cast<void *>(view), static_cast<void *>(&h.ctx));
  EXPECT_EQ(ps1::abi::fromAbi(view), &h.ctx);
  h.ctx.r[17] = 0x1234;
  h.ctx.cop2c[31] = 0x55;
  EXPECT_EQ(view->r17, 0x1234u);
  EXPECT_EQ(view->cop2c[31], 0x55u);
}

TEST(RecompAbi, MemoryThroughServiceTable) {
  Harness h;
  h.mem->write32(0x80001000, 40);
  h.ctx.r[4] = 0x80001000;
  h.ctx.r[5] = 2;
  ps1::abi::invoke(fn(0x80010000), h.rdram(), &h.ctx);
  EXPECT_EQ(h.ctx.r[2], 42u);
  EXPECT_EQ(h.mem->read32(0x80001004), 42u);
  EXPECT_EQ(h.mem->read16(0x80001008), 0xBEEFu);
  EXPECT_EQ(h.ctx.r[3], 0x7FBEEFu);
}

TEST(RecompAbi, BreakBecomesCpuExceptionAtTheBoundary) {
  Harness h;
  try {
    ps1::abi::invoke(fn(0x80010100), h.rdram(), &h.ctx);
    FAIL() << "BREAK did not raise";
  } catch (const CpuException &e) {
    EXPECT_EQ(e.cause, ExceptionCause::Bp);
  }
  EXPECT_EQ(h.ctx.r[2], 0x1111u); // the instruction after BREAK never ran
}

TEST(RecompAbi, NestedExceptionRestoresDrainDepth) {
  DispatchScope scope;
  Harness h;
  h.ctx.callbackDrainBlockDepth = 3;
  h.ctx.r[25] = 0x80010100; // fx_break
  EXPECT_THROW(ps1::abi::invoke(fn(0x80010200), h.rdram(), &h.ctx), CpuException);
  EXPECT_EQ(h.ctx.callbackDrainBlockDepth, 3u);
  EXPECT_EQ(h.ctx.r[2], 0x1111u);

  // The boundary chain is empty again: a plain call still works.
  h.mem->write32(0x80001000, 1);
  h.ctx.r[4] = 0x80001000;
  h.ctx.r[5] = 1;
  ps1::abi::invoke(fn(0x80010000), h.rdram(), &h.ctx);
  EXPECT_EQ(h.ctx.r[2], 2u);
}

TEST(RecompAbi, IndirectCallReturnsNormally) {
  DispatchScope scope;
  Harness h;
  h.mem->write32(0x80001000, 5);
  h.ctx.r[4] = 0x80001000;
  h.ctx.r[5] = 6;
  h.ctx.r[25] = 0x80010000;
  h.ctx.callbackDrainBlockDepth = 0;
  ps1::abi::invoke(fn(0x80010200), h.rdram(), &h.ctx);
  EXPECT_EQ(h.ctx.r[2], 0xDEADu); // ran to the end
  EXPECT_EQ(h.ctx.callbackDrainBlockDepth, 0u);
}

TEST(RecompAbi, HostOnlyFieldsByOffset) {
  Harness h;
  h.ctx.nativeResumePc = 0x80012345;
  h.ctx.nativeEntryPc = 0x80054321;
  ps1::abi::invoke(fn(0x80010300), h.rdram(), &h.ctx);
  EXPECT_EQ(h.ctx.r[3], 0x80012345u);
  EXPECT_EQ(h.ctx.nativeResumePc, 0u);
  EXPECT_EQ(h.ctx.r[4], 0x80054321u);
}

TEST(RecompAbi, UnalignedGteAndSyscall) {
  Harness h;
  h.mem->write32(0x80002000, 0x44332211);
  h.ctx.r[4] = 0x80002000;
  h.ctx.r[8] = 0;
  h.ctx.r[9] = 0xAABBCCDD;
  h.ctx.r[10] = (uint32_t(0) << 16) | 0;   // (0,0)
  h.ctx.r[11] = (uint32_t(0) << 16) | 10;  // (10,0)
  h.ctx.r[12] = (uint32_t(10) << 16) | 0;  // (0,10)
  h.ctx.cop0[COP0_SR] = 0x404;
  h.ctx.r[4] = 0x80002000;

  // Expected values from the C++ helpers the C++ translation uses.
  recomp_context expect{};
  expect.mem = h.mem.get();
  std::memcpy(expect.cop2d, h.ctx.cop2d, sizeof(expect.cop2d));
  expect.cop2d[12] = h.ctx.r[10];
  expect.cop2d[13] = h.ctx.r[11];
  expect.cop2d[14] = h.ctx.r[12];
  GTE::NCLIP(&expect, false, false);

  ps1::abi::invoke(fn(0x80010400), h.rdram(), &h.ctx);
  EXPECT_EQ(h.ctx.r[8], 0x44332211u);
  EXPECT_EQ(h.mem->read32(0x80002010), 0xAABBCCDDu);
  EXPECT_EQ(h.ctx.r[13], expect.cop2d[24]);
  EXPECT_EQ(int32_t(h.ctx.r[13]), 100);
  EXPECT_EQ(h.ctx.r[14], GTE::readControl(&h.ctx, 26));
  // SYSCALL with a0 = 0x80002000 (neither Enter nor ExitCritical): no-op.
  EXPECT_EQ(h.ctx.cop0[COP0_SR], 0x404u);
}

TEST(RecompAbi, GteCommandDecodesMvmvaOperands) {
  recomp_context a{}, b{};
  for (int i = 0; i < 32; ++i) {
    a.cop2c[i] = b.cop2c[i] = 0x00010000u * uint32_t(i + 1) + uint32_t(i * 3);
    a.cop2d[i] = b.cop2d[i] = 0x00020000u * uint32_t(i + 2) + uint32_t(i * 5);
  }
  // MVMVA sf=1 lm=0 mx=1 mv=2 tv=0
  const uint32_t instruction = 0x4A000012u | (1u << 19) | (1u << 17) |
                               (2u << 15) | (0u << 13);
  ps1::abi::executeGteCommand(&a, instruction);
  GTE::MVMVA(&b, 1, 2, 0, true, false);
  EXPECT_EQ(0, std::memcmp(a.cop2d, b.cop2d, sizeof(a.cop2d)));
  EXPECT_EQ(0, std::memcmp(a.cop2c, b.cop2c, sizeof(a.cop2c)));
}

TEST(RecompAbi, FiberSwitchDetachesTheBoundaryChain) {
  EXPECT_EQ(ps1::abi::detachFrames(), nullptr);
  ps1::abi::restoreFrames(nullptr);
}
