// recompiled_out_stub.cpp -- the build without a linked game translation
//
// Bring your own ROM: release builds carry no translation of the game. The
// player's device generates one in C and compiles it with libtcc; the loader
// installs its tables (ps1::abi::installModule) and these entry points
// dispatch over them. Without an installed module (CI, unit tests) every
// call is a no-op, as before.
//
// A desktop C++ translation (`ps1Recomp <config.toml> recompiled_out.cpp`)
// replaces this file and brings its own dispatcher.

#include <cstdint>
#include <runtime/cpu_context.h>
#include <runtime/recomp_module_dispatch.h>

void recomp_init_dispatch_table() {
    // Tables come sorted from the loaded module; nothing to build.
}

void recomp_dispatch(uint8_t* rdram, recomp_context* ctx, uint32_t addr) {
    ps1::abi::moduleDispatch(rdram, ctx, addr);
}

void recomp_resume_dispatch(uint8_t* rdram, recomp_context* ctx, uint32_t addr) {
    ps1::abi::moduleResumeDispatch(rdram, ctx, addr);
}

void recomp_resume_dispatch(uint8_t* /*rdram*/, recomp_context* /*ctx*/, uint32_t /*addr*/) {
    // no-op: no game loaded (resume after a kernel thread switch or savestate)
}
