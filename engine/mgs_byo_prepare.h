#pragma once

// Bring your own ROM on the watch: turns the player's disc 1 into the game
// code this binary does not carry. First launch (or after an app update that
// changes the translator): translate in C, compile with libtcc into a sealed
// object cache, delete the intermediates, all behind a "Preparando o jogo"
// screen. Later launches check the seal and relocate the objects in memory.

#include <memory>
#include <string>

#include <SDL3/SDL.h>

namespace mgsbyo {
class LoadedTranslation;
}

/// Prepares (if needed) and loads the translation of `discPath` (.cue or
/// .bin of disc 1), then installs it as the dispatch target. Returns null
/// after showing the reason on screen when the disc cannot be prepared or
/// the player quits. Keep the result alive while the game runs.
std::unique_ptr<mgsbyo::LoadedTranslation>
mgsPrepareTranslation(SDL_Renderer *renderer, const std::string &discPath);
