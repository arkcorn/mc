#include "ui.h"
#include "renderer.h"
#include "textures.h"
#include "worldgen.h"
#include <cmath>

namespace {

uint32_t shadeColor(float f, uint8_t tint[3], uint8_t alpha = 255) {
    auto ch = [&](int c) { return (uint32_t)std::min(255.0f, c * f); };
    return (ch(tint[0]) << 24) | (ch(tint[1]) << 16) | (ch(tint[2]) << 8) | alpha;
}

void tileUVRect(int tile, float uv[4][2]) {
    float u0 = (float)((tile % ATLAS_TILES) * TILE_PX);
    float v0 = (float)((tile / ATLAS_TILES) * TILE_PX);
    uv[0][0] = u0; uv[0][1] = v0 + TILE_PX;
    uv[1][0] = u0 + TILE_PX; uv[1][1] = v0 + TILE_PX;
    uv[2][0] = u0 + TILE_PX; uv[2][1] = v0;
    uv[3][0] = u0; uv[3][1] = v0;
}

}  // namespace

float GameUI::uiScale(int fbh) const { return std::max(2.0f, std::floor(fbh / 320.0f)); }

void GameUI::drawBlockIcon(Renderer& r, uint8_t id, float x, float y, float size) {
    if (id == B_AIR) return;
    const BlockDef& def = blockDef(id);

    uint8_t white[3] = {255, 255, 255};
    uint8_t topTint[3] = {255, 255, 255}, allTint[3] = {255, 255, 255};
    if (def.tint == TINT_GRASS) biomeGrassColor(BIOME_PLAINS, topTint);
    if (def.tint == TINT_FOLIAGE) biomeFoliageColor(BIOME_PLAINS, allTint);
    if (def.tint == TINT_BIRCH) { allTint[0] = 128; allTint[1] = 167; allTint[2] = 85; }
    if (def.tint == TINT_SPRUCE) { allTint[0] = 97; allTint[1] = 153; allTint[2] = 119; }

    if (def.geom == GEOM_CROSS || def.geom == GEOM_TORCH || def.geom == GEOM_LIQUID) {
        float uv[4][2];
        tileUVRect(def.tiles[0], uv);
        uint8_t* t = (def.tint == TINT_GRASS) ? topTint : allTint;
        float xy[4][2] = {{x, y + size}, {x + size, y + size}, {x + size, y}, {x, y}};
        r.uiQuad4(r.texAtlas, ATLAS_PX, ATLAS_PX, xy, uv, shadeColor(1.0f, t));
        return;
    }

    // isometric cube: top / left / right faces
    float s = size, hw = s * 0.5f, qh = s * 0.25f;
    float topXY[4][2] = {{x, y + qh}, {x + hw, y + s * 0.5f}, {x + s, y + qh}, {x + hw, y}};
    float leftXY[4][2] = {{x, y + qh}, {x + hw, y + s * 0.5f}, {x + hw, y + s}, {x, y + s * 0.75f}};
    float rightXY[4][2] = {{x + hw, y + s * 0.5f}, {x + s, y + qh}, {x + s, y + s * 0.75f}, {x + hw, y + s}};
    float uvT[4][2], uvL[4][2], uvR[4][2];
    tileUVRect(def.tiles[2], uvT);
    tileUVRect(def.tiles[4], uvL);
    tileUVRect(def.tiles[0], uvR);

    bool leaves = blockIsLeaves(id);
    uint8_t* tT = (def.tint == TINT_GRASS || leaves) ? (def.tint == TINT_GRASS ? topTint : allTint) : white;
    uint8_t* tS = leaves ? allTint : white;
    // reorder top quad to map uv sensibly
    float topQ[4][2] = {{topXY[3][0], topXY[3][1]}, {topXY[2][0], topXY[2][1]},
                        {topXY[1][0], topXY[1][1]}, {topXY[0][0], topXY[0][1]}};
    r.uiQuad4(r.texAtlas, ATLAS_PX, ATLAS_PX, topQ, uvT, shadeColor(1.0f, tT));
    float leftQ[4][2] = {{leftXY[3][0], leftXY[3][1]}, {leftXY[2][0], leftXY[2][1]},
                         {leftXY[1][0], leftXY[1][1]}, {leftXY[0][0], leftXY[0][1]}};
    r.uiQuad4(r.texAtlas, ATLAS_PX, ATLAS_PX, leftQ, uvL, shadeColor(0.65f, tS));
    float rightQ[4][2] = {{rightXY[3][0], rightXY[3][1]}, {rightXY[2][0], rightXY[2][1]},
                          {rightXY[1][0], rightXY[1][1]}, {rightXY[0][0], rightXY[0][1]}};
    r.uiQuad4(r.texAtlas, ATLAS_PX, ATLAS_PX, rightQ, uvR, shadeColor(0.82f, tS));
}

void GameUI::drawHotbar(Renderer& r) {
    float sc = uiScale(r.fbh);
    float slot = 20 * sc;
    float w = 9 * slot + 2 * sc;
    float x0 = (r.fbw - w) * 0.5f, y0 = r.fbh - slot - 4 * sc;

    r.uiRect(x0 - sc, y0 - sc, w + 2 * sc, slot + 2 * sc + 2 * sc, 0x000000B0u);
    for (int i = 0; i < 9; i++) {
        float x = x0 + i * slot + sc;
        r.uiRect(x, y0, slot - 2 * sc, slot, 0x8B8B8B30u);
        drawBlockIcon(r, hotbar[i], x + 2 * sc, y0 + 2 * sc, slot - 6 * sc);
    }
    // selection frame
    float x = x0 + sel * slot - sc;
    float t = sc;
    uint32_t white = 0xFFFFFFE0u;
    r.uiRect(x, y0 - 2 * sc, slot + 2 * sc, t, white);
    r.uiRect(x, y0 + slot + sc - t, slot + 2 * sc, t, white);
    r.uiRect(x, y0 - 2 * sc, t, slot + 3 * sc, white);
    r.uiRect(x + slot + sc, y0 - 2 * sc, t, slot + 3 * sc, white);
}

void GameUI::layoutPicker(Renderer& r) {
    pickerCells.clear();
    float sc = uiScale(r.fbh);
    int cols = 9;
    std::vector<uint8_t> ids;
    for (int i = 1; i < BLOCK_COUNT; i++)
        if (BLOCKS[i].inPicker) ids.push_back((uint8_t)i);
    int rows = ((int)ids.size() + cols - 1) / cols;
    float cell = 24 * sc;
    float w = cols * cell, h = rows * cell;
    float x0 = (r.fbw - w) * 0.5f, y0 = (r.fbh - h) * 0.5f;
    for (size_t i = 0; i < ids.size(); i++) {
        float x = x0 + (i % cols) * cell, y = y0 + (i / cols) * cell;
        pickerCells.push_back({ids[i], x, y, cell});
    }
}

std::string GameUI::drawPicker(Renderer& r, double mx, double my) {
    layoutPicker(r);
    float sc = uiScale(r.fbh);
    r.uiRect(0, 0, (float)r.fbw, (float)r.fbh, 0x00000088u);

    if (pickerCells.empty()) return "";
    float x0 = pickerCells[0].x, y0 = pickerCells[0].y;
    float cell = pickerCells[0].size;
    float w = 9 * cell;
    float rows = std::ceil(pickerCells.size() / 9.0f);
    float h = rows * cell;
    r.uiRect(x0 - 6 * sc, y0 - 16 * sc, w + 12 * sc, h + 26 * sc, 0x2B2B2BE8u);

    std::string title = "SELECT BLOCK";
    r.uiText(x0, y0 - 11 * sc, sc, title, 0xE0E0E0FFu);

    std::string hovered;
    for (auto& pc : pickerCells) {
        bool hov = mx >= pc.x && mx < pc.x + pc.size && my >= pc.y && my < pc.y + pc.size;
        r.uiRect(pc.x + sc, pc.y + sc, pc.size - 2 * sc, pc.size - 2 * sc,
                 hov ? 0xFFFFFF50u : 0x8B8B8B28u);
        drawBlockIcon(r, pc.id, pc.x + 4 * sc, pc.y + 4 * sc, pc.size - 8 * sc);
        if (hov) hovered = blockDef(pc.id).name;
    }
    if (!hovered.empty()) {
        float ty = y0 + h + 3 * sc;
        r.uiText(x0, ty, sc, hovered, 0xFFFFFFFFu);
    }
    return hovered;
}

bool GameUI::pickerClick(Renderer& r, double mx, double my) {
    layoutPicker(r);
    for (auto& pc : pickerCells)
        if (mx >= pc.x && mx < pc.x + pc.size && my >= pc.y && my < pc.y + pc.size) {
            hotbar[sel] = pc.id;
            return true;
        }
    return false;
}

void GameUI::drawDebug(Renderer& r, const std::vector<std::string>& lines) {
    float sc = std::max(1.0f, uiScale(r.fbh) - 1.0f);
    float y = 4 * sc;
    for (const auto& ln : lines) {
        float w = r.uiTextWidth(sc, ln);
        r.uiRect(2 * sc, y - sc, w + 4 * sc, 9 * sc, 0x10101070u);
        r.uiText(4 * sc, y, sc, ln, 0xE8E8E8FFu);
        y += 10 * sc;
    }
}

void GameUI::drawPaused(Renderer& r) {
    float sc = uiScale(r.fbh);
    r.uiRect(0, 0, (float)r.fbw, (float)r.fbh, 0x00000070u);
    std::string t = "PAUSED";
    float w = r.uiTextWidth(2 * sc, t);
    r.uiText((r.fbw - w) * 0.5f, r.fbh * 0.4f, 2 * sc, t, 0xFFFFFFFFu);
    std::string hint = "CLICK TO RESUME - ESC RELEASES MOUSE";
    float w2 = r.uiTextWidth(sc, hint);
    r.uiText((r.fbw - w2) * 0.5f, r.fbh * 0.4f + 24 * sc, sc, hint, 0xC0C0C0FFu);
}
