#pragma once

#include <cstdio>
#include <cstdlib>
#include <string>

#include "GameBench.h"

// Stores what a game shows, for people to look at, if GAME_PICTURES names a folder.
inline void savePicture(GameBench& bench, const char* name) {
  const char* folder = std::getenv("GAME_PICTURES");
  if (!folder) return;
  bench.draw();
  FILE* file = std::fopen((std::string(folder) + "/" + name + ".ppm").c_str(), "wb");
  if (!file) return;
  std::fprintf(file, "P6\n%d %d\n255\n", bench.session.width(), bench.session.height());
  for (const uint16_t pixel : bench.pixels) {
    const uint8_t color[] = {static_cast<uint8_t>((pixel >> 11) * 255 / 31), static_cast<uint8_t>((pixel >> 5 & 63) * 255 / 63), static_cast<uint8_t>((pixel & 31) * 255 / 31)};
    std::fwrite(color, 1, 3, file);
  }
  std::fclose(file);
}
