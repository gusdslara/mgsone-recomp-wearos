/*
 * recomp_abi.h -- C ABI between the runtime and a game translation that is
 * generated and compiled on the player's own device ("bring your own ROM").
 *
 * The translation produced by ps1Recomp from the player's disc is plain C99
 * that includes only this header. It never links against runtime symbols:
 * everything it needs from the runtime (memory, PGXP, GTE, BIOS/HLE, dispatch,
 * tracing, logging) is reached through the function table `recomp_rt`, which
 * the runtime hands to `recomp_module_init`. That lets the runtime compile the
 * translation in memory with libtcc (no system headers, no libc, no dlopen),
 * cache the object, and relocate it into the running process.
 *
 * Exceptions: a runtime entry that would throw a C++ exception (BREAK, a
 * savestate reload, shutdown) does NOT unwind through translated frames,
 * which carry no unwind tables under TinyCC. The runtime records the
 * exception, longjmps back to the innermost C++ -> translation boundary
 * (ps1::abi::invoke) and rethrows it there. Consequently translated code must
 * not hold resources across a call into `recomp_rt`; it never does, since all
 * of its state lives in the guest context and guest memory.
 *
 * Versioning: RECOMP_ABI_VERSION changes whenever the layout of
 * recomp_abi_ctx, recomp_rt_api or recomp_abi_module changes or an existing
 * entry changes meaning. Appending entries to the end of recomp_rt_api keeps
 * the version but grows `struct_size`; a cached translation compiled against
 * an older table is rejected by the loader when the version differs.
 */
#ifndef PS1_RECOMP_ABI_H
#define PS1_RECOMP_ABI_H

#define RECOMP_ABI_VERSION 1u

/* TinyCC on the device has no system headers: keep the header freestanding
 * there. Host compilers (tests, desktop parity builds) use <stdint.h>. */
#if defined(__TINYC__) || defined(RECOMP_ABI_FREESTANDING)
typedef signed char int8_t;
typedef unsigned char uint8_t;
typedef signed short int16_t;
typedef unsigned short uint16_t;
typedef signed int int32_t;
typedef unsigned int uint32_t;
typedef signed long long int64_t;
typedef unsigned long long uint64_t;
#else
#include <stdint.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 * Guest CPU context, C view.
 *
 * Mirrors the leading, architectural part of ps1::CPUContext (the runtime
 * static_asserts every offset). Host-only fields that follow it (PGXP side
 * channels, provenance, memory/BIOS pointers, continuation tokens) are opaque
 * to translated code; the few it needs are reached through byte offsets
 * published in recomp_rt_api (see RECOMP_CTX_U32).
 * ------------------------------------------------------------------------- */
typedef struct recomp_abi_ctx {
  union {
    uint32_t r[32];
    struct {
      uint32_t r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11, r12, r13,
          r14, r15, r16, r17, r18, r19, r20, r21, r22, r23, r24, r25, r26, r27,
          r28, r29, r30, r31;
    };
  };
  uint32_t pc;
  uint32_t hi;
  uint32_t lo;
  uint32_t cop0[16];
  uint32_t cop2d[32];
  uint32_t cop2c[32];
  /* opaque host-only tail follows */
} recomp_abi_ctx;

/* A translated MIPS function. `rdram` is the 2 MB main RAM. */
typedef void (*recomp_abi_fn)(uint8_t *rdram, recomp_abi_ctx *ctx);

/* COP0 indices used by translated code. */
#define RECOMP_COP0_SR 12u
#define RECOMP_COP0_CAUSE 13u
#define RECOMP_COP0_EPC 14u

/* Exception causes accepted by recomp_rt_api.raise_exception. */
#define RECOMP_EXC_SYSCALL 0x08u
#define RECOMP_EXC_BREAK 0x09u
#define RECOMP_EXC_RESERVED 0x0Au
#define RECOMP_EXC_OVERFLOW 0x0Cu

/* Bits of *recomp_rt_api.trace_flags. Each is set once at startup from the
 * PS1_* diagnostic environment; the hot paths test one load and branch. */
#define RECOMP_TRACE_PC 0x1u       /* PS1_PC_TRACE / GTE / GPU triggers */
#define RECOMP_TRACE_FUNCTION 0x2u /* PS1_FUNCTION_TRACE */
#define RECOMP_TRACE_LOOP 0x4u     /* PS1_LOOP_TRACE */
#define RECOMP_TRACE_INDIRECT 0x8u /* PS1_INDIRECT_TRACE */

/* Fatal conditions reported through recomp_rt_api.fatal (does not return). */
#define RECOMP_FATAL_BAD_RESUME_PC 1u   /* a = function, b = resume pc */
#define RECOMP_FATAL_UNREACHABLE 2u     /* a = guest pc */
#define RECOMP_FATAL_PRIVATE_CALL 3u    /* a = target, b = range start */
#define RECOMP_FATAL_BAD_ENTRY_PC 4u    /* a = function, b = entry pc */

/* Game hooks: hand-written (decomp) code the translation calls at fixed
 * guest addresses. Ids are stable; unknown ids return 0 in the runtime. */
#define RECOMP_HOOK_MGS_TRY_DECOMPILED 1u      /* arg = pc; ret != 0: handled */
#define RECOMP_HOOK_MGS_TRY_FAST_STAGE_SYNC 2u /* ret != 0: handled */
#define RECOMP_HOOK_MGS_ADJUST_PROJECTION 3u
#define RECOMP_HOOK_MGS_BEFORE_ACT_CONTROL 4u
#define RECOMP_HOOK_MGS_BEFORE_CHANNEL_UNIT 5u
#define RECOMP_HOOK_MGS_BEGIN_MESH_DIVIDE 6u
#define RECOMP_HOOK_MGS_MESH_DIVIDE_COPY 7u
#define RECOMP_HOOK_MGS_MESH_DIVIDE_GRID 8u
#define RECOMP_HOOK_MGS_MESH_DIVIDE_PACKET 9u
#define RECOMP_HOOK_MGS_RELEASE_FAST_PCX_SCRATCH 10u
#define RECOMP_HOOK_MGS_TRY_DISC_CHANGE 11u    /* arg = pc; ret != 0: handled */
#define RECOMP_HOOK_COUNT 12u

/* ---------------------------------------------------------------------------
 * Runtime services, in a single table owned by the runtime.
 * ------------------------------------------------------------------------- */
typedef struct recomp_rt_api {
  uint32_t abi_version; /* RECOMP_ABI_VERSION of the runtime */
  uint32_t struct_size; /* sizeof(recomp_rt_api) of the runtime */

  /* Byte offsets of host-only uint32 fields of the context. */
  uint32_t off_native_resume_pc;
  uint32_t off_native_entry_pc;
  uint32_t off_callback_drain_depth;
  uint32_t reserved0;

  const volatile uint8_t *pgxp_tracking_enabled; /* nonzero: PGXP on */
  const volatile uint32_t *trace_flags;          /* RECOMP_TRACE_* */

  /* Guest memory (any segment, MMIO included). */
  uint32_t (*read8)(recomp_abi_ctx *ctx, uint32_t addr);
  uint32_t (*read16)(recomp_abi_ctx *ctx, uint32_t addr);
  uint32_t (*read32)(recomp_abi_ctx *ctx, uint32_t addr);
  void (*write8)(recomp_abi_ctx *ctx, uint32_t addr, uint32_t value);
  void (*write16)(recomp_abi_ctx *ctx, uint32_t addr, uint32_t value);
  void (*write32)(recomp_abi_ctx *ctx, uint32_t addr, uint32_t value);
  uint32_t (*lwl)(recomp_abi_ctx *ctx, uint32_t rt, uint32_t addr);
  uint32_t (*lwr)(recomp_abi_ctx *ctx, uint32_t rt, uint32_t addr);
  void (*swl)(recomp_abi_ctx *ctx, uint32_t rt, uint32_t addr);
  void (*swr)(recomp_abi_ctx *ctx, uint32_t rt, uint32_t addr);

  /* PGXP side channel (register numbers are 0..31). */
  void (*pgxp_invalidate_gpr)(recomp_abi_ctx *ctx, uint32_t reg);
  void (*pgxp_move_gpr)(recomp_abi_ctx *ctx, uint32_t dst, uint32_t src,
                        uint32_t value);
  void (*pgxp_addiu)(recomp_abi_ctx *ctx, uint32_t dst, uint32_t src,
                     int32_t imm16);
  void (*pgxp_andi)(recomp_abi_ctx *ctx, uint32_t dst, uint32_t src,
                    uint32_t imm16);
  void (*pgxp_and)(recomp_abi_ctx *ctx, uint32_t dst, uint32_t left,
                   uint32_t right);
  void (*pgxp_or)(recomp_abi_ctx *ctx, uint32_t dst, uint32_t left,
                  uint32_t right);
  uint32_t (*pgxp_load_word)(recomp_abi_ctx *ctx, uint32_t dst, uint32_t addr);
  void (*pgxp_store_word)(recomp_abi_ctx *ctx, uint32_t src, uint32_t addr,
                          uint32_t value);
  uint32_t (*pgxp_mfc2)(recomp_abi_ctx *ctx, uint32_t dst, uint32_t data_reg);
  void (*pgxp_mtc2)(recomp_abi_ctx *ctx, uint32_t data_reg, uint32_t src,
                    uint32_t value);
  void (*pgxp_lwc2)(recomp_abi_ctx *ctx, uint32_t data_reg, uint32_t addr);
  void (*pgxp_swc2)(recomp_abi_ctx *ctx, uint32_t data_reg, uint32_t addr);

  /* GTE. gte_command takes the raw COP2 instruction word (bits 0..24 carry
   * the opcode, sf, lm and the MVMVA operands); the runtime decodes it. */
  uint32_t (*gte_read_data)(recomp_abi_ctx *ctx, uint32_t reg);
  void (*gte_write_data)(recomp_abi_ctx *ctx, uint32_t reg, uint32_t value);
  uint32_t (*gte_read_control)(recomp_abi_ctx *ctx, uint32_t reg);
  void (*gte_write_control)(recomp_abi_ctx *ctx, uint32_t reg, uint32_t value);
  void (*gte_command)(recomp_abi_ctx *ctx, uint32_t instruction);

  /* Control flow. dispatch/resume_dispatch resolve any guest address
   * (translated function, overlay, BIOS vector, interpreter fallback). */
  void (*dispatch)(uint8_t *rdram, recomp_abi_ctx *ctx, uint32_t addr);
  void (*resume_dispatch)(uint8_t *rdram, recomp_abi_ctx *ctx, uint32_t addr);
  void (*raise_exception)(recomp_abi_ctx *ctx, uint32_t cause); /* noreturn */
  void (*syscall)(recomp_abi_ctx *ctx);
  void (*psyq_call)(recomp_abi_ctx *ctx, const char *name);
  void (*bios_drain_callbacks)(recomp_abi_ctx *ctx, uint32_t resume_pc);
  uint32_t (*game_hook)(recomp_abi_ctx *ctx, uint32_t hook, uint32_t arg);

  /* Diagnostics (only reached when the matching trace flag is set). */
  void (*trace_pc)(recomp_abi_ctx *ctx, uint32_t pc);
  void (*trace_function)(recomp_abi_ctx *ctx, uint32_t pc);
  void (*trace_loop)(recomp_abi_ctx *ctx, uint32_t pc);
  void (*trace_indirect)(recomp_abi_ctx *ctx, uint32_t target);
  void (*trace_indirect_return)(recomp_abi_ctx *ctx, uint32_t call_ra,
                                uint32_t target);
  void (*fatal)(recomp_abi_ctx *ctx, uint32_t code, uint32_t a,
                uint32_t b); /* noreturn */
  void (*log)(const char *message);
} recomp_rt_api;

/* ---------------------------------------------------------------------------
 * What a translation exports. The loader calls recomp_module_init once after
 * relocation and keeps the returned descriptor for dispatch.
 * ------------------------------------------------------------------------- */
typedef struct recomp_abi_entry {
  uint32_t addr; /* normalized KSEG0 guest address */
  recomp_abi_fn fn;
} recomp_abi_entry;

typedef struct recomp_abi_range {
  uint32_t start;
  uint32_t end;
} recomp_abi_range;

typedef struct recomp_abi_module {
  uint32_t abi_version; /* RECOMP_ABI_VERSION the translation was built for */
  uint32_t struct_size; /* sizeof(recomp_abi_module) of the translation */
  /* Tables sorted by ascending addr. */
  const recomp_abi_entry *functions;
  uint32_t function_count;
  const recomp_abi_entry *resume_points;
  uint32_t resume_count;
  const recomp_abi_entry *entry_aliases;
  uint32_t entry_alias_count;
  /* Interpreter-only islands, sorted by start; prefix_max_end[i] is the
   * maximum end among ranges[0..i]. */
  const recomp_abi_range *private_ranges;
  const uint32_t *private_prefix_max_end;
  uint32_t private_range_count;
  /* Overlay resolution against the bytes currently loaded in RAM. Returns 0
   * when no overlay owns `addr`. May be 0 when the game has no overlays. */
  recomp_abi_fn (*lookup_overlay)(const uint8_t *rdram, uint32_t addr,
                                  uint32_t resume);
  recomp_abi_fn start; /* entry point of the executable */
} recomp_abi_module;

#define RECOMP_ABI_MODULE_INIT "recomp_module_init"
typedef const recomp_abi_module *(*recomp_abi_module_init_fn)(
    const recomp_rt_api *rt);

#ifdef __cplusplus
} /* extern "C" */
#endif

/* ---------------------------------------------------------------------------
 * Helpers for translated code only. The translation defines the global
 * `recomp_rt` (set by recomp_module_init); every shard declares it extern.
 * ------------------------------------------------------------------------- */
#if !defined(__cplusplus) && !defined(RECOMP_ABI_NO_HELPERS)

extern const recomp_rt_api *recomp_rt;

#define RECOMP_CTX_U32(ctx, off) (*(uint32_t *)((char *)(ctx) + (off)))
#define RECOMP_NATIVE_RESUME_PC(ctx)                                           \
  RECOMP_CTX_U32(ctx, recomp_rt->off_native_resume_pc)
#define RECOMP_NATIVE_ENTRY_PC(ctx)                                            \
  RECOMP_CTX_U32(ctx, recomp_rt->off_native_entry_pc)
#define RECOMP_CALLBACK_DRAIN_DEPTH(ctx)                                       \
  RECOMP_CTX_U32(ctx, recomp_rt->off_callback_drain_depth)

#define MEM_READ8(ctx, addr) ((uint8_t)recomp_rt->read8((ctx), (addr)))
#define MEM_READ16(ctx, addr) ((uint16_t)recomp_rt->read16((ctx), (addr)))
#define MEM_READ32(ctx, addr) (recomp_rt->read32((ctx), (addr)))
#define MEM_WRITE8(ctx, addr, val) recomp_rt->write8((ctx), (addr), (val))
#define MEM_WRITE16(ctx, addr, val) recomp_rt->write16((ctx), (addr), (val))
#define MEM_WRITE32(ctx, addr, val) recomp_rt->write32((ctx), (addr), (val))
#define DO_LWL(ctx, rt, addr) recomp_rt->lwl((ctx), (rt), (addr))
#define DO_LWR(ctx, rt, addr) recomp_rt->lwr((ctx), (rt), (addr))
#define DO_SWL(ctx, rt, addr) recomp_rt->swl((ctx), (rt), (addr))
#define DO_SWR(ctx, rt, addr) recomp_rt->swr((ctx), (rt), (addr))

/* The disabled-PGXP check stays inline: it runs on almost every
 * instruction that writes a register. */
#define pgxp_invalidate_gpr(ctx, reg)                                          \
  do {                                                                         \
    if (*recomp_rt->pgxp_tracking_enabled && (reg) != 0)                       \
      recomp_rt->pgxp_invalidate_gpr((ctx), (reg));                            \
  } while (0)
#define pgxp_move_gpr(ctx, d, s, v) recomp_rt->pgxp_move_gpr((ctx), (d), (s), (v))
#define pgxp_addiu(ctx, d, s, imm) recomp_rt->pgxp_addiu((ctx), (d), (s), (imm))
#define pgxp_andi(ctx, d, s, imm) recomp_rt->pgxp_andi((ctx), (d), (s), (imm))
#define pgxp_and(ctx, d, l, r) recomp_rt->pgxp_and((ctx), (d), (l), (r))
#define pgxp_or(ctx, d, l, r) recomp_rt->pgxp_or((ctx), (d), (l), (r))
#define pgxp_load_word(ctx, d, addr) recomp_rt->pgxp_load_word((ctx), (d), (addr))
#define pgxp_store_word(ctx, s, addr, v)                                       \
  recomp_rt->pgxp_store_word((ctx), (s), (addr), (v))
#define pgxp_mfc2(ctx, d, reg) recomp_rt->pgxp_mfc2((ctx), (d), (reg))
#define pgxp_mtc2(ctx, reg, s, v) recomp_rt->pgxp_mtc2((ctx), (reg), (s), (v))
#define pgxp_lwc2(ctx, reg, addr) recomp_rt->pgxp_lwc2((ctx), (reg), (addr))
#define pgxp_swc2(ctx, reg, addr) recomp_rt->pgxp_swc2((ctx), (reg), (addr))

#define gte_read_data(ctx, reg) recomp_rt->gte_read_data((ctx), (reg))
#define gte_write_data(ctx, reg, v) recomp_rt->gte_write_data((ctx), (reg), (v))
#define gte_read_control(ctx, reg) recomp_rt->gte_read_control((ctx), (reg))
#define gte_write_control(ctx, reg, v)                                         \
  recomp_rt->gte_write_control((ctx), (reg), (v))
#define GTE_COMMAND(ctx, instruction) recomp_rt->gte_command((ctx), (instruction))

#define BREAK(ctx) recomp_rt->raise_exception((ctx), RECOMP_EXC_BREAK)
#define SYSCALL(ctx) recomp_rt->syscall(ctx)
#define COP0_RFE(ctx) /* NOP, as in the C++ translation */
#define RECOMP_FATAL(ctx, code, a, b) recomp_rt->fatal((ctx), (code), (a), (b))

/* Spelled the same in the C++ translation (ps1_runtime_macros.h), so config
 * instruction overrides and decomp bridges are written once for both. */
#define RECOMP_BIOS_DRAIN(ctx, pc) recomp_rt->bios_drain_callbacks((ctx), (pc))
#define RECOMP_GAME_HOOK(ctx, hook, arg)                                       \
  recomp_rt->game_hook((ctx), (hook), (arg))

/* Names the emitter uses for runtime entry points. */
#define recomp_dispatch(rdram, ctx, addr)                                      \
  recomp_rt->dispatch((rdram), (ctx), (addr))
#define recomp_resume_dispatch(rdram, ctx, addr)                               \
  recomp_rt->resume_dispatch((rdram), (ctx), (addr))
#define psyq_dispatch(name, ctx) recomp_rt->psyq_call((ctx), (name))

#define PS1_PC_TRACE_HOOK(ctx, addr)                                           \
  do {                                                                         \
    if (*recomp_rt->trace_flags & RECOMP_TRACE_PC)                             \
      recomp_rt->trace_pc((ctx), (uint32_t)(addr));                            \
  } while (0)
#define PS1_FUNCTION_TRACE_HOOK(ctx, addr)                                     \
  do {                                                                         \
    if (*recomp_rt->trace_flags & RECOMP_TRACE_FUNCTION)                       \
      recomp_rt->trace_function((ctx), (uint32_t)(addr));                      \
  } while (0)
#define PS1_LOOP_TRACE_HOOK(ctx, addr)                                         \
  do {                                                                         \
    if (*recomp_rt->trace_flags & RECOMP_TRACE_LOOP)                           \
      recomp_rt->trace_loop((ctx), (uint32_t)(addr));                          \
  } while (0)

#define PS1_INDIRECT_TRACE_HOOK(ctx, addr)                                     \
  do {                                                                         \
    if (*recomp_rt->trace_flags & RECOMP_TRACE_INDIRECT)                       \
      recomp_rt->trace_indirect((ctx), (uint32_t)(addr));                      \
  } while (0)

#define CALL_INDIRECT(ctx, addr)                                               \
  do {                                                                         \
    const uint32_t _indirect_addr = (uint32_t)(addr);                          \
    const uint32_t _indirect_ra = (ctx)->r[31];                                \
    const int _indirect_trace =                                                \
        (*recomp_rt->trace_flags & RECOMP_TRACE_INDIRECT) != 0;                \
    if (_indirect_trace)                                                       \
      recomp_rt->trace_indirect((ctx), _indirect_addr);                        \
    recomp_rt->dispatch(rdram, (ctx), _indirect_addr);                         \
    if (_indirect_trace)                                                       \
      recomp_rt->trace_indirect_return((ctx), _indirect_ra, _indirect_addr);   \
  } while (0)
#define JUMP_INDIRECT(ctx, addr)                                               \
  do {                                                                         \
    const uint32_t _indirect_addr = (uint32_t)(addr);                          \
    if (*recomp_rt->trace_flags & RECOMP_TRACE_INDIRECT)                       \
      recomp_rt->trace_indirect((ctx), _indirect_addr);                        \
    recomp_rt->dispatch(rdram, (ctx), _indirect_addr);                         \
    return;                                                                    \
  } while (0)

/* Replaces the C++ RAII recomp_callback_drain_guard. If the guarded call
 * leaves by exception, ps1::abi::invoke restores the depth it saw on entry. */
#define RECOMP_DRAIN_BLOCK_ENTER(ctx) (++RECOMP_CALLBACK_DRAIN_DEPTH(ctx))
#define RECOMP_DRAIN_BLOCK_LEAVE(ctx)                                          \
  do {                                                                         \
    if (RECOMP_CALLBACK_DRAIN_DEPTH(ctx) != 0)                                 \
      --RECOMP_CALLBACK_DRAIN_DEPTH(ctx);                                      \
  } while (0)

#endif /* helpers */

#endif /* PS1_RECOMP_ABI_H */
