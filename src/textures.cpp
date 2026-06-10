#include "textures.h"
#include "blocks.h"
#include "noise.h"
#include "vmath.h"
#include <cmath>
#include <cstring>
#include <algorithm>

namespace {

struct RGB { int r, g, b; };

inline RGB mixc(RGB a, RGB b, float t) {
    return {(int)(a.r + (b.r - a.r) * t), (int)(a.g + (b.g - a.g) * t),
            (int)(a.b + (b.b - a.b) * t)};
}
inline RGB shade(RGB c, float f) {
    return {std::min(255, (int)(c.r * f)), std::min(255, (int)(c.g * f)),
            std::min(255, (int)(c.b * f))};
}

// Painter for one 16x16 tile inside the atlas.
struct TilePainter {
    uint8_t* atlas;
    int ox, oy;     // pixel origin of the tile in the atlas
    uint32_t salt;  // per-tile randomness salt (derived from world seed)

    void set(int x, int y, RGB c, int a = 255) {
        if (x < 0 || y < 0 || x >= TILE_PX || y >= TILE_PX) return;
        uint8_t* p = atlas + (((oy + y) * ATLAS_PX) + ox + x) * 4;
        p[0] = (uint8_t)std::clamp(c.r, 0, 255);
        p[1] = (uint8_t)std::clamp(c.g, 0, 255);
        p[2] = (uint8_t)std::clamp(c.b, 0, 255);
        p[3] = (uint8_t)a;
    }
    // random float [0,1) for pixel (stable per tile)
    float rnd(int x, int y, uint32_t k = 0) const {
        return hashToFloat(hashCoords3(x, y, (int)(salt + k * 7919u), 0x9E3779B9u));
    }
    // tileable smooth value noise; cell = size of one lattice cell in px
    float vnoise(int cell, int x, int y, uint32_t k = 0) const {
        int n = TILE_PX / cell;
        int gx = x / cell, gy = y / cell;
        float fx = (float)(x % cell) / cell, fy = (float)(y % cell) / cell;
        fx = fx * fx * (3 - 2 * fx);
        fy = fy * fy * (3 - 2 * fy);
        auto corner = [&](int cx, int cy) {
            return hashToFloat(hashCoords3(cx % n, cy % n, (int)(salt + k * 2654435761u), 0xB5297A4Du));
        };
        float v00 = corner(gx, gy), v10 = corner(gx + 1, gy);
        float v01 = corner(gx, gy + 1), v11 = corner(gx + 1, gy + 1);
        return (v00 * (1 - fx) + v10 * fx) * (1 - fy) + (v01 * (1 - fx) + v11 * fx) * fy;
    }
    void fillNoise(RGB base, float amp, int cell, float speckleAmp = 0.0f, int levels = 5) {
        for (int y = 0; y < TILE_PX; y++)
            for (int x = 0; x < TILE_PX; x++) {
                float n = vnoise(cell, x, y) - 0.5f;
                float s = (rnd(x, y, 3) - 0.5f) * speckleAmp;
                float f = 1.0f + n * amp + s;
                if (levels > 0) f = std::round(f * levels) / levels;
                set(x, y, shade(base, f));
            }
    }
};

void tDirtBase(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            RGB c = {134, 96, 67};
            float f = 1.0f + (t.vnoise(4, x, y) - 0.5f) * 0.45f;
            float r = t.rnd(x, y, 1);
            if (r < 0.10f) f *= 0.72f;        // dark crumbs
            else if (r > 0.92f) f *= 1.22f;   // light specks
            f = std::round(f * 6) / 6;
            t.set(x, y, shade(c, f));
        }
}

void tGrassTop(TilePainter& t) {
    // grayscale; tinted per-biome by the mesher
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            float f = 0.62f + t.vnoise(4, x, y) * 0.25f + (t.rnd(x, y) - 0.5f) * 0.28f;
            f = std::round(f * 6) / 6;
            int v = (int)(255 * std::clamp(f, 0.30f, 0.95f));
            t.set(x, y, {v, v, v});
        }
}

void tGrassSide(TilePainter& t, bool snowy) {
    tDirtBase(t);
    for (int x = 0; x < TILE_PX; x++) {
        int depth = 2 + (int)(t.rnd(x, 0, 9) * 3);  // ragged 2..4 px cap
        for (int y = 0; y < depth; y++) {
            if (snowy) {
                int v = 226 + (int)(t.rnd(x, y, 4) * 26);
                t.set(x, y, {v, v, v + 4});
            } else {
                RGB g = {106, 170, 64};
                float f = 0.85f + t.rnd(x, y, 4) * 0.3f;
                t.set(x, y, shade(g, std::round(f * 4) / 4));
            }
        }
    }
}

void tStone(TilePainter& t) { t.fillNoise({127, 127, 127}, 0.30f, 4, 0.18f, 5); }

void tCobbleBase(TilePainter& t, bool mossy) {
    // toroidal voronoi cells with dark borders
    const int N = 7;
    float cxs[N], cys[N];
    for (int i = 0; i < N; i++) {
        cxs[i] = hashToFloat(hashCoords2(i, 0, t.salt)) * TILE_PX;
        cys[i] = hashToFloat(hashCoords2(i, 1, t.salt)) * TILE_PX;
    }
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            float d1 = 1e9f, d2 = 1e9f;
            int id = 0;
            for (int i = 0; i < N; i++) {
                float dx = std::fabs(x - cxs[i]), dy = std::fabs(y - cys[i]);
                dx = std::min(dx, TILE_PX - dx);
                dy = std::min(dy, TILE_PX - dy);
                float d = dx * dx + dy * dy;
                if (d < d1) { d2 = d1; d1 = d; id = i; }
                else if (d < d2) d2 = d;
            }
            bool edge = (std::sqrt(d2) - std::sqrt(d1)) < 1.0f;
            float cellV = 0.78f + hashToFloat(hashCoords2(id, 7, t.salt)) * 0.45f;
            float f = edge ? 0.42f : cellV * (0.9f + (t.rnd(x, y) - 0.5f) * 0.2f);
            RGB c = shade({130, 130, 130}, f);
            if (mossy && t.vnoise(4, x, y, 5) > 0.62f && !edge) c = mixc(c, {84, 118, 54}, 0.75f);
            t.set(x, y, c);
        }
}

void tPlanks(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            int board = y / 4;
            if (y % 4 == 3) { t.set(x, y, {92, 70, 40}); continue; }  // seam
            RGB c = {162, 130, 78};
            float grain = 0.86f + hashToFloat(hashCoords3(x / 2, board, 11, t.salt)) * 0.26f;
            grain += (t.rnd(x, y) - 0.5f) * 0.10f;
            // board end joints
            int joint = (int)(hashToFloat(hashCoords2(board, 21, t.salt)) * TILE_PX);
            if (x == joint) grain *= 0.62f;
            t.set(x, y, shade(c, std::round(grain * 6) / 6));
        }
}

void tBedrock(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            float n = t.vnoise(4, x, y) * 0.65f + t.rnd(x, y) * 0.35f;
            int v = n < 0.35f ? 38 : n < 0.6f ? 80 : n < 0.85f ? 120 : 160;
            t.set(x, y, {v, v, v});
        }
}

void tSand(TilePainter& t) { t.fillNoise({219, 207, 142}, 0.14f, 4, 0.10f, 4); }
void tSnow(TilePainter& t) { t.fillNoise({243, 246, 250}, 0.05f, 4, 0.04f, 3); }

void tGravel(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            // pebbles: coarse hash cells with random brightness
            int cx = (x + (int)(t.rnd(0, y, 2) * 2)) / 3;
            int cy = (y + (int)(t.rnd(x, 0, 3) * 2)) / 3;
            float v = 0.55f + hashToFloat(hashCoords3(cx, cy, 5, t.salt)) * 0.6f;
            v *= 0.92f + (t.rnd(x, y) - 0.5f) * 0.16f;
            RGB c = shade({136, 130, 127}, v);
            t.set(x, y, c);
        }
}

void tLogSide(TilePainter& t, RGB bark, RGB groove) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            float streak = hashToFloat(hashCoords3(x, y / 6, 13, t.salt));
            float f = 0.82f + streak * 0.34f + (t.rnd(x, y) - 0.5f) * 0.12f;
            RGB c = shade(bark, std::round(f * 5) / 5);
            if (t.vnoise(4, x * 2, y, 17) > 0.72f) c = groove;  // vertical grooves
            t.set(x, y, c);
        }
}

void tBirchSide(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            float f = 0.88f + t.vnoise(4, x, y) * 0.18f;
            t.set(x, y, shade({217, 215, 207}, f));
        }
    // dark horizontal "eyes"
    for (int i = 0; i < 5; i++) {
        int px = (int)(hashToFloat(hashCoords2(i, 31, t.salt)) * TILE_PX);
        int py = (int)(hashToFloat(hashCoords2(i, 32, t.salt)) * TILE_PX);
        int w = 2 + (int)(hashToFloat(hashCoords2(i, 33, t.salt)) * 3);
        for (int dx = 0; dx < w; dx++) t.set((px + dx) % TILE_PX, py, {46, 44, 40});
    }
}

void tLogTop(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            int r = std::max(std::abs(2 * x - 15), std::abs(2 * y - 15)) / 2;  // square rings
            RGB c;
            if (r >= 7) c = {96, 74, 46};                       // bark edge
            else c = (r % 2 == 0) ? RGB{176, 142, 88} : RGB{132, 104, 62};
            float f = 0.92f + (t.rnd(x, y) - 0.5f) * 0.14f;
            t.set(x, y, shade(c, f));
        }
}

void tLeaves(TilePainter& t) {
    // grayscale + holes; tinted by the mesher
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            float n = t.vnoise(4, x, y) * 0.5f + t.rnd(x, y) * 0.5f;
            if (n < 0.18f) { t.set(x, y, {0, 0, 0}, 0); continue; }
            float f = 0.35f + n * 0.55f;
            f = std::round(f * 5) / 5;
            int v = (int)(255 * std::clamp(f, 0.2f, 0.95f));
            t.set(x, y, {v, v, v});
        }
}

void tGlass(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            bool border = x == 0 || y == 0 || x == 15 || y == 15;
            if (border) { t.set(x, y, {200, 220, 226}, 255); continue; }
            // diagonal highlight streak
            int d = x - y;
            if ((d == -3 || d == -4) && x < 10) t.set(x, y, {255, 255, 255}, 140);
            else if (d == 7 && x > 8) t.set(x, y, {235, 245, 248}, 90);
            else t.set(x, y, {255, 255, 255}, 28);
        }
}

void tSandstone(TilePainter& t, bool top) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            RGB c = {216, 203, 155};
            float f = 0.94f + t.vnoise(8, x, y) * 0.12f;
            if (!top) {
                if (y < 2 || y > 13) f *= 0.96f;
                else if (t.vnoise(4, x, y, 23) > 0.62f) f *= 0.82f;  // carved blotches
                if (y == 2 || y == 13) f *= 0.88f;
            }
            t.set(x, y, shade(c, std::round(f * 6) / 6));
        }
}

void tOre(TilePainter& t, RGB ore, RGB hi) {
    tStone(t);
    for (int i = 0; i < 5; i++) {
        int bx = 2 + (int)(hashToFloat(hashCoords2(i, 41, t.salt)) * 12);
        int by = 2 + (int)(hashToFloat(hashCoords2(i, 42, t.salt)) * 12);
        int r = 1 + (int)(hashToFloat(hashCoords2(i, 43, t.salt)) * 1.7f);
        for (int dy = -r; dy <= r; dy++)
            for (int dx = -r; dx <= r; dx++) {
                if (std::abs(dx) + std::abs(dy) > r) continue;
                RGB c = (dx == 0 && dy == 0) ? hi : ore;
                if (std::abs(dx) + std::abs(dy) == r && t.rnd(bx + dx, by + dy, 6) < 0.4f) continue;
                t.set(bx + dx, by + dy, c);
            }
    }
}

void tTorch(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) t.set(x, y, {0, 0, 0}, 0);
    for (int y = 8; y < 16; y++)
        for (int x = 7; x <= 8; x++) {
            float f = (x == 7) ? 1.0f : 0.8f;
            t.set(x, y, shade({134, 102, 62}, f * (0.9f + t.rnd(x, y) * 0.2f)));
        }
    t.set(7, 6, {255, 235, 140}); t.set(8, 6, {255, 210, 90});
    t.set(7, 7, {255, 180, 60});  t.set(8, 7, {230, 140, 40});
}

void tFlower(TilePainter& t, RGB petal, RGB center) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) t.set(x, y, {0, 0, 0}, 0);
    // stem
    for (int y = 9; y < 16; y++) {
        int x = 7 + ((y / 3) % 2);
        t.set(x, y, {62, 110, 40});
    }
    t.set(6, 11, {62, 110, 40}); t.set(5, 12, {70, 120, 45});  // leaf
    t.set(9, 13, {62, 110, 40});
    // bloom centered at (7,5)
    const int bx = 7, by = 5;
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++) {
            int m = std::abs(dx) + std::abs(dy);
            if (m > 2) continue;
            if (m == 2 && (dx == 0 || dy == 0)) t.set(bx + dx, by + dy, petal);
            else if (m <= 1) t.set(bx + dx, by + dy, dx == 0 && dy == 0 ? center : petal);
        }
}

void tTallGrass(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) t.set(x, y, {0, 0, 0}, 0);
    for (int i = 0; i < 7; i++) {
        int x0 = 1 + (int)(hashToFloat(hashCoords2(i, 51, t.salt)) * 14);
        int h = 6 + (int)(hashToFloat(hashCoords2(i, 52, t.salt)) * 8);
        int lean = (int)(hashToFloat(hashCoords2(i, 53, t.salt)) * 3) - 1;
        for (int j = 0; j < h; j++) {
            int y = 15 - j;
            int x = x0 + (j > h / 2 ? lean : 0);
            int v = 120 + (int)(hashToFloat(hashCoords3(i, j, 54, t.salt)) * 110);
            t.set(x, y, {v, v, v});
        }
    }
}

void tDeadBush(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) t.set(x, y, {0, 0, 0}, 0);
    RGB c = {123, 92, 51};
    for (int y = 9; y < 16; y++) t.set(7, y, c);
    // diagonal twigs
    for (int j = 0; j < 5; j++) {
        t.set(7 - j, 9 - j, shade(c, 0.9f));
        t.set(7 + j / 2 + 1, 10 - j, shade(c, 1.05f));
        if (j < 4) t.set(7 - j / 2 - 1, 12 - j, shade(c, 0.8f));
    }
}

void tCactusSide(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            RGB c = {96, 152, 56};
            float f = 1.0f;
            if (x == 0 || x == 15) f = 0.55f;       // dark silhouette edge
            else if (x % 4 == 2) f = 0.78f;         // ribs
            f *= 0.92f + t.rnd(x, y) * 0.16f;
            RGB px = shade(c, f);
            if (x % 4 == 0 && y % 5 == 2 && x > 0 && x < 15) px = {220, 228, 200};  // spines
            t.set(x, y, px);
        }
}

void tCactusTop(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            RGB c = {102, 158, 62};
            float f = 0.9f + t.rnd(x, y) * 0.15f;
            if (x < 1 || x > 14 || y < 1 || y > 14) f *= 0.6f;
            else if (x > 5 && x < 10 && y > 5 && y < 10) f *= 1.18f;
            t.set(x, y, shade(c, f));
        }
}

void tBricks(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            int row = y / 4;
            bool mortarH = (y % 4 == 3);
            int off = (row % 2) * 4;
            bool mortarV = ((x + off) % 8 == 7);
            if (mortarH || mortarV) { t.set(x, y, {178, 170, 165}); continue; }
            int id = (x + off) / 8 + row * 3;
            float f = 0.85f + hashToFloat(hashCoords2(id, 61, t.salt)) * 0.3f;
            f *= 0.94f + (t.rnd(x, y) - 0.5f) * 0.12f;
            t.set(x, y, shade({150, 84, 72}, f));
        }
}

void tStoneBricks(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            bool mortar = (y % 8 == 7) || (x % 8 == 7);
            if (mortar) { t.set(x, y, {66, 66, 66}); continue; }
            int id = x / 8 + (y / 8) * 2;
            float f = 0.82f + hashToFloat(hashCoords2(id, 71, t.salt)) * 0.25f;
            f *= 0.95f + (t.rnd(x, y) - 0.5f) * 0.14f;
            RGB c = shade({122, 122, 122}, f);
            // cracks
            if (t.rnd(x, y, 8) > 0.965f) c = shade(c, 0.55f);
            t.set(x, y, c);
        }
}

void tObsidian(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            float n = t.vnoise(4, x, y);
            RGB c = {18, 14, 28};
            if (n > 0.78f) c = {72, 48, 104};
            else if (n > 0.62f) c = {41, 30, 60};
            t.set(x, y, c);
        }
}

void tBookshelf(TilePainter& t) {
    tPlanks(t);
    const RGB palette[6] = {{160, 50, 40}, {52, 96, 150}, {70, 130, 60},
                            {180, 150, 50}, {120, 70, 140}, {200, 200, 190}};
    auto shelfRow = [&](int y0) {
        for (int y = y0; y < y0 + 5; y++)
            for (int x = 1; x < 15; x++) t.set(x, y, {38, 28, 18});
        int x = 1;
        while (x < 15) {
            int w = 1 + (int)(hashToFloat(hashCoords3(x, y0, 81, t.salt)) * 2);
            RGB c = palette[hashCoords3(x, y0, 82, t.salt) % 6];
            int h = 4 - (hashCoords3(x, y0, 83, t.salt) % 2);
            for (int dx = 0; dx < w && x + dx < 15; dx++)
                for (int dy = 0; dy < h; dy++)
                    t.set(x + dx, y0 + 4 - dy, dx == 0 ? c : shade(c, 0.8f));
            x += w + (hashCoords3(x, y0, 84, t.salt) % 2);
        }
    };
    shelfRow(2);
    shelfRow(9);
}

void tGlowstone(TilePainter& t) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            float n = t.vnoise(4, x, y) * 0.6f + t.rnd(x, y) * 0.4f;
            RGB c;
            if (n > 0.72f) c = {255, 235, 160};
            else if (n > 0.5f) c = {224, 180, 100};
            else c = {130, 95, 60};
            t.set(x, y, c);
        }
}

void tCrack(TilePainter& t, int stage) {
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) t.set(x, y, {0, 0, 0}, 0);
    int walks = 2 + stage;
    for (int i = 0; i < walks; i++) {
        float fx = 8, fy = 8;
        float ang = hashToFloat(hashCoords3(i, stage, 91, t.salt)) * 6.2832f;
        int len = 3 + stage + (int)(hashToFloat(hashCoords3(i, stage, 92, t.salt)) * 4);
        for (int s = 0; s < len; s++) {
            t.set((int)fx, (int)fy, {12, 12, 12}, 170);
            if (stage > 4 && s % 3 == 1) t.set((int)fx + 1, (int)fy, {12, 12, 12}, 140);
            ang += (hashToFloat(hashCoords3(i * 31 + s, stage, 93, t.salt)) - 0.5f) * 1.8f;
            fx += std::cos(ang);
            fy += std::sin(ang);
            if (fx < 0 || fy < 0 || fx > 15 || fy > 15) break;
        }
    }
}

}  // namespace

void buildWaterFrame(int frame, uint8_t* rgba) {
    const float ft = (float)frame / LIQUID_FRAMES;
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            float wob = std::sin(6.2832f * (x / 16.0f + ft)) * 1.8f;
            float band = std::sin(6.2832f * ((y + wob) / 8.0f + ft));
            float f = band > 0.55f ? 1.35f : band > 0.1f ? 1.12f : band < -0.6f ? 0.82f : 1.0f;
            uint32_t h = hashCoords3(x, y, frame / 4, 0xABCD1234u);
            if (hashToFloat(h) > 0.97f) f = 1.5f;  // sparkle
            RGB c = shade({53, 97, 215}, f);
            uint8_t* p = rgba + (y * TILE_PX + x) * 4;
            p[0] = (uint8_t)std::min(255, c.r);
            p[1] = (uint8_t)std::min(255, c.g);
            p[2] = (uint8_t)std::min(255, c.b);
            p[3] = 168;
        }
}

void buildLavaFrame(int frame, uint8_t* rgba) {
    const float ft = (float)frame / LIQUID_FRAMES;
    for (int y = 0; y < TILE_PX; y++)
        for (int x = 0; x < TILE_PX; x++) {
            float s = std::sin(6.2832f * (x / 16.0f + ft)) +
                      std::sin(6.2832f * (y / 16.0f - ft)) +
                      std::sin(6.2832f * ((x + y) / 16.0f + 2 * ft)) +
                      0.6f * std::sin(6.2832f * ((x - y) / 8.0f - ft));
            RGB c;
            if (s < -1.6f) c = {64, 12, 4};
            else if (s < -0.4f) c = {142, 33, 8};
            else if (s < 0.6f) c = {215, 80, 14};
            else if (s < 1.8f) c = {252, 150, 28};
            else c = {255, 226, 96};
            uint8_t* p = rgba + (y * TILE_PX + x) * 4;
            p[0] = (uint8_t)c.r; p[1] = (uint8_t)c.g; p[2] = (uint8_t)c.b; p[3] = 255;
        }
}

void buildSunTexture(uint8_t* rgba) {
    for (int y = 0; y < CELESTIAL_PX; y++)
        for (int x = 0; x < CELESTIAL_PX; x++) {
            float dx = (x - 15.5f) / 13.0f, dy = (y - 15.5f) / 13.0f;
            float d = std::max(std::fabs(dx), std::fabs(dy));
            uint8_t* p = rgba + (y * CELESTIAL_PX + x) * 4;
            if (d > 1.0f) { p[0] = p[1] = p[2] = p[3] = 0; continue; }
            float core = 1.0f - smoothstepf(0.55f, 1.0f, d);
            p[0] = 255;
            p[1] = (uint8_t)(225 + 30 * core);
            p[2] = (uint8_t)(120 + 135 * core);
            p[3] = (uint8_t)(255 * (1.0f - smoothstepf(0.8f, 1.0f, d)));
        }
}

void buildMoonTexture(uint8_t* rgba) {
    for (int y = 0; y < CELESTIAL_PX; y++)
        for (int x = 0; x < CELESTIAL_PX; x++) {
            float dx = (x - 15.5f) / 11.0f, dy = (y - 15.5f) / 11.0f;
            float d = std::max(std::fabs(dx), std::fabs(dy));
            uint8_t* p = rgba + (y * CELESTIAL_PX + x) * 4;
            if (d > 1.0f) { p[0] = p[1] = p[2] = p[3] = 0; continue; }
            int v = 212;
            float crater = hashToFloat(hashCoords2(x / 3, y / 3, 0x5EED5u));
            if (crater > 0.72f) v = 168;
            else if (crater < 0.12f) v = 232;
            p[0] = (uint8_t)(v - 8);
            p[1] = (uint8_t)(v - 4);
            p[2] = (uint8_t)(v + 10);
            p[3] = 255;
        }
}

void buildAtlas(uint8_t* rgba, uint32_t seed) {
    std::memset(rgba, 0, ATLAS_PX * ATLAS_PX * 4);
    auto painter = [&](int tile) {
        TilePainter t;
        t.atlas = rgba;
        t.ox = (tile % ATLAS_TILES) * TILE_PX;
        t.oy = (tile / ATLAS_TILES) * TILE_PX;
        t.salt = hashU32(seed ^ (0xA5A5u + tile * 0x1003Fu));
        return t;
    };

    { auto t = painter(T_GRASS_TOP); tGrassTop(t); }
    { auto t = painter(T_GRASS_SIDE); tGrassSide(t, false); }
    { auto t = painter(T_GRASS_SIDE_SNOW); tGrassSide(t, true); }
    { auto t = painter(T_DIRT); tDirtBase(t); }
    { auto t = painter(T_STONE); tStone(t); }
    { auto t = painter(T_COBBLE); tCobbleBase(t, false); }
    { auto t = painter(T_MOSSY_COBBLE); tCobbleBase(t, true); }
    { auto t = painter(T_PLANKS); tPlanks(t); }
    { auto t = painter(T_BEDROCK); tBedrock(t); }
    { auto t = painter(T_SAND); tSand(t); }
    { auto t = painter(T_GRAVEL); tGravel(t); }
    { auto t = painter(T_LOG_SIDE); tLogSide(t, {109, 84, 50}, {66, 50, 30}); }
    { auto t = painter(T_SPRUCE_SIDE); tLogSide(t, {80, 60, 36}, {44, 32, 18}); }
    { auto t = painter(T_BIRCH_SIDE); tBirchSide(t); }
    { auto t = painter(T_LOG_TOP); tLogTop(t); }
    { auto t = painter(T_LEAVES); tLeaves(t); }
    { auto t = painter(T_BIRCH_LEAVES); tLeaves(t); }
    { auto t = painter(T_SPRUCE_LEAVES); tLeaves(t); }
    { auto t = painter(T_GLASS); tGlass(t); }
    { auto t = painter(T_SANDSTONE_SIDE); tSandstone(t, false); }
    { auto t = painter(T_SANDSTONE_TOP); tSandstone(t, true); }
    { auto t = painter(T_SNOW); tSnow(t); }
    { auto t = painter(T_COAL_ORE); tOre(t, {44, 44, 44}, {72, 72, 72}); }
    { auto t = painter(T_IRON_ORE); tOre(t, {197, 159, 130}, {229, 192, 158}); }
    { auto t = painter(T_GOLD_ORE); tOre(t, {248, 216, 88}, {255, 244, 170}); }
    { auto t = painter(T_DIAMOND_ORE); tOre(t, {86, 219, 224}, {168, 247, 250}); }
    { auto t = painter(T_REDSTONE_ORE); tOre(t, {206, 38, 38}, {255, 92, 92}); }
    { auto t = painter(T_TORCH); tTorch(t); }
    { auto t = painter(T_FLOWER_RED); tFlower(t, {200, 32, 38}, {88, 12, 12}); }
    { auto t = painter(T_FLOWER_YELLOW); tFlower(t, {238, 220, 64}, {255, 245, 150}); }
    { auto t = painter(T_TALLGRASS); tTallGrass(t); }
    { auto t = painter(T_DEADBUSH); tDeadBush(t); }
    { auto t = painter(T_CACTUS_SIDE); tCactusSide(t); }
    { auto t = painter(T_CACTUS_TOP); tCactusTop(t); }
    { auto t = painter(T_BRICKS); tBricks(t); }
    { auto t = painter(T_STONEBRICK); tStoneBricks(t); }
    { auto t = painter(T_OBSIDIAN); tObsidian(t); }
    { auto t = painter(T_BOOKSHELF); tBookshelf(t); }
    { auto t = painter(T_GLOWSTONE); tGlowstone(t); }
    for (int s = 0; s < 10; s++) { auto t = painter(T_CRACK_0 + s); tCrack(t, s); }

    // initial liquid frames in the atlas (animated via glTexSubImage2D later)
    uint8_t frame[TILE_PX * TILE_PX * 4];
    buildWaterFrame(0, frame);
    for (int y = 0; y < TILE_PX; y++)
        std::memcpy(rgba + (((T_WATER / ATLAS_TILES) * TILE_PX + y) * ATLAS_PX +
                            (T_WATER % ATLAS_TILES) * TILE_PX) * 4,
                    frame + y * TILE_PX * 4, TILE_PX * 4);
    buildLavaFrame(0, frame);
    for (int y = 0; y < TILE_PX; y++)
        std::memcpy(rgba + (((T_LAVA / ATLAS_TILES) * TILE_PX + y) * ATLAS_PX +
                            (T_LAVA % ATLAS_TILES) * TILE_PX) * 4,
                    frame + y * TILE_PX * 4, TILE_PX * 4);
}
