/* What libmgsgame.so exports (see mgs_embedded_translation.h). Everything else
 * in it, the player's translated game, keeps hidden visibility. */
#include <runtime/recomp_abi.h>

#ifndef MGS_EMBEDDED_IDENTITY
#error "MGS_EMBEDDED_IDENTITY: exe, options and translator the code was made from"
#endif

const recomp_abi_module *recomp_module_init(const recomp_rt_api *rt);

__attribute__((visibility("default"))) const char *mgs_embedded_identity(void) {
  return MGS_EMBEDDED_IDENTITY;
}

__attribute__((visibility("default"))) const recomp_abi_module *
mgs_embedded_module_init(const recomp_rt_api *rt) {
  return recomp_module_init(rt);
}

/* scripts/check-no-game-data.sh refuses any package that holds this text. */
__attribute__((visibility("default"), used)) const char mgs_personal_build_marker[] =
    "MGS-PERSONAL-BUILD: contains code translated from the player's own disc; do not distribute";
