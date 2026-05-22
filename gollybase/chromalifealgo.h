// This file is part of Golly.
// See docs/License.html for the copyright notice.

/**
 *  ChromaLife: 24-plane color Life algorithm.
 *
 *  Each cell holds a 24-bit RGB value.  Bits 23-16 = Red (MSB..LSB),
 *  bits 15-8 = Green, bits 7-0 = Blue.
 *
 *  Each bit-plane runs an independently configurable Life-family rule.
 *  One step processes planes 23 → 22 → ... → 0 in order.  The output
 *  of plane k is written to plane (k+1)%24, so:
 *    - plane 23 output → plane 0  (old plane 0 data is sacrificed)
 *    - plane 22 output → plane 23
 *    - ...
 *    - plane  0 output → plane 1
 *
 *  Processing is in-place: each destination slot is consumed one step
 *  before it is overwritten, so no double-buffering is required.
 *
 *  Grid storage: sparse 32×32 tiles, one tile-map per plane.
 *  Rule engine:  liferules 4x4→2x2 lookup table (same as QuickLife).
 */

#ifndef CHROMALIFEALGO_H
#define CHROMALIFEALGO_H

#include "lifealgo.h"
#include "liferules.h"
#include <unordered_map>
#include <unordered_set>
#include <cstring>

// ---------------------------------------------------------------------------
// Tile: 32 columns × 32 rows, one bit per cell.
// Row r is stored as a uint32_t; bit (31-c) = cell at column c.
// ---------------------------------------------------------------------------
struct CLATile {
    uint32_t rows[32];

    void clear() { memset(rows, 0, sizeof(rows)); }

    bool isEmpty() const {
        for (int r = 0; r < 32; r++) if (rows[r]) return false;
        return true;
    }
};

// ---------------------------------------------------------------------------
// Plane: sparse set of 32×32 tiles keyed by (tile_y << 32)|tile_x.
// ---------------------------------------------------------------------------
typedef std::unordered_map<uint64_t, CLATile*> TileMap;

inline uint64_t tileKey(int tx, int ty) {
    return ((uint64_t)(uint32_t)ty << 32) | (uint32_t)tx;
}

// ---------------------------------------------------------------------------

const int CLA_NUM_PLANES = 24;

class chromalifealgo : public lifealgo {
public:
    chromalifealgo();
    virtual ~chromalifealgo();

    // lifealgo interface
    virtual int  setcell(int x, int y, int newstate);
    virtual int  getcell(int x, int y);
    virtual int  nextcell(int x, int y, int &v);
    virtual void endofpattern();
    virtual void setIncrement(bigint inc) { increment = inc; }
    virtual void setIncrement(int inc)    { increment = inc; }
    virtual void setGeneration(bigint gen){ generation = gen; }
    virtual const bigint &getPopulation();
    virtual int  isEmpty();
    virtual int  hyperCapable() { return 0; }
    virtual void setMaxMemory(int m) { maxMemMB = m; }
    virtual int  getMaxMemory() { return maxMemMB; }
    virtual const char *setrule(const char *s);
    virtual const char *getrule();
    virtual void step();
    virtual void draw(viewport &view, liferender &renderer);
    virtual void fit(viewport &view, int force);
    virtual void lowerRightPixel(bigint &x, bigint &y, int mag);
    virtual void findedges(bigint *t, bigint *l, bigint *b, bigint *r);
    virtual const char *writeNativeFormat(std::ostream &os, char *comments);
    virtual void *getcurrentstate()    { return nullptr; }
    virtual void  setcurrentstate(void*) {}
    virtual int  NumCellStates()       { return 2; } // 2-state per plane; RGB is cosmetic

    // per-plane rule access (used by the rule dialog)
    // Virtual so InterLife can override for Nearest Tenth mode.
    virtual const char *getPlaneRule(int plane);   // not const: liferules::getrule is non-const
    virtual const char *setPlaneRule(int plane, const char *rule);
    // set all planes to the same rule
    const char *setAllRules(const char *rule);

    // Draw color: 24-bit RGB applied by setcell() when drawing live cells.
    // Default is 0xFFFFFF (white). Changed by the ChromaLife color picker.
    static int drawColor;

    // Serialize/restore the full 24-plane state to/from a binary file.
    // Used by the undo system instead of WritePattern/ReadPattern, which
    // cannot faithfully represent 24-bit cell colors.
    // Returns true on success, false on I/O error or format mismatch.
    bool saveForUndo(const char* path);
    bool loadForUndo(const char* path);

    // Sub-step accessors: the display shows "gen,sub" where sub is 0-based.
    int getSubStep() const { return m_subStep; }
    virtual int getSubStepCount() const { return CLA_NUM_PLANES; }  // 24 sub-steps per generation

    static void doInitializeAlgoInfo(staticAlgoInfo &ai);

protected:
    // Planes — one TileMap per bit-plane (planes[0] = bit 23 = brightest red, …)
    TileMap   planes[CLA_NUM_PLANES];

    // Tile helpers (accessible to subclasses for custom step() overrides)
    CLATile  *allocTile();
    void      freeTile(CLATile *t);
    void      clearPlane(int plane);
    CLATile  *getTile(int plane, int tx, int ty) const;
    CLATile  *getOrCreateTile(int plane, int tx, int ty);

    // Core step: run Life rules on planes[src], write results into planes[dst].
    // Caller must clearPlane(dst) before calling if a clean slate is needed.
    void stepOnePlane(int src, int dst);

    // Helpers used by step() overrides
    void copyPlane(int src, int dst);        // deep-copy all tiles from src to dst
    void removeEmptyTiles(int plane);        // delete any all-zero tiles from plane

    // Rule-probing helpers for subclasses that need B/S info per count.
    // Probe the 4x4→2x2 lookup table to determine whether a given neighbor
    // count triggers birth or survival in a specific plane's rule.
    // n must be 0..8.  Returns true if the rule has that B/S condition.
    bool planeBirth(int plane, int n) const;
    bool planeSurvival(int plane, int n) const;

    // Build 34-element extended-row array for tile (tx,ty) in plane p
    void buildExtRows(int p, int tx, int ty, uint64_t extRows[34]) const;

    // Bounding box tracking
    int  minTX, minTY, maxTX, maxTY;
    bool boundsValid;
    void invalidateBounds() { boundsValid = false; }
    void computeBounds();

    // Sub-step counter: which plane is next to be processed (0 = start of cycle).
    int m_subStep;

    // Population validity flag (set false after any structural change)
    bool   popValid;
    bigint population;

private:
    liferules planeRules[CLA_NUM_PLANES];
    int       maxMemMB;
    char      ruleString[4096];

    // Rendering helper
    void renderRegion(viewport &view, liferender &renderer,
                      int vx, int vy, int vw, int vh);

    void buildRuleString();
};

#endif // CHROMALIFEALGO_H
