// recomp_abi_bridge.cpp -- runtime services for C translations (recomp_abi.h)
//
// Each service reuses the exact inline helper or macro the C++ translation
// expands to, so a C translation observes the same guest semantics.

#include <runtime/recomp_abi_bridge.h>

#include <csetjmp>
#include <setjmp.h> // _setjmp / _longjmp
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <mutex>
#include <unordered_map>

#include <runtime/bios_access.h>
#include <runtime/games/mgs_decomp.h>
#include <runtime/games/mgs_disc.h>
#include <runtime/games/mgs_profile.h>
#include <runtime/games/mgs_scene.h>
#include <runtime/gte.h>
#include <runtime/pgxp.h>
#include <runtime/ps1_runtime_macros.h>
#include <runtime/psyq/psyq_registry.h>

void recomp_resume_dispatch(uint8_t *rdram, recomp_context *ctx, uint32_t addr);
void mgsBeginMeshDivide(recomp_context *ctx);
void mgsMeshDivideGrid(recomp_context *ctx);
void mgsMeshDivideCopy(recomp_context *ctx);
void mgsMeshDividePacket(recomp_context *ctx);
// Walking in first person (games/mgs_first_person.cpp); weak for tools that do not link it.
#if !defined(_WIN32)
__attribute__((weak)) void mgsBeforeActControl(recomp_context *ctx);
#endif

namespace ps1::abi {
namespace {

// Layout of the architectural prefix: the C struct must match CPUContext.
static_assert(sizeof(bool) == 1, "pgxp_tracking_enabled is read as a byte");
static_assert(offsetof(CPUContext, r) == offsetof(recomp_abi_ctx, r));
static_assert(offsetof(CPUContext, pc) == offsetof(recomp_abi_ctx, pc));
static_assert(offsetof(CPUContext, hi) == offsetof(recomp_abi_ctx, hi));
static_assert(offsetof(CPUContext, lo) == offsetof(recomp_abi_ctx, lo));
static_assert(offsetof(CPUContext, cop0) == offsetof(recomp_abi_ctx, cop0));
static_assert(offsetof(CPUContext, cop2d) == offsetof(recomp_abi_ctx, cop2d));
static_assert(offsetof(CPUContext, cop2c) == offsetof(recomp_abi_ctx, cop2c));
static_assert(sizeof(recomp_abi_ctx) <= sizeof(CPUContext));

// --- exception transport ----------------------------------------------------

// Every call into translated code passes through invoke(). Bionic's setjmp
// also saves the signal mask (a syscall); the boundary never changes it.
#if defined(_WIN32)
#define RECOMP_SETJMP(buf) setjmp(buf)
#define RECOMP_LONGJMP(buf) std::longjmp(buf, 1)
#else
#define RECOMP_SETJMP(buf) _setjmp(buf)
#define RECOMP_LONGJMP(buf) _longjmp(buf, 1)
#endif

struct Frame {
  std::jmp_buf buf;
  std::exception_ptr pending;
  Frame *prev = nullptr;
  uint32_t drainDepth = 0;
};

thread_local Frame *t_top = nullptr;

[[noreturn]] void jumpToBoundary() { RECOMP_LONGJMP(t_top->buf); }

// Runs a runtime service. Outside invoke() (host-linked code, tests) the
// exception propagates normally. Inside, it is parked in the innermost
// frame and control jumps there; only translated C frames are skipped, and
// this frame holds nothing that needs destruction when the jump happens.
template <class F> auto guarded(F &&f) -> decltype(f()) {
  if (t_top == nullptr)
    return f();
  try {
    return f();
  } catch (...) {
    t_top->pending = std::current_exception();
  }
  jumpToBoundary();
}

inline recomp_context *C(recomp_abi_ctx *ctx) { return fromAbi(ctx); }

DispatchFn g_dispatch = &recomp_dispatch;
DispatchFn g_resumeDispatch = &recomp_resume_dispatch;

// --- services -----------------------------------------------------------------

uint32_t rtRead8(recomp_abi_ctx *ctx, uint32_t addr) {
  return guarded([&] { return uint32_t(MEM_READ8(C(ctx), addr)); });
}
uint32_t rtRead16(recomp_abi_ctx *ctx, uint32_t addr) {
  return guarded([&] { return uint32_t(MEM_READ16(C(ctx), addr)); });
}
uint32_t rtRead32(recomp_abi_ctx *ctx, uint32_t addr) {
  return guarded([&] { return uint32_t(MEM_READ32(C(ctx), addr)); });
}
void rtWrite8(recomp_abi_ctx *ctx, uint32_t addr, uint32_t v) {
  guarded([&] { MEM_WRITE8(C(ctx), addr, uint8_t(v)); });
}
void rtWrite16(recomp_abi_ctx *ctx, uint32_t addr, uint32_t v) {
  guarded([&] { MEM_WRITE16(C(ctx), addr, uint16_t(v)); });
}
void rtWrite32(recomp_abi_ctx *ctx, uint32_t addr, uint32_t v) {
  guarded([&] { MEM_WRITE32(C(ctx), addr, v); });
}
uint32_t rtLwl(recomp_abi_ctx *ctx, uint32_t rt, uint32_t addr) {
  return guarded([&] { return DO_LWL(C(ctx), rt, addr); });
}
uint32_t rtLwr(recomp_abi_ctx *ctx, uint32_t rt, uint32_t addr) {
  return guarded([&] { return DO_LWR(C(ctx), rt, addr); });
}
void rtSwl(recomp_abi_ctx *ctx, uint32_t rt, uint32_t addr) {
  guarded([&] { DO_SWL(C(ctx), rt, addr); });
}
void rtSwr(recomp_abi_ctx *ctx, uint32_t rt, uint32_t addr) {
  guarded([&] { DO_SWR(C(ctx), rt, addr); });
}

void rtPgxpInvalidate(recomp_abi_ctx *ctx, uint32_t reg) {
  ::pgxp_invalidate_gpr(C(ctx), uint8_t(reg));
}
void rtPgxpMove(recomp_abi_ctx *ctx, uint32_t d, uint32_t s, uint32_t v) {
  guarded([&] { ::pgxp_move_gpr(C(ctx), uint8_t(d), uint8_t(s), v); });
}
void rtPgxpAddiu(recomp_abi_ctx *ctx, uint32_t d, uint32_t s, int32_t imm) {
  guarded([&] {
    ::pgxp_addiu(C(ctx), uint8_t(d), uint8_t(s), int16_t(imm));
  });
}
void rtPgxpAndi(recomp_abi_ctx *ctx, uint32_t d, uint32_t s, uint32_t imm) {
  guarded([&] {
    ::pgxp_andi(C(ctx), uint8_t(d), uint8_t(s), uint16_t(imm));
  });
}
void rtPgxpAnd(recomp_abi_ctx *ctx, uint32_t d, uint32_t l, uint32_t r) {
  guarded([&] { ::pgxp_and(C(ctx), uint8_t(d), uint8_t(l), uint8_t(r)); });
}
void rtPgxpOr(recomp_abi_ctx *ctx, uint32_t d, uint32_t l, uint32_t r) {
  guarded([&] { ::pgxp_or(C(ctx), uint8_t(d), uint8_t(l), uint8_t(r)); });
}
uint32_t rtPgxpLoadWord(recomp_abi_ctx *ctx, uint32_t d, uint32_t addr) {
  return guarded([&] { return ::pgxp_load_word(C(ctx), uint8_t(d), addr); });
}
void rtPgxpStoreWord(recomp_abi_ctx *ctx, uint32_t s, uint32_t addr,
                     uint32_t v) {
  guarded([&] { ::pgxp_store_word(C(ctx), uint8_t(s), addr, v); });
}
uint32_t rtPgxpMfc2(recomp_abi_ctx *ctx, uint32_t d, uint32_t reg) {
  return guarded([&] { return ::pgxp_mfc2(C(ctx), uint8_t(d), uint8_t(reg)); });
}
void rtPgxpMtc2(recomp_abi_ctx *ctx, uint32_t reg, uint32_t s, uint32_t v) {
  guarded([&] { ::pgxp_mtc2(C(ctx), uint8_t(reg), uint8_t(s), v); });
}
void rtPgxpLwc2(recomp_abi_ctx *ctx, uint32_t reg, uint32_t addr) {
  guarded([&] { ::pgxp_lwc2(C(ctx), uint8_t(reg), addr); });
}
void rtPgxpSwc2(recomp_abi_ctx *ctx, uint32_t reg, uint32_t addr) {
  guarded([&] { ::pgxp_swc2(C(ctx), uint8_t(reg), addr); });
}

uint32_t rtGteReadData(recomp_abi_ctx *ctx, uint32_t reg) {
  return guarded([&] { return ::gte_read_data(C(ctx), uint8_t(reg)); });
}
void rtGteWriteData(recomp_abi_ctx *ctx, uint32_t reg, uint32_t v) {
  guarded([&] { ::gte_write_data(C(ctx), uint8_t(reg), v); });
}
uint32_t rtGteReadControl(recomp_abi_ctx *ctx, uint32_t reg) {
  return guarded([&] { return ::gte_read_control(C(ctx), uint8_t(reg)); });
}
void rtGteWriteControl(recomp_abi_ctx *ctx, uint32_t reg, uint32_t v) {
  guarded([&] { ::gte_write_control(C(ctx), uint8_t(reg), v); });
}
void rtGteCommand(recomp_abi_ctx *ctx, uint32_t instruction) {
  guarded([&] { executeGteCommand(C(ctx), instruction); });
}

void rtDispatch(uint8_t *rdram, recomp_abi_ctx *ctx, uint32_t addr) {
  guarded([&] { g_dispatch(rdram, C(ctx), addr); });
}
void rtResumeDispatch(uint8_t *rdram, recomp_abi_ctx *ctx, uint32_t addr) {
  guarded([&] { g_resumeDispatch(rdram, C(ctx), addr); });
}
void rtRaise(recomp_abi_ctx *, uint32_t cause) {
  guarded([&] { throw CpuException(static_cast<ExceptionCause>(cause)); });
  std::abort(); // unreachable: guarded never returns from a throw
}
void rtSyscall(recomp_abi_ctx *ctx) {
  recomp_context *c = C(ctx);
  SYSCALL(c);
}
void rtPsyq(recomp_abi_ctx *ctx, const char *name) {
  guarded([&] { psyq_dispatch(name, C(ctx)); });
}
void rtDrain(recomp_abi_ctx *ctx, uint32_t resumePc) {
  guarded([&] {
    recomp_context *c = C(ctx);
    if (c->bios)
      runtimeBiosDrainPendingCallbacks(c->bios, resumePc);
  });
}
uint32_t rtHook(recomp_abi_ctx *ctx, uint32_t hook, uint32_t arg) {
  return guarded([&]() -> uint32_t { return gameHook(C(ctx), hook, arg); });
}

void rtTracePc(recomp_abi_ctx *ctx, uint32_t pc) {
  guarded([&] { PS1_PC_TRACE_HOOK(C(ctx), pc); });
}
void rtTraceFunction(recomp_abi_ctx *ctx, uint32_t pc) {
  guarded([&] { PS1_FUNCTION_TRACE_HOOK(C(ctx), pc); });
}
void rtTraceLoop(recomp_abi_ctx *ctx, uint32_t pc) {
  // The C++ macro keeps one counter per expansion; a guest PC names the
  // same backward branch here.
  static std::mutex mutex;
  static std::unordered_map<uint32_t, uint32_t> iterations;
  uint32_t count;
  {
    std::lock_guard<std::mutex> lock(mutex);
    count = ++iterations[pc];
  }
  if (count == (1u << 20))
    std::fprintf(stderr, "[LOOP] guest_pc=0x%08X sp=0x%08X drain_block_depth=%u\n",
                 pc, ctx->r[29], C(ctx)->callbackDrainBlockDepth);
}
void rtTraceIndirect(recomp_abi_ctx *ctx, uint32_t target) {
  guarded([&] { PS1_INDIRECT_TRACE_HOOK(C(ctx), target); });
}
void rtTraceIndirectReturn(recomp_abi_ctx *ctx, uint32_t ra, uint32_t target) {
  guarded([&] { PS1_INDIRECT_TRACE_RETURN_HOOK(C(ctx), ra, target); });
}
void rtFatal(recomp_abi_ctx *ctx, uint32_t code, uint32_t a, uint32_t b) {
  fatal(ctx ? C(ctx) : nullptr, code, a, b);
}
void rtLog(const char *message) {
  std::fputs(message ? message : "(null)", stderr);
  std::fflush(stderr);
}

uint32_t computeTraceFlags() {
  uint32_t flags = 0;
  if (ps1_dbg::instruction_trace_requested)
    flags |= RECOMP_TRACE_PC;
  if (ps1_dbg::function_trace_requested)
    flags |= RECOMP_TRACE_FUNCTION;
  if (ps1_dbg::loop_trace_requested)
    flags |= RECOMP_TRACE_LOOP;
  if (ps1_dbg::indirect_trace_requested)
    flags |= RECOMP_TRACE_INDIRECT;
  return flags;
}

template <class T> uint32_t fieldOffset(const recomp_context &probe,
                                        const T &field) {
  return uint32_t(reinterpret_cast<const char *>(&field) -
                  reinterpret_cast<const char *>(&probe));
}

recomp_rt_api buildApi() {
  static uint32_t traceFlags = computeTraceFlags();
  static const recomp_context probe{};
  recomp_rt_api api{};
  api.abi_version = RECOMP_ABI_VERSION;
  api.struct_size = sizeof(recomp_rt_api);
  api.off_native_resume_pc = fieldOffset(probe, probe.nativeResumePc);
  api.off_native_entry_pc = fieldOffset(probe, probe.nativeEntryPc);
  api.off_callback_drain_depth =
      fieldOffset(probe, probe.callbackDrainBlockDepth);
  api.pgxp_tracking_enabled =
      reinterpret_cast<const volatile uint8_t *>(&g_pgxpTrackingEnabled);
  api.trace_flags = &traceFlags;
  api.read8 = rtRead8;
  api.read16 = rtRead16;
  api.read32 = rtRead32;
  api.write8 = rtWrite8;
  api.write16 = rtWrite16;
  api.write32 = rtWrite32;
  api.lwl = rtLwl;
  api.lwr = rtLwr;
  api.swl = rtSwl;
  api.swr = rtSwr;
  api.pgxp_invalidate_gpr = rtPgxpInvalidate;
  api.pgxp_move_gpr = rtPgxpMove;
  api.pgxp_addiu = rtPgxpAddiu;
  api.pgxp_andi = rtPgxpAndi;
  api.pgxp_and = rtPgxpAnd;
  api.pgxp_or = rtPgxpOr;
  api.pgxp_load_word = rtPgxpLoadWord;
  api.pgxp_store_word = rtPgxpStoreWord;
  api.pgxp_mfc2 = rtPgxpMfc2;
  api.pgxp_mtc2 = rtPgxpMtc2;
  api.pgxp_lwc2 = rtPgxpLwc2;
  api.pgxp_swc2 = rtPgxpSwc2;
  api.gte_read_data = rtGteReadData;
  api.gte_write_data = rtGteWriteData;
  api.gte_read_control = rtGteReadControl;
  api.gte_write_control = rtGteWriteControl;
  api.gte_command = rtGteCommand;
  api.dispatch = rtDispatch;
  api.resume_dispatch = rtResumeDispatch;
  api.raise_exception = rtRaise;
  api.syscall = rtSyscall;
  api.psyq_call = rtPsyq;
  api.bios_drain_callbacks = rtDrain;
  api.game_hook = rtHook;
  api.trace_pc = rtTracePc;
  api.trace_function = rtTraceFunction;
  api.trace_loop = rtTraceLoop;
  api.trace_indirect = rtTraceIndirect;
  api.trace_indirect_return = rtTraceIndirectReturn;
  api.fatal = rtFatal;
  api.log = rtLog;
  return api;
}

} // namespace

void fatal(recomp_context *ctx, uint32_t code, uint32_t a, uint32_t b) {
  switch (code) {
  case RECOMP_FATAL_BAD_RESUME_PC:
    std::fprintf(stderr,
                 "[SaveState] invalid native resume PC 0x%08X in 0x%08X\n", b,
                 a);
    break;
  case RECOMP_FATAL_BAD_ENTRY_PC:
    std::fprintf(stderr,
                 "[Dispatch] invalid native entry PC 0x%08X in 0x%08X\n", b,
                 a);
    break;
  case RECOMP_FATAL_PRIVATE_CALL:
    std::fprintf(stderr,
                 "[DISPATCH] FATAL: private call 0x%08X in island 0x%08X "
                 "failed\n",
                 a, b);
    break;
  default:
    std::fprintf(stderr, "[RECOMP] FATAL %u: 0x%08X 0x%08X (ra=0x%08X)\n",
                 code, a, b, ctx ? ctx->r[31] : 0u);
    break;
  }
  std::fflush(stderr);
  std::abort();
}

uint32_t gameHook(recomp_context *c, uint32_t hook, uint32_t arg) {
  switch (hook) {
  case RECOMP_HOOK_MGS_TRY_DECOMPILED: return mgsTryDecompiled(c, arg);
  case RECOMP_HOOK_MGS_TRY_FAST_STAGE_SYNC: return mgsTryFastStageSync(c);
  case RECOMP_HOOK_MGS_ADJUST_PROJECTION: mgsAdjustProjection(c); return 0;
  case RECOMP_HOOK_MGS_BEFORE_ACT_CONTROL:
#if !defined(_WIN32)
    if (&mgsBeforeActControl != nullptr)
      mgsBeforeActControl(c);
#endif
    return 0;
  case RECOMP_HOOK_MGS_BEFORE_CHANNEL_UNIT: mgsBeforeChannelUnit(c); return 0;
  case RECOMP_HOOK_MGS_BEGIN_MESH_DIVIDE: mgsBeginMeshDivide(c); return 0;
  case RECOMP_HOOK_MGS_MESH_DIVIDE_COPY: mgsMeshDivideCopy(c); return 0;
  case RECOMP_HOOK_MGS_MESH_DIVIDE_GRID: mgsMeshDivideGrid(c); return 0;
  case RECOMP_HOOK_MGS_MESH_DIVIDE_PACKET: mgsMeshDividePacket(c); return 0;
  case RECOMP_HOOK_MGS_RELEASE_FAST_PCX_SCRATCH:
    mgsReleaseFastPcxScratch(c);
    return 0;
  case RECOMP_HOOK_MGS_TRY_DISC_CHANGE: return mgsTryDiscChange(c, arg);
  default: return 0;
  }
}

const recomp_rt_api &runtimeApi() {
  static const recomp_rt_api api = buildApi();
  return api;
}

void setDispatchHandlers(DispatchFn dispatch, DispatchFn resumeDispatch) {
  g_dispatch = dispatch ? dispatch : &recomp_dispatch;
  g_resumeDispatch = resumeDispatch ? resumeDispatch : &recomp_resume_dispatch;
}

recomp_abi_ctx *toAbi(recomp_context *ctx) {
  return reinterpret_cast<recomp_abi_ctx *>(static_cast<CPUContext *>(ctx));
}

recomp_context *fromAbi(recomp_abi_ctx *ctx) {
  return static_cast<recomp_context *>(reinterpret_cast<CPUContext *>(ctx));
}

void invoke(recomp_abi_fn fn, uint8_t *rdram, recomp_context *ctx) {
  Frame frame;
  frame.prev = t_top;
  frame.drainDepth = ctx->callbackDrainBlockDepth;
  t_top = &frame;
  if (RECOMP_SETJMP(frame.buf) == 0) {
    fn(rdram, toAbi(ctx));
    t_top = frame.prev;
    return;
  }
  t_top = frame.prev;
  ctx->callbackDrainBlockDepth = frame.drainDepth;
  std::exception_ptr pending = std::move(frame.pending);
  std::rethrow_exception(pending);
}

void *detachFrames() noexcept {
  Frame *frames = t_top;
  t_top = nullptr;
  return frames;
}

void restoreFrames(void *frames) noexcept {
  t_top = static_cast<Frame *>(frames);
}

void executeGteCommand(CPUContext *ctx, uint32_t instruction) {
  const bool sf = (instruction >> 19) & 1u;
  const bool lm = (instruction >> 10) & 1u;
  switch (instruction & 0x3Fu) {
  case 0x01: GTE::RTPS(ctx, sf, lm); break;
  case 0x06: GTE::NCLIP(ctx, sf, lm); break;
  case 0x0C: GTE::OP(ctx, sf, lm); break;
  case 0x10: GTE::DPCS(ctx, sf, lm); break;
  case 0x11: GTE::INTPL(ctx, sf, lm); break;
  case 0x12:
    GTE::MVMVA(ctx, uint8_t((instruction >> 17) & 3u),
               uint8_t((instruction >> 15) & 3u),
               uint8_t((instruction >> 13) & 3u), sf, lm);
    break;
  case 0x13: GTE::NCDS(ctx, sf, lm); break;
  case 0x14: GTE::CDP(ctx, sf, lm); break;
  case 0x16: GTE::NCDT(ctx, sf, lm); break;
  case 0x1B: GTE::NCCS(ctx, sf, lm); break;
  case 0x1C: GTE::CC(ctx, sf, lm); break;
  case 0x1E: GTE::NCS(ctx, sf, lm); break;
  case 0x20: GTE::NCT(ctx, sf, lm); break;
  case 0x28: GTE::SQR(ctx, sf, lm); break;
  case 0x29: GTE::DCPL(ctx, sf, lm); break;
  case 0x2A: GTE::DPCT(ctx, sf, lm); break;
  case 0x2D: GTE::AVSZ3(ctx, sf, lm); break;
  case 0x2E: GTE::AVSZ4(ctx, sf, lm); break;
  case 0x30: GTE::RTPT(ctx, sf, lm); break;
  case 0x3D: GTE::GPF(ctx, sf, lm); break;
  case 0x3E: GTE::GPL(ctx, sf, lm); break;
  case 0x3F: GTE::NCCT(ctx, sf, lm); break;
  default: break; // unknown opcodes are no-ops, as in the C++ emitter
  }
}

} // namespace ps1::abi
