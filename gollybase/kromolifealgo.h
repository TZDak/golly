// This file is part of Golly.
// See docs/License.html for the copyright notice.

/**
 *  KromoLife: a variant of ChromaLife with 12 active bit-planes and 12 derived
 *  lower-nibble planes split into:
 *    • 9 "boost" planes  (upper 3 bits of lower nibble per channel)
 *    • 3 "temp"  planes  (lowest bit of each channel byte — temporary storage)
 *
 *  Plane layout (planes[k] = bit k of 24-bit RGB):
 *    Active planes — upper nibble of each channel:
 *      Red   bits 23-20 → plane indices 23,22,21,20
 *      Green bits 15-12 → plane indices 15,14,13,12
 *      Blue  bits  7-4  → plane indices  7, 6, 5, 4
 *    Boost planes — upper 3 bits of lower nibble (brightness boost):
 *      Red   bits 19-17 → plane indices 19,18,17
 *      Green bits 11-9  → plane indices 11,10, 9
 *      Blue  bits  3-1  → plane indices  3, 2, 1
 *    Temp planes — lowest bit of each channel byte (transient storage):
 *      Red   bit 16     → plane index 16
 *      Green bit  8     → plane index  8
 *      Blue  bit  0     → plane index  0
 *
 *  One generation = 4 sub-steps, each advancing 3 planes (one per channel):
 *    Sub-step 0: backup bits 20→0, 12→16, 4→8; then run 23→4, 15→20, 7→12.
 *    Sub-step 1: run 22→23, 14→15, 6→7.
 *    Sub-step 2: run 21→22, 13→14, 5→6.
 *    Sub-step 3: run 0→21, 16→13, 8→5 (from temp); derive boost planes.
 *
 *  After sub-step 3 the boost planes are set to the OR of all 12 active planes
 *  (any live cell carries at least RGB(14,14,14)) and the temp planes are cleared.
 *
 *  setcell() forces the boost bits on but leaves temp bits (0, 8, 16) off.
 */

#ifndef KROMOLIFEALGO_H
#define KROMOLIFEALGO_H

#include "chromalifealgo.h"

// Active plane indices (upper nibble per channel, indices into planes[])
static const int kKromoActive[12] = {
   23, 22, 21, 20,    // Red   bits 23-20
   15, 14, 13, 12,    // Green bits 15-12
    7,  6,  5,  4     // Blue  bits  7-4
};

// Boost plane indices (upper 3 bits of lower nibble — brightness boost)
static const int kKromoBoost[9] = {
   19, 18, 17,        // Red   bits 19-17
   11, 10,  9,        // Green bits 11-9
    3,  2,  1         // Blue  bits  3-1
};

// Temp plane indices (lowest bit of each channel byte — transient storage)
static const int kKromoTemp[3] = { 16, 8, 0 };   // Red, Green, Blue

// All 12 lower-nibble indices (boost + temp) — kept for UI skip-detection
static const int kKromoSkip[12] = {
   19, 18, 17, 16,    // Red   bits 19-16
   11, 10,  9,  8,    // Green bits 11-8
    3,  2,  1,  0     // Blue  bits  3-0
};

// Mask covering all lower-nibble bits of each channel
static const int KROMO_SKIP_MASK  = 0x0F0F0F;
// Mask covering only the 9 boost bits (upper 3 of lower nibble per channel)
static const int KROMO_BOOST_MASK = 0x0E0E0E;
// Mask covering only the 12 active bits (upper nibble per channel)
static const int KROMO_ACTIVE_MASK = 0xF0F0F0;

class kromolifealgo : public chromalifealgo {
public:
    kromolifealgo();
    virtual ~kromolifealgo() {}

    // Draw color: separate from ChromaLife's static (default has skip bits forced on)
    static int drawColor;

    virtual int  setcell(int x, int y, int newstate);
    virtual void step();
    virtual int  getSubStepCount() const { return 4; }

    static void doInitializeAlgoInfo(staticAlgoInfo &ai);

private:
    // After evolving the 12 active planes, derive all 12 skip planes so that
    // each skip plane cell mirrors the OR of the 4 active planes in its channel.
    void deriveSkipPlanes();
};

#endif // KROMOLIFEALGO_H
