// This file is part of Golly.
// See docs/License.html for the copyright notice.

#include "interlifealgo.h"
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <vector>

// ---------------------------------------------------------------------------
// Static creator / initialiser
// ---------------------------------------------------------------------------

// Default draw color: RGB(131, 100, 200).
int interlifealgo::drawColor = 0x8A08C0;

// Outer-plane shielding: off by default.
bool interlifealgo::outerShielding = true;

static lifealgo *interCreator() { return new interlifealgo(); }

void interlifealgo::doInitializeAlgoInfo(staticAlgoInfo &ai) {
    ai.setAlgorithmName("InterLife");
    ai.setAlgorithmCreator(&interCreator);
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

interlifealgo::interlifealgo() : chromalifealgo()
{
    for (int k = 0; k < CLA_NUM_PLANES; k++) {
        m_roundMode[k]     = INTER_FAVOR_DOWN;  // nearest, ties down
        m_majorityRules[k] = true;              // MR on by default
        memset(m_birthT[k], 0, sizeof(m_birthT[k]));
        memset(m_survT[k],  0, sizeof(m_survT[k]));
    }
    m_ruleStr[0] = '\0';
}

// ---------------------------------------------------------------------------
// setcell — redirect drawing sentinel (state 1) to interlifealgo::drawColor
// ---------------------------------------------------------------------------

int interlifealgo::setcell(int x, int y, int newstate) {
    if (newstate == 0)
        return chromalifealgo::setcell(x, y, 0);

    if (newstate > 1) {
        // Exact 24-bit color from undo/redo or paste — pass straight through.
        return chromalifealgo::setcell(x, y, newstate);
    }

    // newstate == 1: Golly's generic "alive" sentinel from the drawing tool.
    // Route through chromalifealgo::setcell with our own drawColor.
    int saved = chromalifealgo::drawColor;
    chromalifealgo::drawColor = interlifealgo::drawColor;
    int r = chromalifealgo::setcell(x, y, 1);
    chromalifealgo::drawColor = saved;
    return r;
}

// ---------------------------------------------------------------------------
// Per-plane rounding mode
// ---------------------------------------------------------------------------

InterRoundMode interlifealgo::getPlaneRoundMode(int plane) const {
    if (plane < 0 || plane >= CLA_NUM_PLANES) return INTER_FAVOR_DOWN;
    return m_roundMode[plane];
}

void interlifealgo::setPlaneRoundMode(int plane, InterRoundMode mode) {
    if (plane < 0 || plane >= CLA_NUM_PLANES) return;
    m_roundMode[plane] = mode;
}

// ---------------------------------------------------------------------------
// Per-plane Majority Rules flag
// ---------------------------------------------------------------------------

bool interlifealgo::getMajorityRules(int plane) const {
    if (plane < 0 || plane >= CLA_NUM_PLANES) return true;
    return m_majorityRules[plane];
}

void interlifealgo::setMajorityRules(int plane, bool v) {
    if (plane < 0 || plane >= CLA_NUM_PLANES) return;
    m_majorityRules[plane] = v;
}

// ---------------------------------------------------------------------------
// NT table accessors
// ---------------------------------------------------------------------------

bool interlifealgo::getNTBirth(int plane, int tenth) const {
    if (plane < 0 || plane >= CLA_NUM_PLANES) return false;
    if (tenth < 0 || tenth > 80) return false;
    return m_birthT[plane][tenth];
}

bool interlifealgo::getNTSurvival(int plane, int tenth) const {
    if (plane < 0 || plane >= CLA_NUM_PLANES) return false;
    if (tenth < 0 || tenth > 80) return false;
    return m_survT[plane][tenth];
}

void interlifealgo::setNTBirth(int plane, int tenth, bool v) {
    if (plane < 0 || plane >= CLA_NUM_PLANES) return;
    if (tenth < 0 || tenth > 80) return;
    m_birthT[plane][tenth] = v;
}

void interlifealgo::setNTSurvival(int plane, int tenth, bool v) {
    if (plane < 0 || plane >= CLA_NUM_PLANES) return;
    if (tenth < 0 || tenth > 80) return;
    m_survT[plane][tenth] = v;
}

// ---------------------------------------------------------------------------
// NT rule string building — emits "B3,3.7/S2,2.3" style
// ---------------------------------------------------------------------------

void interlifealgo::buildNTRuleStr(int plane) const {
    char buf[256];
    char *p = buf;

    *p++ = 'B';
    bool first = true;
    for (int t = 0; t <= 80; t++) {
        if (!m_birthT[plane][t]) continue;
        if (!first) *p++ = ',';
        first = false;
        if (t % 10 == 0)
            p += snprintf(p, 8, "%d", t / 10);
        else
            p += snprintf(p, 8, "%d.%d", t / 10, t % 10);
    }

    *p++ = '/';
    *p++ = 'S';
    first = true;
    for (int t = 0; t <= 80; t++) {
        if (!m_survT[plane][t]) continue;
        if (!first) *p++ = ',';
        first = false;
        if (t % 10 == 0)
            p += snprintf(p, 8, "%d", t / 10);
        else
            p += snprintf(p, 8, "%d.%d", t / 10, t % 10);
    }

    *p = '\0';
    strncpy(m_ruleStr, buf, sizeof(m_ruleStr) - 1);
    m_ruleStr[sizeof(m_ruleStr) - 1] = '\0';
}

// ---------------------------------------------------------------------------
// NT rule string parsing
//
// Reads one digit at a time (like standard B/S) unless that digit is
// immediately followed by '.', in which case the digit and one decimal digit
// form a fractional count (e.g. "3.7" → tenth index 37).
//
// This means "S23" is parsed identically to "S2,3": digit '2' → tenth 20,
// digit '3' → tenth 30.  Commas are optional separators, '/' resets inB/inS.
// ---------------------------------------------------------------------------

const char *interlifealgo::parseNTRule(int plane, const char *rule) {
    memset(m_birthT[plane], 0, sizeof(m_birthT[plane]));
    memset(m_survT[plane],  0, sizeof(m_survT[plane]));

    bool inB = false, inS = false, parsedAny = false;
    const char *c = rule;
    while (*c) {
        if      (*c == 'B' || *c == 'b') { inB = true;  inS = false; parsedAny = true; c++; continue; }
        else if (*c == 'S' || *c == 's') { inS = true;  inB = false; parsedAny = true; c++; continue; }
        else if (*c == '/')              { inB = false; inS = false; c++; continue; }
        else if (*c == ',')              { c++; continue; }
        else if (*c >= '0' && *c <= '9') {
            // Read exactly one digit (the integer part of this count).
            int intDigit = *c - '0'; c++;
            int fracDigit = 0;
            if (*c == '.') {
                // Fractional entry: consume dot and one decimal digit.
                c++;
                if (*c >= '0' && *c <= '9') { fracDigit = *c - '0'; c++; }
            }
            // intDigit is 0-8 (single digit), fracDigit is 0-9.
            int tenth = intDigit * 10 + fracDigit;
            // tenth is 0..89; valid range is 0..80 (0.0..8.0).
            if (tenth > 80) return "Count out of range (0.0..8.0)";
            if (inB) m_birthT[plane][tenth] = true;
            if (inS) m_survT[plane][tenth]  = true;
        } else {
            c++;  // skip unrecognised characters
        }
    }
    if (!parsedAny) return "Not a valid NT rule string";
    return nullptr;
}

// ---------------------------------------------------------------------------
// Override getPlaneRule / setPlaneRule for NT mode
// ---------------------------------------------------------------------------

const char *interlifealgo::getPlaneRule(int plane) {
    if (plane < 0 || plane >= CLA_NUM_PLANES) return "";
    if (m_roundMode[plane] == INTER_NEAREST_TENTH) {
        buildNTRuleStr(plane);
        return m_ruleStr;
    }
    return chromalifealgo::getPlaneRule(plane);
}

const char *interlifealgo::setPlaneRule(int plane, const char *rule) {
    if (plane < 0 || plane >= CLA_NUM_PLANES) return "Bad plane index";
    if (m_roundMode[plane] == INTER_NEAREST_TENTH) {
        return parseNTRule(plane, rule);
    }
    return chromalifealgo::setPlaneRule(plane, rule);
}

// ---------------------------------------------------------------------------
// countNeighborsInTile — 8-neighbour counts from a single plane
// ---------------------------------------------------------------------------

void interlifealgo::countNeighborsInTile(int p, int tx, int ty,
                                         int results[32][32]) const {
    const CLATile *tiles[3][3];
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            tiles[dy + 1][dx + 1] = getTile(p, tx + dx, ty + dy);

    for (int r = 0; r < 32; r++) {
        for (int c = 0; c < 32; c++) {
            int count = 0;
            for (int dr = -1; dr <= 1; dr++) {
                int nr = r + dr, tyr;
                if      (nr < 0)   { nr += 32; tyr = 0; }
                else if (nr >= 32) { nr -= 32; tyr = 2; }
                else               {           tyr = 1; }

                for (int dc = -1; dc <= 1; dc++) {
                    if (!dr && !dc) continue;
                    int nc = c + dc, txc;
                    if      (nc < 0)   { nc += 32; txc = 0; }
                    else if (nc >= 32) { nc -= 32; txc = 2; }
                    else               {           txc = 1; }

                    const CLATile *t = tiles[tyr][txc];
                    if (t) count += (t->rows[nr] >> (31 - nc)) & 1;
                }
            }
            results[r][c] = count;
        }
    }
}

// ---------------------------------------------------------------------------
// countMajorityNeighborsInTile
//
// For each of 8 neighbor positions of each cell, take a majority vote across
// three planes (pPrev, pSelf, pNext).  majority(a,b,c) = 1 iff ≥2 are 1.
// Sums the majority bits to yield a count 0-8 per cell.
// ---------------------------------------------------------------------------

void interlifealgo::countMajorityNeighborsInTile(int pPrev, int pSelf, int pNext,
                                                  int tx, int ty,
                                                  int results[32][32]) const {
    // Cache 3×3 tile blocks for each of the three planes.
    const CLATile *tP[3][3], *tS[3][3], *tN[3][3];
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            tP[dy+1][dx+1] = getTile(pPrev, tx+dx, ty+dy);
            tS[dy+1][dx+1] = getTile(pSelf, tx+dx, ty+dy);
            tN[dy+1][dx+1] = getTile(pNext, tx+dx, ty+dy);
        }
    }

    for (int r = 0; r < 32; r++) {
        for (int c = 0; c < 32; c++) {
            int count = 0;
            for (int dr = -1; dr <= 1; dr++) {
                int nr = r + dr, tyr;
                if      (nr < 0)   { nr += 32; tyr = 0; }
                else if (nr >= 32) { nr -= 32; tyr = 2; }
                else               {           tyr = 1; }

                for (int dc = -1; dc <= 1; dc++) {
                    if (!dr && !dc) continue;
                    int nc = c + dc, txc;
                    if      (nc < 0)   { nc += 32; txc = 0; }
                    else if (nc >= 32) { nc -= 32; txc = 2; }
                    else               {           txc = 1; }

                    int bit = 1u << (31 - nc);
                    int bP  = tP[tyr][txc] ? ((tP[tyr][txc]->rows[nr] & bit) != 0) : 0;
                    int bSl = tS[tyr][txc] ? ((tS[tyr][txc]->rows[nr] & bit) != 0) : 0;
                    int bN  = tN[tyr][txc] ? ((tN[tyr][txc]->rows[nr] & bit) != 0) : 0;
                    // Majority: at least 2 of 3 are 1.
                    count += ((bP + bSl + bN) >= 2) ? 1 : 0;
                }
            }
            results[r][c] = count;
        }
    }
}

// ---------------------------------------------------------------------------
// collectExpandedTiles — all tiles in plane p plus their 8 surrounding tiles
// ---------------------------------------------------------------------------

void interlifealgo::collectExpandedTiles(int p,
                                         std::unordered_set<uint64_t> &keys) const {
    for (auto &kv : planes[p]) {
        int tx = (int)(uint32_t)kv.first;
        int ty = (int)(uint32_t)(kv.first >> 32);
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++)
                keys.insert(tileKey(tx + dx, ty + dy));
    }
}

// ---------------------------------------------------------------------------
// checkNeighborhoodsIdentical
//
// For each cell (r,c) in tile (tx,ty), compares the full 3×3 Moore
// NEIGHBORHOOD (all 9 cells: 8 surrounding neighbors + the center cell) of
// plane pPrev with that of plane pNext.  Sets results[r][c]=true when every
// one of the 9 positions is the same in both planes.
//
// "Neighborhood" (9 cells, center included) is intentionally different from
// "neighbors" (8 cells, center excluded).  The center bit is critical: an
// isolated live cell has all-zero 8-neighbor bits just like an empty plane,
// so excluding the center would silently suppress it.
//
// Rationale: if kPrev and kNext present an identical 3×3 neighborhood to
// plane k at a cell, their influence is symmetric and should be cancelled to
// protect a lone structure in k from being disrupted by its own symmetric
// echo in the adjacent planes.
// ---------------------------------------------------------------------------

void interlifealgo::checkNeighborhoodsIdentical(int pPrev, int pNext,
                                                 int tx, int ty,
                                                 bool results[32][32]) const {
    // Cache the 3×3 tile blocks for both planes.
    const CLATile *tP[3][3], *tN[3][3];
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            tP[dy+1][dx+1] = getTile(pPrev, tx+dx, ty+dy);
            tN[dy+1][dx+1] = getTile(pNext, tx+dx, ty+dy);
        }
    }

    for (int r = 0; r < 32; r++) {
        for (int c = 0; c < 32; c++) {
            bool identical = true;
            for (int dr = -1; dr <= 1 && identical; dr++) {
                int nr = r + dr, tyr;
                if      (nr < 0)   { nr += 32; tyr = 0; }
                else if (nr >= 32) { nr -= 32; tyr = 2; }
                else               {           tyr = 1; }

                for (int dc = -1; dc <= 1 && identical; dc++) {
                    // All 9 cells compared — center cell is NOT skipped.
                    int nc = c + dc, txc;
                    if      (nc < 0)   { nc += 32; txc = 0; }
                    else if (nc >= 32) { nc -= 32; txc = 2; }
                    else               {           txc = 1; }

                    uint32_t bitMask = 1u << (31 - nc);
                    int bP = tP[tyr][txc] ? ((tP[tyr][txc]->rows[nr] & bitMask) != 0) : 0;
                    int bN = tN[tyr][txc] ? ((tN[tyr][txc]->rows[nr] & bitMask) != 0) : 0;
                    if (bP != bN) identical = false;
                }
            }
            results[r][c] = identical;
        }
    }
}

// ---------------------------------------------------------------------------
// B/S action helper
// ---------------------------------------------------------------------------

static inline int applyBSAction(int current, bool b, bool s) {
    if ( b &&  s) return 1;            // Activate
    if ( b && !s) return 1 - current;  // Toggle
    if (!b &&  s) return current;      // Stagnate
    return 0;                          // Deactivate
}

// ---------------------------------------------------------------------------
// step — simultaneous update of all 24 planes
//
// LOCAL NON-EMPTY: a plane is locally non-empty at cell (r,c) if it has any
// live cell in the 9-cell Moore neighborhood (8 neighbors + center) at that
// position.  This is evaluated PER CELL.
//
// OUTER-PLANE SHIELDING: before consulting plane k-1 (or k+1), check whether
// plane k-2 (or k+2) is locally non-empty at that same position.  If the
// outer plane IS locally non-empty, the adjacent plane is treated as locally
// empty — its contribution is suppressed ("shielded").  This limits cross-
// plane infection and reduces run-away population growth.
//
// MAJORITY RULES: fires only when all three effective planes (after shielding)
// are locally non-empty.  Otherwise the averaging path is used.
// ---------------------------------------------------------------------------

void interlifealgo::step() {
    bool planeHasCells[CLA_NUM_PLANES];
    for (int k = 0; k < CLA_NUM_PLANES; k++)
        planeHasCells[k] = !planes[k].empty();

    TileMap newMaps[CLA_NUM_PLANES];

    for (int k = 0; k < CLA_NUM_PLANES; k++) {
        int kPrev     = (k - 1 + CLA_NUM_PLANES) % CLA_NUM_PLANES;
        int kNext     = (k + 1)                   % CLA_NUM_PLANES;
        int kPrevPrev = (k - 2 + CLA_NUM_PLANES) % CLA_NUM_PLANES;
        int kNextNext = (k + 2)                   % CLA_NUM_PLANES;

        bool hasPrev     = planeHasCells[kPrev];
        bool hasSelf     = planeHasCells[k];
        bool hasNext     = planeHasCells[kNext];
        // Outer-plane shielding: only consulted when the toggle is on.
        bool hasPrevPrev = outerShielding && planeHasCells[kPrevPrev];
        bool hasNextNext = outerShielding && planeHasCells[kNextNext];

        // MR possible only if all three adjacent planes globally exist
        // (a globally empty plane is locally empty everywhere).
        bool mightUseMR = m_majorityRules[k] && hasPrev && hasSelf && hasNext;

        std::unordered_set<uint64_t> candidates;
        collectExpandedTiles(kPrev, candidates);
        collectExpandedTiles(k,     candidates);
        collectExpandedTiles(kNext, candidates);

        InterRoundMode mode = m_roundMode[k];

        for (uint64_t key : candidates) {
            int tx = (int)(uint32_t)key;
            int ty = (int)(uint32_t)(key >> 32);

            // Per-plane 8-neighbor counts.
            int cntPrev[32][32]={}, cntSelf[32][32]={}, cntNext[32][32]={};
            int cntPP  [32][32]={}, cntNN  [32][32]={};
            if (hasPrev)     countNeighborsInTile(kPrev,     tx, ty, cntPrev);
            if (hasSelf)     countNeighborsInTile(k,         tx, ty, cntSelf);
            if (hasNext)     countNeighborsInTile(kNext,     tx, ty, cntNext);
            if (hasPrevPrev) countNeighborsInTile(kPrevPrev, tx, ty, cntPP);
            if (hasNextNext) countNeighborsInTile(kNextNext, tx, ty, cntNN);

            // Identical-neighborhood suppression.
            // If kPrev and kNext have the same 8-neighbor pattern at a cell,
            // both are suppressed: a structure in plane k is insulated from
            // the symmetric "echo" of itself in the planes on both sides.
            bool sameNbr[32][32] = {};
            if (hasPrev && hasNext)
                checkNeighborhoodsIdentical(kPrev, kNext, tx, ty, sameNbr);

            // MR counts (computed regardless of shielding; used only when
            // neither adjacent plane is shielded at the specific cell).
            int mrCount[32][32] = {};
            if (mightUseMR)
                countMajorityNeighborsInTile(kPrev, k, kNext, tx, ty, mrCount);

            // Center-cell tiles for the local-nonempty check.
            const CLATile *kTile   = getTile(k,         tx, ty);
            const CLATile *prevTile= hasPrev     ? getTile(kPrev,     tx, ty) : nullptr;
            const CLATile *nextTile= hasNext     ? getTile(kNext,     tx, ty) : nullptr;
            const CLATile *ppTile  = hasPrevPrev ? getTile(kPrevPrev, tx, ty) : nullptr;
            const CLATile *nnTile  = hasNextNext ? getTile(kNextNext, tx, ty) : nullptr;

            uint32_t outRows[32] = {};
            bool anyOut = false;

            for (int r = 0; r < 32; r++) {
                uint32_t kRow    = kTile    ? kTile->rows[r]    : 0u;
                uint32_t prevRow = prevTile ? prevTile->rows[r] : 0u;
                uint32_t nextRow = nextTile ? nextTile->rows[r] : 0u;
                uint32_t ppRow   = ppTile   ? ppTile->rows[r]   : 0u;
                uint32_t nnRow   = nnTile   ? nnTile->rows[r]   : 0u;

                for (int c = 0; c < 32; c++) {
                    int current = (kRow >> (31 - c)) & 1;
                    int bit = 31 - c;

                    // Outer-plane local-nonempty (the "shields").
                    bool ppNE = (cntPP[r][c] > 0) || ((ppRow >> bit) & 1);
                    bool nnNE = (cntNN[r][c] > 0) || ((nnRow >> bit) & 1);

                    // Effective local-nonempty after shielding:
                    //   kPrev is visible only when kPrevPrev is locally empty.
                    //   kNext is visible only when kNextNext is locally empty.
                    //   k itself is never shielded.
                    bool rawPrevNE = (cntPrev[r][c] > 0) || ((prevRow >> bit) & 1);
                    bool rawNextNE = (cntNext[r][c] > 0) || ((nextRow >> bit) & 1);
                    // Suppress kPrev/kNext when they have identical Moore-neighbor
                    // patterns at this cell (symmetric influence cancels out).
                    bool localPrevNE = !ppNE && rawPrevNE && !sameNbr[r][c];
                    bool localSelfNE = (cntSelf[r][c] > 0) || (current != 0);
                    bool localNextNE = !nnNE && rawNextNE && !sameNbr[r][c];
                    int  localNonempty = (localPrevNE ? 1 : 0)
                                       + (localSelfNE ? 1 : 0)
                                       + (localNextNE ? 1 : 0);

                    int newState;
                    if (localNonempty == 0) {
                        newState = 0;

                    } else if (mightUseMR && localPrevNE && localSelfNE && localNextNE) {
                        // MR: all three effective planes locally present → majority vote.
                        // (MR counts were computed from unshielded kPrev/kNext, but MR
                        //  only fires when neither is shielded, so the counts are valid.)
                        int n = mrCount[r][c];
                        if (n > 8) n = 8;
                        bool b = planeBirth(k, n);
                        bool s = planeSurvival(k, n);
                        newState = applyBSAction(current, b, s);

                    } else {
                        // Averaging: use only the effective (unshielded) plane counts.
                        int effPrev = localPrevNE ? cntPrev[r][c] : 0;
                        int effNext = localNextNE ? cntNext[r][c] : 0;
                        int num = effPrev + cntSelf[r][c] + effNext;
                        int den = localNonempty;

                        if (mode == INTER_NEAREST_TENTH) {
                            int tenth = (20 * num + den) / (2 * den);
                            if (tenth > 80) tenth = 80;
                            bool b = m_birthT[k][tenth];
                            bool s = m_survT[k][tenth];
                            newState = applyBSAction(current, b, s);
                        } else {
                            int n;
                            switch (mode) {
                                case INTER_ROUND_UP:   n = (num + den - 1) / den; break;
                                case INTER_FAVOR_UP:   n = (2*num + den)     / (2*den); break;
                                case INTER_FAVOR_DOWN: n = (2*num + den - 1) / (2*den); break;
                                case INTER_ROUND_DOWN:
                                default:               n = num / den; break;
                            }
                            if (n > 8) n = 8;
                            bool b = planeBirth(k, n);
                            bool s = planeSurvival(k, n);
                            newState = applyBSAction(current, b, s);
                        }
                    }

                    if (newState) {
                        outRows[r] |= (1u << (31 - c));
                        anyOut = true;
                    }
                }
            }

            if (anyOut) {
                CLATile *t = allocTile();
                memcpy(t->rows, outRows, sizeof(outRows));
                newMaps[k][key] = t;
            }
        }
    }

    for (int k = 0; k < CLA_NUM_PLANES; k++) {
        clearPlane(k);
        planes[k] = std::move(newMaps[k]);
    }

    poller->poll();
    m_subStep = 0;
    generation += 1;
    popValid = false;
    invalidateBounds();
}
