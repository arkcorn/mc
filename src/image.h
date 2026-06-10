// Minimal PNG writer (RGB8, zlib "stored" blocks) -- no libpng needed.
#pragma once
#include <cstdint>
#include <string>

bool writePNG(const std::string& path, int w, int h, const uint8_t* rgb /* w*h*3, top-down */);
