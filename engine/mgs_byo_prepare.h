#pragma once

// Bring your own ROM on the watch: turns the player's disc 1 into the game
// code this binary does not carry. First launch (or after an app update that
// changes the translator): translate in C, compile with libtcc into a sealed
// object cache, delete the intermediates, all behind a "Preparando o jogo"
// screen. Later launches check the seal and relocate the objects in memory.
// A personal build (./build-with-rom.sh) that carries the translation of this
// very disc skips all of it; with any other disc it prepares like the rest.

#include <memory>
#include <string>

#include <SDL3/SDL.h>

#include <runtime/recomp_abi.h>

/// Owns whatever keeps the game's code in memory.
using MgsTranslation = std::shared_ptr<const recomp_abi_module>;

/// Prepares (if needed) and loads the translation of `discPath` (.cue or
/// .bin of disc 1), then installs it as the dispatch target. Returns null
/// after showing the reason on screen when the disc cannot be prepared or
/// the player quits. Keep the result alive while the game runs.
MgsTranslation mgsPrepareTranslation(SDL_Renderer *renderer, const std::string &discPath);
