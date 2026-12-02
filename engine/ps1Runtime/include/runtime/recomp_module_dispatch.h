#pragma once
/**
 * @file recomp_module_dispatch.h
 * @brief Dispatch over the tables of a translation loaded at run time.
 *
 * A C++ translation linked into the binary brings its own recomp_dispatch.
 * A C translation compiled on the player's device only exports sorted tables
 * (recomp_abi_module); this is the same dispatcher policy over those tables:
 * overlays, direct and KSEG-normalized lookup, entry aliases, private labels,
 * BIOS vectors and sentinels, empty JR RA trampolines, heap code, and the
 * fatal diagnostic for anything the recompiler never emitted.
 */

#include <cstdint>
#include <runtime/cpu_context.h>
#include <runtime/recomp_abi.h>

namespace ps1::abi {

/// Makes `module` the translation every dispatch goes to (null removes it).
/// The tables must stay valid until replaced.
void installModule(const recomp_abi_module *module);
const recomp_abi_module *installedModule();

/// recomp_dispatch / recomp_resume_dispatch for the installed module.
/// Without a module both are no-ops, like the build without a translation.
void moduleDispatch(uint8_t *rdram, recomp_context *ctx, uint32_t addr);
void moduleResumeDispatch(uint8_t *rdram, recomp_context *ctx, uint32_t addr);

/// Table lookup (exact address); null when absent.
recomp_abi_fn findEntry(const recomp_abi_entry *table, uint32_t count,
                        uint32_t addr);

/// Checks what the dispatcher relies on: ascending, duplicate-free tables
/// and a consistent private-range prefix. Returns null or the reason.
const char *validateModule(const recomp_abi_module *module);

} // namespace ps1::abi
