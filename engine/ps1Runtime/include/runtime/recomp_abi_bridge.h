#pragma once
/**
 * @file recomp_abi_bridge.h
 * @brief C++ side of recomp_abi.h: builds the runtime service table and runs
 *        translated C code with C++ exceptions carried across it.
 *
 * Translated code compiled on the device by TinyCC has no unwind tables, so a
 * C++ exception must never unwind through it. Every service in the table
 * catches whatever the runtime throws, parks it in the innermost
 * invoke() frame and longjmps there; invoke() rethrows it in C++.
 * Only translated (C) frames lie between the throw site and the jump target,
 * and they own no resources.
 */

#include <cstdint>
#include <runtime/cpu_context.h>
#include <runtime/recomp_abi.h>

namespace ps1::abi {

/// The process-wide service table handed to recomp_module_init.
const recomp_rt_api &runtimeApi();

/// Where rt->dispatch / rt->resume_dispatch go. Defaults to the linked
/// recomp_dispatch / recomp_resume_dispatch; the translation loader replaces
/// them with its module-table dispatcher, tests with fixtures.
using DispatchFn = void (*)(uint8_t *rdram, recomp_context *ctx,
                            uint32_t addr);
void setDispatchHandlers(DispatchFn dispatch, DispatchFn resumeDispatch);

/// C view of the runtime context (same object, leading architectural part).
recomp_abi_ctx *toAbi(recomp_context *ctx);
recomp_context *fromAbi(recomp_abi_ctx *ctx);

/// Runs a translated function. Exceptions raised by runtime services while
/// it runs are rethrown here, after the callback-drain depth has been put
/// back to its value on entry (the C translation has no RAII guard).
void invoke(recomp_abi_fn fn, uint8_t *rdram, recomp_context *ctx);

/// Kernel-thread fibers each own a native stack, hence their own chain of
/// invoke() frames. The fiber switch detaches the chain before swapping
/// stacks and restores it once control comes back.
void *detachFrames() noexcept;
void restoreFrames(void *frames) noexcept;

/// Decodes a COP2 command word and runs the matching GTE operation.
void executeGteCommand(CPUContext *ctx, uint32_t instruction);

} // namespace ps1::abi
