// This file is part of Golly.
// See docs/License.html for the copyright notice.

#include "chromalifealgo.h"
#include "util.h"
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <climits>
#include <algorithm>
#include <vector>

// ---------------------------------------------------------------------------
// Static creator/initialiser
// ---------------------------------------------------------------------------

// Default draw color: RGB(126, 7, 224) — two 6-plane groups separated by 6 off layers.
int chromalifealgo::drawColor = 0x7E07E0;

static lifealgo *creator() { return new chromalifealgo(); }

void chromalifealgo::doInitializeAlgoInfo(staticAlgoInfo &ai) {
    ai.setAlgorithmName("ChromaLife");
    ai.setAlgorithmCreator(&creator);
    ai.setDefaultBaseStep(1);
    ai.setDefaultMaxMem(0);
    ai.minstates = 2;
    ai.maxstates = 2;
    ai.defgradient = false;
    // state 0 = dead (black), state 1 = alive (white placeholder;
    // actual colour is computed from 24 planes in draw())
    ai.defr[0] = ai.defg[0] = ai.defb[0] = 0;
    ai.defr[1] = ai.defg[1] = ai.defb[1] = 255;
    ai.defr1 = ai.defg1 = ai.defb1 = 0;
    ai.defr2 = ai.defg2 = ai.defb2 = 255;
}

// ---------------------------------------------------------------------------
// Constructor / Destructor
// ---------------------------------------------------------------------------

chromalifealgo::chromalifealgo()
    : maxMemMB(0), m_subStep(0), popValid(false),
      minTX(0), minTY(0), maxTX(-1), maxTY(-1), boundsValid(false)
{
    generation = 0;
    increment  = 1;
    ruleString[0] = '\0';

    // Set all planes to Conway's Life by default
    for (int k = 0; k < CLA_NUM_PLANES; k++) {
        planeRules[k].setrule("B3/S23", this);
    }
    buildRuleString();
}

chromalifealgo::~chromalifealgo() {
    for (int k = 0; k < CLA_NUM_PLANES; k++) {
        for (auto &kv : planes[k]) {
            delete kv.second;
        }
        planes[k].clear();
    }
}

// ---------------------------------------------------------------------------
// Tile helpers
// ---------------------------------------------------------------------------

CLATile *chromalifealgo::allocTile() {
    CLATile *t = new CLATile();
    t->clear();
    return t;
}

void chromalifealgo::freeTile(CLATile *t) {
    delete t;
}

void chromalifealgo::clearPlane(int plane) {
    for (auto &kv : planes[plane]) {
        delete kv.second;
    }
    planes[plane].clear();
}

CLATile *chromalifealgo::getTile(int plane, int tx, int ty) const {
    auto it = planes[plane].find(tileKey(tx, ty));
    if (it == planes[plane].end()) return nullptr;
    return it->second;
}

void chromalifealgo::copyPlane(int src, int dst) {
    clearPlane(dst);
    for (auto &kv : planes[src]) {
        CLATile *srcTile = kv.second;
        CLATile *dstTile = allocTile();
        memcpy(dstTile->rows, srcTile->rows, sizeof(srcTile->rows));
        planes[dst][kv.first] = dstTile;
    }
}

void chromalifealgo::removeEmptyTiles(int plane) {
    std::vector<uint64_t> toRemove;
    for (auto &kv : planes[plane])
        if (kv.second->isEmpty()) toRemove.push_back(kv.first);
    for (auto key : toRemove) {
        delete planes[plane][key];
        planes[plane].erase(key);
    }
}

CLATile *chromalifealgo::getOrCreateTile(int plane, int tx, int ty) {
    uint64_t key = tileKey(tx, ty);
    auto it = planes[plane].find(key);
    if (it != planes[plane].end()) return it->second;
    CLATile *t = allocTile();
    planes[plane][key] = t;
    return t;
}

// ---------------------------------------------------------------------------
// Bit helpers: cell c of row r in a tile (bit 31-c = MSB = col 0)
// ---------------------------------------------------------------------------

static inline int getTileBit(const CLATile *t, int c, int r) {
    if (!t) return 0;
    return (t->rows[r] >> (31 - c)) & 1;
}

static inline void setTileBit(CLATile *t, int c, int r, int v) {
    uint32_t mask = (uint32_t)1 << (31 - c);
    if (v) t->rows[r] |= mask;
    else   t->rows[r] &= ~mask;
}

// ---------------------------------------------------------------------------
// setcell / getcell — state is a 24-bit RGB composite
// ---------------------------------------------------------------------------

int chromalifealgo::setcell(int x, int y, int newstate) {
    // State 1 is Golly's generic "alive" sentinel (used by the drawing tool
    // and by readpattern for 2-state files).  Map it to the current draw color.
    // Any value > 1 is an exact 24-bit RGB color (e.g. from undo/redo, paste,
    // or a ChromaLife-native file) and must be stored without remapping.
    if (newstate == 1) newstate = drawColor ? drawColor : (1 << CLA_NUM_PLANES) - 1;

    int tx = x >> 5;   // tile x (floor div 32)
    int ty = y >> 5;
    int cx = x & 31;   // col within tile
    int cy = y & 31;   // row within tile

    // Handle negative coordinates (arithmetic right shift)
    if (x < 0) { tx = (x - 31) / 32; cx = x - tx * 32; }
    if (y < 0) { ty = (y - 31) / 32; cy = y - ty * 32; }

    for (int k = 0; k < CLA_NUM_PLANES; k++) {
        int bit = (newstate >> k) & 1;
        if (bit) {
            getOrCreateTile(k, tx, ty);
            setTileBit(planes[k][tileKey(tx, ty)], cx, cy, 1);
        } else {
            CLATile *t = getTile(k, tx, ty);
            if (t) setTileBit(t, cx, cy, 0);
        }
    }
    popValid = false;
    invalidateBounds();
    return 0;
}

int chromalifealgo::getcell(int x, int y) {
    int tx = x >> 5;
    int ty = y >> 5;
    int cx = x & 31;
    int cy = y & 31;
    if (x < 0) { tx = (x - 31) / 32; cx = x - tx * 32; }
    if (y < 0) { ty = (y - 31) / 32; cy = y - ty * 32; }

    int state = 0;
    for (int k = 0; k < CLA_NUM_PLANES; k++) {
        const CLATile *t = getTile(k, tx, ty);
        if (t && getTileBit(t, cx, cy)) state |= (1 << k);
    }
    return state;
}

int chromalifealgo::nextcell(int x, int y, int &v) {
    // Find next live cell at or after (x, y) in the same row y.
    // Returns offset from x, or -1 if none found.
    auto floorDiv32 = [](int c) -> int {
        return (c >= 0) ? (c >> 5) : (c - 31) / 32;
    };
    int ty = floorDiv32(y);
    int cy = y - ty * 32;
    int txStart = floorDiv32(x);
    int cxStart = x - txStart * 32;

    // Collect tile x-coords in this row from all planes, >= txStart
    std::vector<int> txVec;
    for (int k = 0; k < CLA_NUM_PLANES; k++) {
        for (auto &kv : planes[k]) {
            int ktx = (int)(uint32_t)kv.first;
            int kty = (int)(uint32_t)(kv.first >> 32);
            if (kty == ty && ktx >= txStart)
                txVec.push_back(ktx);
        }
    }
    // Deduplicate and sort
    std::sort(txVec.begin(), txVec.end());
    txVec.erase(std::unique(txVec.begin(), txVec.end()), txVec.end());

    for (int tx : txVec) {
        int start_cx = (tx == txStart) ? cxStart : 0;
        for (int cx = start_cx; cx < 32; cx++) {
            int s = 0;
            for (int k = 0; k < CLA_NUM_PLANES; k++) {
                const CLATile *t = getTile(k, tx, ty);
                if (t && ((t->rows[cy] >> (31 - cx)) & 1))
                    s |= (1 << k);
            }
            // Return state 1 (not raw 24-bit) so writerle()'s "!$bo"[state+2]
            // index stays in bounds for 2-state RLE encoding.
            if (s) { v = 1; return (tx * 32 + cx) - x; }
        }
    }
    return -1;
}

void chromalifealgo::endofpattern() {
    poller->bailIfCalculating();
    // Remove empty tiles from all planes
    for (int k = 0; k < CLA_NUM_PLANES; k++) {
        std::vector<uint64_t> toRemove;
        for (auto &kv : planes[k]) {
            if (kv.second->isEmpty()) toRemove.push_back(kv.first);
        }
        for (auto key : toRemove) {
            delete planes[k][key];
            planes[k].erase(key);
        }
    }
    popValid = false;
    invalidateBounds();
}

// ---------------------------------------------------------------------------
// Undo/redo binary serialization
// ---------------------------------------------------------------------------
//
// Format:
//   4 bytes  : magic "CLA1"
//   4 bytes  : uint32_t genLen  (byte length of generation decimal string)
//   genLen bytes: generation as ASCII decimal (no null terminator in file)
//   For each plane k = 0..23:
//     4 bytes  : uint32_t ntiles
//     For each tile:
//       4 bytes  : int32_t tx
//       4 bytes  : int32_t ty
//       128 bytes: uint32_t rows[32]  (native byte order — temp file only)
// ---------------------------------------------------------------------------

bool chromalifealgo::saveForUndo(const char* path) {
    FILE* f = fopen(path, "wb");
    if (!f) return false;

    // Magic
    const char magic[4] = {'C','L','A','1'};
    if (fwrite(magic, 4, 1, f) != 1) { fclose(f); return false; }

    // Generation as ASCII decimal string
    const char* genStr = getGeneration().tostring('\0');
    uint32_t genLen = (uint32_t)strlen(genStr);
    if (fwrite(&genLen, 4, 1, f) != 1) { fclose(f); return false; }
    if (genLen > 0 && fwrite(genStr, genLen, 1, f) != 1) { fclose(f); return false; }

    // Plane data
    for (int k = 0; k < CLA_NUM_PLANES; k++) {
        uint32_t ntiles = (uint32_t)planes[k].size();
        if (fwrite(&ntiles, 4, 1, f) != 1) { fclose(f); return false; }
        for (auto& kv : planes[k]) {
            int32_t tx = (int32_t)(uint32_t)(kv.first);          // low 32 bits
            int32_t ty = (int32_t)(uint32_t)(kv.first >> 32);    // high 32 bits
            if (fwrite(&tx, 4, 1, f) != 1 ||
                fwrite(&ty, 4, 1, f) != 1 ||
                fwrite(kv.second->rows, sizeof(kv.second->rows), 1, f) != 1) {
                fclose(f); return false;
            }
        }
    }

    fclose(f);
    return true;
}

bool chromalifealgo::loadForUndo(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;

    // Check magic
    char magic[4];
    if (fread(magic, 4, 1, f) != 1 ||
        magic[0] != 'C' || magic[1] != 'L' || magic[2] != 'A' || magic[3] != '1') {
        fclose(f);
        return false;
    }

    // Generation string
    uint32_t genLen;
    if (fread(&genLen, 4, 1, f) != 1) { fclose(f); return false; }
    char genBuf[64] = {};
    if (genLen > 0) {
        if (genLen >= (uint32_t)sizeof(genBuf)) { fclose(f); return false; }
        if (fread(genBuf, genLen, 1, f) != 1) { fclose(f); return false; }
    }
    genBuf[genLen] = '\0';

    // Clear all existing plane data
    for (int k = 0; k < CLA_NUM_PLANES; k++) clearPlane(k);

    // Read plane data
    for (int k = 0; k < CLA_NUM_PLANES; k++) {
        uint32_t ntiles;
        if (fread(&ntiles, 4, 1, f) != 1) { fclose(f); return false; }
        for (uint32_t i = 0; i < ntiles; i++) {
            int32_t tx, ty;
            if (fread(&tx, 4, 1, f) != 1 ||
                fread(&ty, 4, 1, f) != 1) {
                fclose(f); return false;
            }
            CLATile* t = getOrCreateTile(k, (int)tx, (int)ty);
            if (fread(t->rows, sizeof(t->rows), 1, f) != 1) {
                fclose(f); return false;
            }
        }
    }

    fclose(f);

    // Restore generation count
    if (genLen > 0) setGeneration(bigint(genBuf));

    popValid = false;
    invalidateBounds();
    return true;
}

// ---------------------------------------------------------------------------
// Population
// ---------------------------------------------------------------------------

const bigint &chromalifealgo::getPopulation() {
    if (!popValid) {
        population = 0;
        // Count cells that are alive in ANY plane (nonzero state = "alive")
        // Use plane 23 (MSB) as reference – a cell is "alive" for population
        // purposes if its composite state is nonzero.
        // Efficient: union of all plane tile positions.
        std::unordered_set<uint64_t> seen;
        for (int k = 0; k < CLA_NUM_PLANES; k++) {
            for (auto &kv : planes[k]) {
                if (seen.count(kv.first)) continue;
                seen.insert(kv.first);
                // decode tx,ty from key
                int tx = (int)(uint32_t)kv.first;
                int ty = (int)(uint32_t)(kv.first >> 32);
                for (int cy = 0; cy < 32; cy++) {
                    for (int cx = 0; cx < 32; cx++) {
                        if (getcell(tx * 32 + cx, ty * 32 + cy)) {
                            population += bigint(1);
                        }
                    }
                }
            }
        }
        popValid = true;
    }
    return population;
}

int chromalifealgo::isEmpty() {
    for (int k = 0; k < CLA_NUM_PLANES; k++) {
        if (!planes[k].empty()) return 0;
    }
    return 1;
}

// ---------------------------------------------------------------------------
// Rule handling
// ---------------------------------------------------------------------------

void chromalifealgo::buildRuleString() {
    // If all planes have the same rule, use that rule string.
    // Otherwise encode as 24 comma-separated rules.
    const char *r0 = planeRules[0].getrule();
    bool allSame = true;
    for (int k = 1; k < CLA_NUM_PLANES; k++) {
        if (strcmp(planeRules[k].getrule(), r0) != 0) { allSame = false; break; }
    }
    if (allSame) {
        strncpy(ruleString, r0, sizeof(ruleString) - 1);
        ruleString[sizeof(ruleString) - 1] = '\0';
    } else {
        int pos = 0;
        for (int k = CLA_NUM_PLANES - 1; k >= 0; k--) {
            const char *r = planeRules[k].getrule();
            int len = (int)strlen(r);
            if (pos + len + 2 >= (int)sizeof(ruleString)) break;
            memcpy(ruleString + pos, r, len);
            pos += len;
            if (k > 0) ruleString[pos++] = ',';
        }
        ruleString[pos] = '\0';
    }
}

const char *chromalifealgo::setrule(const char *s) {
    // Try as a single rule for all planes
    liferules temp;
    const char *err = temp.setrule(s, this);
    if (!err) {
        for (int k = 0; k < CLA_NUM_PLANES; k++) {
            planeRules[k].setrule(s, this);
        }
        buildRuleString();
        return nullptr;
    }
    // Try as comma-separated per-plane rules (plane 23 first)
    char buf[4096];
    strncpy(buf, s, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    char *token = strtok(buf, ",");
    int k = CLA_NUM_PLANES - 1;
    bool anyErr = false;
    while (token && k >= 0) {
        liferules tmp;
        if (tmp.setrule(token, this)) { anyErr = true; break; }
        k--;
        token = strtok(nullptr, ",");
    }
    if (anyErr || k >= 0) return "Bad ChromaLife rule string";
    // Apply
    strncpy(buf, s, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    token = strtok(buf, ",");
    k = CLA_NUM_PLANES - 1;
    while (token && k >= 0) {
        planeRules[k].setrule(token, this);
        k--;
        token = strtok(nullptr, ",");
    }
    buildRuleString();
    return nullptr;
}

const char *chromalifealgo::getrule() {
    return ruleString;
}

const char *chromalifealgo::getPlaneRule(int plane) {
    if (plane < 0 || plane >= CLA_NUM_PLANES) return "";
    return planeRules[plane].getrule();
}

const char *chromalifealgo::setPlaneRule(int plane, const char *rule) {
    if (plane < 0 || plane >= CLA_NUM_PLANES) return "Bad plane index";
    const char *err = planeRules[plane].setrule(rule, this);
    if (!err) buildRuleString();
    return err;
}

const char *chromalifealgo::setAllRules(const char *rule) {
    liferules temp;
    const char *err = temp.setrule(rule, this);
    if (err) return err;
    for (int k = 0; k < CLA_NUM_PLANES; k++) {
        planeRules[k].setrule(rule, this);
    }
    buildRuleString();
    return nullptr;
}

// ---------------------------------------------------------------------------
// Core step: compute Life(src plane) → write to dst plane
// ---------------------------------------------------------------------------

// Build a 34-element extended row array for the 34×34 neighbourhood of tile
// (tx,ty) in plane p.  ext[0] = row -1 (border from tile above), etc.
// Each element is a uint64_t where bit (32-c) = extended column c, c in -1..32.
void chromalifealgo::buildExtRows(int p, int tx, int ty,
                                  uint64_t extRows[34]) const {
    // Gather pointers for the 3×3 neighbourhood of source tiles
    // n[row][col]: row in {0=above,1=self,2=below}, col in {0=left,1=self,2=right}
    const CLATile *n[3][3];
    for (int dr = -1; dr <= 1; dr++)
        for (int dc = -1; dc <= 1; dc++)
            n[dr+1][dc+1] = getTile(p, tx + dc, ty + dr);

    // Helper: get a row from the 3x3 neighbourhood
    // nty in {-1,0,1}, row in 0..31
    auto getRow = [&](int nty, int ntx, int r) -> uint32_t {
        const CLATile *t = n[nty+1][ntx+1];
        return t ? t->rows[r] : 0;
    };

    // Build each of the 34 extended rows (er = -1..32)
    for (int er = -1; er <= 32; er++) {
        int nty, r;
        if (er == -1)      { nty = -1; r = 31; }   // bottom row of tile above
        else if (er == 32) { nty =  1; r =  0; }   // top row of tile below
        else               { nty =  0; r = er; }   // own row

        uint32_t selfRow  = getRow(nty,  0, r);
        uint32_t leftRow  = getRow(nty, -1, r);
        uint32_t rightRow = getRow(nty,  1, r);

        // Left border: rightmost cell of left neighbour tile = bit 0 of leftRow
        uint64_t leftBit  = (uint64_t)(leftRow & 1);
        // Right border: leftmost cell of right neighbour tile = bit 31 of rightRow
        uint64_t rightBit = (uint64_t)((rightRow >> 31) & 1);

        // Pack: bit 33 = col -1, bits 32..1 = tile cols 0..31, bit 0 = col 32
        extRows[er + 1] = (leftBit << 33) | ((uint64_t)selfRow << 1) | rightBit;
    }
}

void chromalifealgo::stepOnePlane(int src, int dst) {
    const liferules &rules = planeRules[src];
    const char *rule0 = rules.rule0;

    // Collect all tile positions that might produce output:
    // every non-empty source tile plus all 8 neighbours.
    std::unordered_set<uint64_t> activeKeys;
    for (auto &kv : planes[src]) {
        int tx = (int)(uint32_t)kv.first;
        int ty = (int)(uint32_t)(kv.first >> 32);
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++)
                activeKeys.insert(tileKey(tx + dx, ty + dy));
    }

    for (uint64_t key : activeKeys) {
        int tx = (int)(uint32_t)key;
        int ty = (int)(uint32_t)(key >> 32);

        uint64_t extRows[34];
        buildExtRows(src, tx, ty, extRows);

        // Check whether there is any live content in the 9 tiles; skip if all zero
        bool anyLive = false;
        for (int i = 0; i < 34 && !anyLive; i++)
            if (extRows[i]) anyLive = true;
        if (!anyLive) continue;

        // Compute 32×32 output using 16×16 = 256 table lookups
        uint32_t outRows[32] = {};

        for (int re = -1; re <= 29; re += 2) {        // extended row pair
            for (int ce = -1; ce <= 29; ce += 2) {    // extended col pair
                // Extract 4 bits from each of 4 extended rows:
                // bit position of ext col c = (32 - c) in extRows[re+1+i]
                // 4 bits at cols ce,ce+1,ce+2,ce+3 → shift right by (29-ce)
                int shift = 29 - ce;
                uint16_t idx =
                    (uint16_t)(((extRows[re+1] >> shift) & 0xF) << 12) |
                    (uint16_t)(((extRows[re+2] >> shift) & 0xF) << 8)  |
                    (uint16_t)(((extRows[re+3] >> shift) & 0xF) << 4)  |
                    (uint16_t)(((extRows[re+4] >> shift) & 0xF));

                uint8_t result = (uint8_t)rule0[idx];
                // result bit5 → (re+1, ce+1), bit4 → (re+1, ce+2)
                // result bit1 → (re+2, ce+1), bit0 → (re+2, ce+2)
                int or1 = re + 1;  // output row index 0..30
                int or2 = re + 2;  // output row index 1..31
                // col ce+1 at bit position 31-(ce+1) = 30-ce
                // col ce+2 at bit position 31-(ce+2) = 29-ce
                outRows[or1] |= ((result >> 4) & 0x3) << (29 - ce);
                outRows[or2] |= ( result       & 0x3) << (29 - ce);
            }
        }

        // Write to destination plane
        bool anyOut = false;
        for (int r = 0; r < 32; r++) if (outRows[r]) { anyOut = true; break; }
        if (!anyOut) continue;

        CLATile *dstTile = getOrCreateTile(dst, tx, ty);
        for (int r = 0; r < 32; r++) dstTile->rows[r] = outRows[r];
    }
}

// ---------------------------------------------------------------------------
// Rule probing: birth/survival at a specific neighbor count
// ---------------------------------------------------------------------------
//
//  The 4x4→2x2 lookup (rule0) maps a 16-bit input to a 6-bit output.
//  Input layout:  bit 15=row0col0 ... bit 12=row0col3 | bit 11=row1col0 ...
//  Output layout: bit 5=center-top-left, bit 4=center-top-right,
//                 bits 3:2 always zero, bit 1=center-bot-left, bit 0=center-bot-right.
//
//  We probe the rule for cell at (row1,col1) = input bit 10.
//  Its 8 neighbours occupy bits: 15,14,13,11,9,7,6,5.
//  Output bit 5 reflects the fate of that centre cell.

bool chromalifealgo::planeBirth(int plane, int n) const {
    // n must be 0..8
    static const int nb[8] = {15, 14, 13, 11, 9, 7, 6, 5};
    uint16_t pat = 0;  // bit 10 = 0 → dead centre cell (birth test)
    for (int i = 0; i < n; i++) pat |= (uint16_t)(1 << nb[i]);
    return ((unsigned char)planeRules[plane].rule0[pat] >> 5) & 1;
}

bool chromalifealgo::planeSurvival(int plane, int n) const {
    static const int nb[8] = {15, 14, 13, 11, 9, 7, 6, 5};
    uint16_t pat = (uint16_t)(1 << 10);  // bit 10 = 1 → alive centre cell
    for (int i = 0; i < n; i++) pat |= (uint16_t)(1 << nb[i]);
    return ((unsigned char)planeRules[plane].rule0[pat] >> 5) & 1;
}

// ---------------------------------------------------------------------------

void chromalifealgo::step() {
    // One plane per call (rolling update).
    // m_subStep = 0..CLA_NUM_PLANES-1; getSubStepCount() controls the display cycle.
    // Processing order: plane 23 → dst 0, plane 22 → dst 23, ..., plane 0 → dst 1.
    // Each destination was consumed one sub-step earlier so overwrite is safe.
    int k   = CLA_NUM_PLANES - 1 - m_subStep;   // source: 23, 22, ..., 0
    int dst = (k + 1) % CLA_NUM_PLANES;           // dest:    0, 23, ..., 1

    clearPlane(dst);
    stepOnePlane(k, dst);
    poller->poll();
    removeEmptyTiles(dst);

    m_subStep = (m_subStep + 1) % getSubStepCount();
    generation += 1;
    popValid = false;
    invalidateBounds();
}

// ---------------------------------------------------------------------------
// Bounding box
// ---------------------------------------------------------------------------

void chromalifealgo::computeBounds() {
    if (boundsValid) return;
    minTX = INT_MAX; minTY = INT_MAX;
    maxTX = INT_MIN; maxTY = INT_MIN;
    for (int k = 0; k < CLA_NUM_PLANES; k++) {
        for (auto &kv : planes[k]) {
            int tx = (int)(uint32_t)kv.first;
            int ty = (int)(uint32_t)(kv.first >> 32);
            if (tx < minTX) minTX = tx;
            if (ty < minTY) minTY = ty;
            if (tx > maxTX) maxTX = tx;
            if (ty > maxTY) maxTY = ty;
        }
    }
    if (minTX == INT_MAX) { minTX = minTY = 0; maxTX = maxTY = -1; }
    boundsValid = true;
}

void chromalifealgo::findedges(bigint *t, bigint *l, bigint *b, bigint *r) {
    if (isEmpty()) {
        *t = *l = *b = *r = bigint(0);
        return;
    }
    computeBounds();
    // Refine to actual cell level
    int cellMinX = minTX * 32, cellMinY = minTY * 32;
    int cellMaxX = maxTX * 32 + 31, cellMaxY = maxTY * 32 + 31;
    *t = bigint(cellMinY);
    *l = bigint(cellMinX);
    *b = bigint(cellMaxY);
    *r = bigint(cellMaxX);
}

void chromalifealgo::fit(viewport &view, int force) {
    if (isEmpty()) return;
    bigint top, left, bot, right;
    findedges(&top, &left, &bot, &right);
    // Use toint() — bounding box is not astronomically large for typical patterns
    int l = left.toint(), r = right.toint();
    int t = top.toint(),  b = bot.toint();
    int w = r - l + 1,   h = b - t + 1;
    bigint cx((l + r) / 2);
    bigint cy((t + b) / 2);
    view.setpositionmag(cx, cy, 0);
    int vw = view.getwidth(), vh = view.getheight();
    int mag = 0;
    while (mag > -30) {
        int cellsW, cellsH;
        if (mag >= 0) {
            int s = 1 << mag;
            cellsW = vw / s;
            cellsH = vh / s;
        } else {
            cellsW = vw << (-mag);
            cellsH = vh << (-mag);
        }
        if (w <= cellsW && h <= cellsH) break;
        mag--;
    }
    view.setmag(mag);
    (void)force;
}

void chromalifealgo::lowerRightPixel(bigint &x, bigint &y, int mag) {
    if (mag >= 0) { x += bigint(1); y += bigint(1); }
}

// ---------------------------------------------------------------------------
// File I/O
// ---------------------------------------------------------------------------

const char *chromalifealgo::writeNativeFormat(std::ostream &, char *) {
    return "ChromaLife has no native file format yet.";
}

// ---------------------------------------------------------------------------
// Draw — implemented in chromadraw.cpp
// ---------------------------------------------------------------------------
// (see chromadraw.cpp)
