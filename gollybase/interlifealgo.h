// This file is part of Golly.
// See docs/License.html for the copyright notice.

/**
 *  InterLife: simultaneous 24-plane color Life with interpolated neighbor counts.
 *
 *  Each cell has a 24-bit RGB value stored across 24 bit-planes.
 *  All 24 planes advance simultaneously (no rolling dependency).
 *
 *  For each plane k, the effective neighbor count is computed from planes
 *  k-1, k, and k+1.  Two counting strategies are available per plane:
 *
 *  MAJORITY RULES (MR=true, default):
 *    Applies only when all three planes {k-1, k, k+1} are non-empty.
 *    For each of the 8 neighbor positions, a majority vote is taken across
 *    the three planes: majority(a,b,c) = 1 if at least 2 of {a,b,c} are 1.
 *    The count of majority-1 neighbor positions (0-8) is used directly.
 *    Falls back to AVERAGING when any of the three planes is empty.
 *
 *  AVERAGING (MR=false, or MR=true with < 3 non-empty planes):
 *    nonempty = number of {k-1, k, k+1} that have at least one live cell
 *    sum      = neighbor_count(k-1) + neighbor_count(k) + neighbor_count(k+1)
 *    avg      = sum / nonempty   (rational; rounded per per-plane rounding mode)
 *    If nonempty == 0: result is Deactivate (all three planes are empty).
 *
 *  ROUNDING MODES (per plane, used by averaging path):
 *    Round Up      — fractions always round up:   (num+den-1)/den
 *    Favor Up      — nearest, ties go up:          (2n+d)/(2d)
 *    Nearest Tenth — round to nearest 0.1 step
 *    Favor Down    — nearest, ties go down:        (2n+d-1)/(2d)
 *    Round Down    — always truncate:              n/d
 *
 *  For integer counts (all modes except Nearest Tenth, and MR result), the
 *  four B/S combinations give four actions:
 *    B(n) ∧  S(n)  →  Activate  (output = 1)
 *    B(n) ∧ ¬S(n)  →  Toggle    (output = 1 − current)
 *   ¬B(n) ∧  S(n)  →  Stagnate  (output = current)
 *   ¬B(n) ∧ ¬S(n)  →  Deactivate (output = 0)
 *
 *  NEAREST TENTH rule string format: "B3,3.7/S2,2.3"
 *    Single-digit integers (no decimal) parse the same as standard B/S:
 *    each digit is a separate count, so "S23" == "S2,3".
 *    A decimal point on a digit introduces a fractional entry: "3.7" → 3.7.
 *    Commas are optional separators (useful for readability).
 */

#ifndef INTERLIFEALGO_H
#define INTERLIFEALGO_H

#include "chromalifealgo.h"
#include <unordered_set>

// ---------------------------------------------------------------------------
// Rounding modes for InterLife neighbor-count averaging
// ---------------------------------------------------------------------------

enum InterRoundMode {
    INTER_ROUND_UP       = 0,   // always rounds fraction up
    INTER_FAVOR_UP       = 1,   // nearest, ties go up
    INTER_NEAREST_TENTH  = 2,   // nearest 0.1 step
    INTER_FAVOR_DOWN     = 3,   // nearest, ties go down  (default)
    INTER_ROUND_DOWN     = 4,   // always truncates
    INTER_ROUND_MODE_COUNT = 5
};

// ---------------------------------------------------------------------------

class interlifealgo : public chromalifealgo {
public:
    interlifealgo();
    virtual ~interlifealgo() {}

    static void doInitializeAlgoInfo(staticAlgoInfo &ai);

    // Full simultaneous generation per step() call.
    virtual void step();
    virtual int getSubStepCount() const { return 1; }

    // Override setcell so drawing uses interlifealgo::drawColor.
    virtual int setcell(int x, int y, int newstate);

    // Default draw color for InterLife: RGB(131, 100, 200).
    static int drawColor;

    // When true, plane k−2 (k+2) shields k−1 (k+1) from influencing plane k.
    // Defaults to false; can be toggled from the Color Rules dialog.
    static bool outerShielding;

    // Per-plane rounding mode access.
    InterRoundMode getPlaneRoundMode(int plane) const;
    void           setPlaneRoundMode(int plane, InterRoundMode mode);

    // Per-plane Majority Rules flag.
    bool getMajorityRules(int plane) const;
    void setMajorityRules(int plane, bool v);

    // Per-plane birth/survival at a given tenth-index (0..80).
    // Only meaningful when the plane's round mode is INTER_NEAREST_TENTH.
    bool getNTBirth   (int plane, int tenth) const;
    bool getNTSurvival(int plane, int tenth) const;
    void setNTBirth   (int plane, int tenth, bool v);
    void setNTSurvival(int plane, int tenth, bool v);

    // Override rule string access to handle NT format "B3,3.7/S2,2.3".
    // When mode is NEAREST_TENTH the returned/accepted string uses the NT format.
    // For other modes, delegates to chromalifealgo base.
    virtual const char *getPlaneRule(int plane);
    virtual const char *setPlaneRule(int plane, const char *rule);

private:
    InterRoundMode m_roundMode[CLA_NUM_PLANES];
    bool           m_majorityRules[CLA_NUM_PLANES];  // true = use MR when applicable

    // Nearest Tenth tables: index = count × 10  (0 = 0.0, 37 = 3.7, 80 = 8.0).
    bool m_birthT [CLA_NUM_PLANES][81];
    bool m_survT  [CLA_NUM_PLANES][81];

    // Scratch buffer for getPlaneRule (returns a pointer to this).
    mutable char m_ruleStr[256];

    // Build the NT rule string for plane into m_ruleStr.
    void buildNTRuleStr(int plane) const;

    // Parse an NT rule string "B.../S..." into the m_birthT/m_survT tables.
    // Returns nullptr on success, or an error string.
    const char *parseNTRule(int plane, const char *rule);

    // For each cell in tile (tx, ty) from plane p, compute the count of live
    // neighbours (0..8) and store in results[row][col].
    void countNeighborsInTile(int p, int tx, int ty,
                              int results[32][32]) const;

    // For each cell in tile (tx, ty), compute the majority-vote neighbor count
    // across three planes (pPrev, pSelf, pNext).  For each of the 8 neighbor
    // positions, majority(a,b,c) = 1 iff at least 2 of {a,b,c} are 1.
    void countMajorityNeighborsInTile(int pPrev, int pSelf, int pNext,
                                      int tx, int ty,
                                      int results[32][32]) const;

    // Add to `keys` all tile positions occupied by plane p, plus the 8
    // surrounding tiles for each occupied tile (the "halo" of influence).
    void collectExpandedTiles(int p,
                              std::unordered_set<uint64_t> &keys) const;

    // For each cell (r,c) in tile (tx,ty), compare the 8 Moore-neighbor
    // bit patterns of planes pPrev and pNext.  results[r][c] = true when
    // all 8 neighbor positions are identically 0 or 1 in both planes.
    // Used to suppress symmetric adjacent-plane influence on plane k.
    void checkNeighborhoodsIdentical(int pPrev, int pNext,
                                     int tx, int ty,
                                     bool results[32][32]) const;
};

#endif // INTERLIFEALGO_H
