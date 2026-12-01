/* A miniature C translation written against recomp_abi.h only, the way
 * ps1Recomp will emit one. It is compiled as C by the host compiler here; on
 * the device the same source goes through libtcc. Freestanding on purpose:
 * no header other than the ABI. */
#define RECOMP_ABI_FREESTANDING 1
#include <runtime/recomp_abi.h>

const recomp_rt_api *recomp_rt;

/* r2 = word at r4 + r5; store it to r4 + 4; PGXP and trace hooks as emitted. */
static void fx_load_add_store(uint8_t *rdram, recomp_abi_ctx *ctx) {
  (void)rdram;
  PS1_FUNCTION_TRACE_HOOK(ctx, 0x80010000u);
  PS1_PC_TRACE_HOOK(ctx, 0x80010000u);
  pgxp_invalidate_gpr(ctx, 2);
  ctx->r2 = MEM_READ32(ctx, ctx->r4) + ctx->r5;
  PS1_PC_TRACE_HOOK(ctx, 0x80010004u);
  MEM_WRITE32(ctx, ctx->r4 + 4, ctx->r2);
  MEM_WRITE16(ctx, ctx->r4 + 8, 0xBEEFu);
  MEM_WRITE8(ctx, ctx->r4 + 10, 0x7Fu);
  ctx->r3 = MEM_READ16(ctx, ctx->r4 + 8) | ((uint32_t)MEM_READ8(ctx, ctx->r4 + 10) << 16);
}

/* BREAK must leave through the runtime; the store after it never happens. */
static void fx_break(uint8_t *rdram, recomp_abi_ctx *ctx) {
  (void)rdram;
  ctx->r2 = 0x1111u;
  BREAK(ctx);
  ctx->r2 = 0xDEADu;
}

/* Drain-blocked indirect call whose callee breaks: the exception crosses
 * C -> runtime -> C -> runtime and the drain depth must be restored. */
static void fx_guarded_indirect(uint8_t *rdram, recomp_abi_ctx *ctx) {
  RECOMP_DRAIN_BLOCK_ENTER(ctx);
  ctx->r[31] = 0x80020008u;
  CALL_INDIRECT(ctx, ctx->r25);
  RECOMP_DRAIN_BLOCK_LEAVE(ctx);
  ctx->r2 = 0xDEADu;
}

/* Native resume token, read and consumed as the emitter's prologue does. */
static void fx_resume(uint8_t *rdram, recomp_abi_ctx *ctx) {
  (void)rdram;
  if (RECOMP_NATIVE_RESUME_PC(ctx) != 0) {
    ctx->r3 = RECOMP_NATIVE_RESUME_PC(ctx);
    RECOMP_NATIVE_RESUME_PC(ctx) = 0;
  }
  ctx->r4 = RECOMP_NATIVE_ENTRY_PC(ctx);
}

/* Unaligned and GTE paths. */
static void fx_misc(uint8_t *rdram, recomp_abi_ctx *ctx) {
  (void)rdram;
  ctx->r8 = DO_LWL(ctx, ctx->r8, ctx->r4 + 3);
  ctx->r8 = DO_LWR(ctx, ctx->r8, ctx->r4 + 0);
  DO_SWL(ctx, ctx->r9, ctx->r4 + 0x13);
  DO_SWR(ctx, ctx->r9, ctx->r4 + 0x10);
  gte_write_data(ctx, 12, ctx->r10); /* SXY0 */
  gte_write_data(ctx, 13, ctx->r11); /* SXY1 */
  gte_write_data(ctx, 14, ctx->r12); /* SXY2 */
  GTE_COMMAND(ctx, 0x4A000006u);      /* NCLIP */
  ctx->r13 = gte_read_data(ctx, 24); /* MAC0 */
  gte_write_control(ctx, 26, 0x123u);
  ctx->r14 = gte_read_control(ctx, 26);
  SYSCALL(ctx);
}

static const recomp_abi_entry fx_functions[] = {
    {0x80010000u, fx_load_add_store},
    {0x80010100u, fx_break},
    {0x80010200u, fx_guarded_indirect},
    {0x80010300u, fx_resume},
    {0x80010400u, fx_misc},
};

static recomp_abi_module fx_module;

const recomp_abi_module *recomp_module_init(const recomp_rt_api *rt) {
  if (rt->abi_version != RECOMP_ABI_VERSION ||
      rt->struct_size < sizeof(recomp_rt_api))
    return 0;
  recomp_rt = rt;
  fx_module.abi_version = RECOMP_ABI_VERSION;
  fx_module.struct_size = sizeof(recomp_abi_module);
  fx_module.functions = fx_functions;
  fx_module.function_count = sizeof(fx_functions) / sizeof(fx_functions[0]);
  fx_module.start = fx_load_add_store;
  return &fx_module;
}
