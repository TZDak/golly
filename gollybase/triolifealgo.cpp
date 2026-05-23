// This file is part of Golly.
// See docs/License.html for the copyright notice.

#include "triolifealgo.h"
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <unordered_set>
#include <vector>

// ---------------------------------------------------------------------------
// Static data / creator
// ---------------------------------------------------------------------------

// Default: all 9 TrioLife primaries + their 15 mirrors = 0xFFFFFF (all channels=7 = white).
int triolifealgo::drawColor = 0xFFFFFF;

static lifealgo *trioCreator() { return new triolifealgo(); }

void triolifealgo::doInitializeAlgoInfo(staticAlgoInfo &ai) {
    ai.setAlgorithmName("TrioLife");
    ai.setAlgorithmCreator(&trioCreator);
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

triolifealgo::triolifealgo() : chromalifealgo()
{
    setDefaultRule();
    buildRuleStr();
    // Base-class constructor already initialised all 24 plane rules to B3/S23.
    // TrioLife ignores planeRules[] — it uses its own rule[] table instead.
}

// ---------------------------------------------------------------------------
// Rule management
// ---------------------------------------------------------------------------

void triolifealgo::setDefaultRule()
{
    // winner 0 (no unique winner) → Deactivate; winners 1-7 → Activate.
    for (int c = 0; c < 3; c++) {
        rule[c][0] = TRA_DEACTIVATE;
        for (int w = 1; w <= 7; w++)
            rule[c][w] = TRA_ACTIVATE;
    }
}

void triolifealgo::buildRuleStr()
{
    // Check if all three channels share the same 8-action sequence.
    bool allSame = true;
    for (int c = 1; c < 3 && allSame; c++)
        for (int w = 0; w < 8; w++)
            if (rule[c][w] != rule[0][w]) { allSame = false; break; }

    char rbuf[10], gbuf[10], bbuf[10];
    for (int w = 0; w < 8; w++) rbuf[w] = '0' + (int)rule[0][w];
    rbuf[8] = '\0';
    for (int w = 0; w < 8; w++) gbuf[w] = '0' + (int)rule[1][w];
    gbuf[8] = '\0';
    for (int w = 0; w < 8; w++) bbuf[w] = '0' + (int)rule[2][w];
    bbuf[8] = '\0';

    if (allSame)
        snprintf(ruleStr, sizeof(ruleStr), "Trio/%s", rbuf);
    else
        snprintf(ruleStr, sizeof(ruleStr), "Trio/%s/%s/%s", rbuf, gbuf, bbuf);
}

const char *triolifealgo::setrule(const char *s)
{
    if (!s || s[0] == '\0') return "Empty rule string";
    if (strncmp(s, "Trio", 4) != 0)
        return "TrioLife rule must begin with 'Trio'";

    const char *rest = s + 4;
    if (*rest == '\0') {
        setDefaultRule();
        buildRuleStr();
        return nullptr;
    }
    if (*rest != '/')
        return "TrioLife: expected '/' after 'Trio'";
    rest++;

    // Parse one or three groups of exactly 8 action characters ('0'–'7').
    const char *groups[3] = { nullptr, nullptr, nullptr };
    int ngroups = 0;
    const char *p = rest;

    for (int g = 0; g < 3; g++) {
        for (int w = 0; w < 8; w++) {
            if (p[w] < '0' || p[w] > '7')
                return "TrioLife: each action group must be 8 digits '0'–'7'";
        }
        groups[g] = p;
        p += 8;
        ngroups = g + 1;
        if (*p == '\0') break;
        if (*p != '/') return "TrioLife: expected '/' between action groups";
        p++;
    }
    if (*p != '\0') return "TrioLife: unexpected characters after rule groups";

    if (ngroups == 1) {
        for (int c = 0; c < 3; c++)
            for (int w = 0; w < 8; w++)
                rule[c][w] = (TrioAction)(groups[0][w] - '0');
    } else if (ngroups == 3) {
        for (int c = 0; c < 3; c++)
            for (int w = 0; w < 8; w++)
                rule[c][w] = (TrioAction)(groups[c][w] - '0');
    } else {
        return "TrioLife: expected 1 or 3 action groups";
    }

    buildRuleStr();
    return nullptr;
}

const char *triolifealgo::getrule()
{
    return ruleStr;
}

// ---------------------------------------------------------------------------
// setcell — expand 9-bit drawColor to 24-bit primary+mirror planes
// ---------------------------------------------------------------------------

int triolifealgo::setcell(int x, int y, int newstate)
{
    if (newstate == 0)
        return chromalifealgo::setcell(x, y, 0);

    if (newstate > 1) {
        // Exact 24-bit color from undo/redo or paste — pass straight through.
        return chromalifealgo::setcell(x, y, newstate);
    }

    // newstate == 1: use our fully-expanded 24-bit drawColor (primary + mirror planes).
    // drawColor is kept as a 24-bit value so the GUI infrastructure (swatch, bit
    // palette) can display it directly without any conversion.
    int dc = drawColor ? drawColor : 0xFFFFFF;
    return chromalifealgo::setcell(x, y, dc);
}

// ---------------------------------------------------------------------------
// Mirror planes — keep non-primary planes in sync with primaries
// ---------------------------------------------------------------------------

void triolifealgo::rebuildMirrors()
{
    for (int bi = 0; bi < 9; bi++) {
        int mc = kTrioMirrorCount[bi];
        if (mc == 0) continue;

        int src = kTrioPrimary[bi];
        for (int m = 0; m < mc; m++)
            clearPlane(kTrioMirrors[bi][m]);

        for (auto &kv : planes[src]) {
            int tx = (int)(uint32_t)kv.first;
            int ty = (int)(uint32_t)(kv.first >> 32);
            const CLATile *srcTile = kv.second;
            for (int m = 0; m < mc; m++) {
                CLATile *dst = getOrCreateTile(kTrioMirrors[bi][m], tx, ty);
                memcpy(dst->rows, srcTile->rows, sizeof(dst->rows));
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Helper: highest v (1–7) whose count is uniquely nonzero across all states
// ---------------------------------------------------------------------------

int triolifealgo::findWinner(const int hist[8])
{
    // Require at least three neighbours sharing the same channel value before
    // that value can win.  This threshold gives Conway-Life-like critical-mass
    // dynamics:
    //   • A 2×2 block is the minimum stable still-life (each cell has exactly
    //     3 same-value neighbours; edge-adjacent dead cells have only 2 → no birth).
    //   • Configurations with fewer than 3 shared-value neighbours produce
    //     winner = 0 (deactivate with the default rule), analogous to the
    //     under-population death rule in Conway's Life.
    //   • Larger dense clusters evolve and can birth new cells.
    for (int v = 7; v >= 1; v--) {
        if (hist[v] < 3) continue;              // need at least 3 neighbours at value v
        bool unique = true;
        for (int j = 1; j <= 7; j++) {
            if (j != v && hist[j] == hist[v]) { unique = false; break; }
        }
        if (unique) return v;
    }
    return 0;  // no winner (isolated, tied, or all singletons)
}

// ---------------------------------------------------------------------------
// Helper: apply one action to a single channel
// ---------------------------------------------------------------------------

int triolifealgo::applyAction(TrioAction a, int curC, int winner,
                              int oldR, int oldG, int oldB, int chan)
{
    switch (a) {
        case TRA_DEACTIVATE: return 0;
        case TRA_SUSTAIN:    return curC;
        case TRA_ACTIVATE:   return (curC == 0) ? winner : curC;
        case TRA_TOGGLE:     return curC ^ 7;

        case TRA_COPY_RS:          // red-shift: R←G, G←B, B←R
            if (chan == 0) return oldG;
            if (chan == 1) return oldB;
            return oldR;

        case TRA_COPY_BS:          // blue-shift: R←B, G←R, B←G
            if (chan == 0) return oldB;
            if (chan == 1) return oldR;
            return oldG;

        case TRA_FLIP_RS:          // flip + red-shift
            if (chan == 0) return oldG ^ 7;
            if (chan == 1) return oldB ^ 7;
            return oldR ^ 7;

        case TRA_FLIP_BS:          // flip + blue-shift
            if (chan == 0) return oldB ^ 7;
            if (chan == 1) return oldR ^ 7;
            return oldG ^ 7;
    }
    return curC;
}

// ---------------------------------------------------------------------------
// processTrioTile — compute new states for one 32×32 tile
// ---------------------------------------------------------------------------

void triolifealgo::processTrioTile(int tx, int ty, TileMap newMaps[9])
{
    // Build 34-element extended-row arrays for all 9 primary planes.
    // extP[bi][er]: uint64_t where bit (33-ec) = extended column ec, ec in 0..33.
    // Extended row 0 = tile row -1, extended row 1 = tile row 0, ...,
    // extended row 33 = tile row 32.
    uint64_t extP[9][34];
    for (int bi = 0; bi < 9; bi++)
        buildExtRows(kTrioPrimary[bi], tx, ty, extP[bi]);

    // Quick skip: if all extended rows are zero across all planes, nothing to do.
    bool anyLive = false;
    for (int bi = 0; bi < 9 && !anyLive; bi++)
        for (int er = 0; er < 34 && !anyLive; er++)
            if (extP[bi][er]) anyLive = true;
    if (!anyLive) return;

    // Precompute the 9-bit state for every cell in the 34×34 extended region.
    // states[er][ec]: er 0..33, ec 0..33 (ec 0 = tile column -1).
    uint16_t states[34][34];
    for (int er = 0; er < 34; er++) {
        for (int ec = 0; ec < 34; ec++) {
            uint16_t s = 0;
            int bitPos = 33 - ec;
            for (int bi = 0; bi < 9; bi++) {
                if ((extP[bi][er] >> bitPos) & 1)
                    s |= (uint16_t)(1u << bi);
            }
            states[er][ec] = s;
        }
    }

    // Compute new 9-bit states for the 32×32 tile interior.
    // In the extended layout: tile row r → extended row r+1; tile col c → ec c+1.
    uint32_t newRows[9][32];
    memset(newRows, 0, sizeof(newRows));
    bool anyNewLive = false;

    for (int row = 0; row < 32; row++) {
        int er = row + 1;
        for (int col = 0; col < 32; col++) {
            int ec = col + 1;

            uint16_t cur = states[er][ec];
            int curR = (cur >> 6) & 7;
            int curG = (cur >> 3) & 7;
            int curB =  cur       & 7;

            // Build per-channel histograms of neighbor values.
            int histR[8] = {}, histG[8] = {}, histB[8] = {};
            for (int dr = -1; dr <= 1; dr++) {
                for (int dc = -1; dc <= 1; dc++) {
                    if ((dr | dc) == 0) continue;   // skip center
                    uint16_t nb = states[er + dr][ec + dc];
                    int nR = (nb >> 6) & 7;
                    int nG = (nb >> 3) & 7;
                    int nB =  nb       & 7;
                    if (nR) histR[nR]++;
                    if (nG) histG[nG]++;
                    if (nB) histB[nB]++;
                }
            }

            // Find winning value for each channel.
            int winR = findWinner(histR);
            int winG = findWinner(histG);
            int winB = findWinner(histB);

            // Apply actions independently for each channel.
            int newR = applyAction(rule[0][winR], curR, winR, curR, curG, curB, 0);
            int newG = applyAction(rule[1][winG], curG, winG, curR, curG, curB, 1);
            int newB = applyAction(rule[2][winB], curB, winB, curR, curG, curB, 2);

            if ((newR | newG | newB) == 0) continue;   // dead cell — skip

            // Pack new 9-bit state (bit 8=R MSB ... bit 0=B LSB).
            uint16_t newState = (uint16_t)((newR << 6) | (newG << 3) | newB);
            uint32_t mask = 1u << (31 - col);
            for (int bi = 0; bi < 9; bi++) {
                if ((newState >> bi) & 1)
                    newRows[bi][row] |= mask;
            }
            anyNewLive = true;
        }
    }

    if (!anyNewLive) return;

    // Write non-empty primary plane data into newMaps[].
    uint64_t key = tileKey(tx, ty);
    for (int bi = 0; bi < 9; bi++) {
        bool hasData = false;
        for (int r = 0; r < 32 && !hasData; r++)
            if (newRows[bi][r]) hasData = true;
        if (!hasData) continue;

        CLATile *t = allocTile();
        t->clear();
        memcpy(t->rows, newRows[bi], sizeof(t->rows));
        newMaps[bi][key] = t;
    }
}

// ---------------------------------------------------------------------------
// step — full one-generation TrioLife update
// ---------------------------------------------------------------------------

void triolifealgo::step()
{
    // Collect tile positions that may have live cells or produce births:
    // every occupied primary-plane tile plus all 8 Moore neighbours.
    std::unordered_set<uint64_t> workKeys;
    for (int bi = 0; bi < 9; bi++) {
        int pp = kTrioPrimary[bi];
        for (auto &kv : planes[pp]) {
            int tx = (int)(uint32_t)kv.first;
            int ty = (int)(uint32_t)(kv.first >> 32);
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                    workKeys.insert(tileKey(tx + dx, ty + dy));
        }
    }

    // Double-buffer: compute new primary plane tiles into newMaps[].
    TileMap newMaps[9];

    for (uint64_t key : workKeys) {
        int tx = (int)(uint32_t)key;
        int ty = (int)(uint32_t)(key >> 32);
        processTrioTile(tx, ty, newMaps);
    }

    // Install new primary planes: clear old, move in new.
    for (int bi = 0; bi < 9; bi++) {
        int pp = kTrioPrimary[bi];
        clearPlane(pp);
        for (auto &kv : newMaps[bi])
            planes[pp][kv.first] = kv.second;
        newMaps[bi].clear();
    }

    // Synchronise mirror planes from the updated primaries.
    rebuildMirrors();

    poller->poll();
    m_subStep = 0;   // TrioLife is single-sub-step per generation
    generation += 1;
    popValid = false;
    invalidateBounds();
}
