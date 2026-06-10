// HUD: hotbar with isometric block icons, block-picker screen (E), F3 debug
// overlay, pause / underwater overlays.
#pragma once
#include "blocks.h"
#include <cstdint>
#include <string>
#include <vector>

struct Renderer;

struct GameUI {
    uint8_t hotbar[9] = {B_GRASS, B_DIRT,  B_STONE, B_OAK_LOG, B_PLANKS,
                         B_GLASS, B_TORCH, B_COBBLE, B_GLOWSTONE};
    int sel = 0;
    bool pickerOpen = false;
    bool debugOpen = false;

    float uiScale(int fbh) const;
    void drawBlockIcon(Renderer& r, uint8_t id, float x, float y, float size);
    void drawHotbar(Renderer& r);
    // returns the hovered block name (empty if none)
    std::string drawPicker(Renderer& r, double mouseX, double mouseY);
    // assign hovered picker block to the selected slot; true if something was hit
    bool pickerClick(Renderer& r, double mouseX, double mouseY);
    void drawDebug(Renderer& r, const std::vector<std::string>& lines);
    void drawPaused(Renderer& r);

  private:
    struct PickerCell {
        uint8_t id;
        float x, y, size;
    };
    std::vector<PickerCell> pickerCells;  // rebuilt on draw
    void layoutPicker(Renderer& r);
};
