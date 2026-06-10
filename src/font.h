// Tiny built-in 5x7 bitmap font (ASCII 32..95; lowercase is mapped to
// uppercase when drawing). Rendered into a 128x32 texture, 16 glyphs per
// row in 8x8 cells.
#pragma once
#include <cstdint>

constexpr int FONT_TEX_W = 128;
constexpr int FONT_TEX_H = 32;
constexpr int FONT_CELL = 8;
constexpr int FONT_GLYPH_W = 5;
constexpr int FONT_GLYPH_H = 7;
constexpr int FONT_ADVANCE = 6;

void buildFontTexture(uint8_t* rgba /* FONT_TEX_W*FONT_TEX_H*4 */);

// uv cell (in pixels) for a character; returns false for unprintable chars
bool fontGlyphUV(char ch, int& px, int& py);
