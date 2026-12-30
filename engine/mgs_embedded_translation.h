#pragma once

// Personal builds (./build-with-rom.sh) carry the translation of the player's
// own disc already compiled by the NDK's Clang, in a library of its own,
// libmgsgame.so. Public builds have no such library: nothing here finds one
// and the device prepares the game itself (mgs_byo_prepare.cpp).

#include <string>

#include <runtime/recomp_abi.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Exported by libmgsgame.so (engine/mgs_embedded_module.c).
#define MGS_EMBEDDED_IDENTITY_SYMBOL "mgs_embedded_identity"
#define MGS_EMBEDDED_INIT_SYMBOL "mgs_embedded_module_init"
typedef const char *(*mgs_embedded_identity_fn)(void);

#ifdef __cplusplus
}
#endif

/// The embedded translation when this app carries one made from exactly this
/// disc by exactly this translator (`exeSha256`: SLUS_005.94 as read from the
/// player's disc now). Null otherwise, with the reason in `reason`; empty when
/// there is simply no embedded translation. The code stays loaded for good.
const recomp_abi_module *mgsLoadEmbeddedTranslation(const std::string &exeSha256,
                                                    std::string &reason);
