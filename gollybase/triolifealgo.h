// This file is part of Golly.
// See docs/License.html for the copyright notice.

/**
 *  TrioLife: 9-plane color Life with per-channel (R,G,B) histogram-based rules.
 *
 *  Each cell holds a 9-bit internal state: bits 8-6 = Red (3 bits),
 *  bits 5-3 = Green, bits 2-0 = Blue.  Channel values range 0 (off) to 7 (max).
 *
 *  Display mapping (24 chromalifealgo planes → 24-bit RGB):
 *    The 9 bits are spread across all 24 planes so that the natural
 *    chromalifealgo rendering (plane k → bit k of 24-bit color) gives
 *    each channel weight 128 + 96 + 31 = 255 when fully set:
 *
 *      R MSB (r₂) → plane 23               weight 0x800000  (R += 128)
 *      R mid (r₁) → planes 22, 21          weight 0x600000  (R +=  96)
 *      R LSB (r₀) → planes 20-16           weight 0x1F0000  (R +=  31)
 *      G MSB (g₂) → plane 15               weight 0x008000  (G += 128)
 *      G mid (g₁) → planes 14, 13          weight 0x006000  (G +=  96)
 *      G LSB (g₀) → planes 12-8            weight 0x001F00  (G +=  31)
 *      B MSB (b₂) → plane  7               weight 0x000080  (B += 128)
 *      B mid (b₁) → planes  6,  5          weight 0x000060  (B +=  96)
 *      B LSB (b₀) → planes  4- 0           weight 0x00001F  (B +=  31)
 *
 *  For each channel (R, G, B) per step:
 *    1. Build histogram of that channel's values (1–7) across the 8 neighbors.
 *    2. Find the "winning" value: the highest v where count[v] ≥ 3 and
 *       count[v] is unique among all values with count ≥ 3.
 *       Winner = 0 if no value has count ≥ 3 (too few supporters, or tied).
 *       This threshold gives a 2×2 same-value block as the minimum stable
 *       still-life (analogous to Conway's block), with no explosive birth
 *       from sparse neighbourhoods.
 *    3. Apply rule[channel][winner] → TrioAction to produce the new value.
 *
 *  All three channels are updated simultaneously from the previous state.
 *
 *  Rule string: "Trio"                        — default rule
 *               "Trio/XXXXXXXX"               — same 8 actions for all channels
 *               "Trio/XXXXXXXX/YYYYYYYY/ZZZZZZZZ" — per-channel R/G/B
 *  Each character is '0'–'7' encoding a TrioAction for winner values 0–7.
 *  Default: '0' (Deactivate) for winner 0, '2' (Activate) for winners 1–7
 *           → "Trio/02222222"
 */

#ifndef TRIOLIFEALGO_H
#define TRIOLIFEALGO_H

#include "chromalifealgo.h"

// ---------------------------------------------------------------------------
// TrioAction — 8 possible per-channel cell actions
// ---------------------------------------------------------------------------
enum TrioAction : uint8_t {
    TRA_DEACTIVATE = 0,  // channel → 0
    TRA_SUSTAIN    = 1,  // channel stays as-is
    TRA_ACTIVATE   = 2,  // dead → winner value; alive → keep current
    TRA_TOGGLE     = 3,  // channel XOR 7  (complement in 3-bit space)
    TRA_COPY_RS    = 4,  // red-shift copy-from:   R←G, G←B, B←R
    TRA_COPY_BS    = 5,  // blue-shift copy-from:  R←B, G←R, B←G
    TRA_FLIP_RS    = 6,  // flip + red-shift:       R←(G^7), G←(B^7), B←(R^7)
    TRA_FLIP_BS    = 7   // flip + blue-shift:      R←(B^7), G←(R^7), B←(G^7)
};

// ---------------------------------------------------------------------------
// Plane layout
// ---------------------------------------------------------------------------

// Primary plane index for each of the 9 state bits.
// Bit index: 0 = B LSB, 1 = B mid, 2 = B MSB,
//            3 = G LSB, 4 = G mid, 5 = G MSB,
//            6 = R LSB, 7 = R mid, 8 = R MSB.
static const int kTrioPrimary[9] = {
     4,   // bit 0: B LSB  → display plane 4  (+ mirrors 3,2,1,0)
     6,   // bit 1: B mid  → display plane 6  (+ mirror 5)
     7,   // bit 2: B MSB  → display plane 7  (no mirrors)
    12,   // bit 3: G LSB  → display plane 12 (+ mirrors 11,10,9,8)
    14,   // bit 4: G mid  → display plane 14 (+ mirror 13)
    15,   // bit 5: G MSB  → display plane 15 (no mirrors)
    20,   // bit 6: R LSB  → display plane 20 (+ mirrors 19,18,17,16)
    22,   // bit 7: R mid  → display plane 22 (+ mirror 21)
    23    // bit 8: R MSB  → display plane 23 (no mirrors)
};

// Number of mirror planes per primary (max 4).
static const int kTrioMirrorCount[9] = { 4, 1, 0, 4, 1, 0, 4, 1, 0 };

// Mirror plane indices (unused trailing entries are -1).
static const int kTrioMirrors[9][4] = {
    {  3,  2,  1,  0 },  // bit 0: B LSB mirrors
    {  5, -1, -1, -1 },  // bit 1: B mid mirror
    { -1, -1, -1, -1 },  // bit 2: B MSB — none
    { 11, 10,  9,  8 },  // bit 3: G LSB mirrors
    { 13, -1, -1, -1 },  // bit 4: G mid mirror
    { -1, -1, -1, -1 },  // bit 5: G MSB — none
    { 19, 18, 17, 16 },  // bit 6: R LSB mirrors
    { 21, -1, -1, -1 },  // bit 7: R mid mirror
    { -1, -1, -1, -1 }   // bit 8: R MSB — none
};

// ---------------------------------------------------------------------------
class triolifealgo : public chromalifealgo {
public:
    triolifealgo();
    virtual ~triolifealgo() {}

    // lifealgo interface
    virtual int         setcell(int x, int y, int newstate);
    virtual void        step();
    virtual const char *setrule(const char *s);
    virtual const char *getrule();
    virtual int         getSubStepCount() const { return 1; }

    // Draw color: 9-bit value (0–511); default = 511 = all channels max = white.
    static int drawColor;

    // Per-channel rule table.
    //   rule[chan][winner]
    //   chan:   0=R, 1=G, 2=B
    //   winner: 0 (no unique winner), 1–7 (winning channel value)
    TrioAction rule[3][8];

    static void doInitializeAlgoInfo(staticAlgoInfo &ai);

private:
    char ruleStr[256];

    void setDefaultRule();
    void buildRuleStr();
    void rebuildMirrors();

    // Per-tile computation: reads from planes[], writes new data to newMaps[9].
    void processTrioTile(int tx, int ty, TileMap newMaps[9]);

    // Find the winning channel value (highest v with count ≥ 3 and a unique count).
    static int findWinner(const int hist[8]);

    // Apply one action to a single channel.
    //   curC:  current value of this channel (0–7)
    //   winner: winner value for this channel (0–7)
    //   oldR/G/B: full channel values of this cell BEFORE update
    //   chan:  0=R, 1=G, 2=B  (determines which source to copy from)
    static int applyAction(TrioAction a, int curC, int winner,
                           int oldR, int oldG, int oldB, int chan);
};

#endif // TRIOLIFEALGO_H
