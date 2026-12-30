#include "mgs_embedded_translation.h"

#include <dlfcn.h>

#include <mgsbyo/pipeline.h>
#include <runtime/recomp_abi_bridge.h>
#include <runtime/recomp_module_dispatch.h>

const recomp_abi_module *mgsLoadEmbeddedTranslation(const std::string &exeSha256,
                                                    std::string &reason) {
  reason.clear();
  void *library = dlopen("libmgsgame.so", RTLD_NOW | RTLD_LOCAL);
  if (library == nullptr)
    return nullptr; // a public build
  const auto identityOf = reinterpret_cast<mgs_embedded_identity_fn>(
      dlsym(library, MGS_EMBEDDED_IDENTITY_SYMBOL));
  const auto init = reinterpret_cast<recomp_abi_module_init_fn>(
      dlsym(library, MGS_EMBEDDED_INIT_SYMBOL));
  const auto refuse = [&](const char *why) -> const recomp_abi_module * {
    reason = why;
    dlclose(library);
    return nullptr;
  };
  if (identityOf == nullptr || init == nullptr)
    return refuse("not a translation library");
  const std::string identity = identityOf();
  if (identity != mgsbyo::translationIdentity(exeSha256, true) &&
      identity != mgsbyo::translationIdentity(exeSha256, false))
    return refuse("made from another disc or translator");
  const recomp_abi_module *module = init(&ps1::abi::runtimeApi());
  if (module == nullptr)
    return refuse("refused this runtime's ABI");
  if (const char *invalid = ps1::abi::validateModule(module))
    return refuse(invalid);
  return module;
}
