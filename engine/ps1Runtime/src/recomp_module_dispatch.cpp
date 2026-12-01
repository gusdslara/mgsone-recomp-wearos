// recomp_module_dispatch.cpp -- recomp_dispatch over a loaded C translation.
//
// Mirrors the policy ps1Recomp emits for a linked C++ translation
// (dispatch_emitter.cpp and the resume dispatcher in recompiler.cpp); only
// the lookups differ: binary search over the module's sorted tables instead
// of hash maps built at startup. Every call into translated code goes through
// ps1::abi::invoke so runtime exceptions cross the C frames safely.

#include <runtime/recomp_module_dispatch.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>

#include <runtime/bios_access.h>
#include <runtime/mips_interpreter.h>
#include <runtime/recomp_abi_bridge.h>

namespace ps1::abi {
namespace {

std::atomic<const recomp_abi_module *> g_module{nullptr};

uint32_t ramWord(const uint8_t *rdram, uint32_t phys) {
  return uint32_t(rdram[phys]) | (uint32_t(rdram[phys + 1]) << 8) |
         (uint32_t(rdram[phys + 2]) << 16) | (uint32_t(rdram[phys + 3]) << 24);
}

// Private labels inside a compiled body: the latest containing range wins
// (nested analyzer ranges select the most specific owner).
bool tryPrivateLabel(const recomp_abi_module &m, uint8_t *rdram,
                     recomp_context *ctx, uint32_t normalized) {
  uint32_t low = 0, high = m.private_range_count;
  while (low < high) {
    const uint32_t middle = low + (high - low) / 2;
    if (m.private_ranges[middle].start <= normalized)
      low = middle + 1;
    else
      high = middle;
  }
  for (uint32_t i = low; i-- > 0;) {
    const recomp_abi_range &range = m.private_ranges[i];
    if (normalized < range.end) {
      if (!ps1::mips::interpretStaticPrivateCall(rdram, ctx, normalized,
                                                 range.start, range.end))
        std::abort();
      return true;
    }
    if (i == 0 || m.private_prefix_max_end[i - 1] <= normalized)
      break;
  }
  return false;
}

bool permissive() {
  static const bool value = [] {
    const char *e = std::getenv("PS1_DISPATCH_PERMISSIVE");
    return e && e[0] != '\0' && std::strcmp(e, "0") != 0;
  }();
  return value;
}

[[noreturn]] void unmapped(const uint8_t *rdram, const recomp_context *ctx,
                           uint32_t addr, uint32_t phys) {
  std::fprintf(stderr,
               "[DISPATCH] FATAL: unmapped call to 0x%08X (RA=0x%08X, "
               "phys=0x%08X)\n"
               "           a0=0x%08X a1=0x%08X a3=0x%08X s0=0x%08X "
               "s5=0x%08X s6=0x%08X s7=0x%08X gp=0x%08X sp=0x%08X "
               "fp=0x%08X\n"
               "           This address was never emitted by the "
               "recompiler.\n"
               "           Set PS1_DISPATCH_PERMISSIVE=1 to log and continue "
               "instead.\n",
               addr, ctx->r[31], phys, ctx->r[4], ctx->r[5], ctx->r[7],
               ctx->r[16], ctx->r[21], ctx->r[22], ctx->r[23], ctx->r[28],
               ctx->r[29], ctx->r[30]);
  const uint32_t spPhys = ctx->r[29] & 0x1FFFFFu;
  if (spPhys <= 0x1FFFE0u)
    std::fprintf(stderr,
                 "           [sp+00..1C] %08X %08X %08X %08X %08X %08X %08X "
                 "%08X\n",
                 ramWord(rdram, spPhys), ramWord(rdram, spPhys + 4),
                 ramWord(rdram, spPhys + 8), ramWord(rdram, spPhys + 12),
                 ramWord(rdram, spPhys + 16), ramWord(rdram, spPhys + 20),
                 ramWord(rdram, spPhys + 24), ramWord(rdram, spPhys + 28));
  std::fflush(stderr);
  std::abort();
}

void logUnknown(const recomp_context *ctx, uint32_t addr, uint32_t phys) {
  static std::mutex mutex;
  static std::unordered_map<uint32_t, uint32_t> hits;
  std::lock_guard lock(mutex);
  uint32_t &count = hits[addr];
  if (count < 5)
    std::fprintf(stderr,
                 "[DISPATCH] Unknown target: 0x%08X (RA=0x%08X, phys=0x%08X)\n",
                 addr, ctx->r[31], phys);
  else if (count == 5)
    std::fprintf(stderr,
                 "[DISPATCH] Unknown target: 0x%08X -- suppressing further "
                 "logs\n",
                 addr);
  ++count;
}

bool sortedEntries(const recomp_abi_entry *table, uint32_t count) {
  if (count != 0 && table == nullptr)
    return false;
  for (uint32_t i = 0; i < count; ++i) {
    if (table[i].fn == nullptr)
      return false;
    if (i > 0 && table[i - 1].addr >= table[i].addr)
      return false;
  }
  return true;
}

} // namespace

void installModule(const recomp_abi_module *module) {
  g_module.store(module, std::memory_order_release);
}

const recomp_abi_module *installedModule() {
  return g_module.load(std::memory_order_acquire);
}

recomp_abi_fn findEntry(const recomp_abi_entry *table, uint32_t count,
                        uint32_t addr) {
  uint32_t low = 0, high = count;
  while (low < high) {
    const uint32_t middle = low + (high - low) / 2;
    if (table[middle].addr < addr)
      low = middle + 1;
    else
      high = middle;
  }
  return (low < count && table[low].addr == addr) ? table[low].fn : nullptr;
}

const char *validateModule(const recomp_abi_module *m) {
  if (m == nullptr)
    return "no module";
  if (m->abi_version != RECOMP_ABI_VERSION)
    return "ABI version mismatch";
  if (m->struct_size < sizeof(recomp_abi_module))
    return "module descriptor too small";
  if (!sortedEntries(m->functions, m->function_count))
    return "function table not sorted";
  if (!sortedEntries(m->resume_points, m->resume_count))
    return "resume table not sorted";
  if (!sortedEntries(m->entry_aliases, m->entry_alias_count))
    return "entry alias table not sorted";
  if (m->private_range_count != 0 &&
      (m->private_ranges == nullptr || m->private_prefix_max_end == nullptr))
    return "private ranges missing";
  uint32_t prefix = 0;
  for (uint32_t i = 0; i < m->private_range_count; ++i) {
    const recomp_abi_range &range = m->private_ranges[i];
    if (range.start >= range.end ||
        (i > 0 && m->private_ranges[i - 1].start > range.start))
      return "private ranges not sorted";
    prefix = range.end > prefix ? range.end : prefix;
    if (m->private_prefix_max_end[i] != prefix)
      return "private range prefix inconsistent";
  }
  if (m->start == nullptr)
    return "no entry point";
  return nullptr;
}

void moduleDispatch(uint8_t *rdram, recomp_context *ctx, uint32_t addr) {
  const recomp_abi_module *m = installedModule();
  if (m == nullptr)
    return;

  // Compatibility-interpreter exits are architectural tail transfers: keep
  // resolving them in this frame (see dispatch_emitter.cpp).
  uint32_t deferredTailHops = 0;
  auto continueDeferredTail = [&]() {
    uint32_t target = 0;
    if (!ps1::mips::takeDeferredTailDispatch(target))
      return false;
    if (++deferredTailHops > 1'000'000u) {
      std::fprintf(stderr,
                   "[DISPATCH] FATAL: interpreter tail chain exceeded one "
                   "million transfers at 0x%08X\n",
                   target);
      std::abort();
    }
    addr = target;
    return true;
  };

  for (;;) {
    if (addr == 0) [[unlikely]] {
      static std::atomic<bool> warned{false};
      if (!warned.exchange(true))
        std::fprintf(stderr,
                     "[DISPATCH] null addr suppressed (startup transient, "
                     "RA=0x%08X)\n",
                     ctx->r[31]);
      return;
    }

    if (m->lookup_overlay != nullptr) {
      if (recomp_abi_fn overlay = m->lookup_overlay(rdram, addr, 0)) {
        invoke(overlay, rdram, ctx);
        if (continueDeferredTail())
          continue;
        return;
      }
    }

    if (recomp_abi_fn fn = findEntry(m->functions, m->function_count, addr)) {
      invoke(fn, rdram, ctx);
      if (continueDeferredTail())
        continue;
      return;
    }

    const uint32_t phys = addr & 0x1FFFFFFFu;
    const uint32_t normalized = phys | 0x80000000u;
    if (normalized != addr) {
      if (recomp_abi_fn fn =
              findEntry(m->functions, m->function_count, normalized)) {
        invoke(fn, rdram, ctx);
        if (continueDeferredTail())
          continue;
        return;
      }
    }

    // Native entry aliases: re-enter the one compiled owner at that label.
    if (recomp_abi_fn fn =
            findEntry(m->entry_aliases, m->entry_alias_count, normalized)) {
      ctx->nativeEntryPc = normalized;
      invoke(fn, rdram, ctx);
      if (continueDeferredTail())
        continue;
      return;
    }

    if (tryPrivateLabel(*m, rdram, ctx, normalized)) {
      if (continueDeferredTail())
        continue;
      return;
    }

    if (ctx->bios) {
      // BIOS entry points (A0, B0, C0 -- any KSEG mirror).
      if (phys == 0xA0) { ps1::runtimeBiosExecuteA0(ctx->bios); return; }
      if (phys == 0xB0) { ps1::runtimeBiosExecuteB0(ctx->bios); return; }
      if (phys == 0xC0) { ps1::runtimeBiosExecuteC0(ctx->bios); return; }
      // BIOS table sentinels (A0:xx / B0:xx / C0:xx).
      if (phys >= 0xB000 && phys < 0xB100) {
        ctx->r[9] = phys & 0xFF;
        ps1::runtimeBiosExecuteB0(ctx->bios);
        return;
      }
      if (phys >= 0xC000 && phys < 0xC100) {
        ctx->r[9] = phys & 0xFF;
        ps1::runtimeBiosExecuteC0(ctx->bios);
        return;
      }
      if (phys >= 0xA000 && phys < 0xA100) {
        ctx->r[9] = phys & 0xFF;
        ps1::runtimeBiosExecuteA0(ctx->bios);
        return;
      }
    }

    // Empty `jr $ra; nop` trampoline in RAM: a no-op return. A non-NOP delay
    // slot is guest work and falls through to the interpreter.
    if (phys + 8u <= 0x200000u && ramWord(rdram, phys) == 0x03E00008u &&
        ramWord(rdram, phys + 4) == 0u)
      return;

    // Heap-loaded native code (opt-in, range/shape checked by the runtime).
    if (phys < 0x200000u && ps1::mips::interpretDynamicCall(rdram, ctx, addr)) {
      if (continueDeferredTail())
        continue;
      return;
    }

    if (!permissive())
      unmapped(rdram, ctx, addr, phys);
    logUnknown(ctx, addr, phys);
    return;
  }
}

void moduleResumeDispatch(uint8_t *rdram, recomp_context *ctx, uint32_t addr) {
  const recomp_abi_module *m = installedModule();
  if (m == nullptr)
    return;
  const uint32_t normalized = (addr & 0x1FFFFFFFu) | 0x80000000u;
  if (m->lookup_overlay != nullptr) {
    if (recomp_abi_fn fn = m->lookup_overlay(rdram, normalized, 1)) {
      ctx->nativeResumePc = normalized;
      invoke(fn, rdram, ctx);
      return;
    }
  }
  recomp_abi_fn fn = findEntry(m->resume_points, m->resume_count, normalized);
  if (fn == nullptr) {
    std::fprintf(stderr,
                 "[SaveState] FATAL: no native continuation for 0x%08X\n",
                 normalized);
    std::abort();
  }
  ctx->nativeResumePc = normalized;
  invoke(fn, rdram, ctx);
}

} // namespace ps1::abi
