// This file is part of Golly.
// See docs/License.html for the copyright notice.

#include "kromolifealgo.h"
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <unordered_set>
#include <vector>

// ---------------------------------------------------------------------------
// Static creator / initialiser
// ---------------------------------------------------------------------------

// Default draw color: RGB(127,31,207) — lower nibble of each channel = 0xF
int kromolifealgo::drawColor = 0x7F1FCF;

static lifealgo *kromoCreator() { return new kromolifealgo(); }

void kromolifealgo::doInitializeAlgoInfo(staticAlgoInfo &ai) {
    ai.setAlgorithmName("KromoLife");
    ai.setAlgorithmCreator(&kromoCreator);
    ai.setDefaultBaseStep(1);
    ai.setDefaultMaxMem(0);
    ai.minstates = 2;
    ai.maxstates = 2;
    ai.defgradient = false;
    ai.defr[0] = ai.defg[0] = ai.defb[0] = 0;
    ai.defr[1] = ai.defg[1] = ai.defb[1] = 255;
    ai.defr1 = ai.defg1 = ai.defb1 = 0;
    ai.defr2 = ai.defg2 = ai.defb2 = 255;
}

// ---------------------------------------------------------------------------
// Constructor
// ---------------------------------------------------------------------------

kromolifealgo::kromolifealgo() : chromalifealgo()
{
    // Base class already initialised all 24 planes to B3/S23.
    // Skip-plane rules don't matter (they're never used in step()),
    // but leaving them as B3/S23 is harmless.
}

// ---------------------------------------------------------------------------
// setcell — force boost bits on, temp bits off, for live cells
// ---------------------------------------------------------------------------

int kromolifealgo::setcell(int x, int y, int newstate) {
    if (newstate == 0)
        return chromalifealgo::setcell(x, y, 0);

    if (newstate > 1) {
        // Exact 24-bit color from undo/redo or paste — pass straight through.
        return chromalifealgo::setcell(x, y, newstate);
    }

    // newstate == 1: Golly's generic "alive" sentinel from the drawing tool.
    // Force boost bits ON and temp bits OFF using kromolifealgo::drawColor.
    int saved = chromalifealgo::drawColor;
    chromalifealgo::drawColor = (kromolifealgo::drawColor | KROMO_BOOST_MASK) & 0x00FEFEFE;
    int r = chromalifealgo::setcell(x, y, 1);
    chromalifealgo::drawColor = saved;
    return r;
}

// ---------------------------------------------------------------------------
// step — 4-sub-step scheme: 3 planes per channel per sub-step
// ---------------------------------------------------------------------------
//
//  Sub-step 0: backup bit 20→0, 12→16, 4→8; run Life 23→4, 15→20, 7→12.
//  Sub-step 1: run Life 22→23, 14→15, 6→7.
//  Sub-step 2: run Life 21→22, 13→14, 5→6.
//  Sub-step 3: run Life 0→21, 16→13, 8→5 (backups); derive boost planes.
//
//  All sources and destinations are disjoint within each sub-step, so no
//  temporary tile-maps are required — careful ordering is sufficient.

void kromolifealgo::step() {
    int i = m_subStep;   // 0..3

    switch (i) {
    case 0:
        // Backup the lowest active bit of each channel into temp planes
        // so it can be processed last (sub-step 3) after it would otherwise
        // be overwritten.
        copyPlane(20, 0);   // Red   active bit 20 → Red   temp (plane 0)
        copyPlane(12, 16);  // Green active bit 12 → Green temp (plane 16)
        copyPlane( 4,  8);  // Blue  active bit  4 → Blue  temp (plane 8)
        // Run Life on the 3 highest active planes; sources ≠ dests, no conflict.
        clearPlane( 4); stepOnePlane(23,  4);  // Red   MSB → Red   lowest slot
        clearPlane(20); stepOnePlane(15, 20);  // Green MSB → Green lowest slot
        clearPlane(12); stepOnePlane( 7, 12);  // Blue  MSB → Blue  lowest slot
        removeEmptyTiles( 4);
        removeEmptyTiles(20);
        removeEmptyTiles(12);
        break;

    case 1:
        // 2nd active bit of each channel: sources {22,14,6}, dests {23,15,7}.
        clearPlane(23); stepOnePlane(22, 23);
        clearPlane(15); stepOnePlane(14, 15);
        clearPlane( 7); stepOnePlane( 6,  7);
        removeEmptyTiles(23);
        removeEmptyTiles(15);
        removeEmptyTiles( 7);
        break;

    case 2:
        // 3rd active bit of each channel: sources {21,13,5}, dests {22,14,6}.
        clearPlane(22); stepOnePlane(21, 22);
        clearPlane(14); stepOnePlane(13, 14);
        clearPlane( 6); stepOnePlane( 5,  6);
        removeEmptyTiles(22);
        removeEmptyTiles(14);
        removeEmptyTiles( 6);
        break;

    case 3:
        // Lowest active bit from backups: sources {0,16,8}, dests {21,13,5}.
        clearPlane(21); stepOnePlane( 0, 21);
        clearPlane(13); stepOnePlane(16, 13);
        clearPlane( 5); stepOnePlane( 8,  5);
        removeEmptyTiles(21);
        removeEmptyTiles(13);
        removeEmptyTiles( 5);
        // Rebuild boost planes and clear the 3 temp planes.
        deriveSkipPlanes();
        break;
    }

    poller->poll();
    m_subStep = (m_subStep + 1) % 4;
    generation += 1;
    popValid = false;
    invalidateBounds();
}

// ---------------------------------------------------------------------------
// deriveSkipPlanes — rebuild boost planes; clear temp planes
// ---------------------------------------------------------------------------
//
//  After sub-step 3 completes we:
//    1. Clear the 3 temp planes (0, 8, 16) — they were only needed during the
//       4-sub-step cycle.
//    2. Set each of the 9 boost planes (19-17, 11-9, 3-1) to the OR of all
//       12 active planes.  Any live cell in any channel forces all boost bits
//       on, giving a minimum displayed color of RGB(0xEE, 0xEE, 0xEE) for a
//       fully-lit cell — no "nearly black" artifacts.

void kromolifealgo::deriveSkipPlanes() {
    // Collect all tile positions present in any of the 12 active planes.
    std::unordered_set<uint64_t> keys;
    for (int j = 0; j < 12; j++)
        for (auto &kv : planes[kKromoActive[j]])
            keys.insert(kv.first);

    // Clear all 9 boost planes and all 3 temp planes.
    for (int j = 0; j < 9; j++) clearPlane(kKromoBoost[j]);
    for (int j = 0; j < 3; j++) clearPlane(kKromoTemp[j]);

    for (uint64_t key : keys) {
        int tx = (int)(uint32_t)key;
        int ty = (int)(uint32_t)(key >> 32);

        // OR all 12 active planes for this tile position.
        uint32_t combined[32] = {};
        for (int j = 0; j < 12; j++) {
            const CLATile *t = getTile(kKromoActive[j], tx, ty);
            if (t)
                for (int r = 0; r < 32; r++)
                    combined[r] |= t->rows[r];
        }

        bool any = false;
        for (int r = 0; r < 32; r++) if (combined[r]) { any = true; break; }
        if (!any) continue;

        // Write the combined mask to every boost plane (temp planes stay clear).
        for (int j = 0; j < 9; j++) {
            CLATile *t = getOrCreateTile(kKromoBoost[j], tx, ty);
            for (int r = 0; r < 32; r++) t->rows[r] = combined[r];
        }
    }
}
