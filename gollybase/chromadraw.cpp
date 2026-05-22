// This file is part of Golly.
// See docs/License.html for the copyright notice.

#include "chromalifealgo.h"
#include "viewport.h"
#include "liferender.h"
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <unordered_map>

// ---------------------------------------------------------------------------
// ChromaLife rendering
//
// Cell colour: bits 23-16 = Red, 15-8 = Green, 7-0 = Blue.
//
// For mag >= 0 (zoomed in, cellSize = 2^mag pixels per cell):
//   Process the viewport in BLIT_W×BLIT_H pixel chunks.  For each chunk,
//   find the tiles that overlap it, composite 24 planes into per-cell RGB,
//   and paint only the live cells.  One pixblit call per chunk.
//
// For mag < 0 (zoomed out, 2^(-mag) cells per pixel):
//   Fill the entire viewport pixel-by-pixel, sampling one cell per pixel.
//   One pixblit call per BLIT_W×BLIT_H chunk.
// ---------------------------------------------------------------------------

static const int BLIT_W = 256;
static const int BLIT_H = 256;
static unsigned char pixbuf[BLIT_W * BLIT_H * 4];

static void fillRGBA(unsigned char *buf, int w, int h,
                     unsigned char r, unsigned char g,
                     unsigned char b, unsigned char a) {
    int n = w * h;
    for (int i = 0; i < n; i++) {
        buf[i*4+0] = r; buf[i*4+1] = g; buf[i*4+2] = b; buf[i*4+3] = a;
    }
}

// Floor division (rounds toward -inf, unlike C++ / which truncates toward 0)
static inline int floorDiv(int a, int b) {
    return a / b - (a % b != 0 && (a ^ b) < 0);
}

static inline int floorDiv32(int c) {
    return (c >= 0) ? (c >> 5) : (c - 31) / 32;
}

// ---------------------------------------------------------------------------
void chromalifealgo::draw(viewport &view, liferender &renderer) {
    int vw = view.getwidth();
    int vh = view.getheight();
    int mag = view.getmag();

    unsigned char *colR, *colG, *colB, deadA, liveA;
    renderer.getcolors(&colR, &colG, &colB, &deadA, &liveA);
    unsigned char deadR = colR[0], deadG = colG[0], deadB = colB[0];

    if (mag >= 0) {
        // ---- Zoomed in: cellSize × cellSize pixels per cell ----
        int cellSize = 1 << mag;

        // Top-left cell visible at screen (0,0)
        auto tl = view.at(0, 0);
        int tlCX = tl.first.toint();
        int tlCY = tl.second.toint();

        // Screen position of that cell's top-left pixel
        auto tlPx = view.screenPosOf(bigint(tlCX), bigint(tlCY), this);
        int tlSX = tlPx.first;
        int tlSY = tlPx.second;

        // Process viewport in BLIT_W × BLIT_H pixel chunks
        for (int chunkY = 0; chunkY < vh; chunkY += BLIT_H) {
            for (int chunkX = 0; chunkX < vw; chunkX += BLIT_W) {
                int pw = std::min(BLIT_W, vw - chunkX);
                int ph = std::min(BLIT_H, vh - chunkY);

                // Fill chunk with dead colour
                fillRGBA(pixbuf, pw, ph, deadR, deadG, deadB, 255);

                // Cell range (with 1-cell margin) covered by this chunk
                int cellX0 = tlCX + floorDiv(chunkX - tlSX, cellSize) - 1;
                int cellY0 = tlCY + floorDiv(chunkY - tlSY, cellSize) - 1;
                int cellX1 = tlCX + floorDiv(chunkX + pw - 1 - tlSX, cellSize) + 1;
                int cellY1 = tlCY + floorDiv(chunkY + ph - 1 - tlSY, cellSize) + 1;

                // Tile range
                int txMin = floorDiv32(cellX0);
                int tyMin = floorDiv32(cellY0);
                int txMax = floorDiv32(cellX1);
                int tyMax = floorDiv32(cellY1);

                for (int ty = tyMin; ty <= tyMax; ty++) {
                    for (int tx = txMin; tx <= txMax; tx++) {
                        // Quick check: any live plane in this tile?
                        bool anyLive = false;
                        for (int k = 0; k < CLA_NUM_PLANES && !anyLive; k++)
                            if (getTile(k, tx, ty)) anyLive = true;
                        if (!anyLive) continue;

                        // Composite 24 planes → per-cell 24-bit state
                        int state32[32][32] = {};
                        for (int k = 0; k < CLA_NUM_PLANES; k++) {
                            const CLATile *t = getTile(k, tx, ty);
                            if (!t) continue;
                            for (int r = 0; r < 32; r++) {
                                uint32_t row = t->rows[r];
                                if (!row) continue;
                                for (int c = 0; c < 32; c++) {
                                    if ((row >> (31 - c)) & 1)
                                        state32[r][c] |= (1 << k);
                                }
                            }
                        }

                        // Paint live cells into the chunk buffer
                        for (int r = 0; r < 32; r++) {
                            int cellY = ty * 32 + r;
                            int csY = tlSY + (cellY - tlCY) * cellSize;
                            int ly0 = std::max(csY,           chunkY) - chunkY;
                            int ly1 = std::min(csY + cellSize, chunkY + ph) - chunkY;
                            if (ly1 <= ly0) continue;

                            for (int c = 0; c < 32; c++) {
                                int s = state32[r][c];
                                if (!s) continue;
                                int cellX = tx * 32 + c;
                                int csX = tlSX + (cellX - tlCX) * cellSize;
                                int lx0 = std::max(csX,           chunkX) - chunkX;
                                int lx1 = std::min(csX + cellSize, chunkX + pw) - chunkX;
                                if (lx1 <= lx0) continue;

                                unsigned char R = (s >> 16) & 0xFF;
                                unsigned char G = (s >>  8) & 0xFF;
                                unsigned char B =  s        & 0xFF;

                                for (int py = ly0; py < ly1; py++) {
                                    for (int px = lx0; px < lx1; px++) {
                                        int idx = (py * pw + px) * 4;
                                        pixbuf[idx]   = R;
                                        pixbuf[idx+1] = G;
                                        pixbuf[idx+2] = B;
                                        pixbuf[idx+3] = 255;
                                    }
                                }
                            }
                        }
                    }
                }

                renderer.pixblit(chunkX, chunkY, pw, ph, pixbuf, 1);
            }
        }

    } else {
        // ---- Zoomed out: 2^(-mag) cells per pixel ----
        int cpp = 1 << (-mag);

        for (int py0 = 0; py0 < vh; py0 += BLIT_H) {
            for (int px0 = 0; px0 < vw; px0 += BLIT_W) {
                int cw = std::min(BLIT_W, vw - px0);
                int ch = std::min(BLIT_H, vh - py0);

                for (int i = 0; i < cw * ch; i++) {
                    pixbuf[i*4+0] = deadR; pixbuf[i*4+1] = deadG;
                    pixbuf[i*4+2] = deadB; pixbuf[i*4+3] = deadA;
                }

                for (int sy = 0; sy < ch; sy++) {
                    for (int sx = 0; sx < cw; sx++) {
                        auto cellPos = view.at(px0 + sx, py0 + sy);
                        int cx = cellPos.first.toint();
                        int cy = cellPos.second.toint();

                        int s = getcell(cx, cy);
                        if (!s) continue;

                        int idx = (sy * cw + sx) * 4;
                        pixbuf[idx+0] = (s >> 16) & 0xFF;
                        pixbuf[idx+1] = (s >>  8) & 0xFF;
                        pixbuf[idx+2] =  s        & 0xFF;
                        pixbuf[idx+3] = liveA;
                    }
                }

                renderer.pixblit(px0, py0, cw, ch, pixbuf, 1);
            }
        }
    }
}
