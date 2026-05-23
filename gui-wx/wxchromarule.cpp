// This file is part of Golly.
// See docs/License.html for the copyright notice.

#include "wx/wxprec.h"
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif
#include "wx/scrolwin.h"
#include "wx/colordlg.h"
#include "wx/notebook.h"
#include "wx/statline.h"
#include <functional>
#include <vector>

#include "chromalifealgo.h"
#include "kromolifealgo.h"
#include "interlifealgo.h"
#include "triolifealgo.h"
#include "wxgolly.h"       // for wxGetApp
#include "wxalgos.h"       // for GetAlgoName
#include "wxlayer.h"       // for currlayer
#include "wxutils.h"       // for Warning
#include "wxchromarule.h"

// ---------------------------------------------------------------------------
// Helpers — resolve which algorithm is currently active
// ---------------------------------------------------------------------------

// Returns true if the current layer runs KromoLife.
static bool IsKromoActive() {
    return dynamic_cast<kromolifealgo*>(currlayer->algo) != nullptr;
}

// Returns true if the current layer runs InterLife.
static bool IsInterActive() {
    return dynamic_cast<interlifealgo*>(currlayer->algo) != nullptr;
}

// Returns true if the current layer runs TrioLife.
static bool IsTrioActive() {
    return dynamic_cast<triolifealgo*>(currlayer->algo) != nullptr;
}

// Reference to the draw-color of whichever algorithm is currently active.
// For TrioLife the value is stored as the fully-expanded 24-bit primary+mirror color,
// so it is display-compatible with the standard swatch/color-picker infrastructure.
static int& ActiveDrawColor() {
    if (IsKromoActive()) return kromolifealgo::drawColor;
    if (IsInterActive()) return interlifealgo::drawColor;
    if (IsTrioActive())  return triolifealgo::drawColor;
    return chromalifealgo::drawColor;
}

// ---------------------------------------------------------------------------
// TrioLife bit-palette helpers
// ---------------------------------------------------------------------------

// Which of the 9 TrioLife groups (0-8) does display position p (0-23) belong to?
//   Positions 0-7  = R channel: group 0 (pos 0), group 1 (pos 1-2), group 2 (pos 3-7)
//   Positions 8-15 = G channel: groups 3-5 (same pattern)
//   Positions 16-23= B channel: groups 6-8 (same pattern)
static int TrioGroupForPos(int p)
{
    int channel  = p / 8;        // 0=R, 1=G, 2=B
    int inCh     = p % 8;        // 0-7 within channel
    int subGroup = (inCh == 0) ? 0 : (inCh <= 2) ? 1 : 2;
    return channel * 3 + subGroup;
}

// The kTrioPrimary[] index (bi, 0-8) for a given group (0-8).
static int TrioBiForGroup(int group)
{
    return 8 - group;
}

// Is the TrioLife group at position p currently "on" (primary plane bit set)?
static bool TrioGroupIsOn(int p)
{
    int group = TrioGroupForPos(p);
    int bi    = TrioBiForGroup(group);
    return (ActiveDrawColor() >> kTrioPrimary[bi]) & 1;
}

// Toggle the TrioLife group that contains display position p
// (flips the primary plane bit and all mirror bits in ActiveDrawColor()).
static void TrioToggleGroup(int p)
{
    int group = TrioGroupForPos(p);
    int bi    = TrioBiForGroup(group);
    int flip  = (1 << kTrioPrimary[bi]);
    for (int m = 0; m < kTrioMirrorCount[bi]; m++)
        flip |= (1 << kTrioMirrors[bi][m]);
    ActiveDrawColor() ^= flip;
}

// Convert a standard 24-bit OS color (R,G,B each 0-255) picked by the user
// into a fully-expanded TrioLife drawColor (primary + mirror planes).
static int TrioConvertColor(int R, int G, int B)
{
    // Quantise each channel to the nearest 3-bit value (0-7).
    int qR = (R * 7 + 127) / 255;
    int qG = (G * 7 + 127) / 255;
    int qB = (B * 7 + 127) / 255;
    int state9 = (qR << 6) | (qG << 3) | qB;
    int color24 = 0;
    for (int bi = 0; bi < 9; bi++) {
        if (!((state9 >> bi) & 1)) continue;
        color24 |= (1 << kTrioPrimary[bi]);
        for (int m = 0; m < kTrioMirrorCount[bi]; m++)
            color24 |= (1 << kTrioMirrors[bi][m]);
    }
    return color24;
}

// The combined 24-bit display color produced when TrioLife group bi is fully on.
static int TrioGroupCombinedColor(int bi)
{
    int c = (1 << kTrioPrimary[bi]);
    for (int m = 0; m < kTrioMirrorCount[bi]; m++)
        c |= (1 << kTrioMirrors[bi][m]);
    return c;
}

// Returns true for the 12 skip-plane palette positions in KromoLife:
//   positions 4-7 (Red lower nibble), 12-15 (Green lower nibble), 20-23 (Blue lower nibble).
static bool IsKromoSkipBit(int p) {
    return (p % 8) >= 4;
}

// ---------------------------------------------------------------------------
// Plane labels: index 0 = plane 23 = Brightest Red
// ---------------------------------------------------------------------------

static const char* s_planeLabel[CLA_NUM_PLANES] = {
    "Brightest Red",        // plane 23
    "2nd Brightest Red",    // plane 22
    "3rd Brightest Red",    // plane 21
    "4th Brightest Red",    // plane 20
    "4th Darkest Red",      // plane 19
    "3rd Darkest Red",      // plane 18
    "2nd Darkest Red",      // plane 17
    "Darkest Red",          // plane 16
    "Brightest Green",      // plane 15
    "2nd Brightest Green",  // plane 14
    "3rd Brightest Green",  // plane 13
    "4th Brightest Green",  // plane 12
    "4th Darkest Green",    // plane 11
    "3rd Darkest Green",    // plane 10
    "2nd Darkest Green",    // plane  9
    "Darkest Green",        // plane  8
    "Brightest Blue",       // plane  7
    "2nd Brightest Blue",   // plane  6
    "3rd Brightest Blue",   // plane  5
    "4th Brightest Blue",   // plane  4
    "4th Darkest Blue",     // plane  3
    "3rd Darkest Blue",     // plane  2
    "2nd Darkest Blue",     // plane  1
    "Darkest Blue",         // plane  0
};

// KromoLife shows 4 planes per channel; label them symmetrically.
static const char* s_kromoLabel[3][4] = {
    { "Brightest Red",   "2nd Brightest Red",   "2nd Darkest Red",   "Darkest Red"   },
    { "Brightest Green", "2nd Brightest Green", "2nd Darkest Green", "Darkest Green" },
    { "Brightest Blue",  "2nd Brightest Blue",  "2nd Darkest Blue",  "Darkest Blue"  },
};

static wxArrayString CommonRules()
{
    wxArrayString a;
    a.Add(wxT("B3/S23"));
    a.Add(wxT("B36/S23"));
    a.Add(wxT("B3/S12345"));
    a.Add(wxT("B3678/S34678"));
    a.Add(wxT("B2/S"));
    a.Add(wxT("B368/S245"));
    a.Add(wxT("B3/S0"));
    return a;
}

// ---------------------------------------------------------------------------
// BsToSatd: convert a B/S rule string to SATD notation used by InterLife.
//
//  For each neighbour count 0-8 the B/S combination maps to one of four actions:
//    ¬B ∧  S  →  S (Stagnate)    — cell is preserved unchanged
//     B ∧  S  →  A (Activate)    — cell becomes/stays alive
//     B ∧ ¬S  →  T (Toggle)      — cell flips
//    ¬B ∧ ¬S  →  D (Deactivate)  — cell dies (default; omitted unless all counts)
//
//  Result format: "S{digits}/A{digits}/T{digits}" — D is implicit for any count
//  not listed.  Order follows the SATD mnemonic.  Returns "D" if all counts
//  deactivate.  Returns "?" if the rule string is not a recognised B/S rule.
// ---------------------------------------------------------------------------

static wxString BsToSatd(const wxString& bsRule)
{
    bool birth[9] = {}, surv[9] = {};
    bool inB = false, inS = false;
    bool parsedAny = false;

    for (size_t i = 0; i < bsRule.Len(); i++) {
        wxChar c = bsRule[i];
        if      (c == wxT('B') || c == wxT('b')) { inB = true;  inS = false; parsedAny = true; }
        else if (c == wxT('S') || c == wxT('s')) { inS = true;  inB = false; parsedAny = true; }
        else if (c == wxT('/'))                   { inB = false; inS = false; }
        else if (c >= wxT('0') && c <= wxT('8')) {
            int n = (int)(c - wxT('0'));
            if (inB) birth[n] = true;
            if (inS) surv[n]  = true;
        }
    }
    if (!parsedAny) return wxT("?");

    wxString S_out, A_out, T_out;
    for (int n = 0; n <= 8; n++) {
        bool b = birth[n], s = surv[n];
        if (!b &&  s) S_out += wxString::Format(wxT("%d"), n);  // Stagnate
        if ( b &&  s) A_out += wxString::Format(wxT("%d"), n);  // Activate
        if ( b && !s) T_out += wxString::Format(wxT("%d"), n);  // Toggle
        // !b && !s  →  Deactivate (default, omitted)
    }

    wxString result;
    auto append = [&](const wxChar* prefix, const wxString& digits) {
        if (digits.IsEmpty()) return;
        if (!result.IsEmpty()) result += wxT("/");
        result += prefix + digits;
    };
    append(wxT("S"), S_out);
    append(wxT("A"), A_out);
    append(wxT("T"), T_out);

    return result.IsEmpty() ? wxT("D") : result;
}

// ---------------------------------------------------------------------------
// Helper: solid-color bitmap for swatches
// ---------------------------------------------------------------------------

static wxBitmap MakeColorBitmap(int rgb, int w = 48, int h = 16)
{
    wxBitmap bmp(w, h);
    wxMemoryDC dc(bmp);
    dc.SetBackground(wxBrush(wxColour((rgb >> 16) & 0xFF,
                                      (rgb >>  8) & 0xFF,
                                       rgb        & 0xFF)));
    dc.Clear();
    dc.SetPen(*wxBLACK_PEN);
    dc.SetBrush(*wxTRANSPARENT_BRUSH);
    dc.DrawRectangle(0, 0, w, h);
    return bmp;
}

// ---------------------------------------------------------------------------
// Bit-palette geometry (shared by dialog and bar)
// ---------------------------------------------------------------------------

static const int CHROMABAR_HT    = 30;
static const int BITPALETTE_SQ   = 18;   // square side length (px)
static const int BIT_INNER_GAP   =  1;   // gap between squares in same channel
static const int BIT_CHANNEL_GAP =  5;   // gap between R / G / B groups
static const int BIT_PAD_X       =  4;   // left/right padding inside the panel

// X pixel of display position p (0=bit23/brightestRed … 23=bit0/darkestBlue)
static int BitPosX(int p)
{
    return BIT_PAD_X + p * (BITPALETTE_SQ + BIT_INNER_GAP) + (p / 8) * BIT_CHANNEL_GAP;
}

// Exact single-bit color contribution for position p
static wxColour BitColor(int p)
{
    int bit = 23 - p;
    if (bit >= 16) return wxColour(1 << (bit - 16), 0,             0);
    if (bit >= 8)  return wxColour(0,             1 << (bit - 8),  0);
    return             wxColour(0,             0,             1 << bit);
}

// Full-brightness channel color for the border (always legible)
static wxColour BitBorderColor(int p)
{
    int bit = 23 - p;
    if (bit >= 16) return wxColour(255,   0,   0);
    if (bit >= 8)  return wxColour(  0, 255,   0);
    return             wxColour(  0,   0, 255);
}

static int BitPaletteWidth()
{
    return BitPosX(23) + BITPALETTE_SQ + BIT_PAD_X;
}

// ---------------------------------------------------------------------------
// BitPalettePanel — 24 colored squares, one per bit plane.
// Clicking toggles that bit in drawColor, then calls m_onChange.
// ---------------------------------------------------------------------------

class BitPalettePanel : public wxPanel
{
public:
    BitPalettePanel(wxWindow* parent, std::function<void()> onChange);
    void Sync();    // re-read drawColor and repaint

private:
    std::function<void()> m_onChange;

    void OnPaint   (wxPaintEvent& event);
    void OnLeftDown(wxMouseEvent& event);
    int  HitTest   (int x, int y);   // returns 0-23 or -1

    DECLARE_EVENT_TABLE()
};

BEGIN_EVENT_TABLE(BitPalettePanel, wxPanel)
    EVT_PAINT    (BitPalettePanel::OnPaint)
    EVT_LEFT_DOWN(BitPalettePanel::OnLeftDown)
END_EVENT_TABLE()

BitPalettePanel::BitPalettePanel(wxWindow* parent, std::function<void()> onChange)
    : wxPanel(parent, wxID_ANY, wxDefaultPosition,
              wxSize(BitPaletteWidth(), CHROMABAR_HT))
    , m_onChange(onChange)
{
    SetBackgroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_BTNFACE));
}

void BitPalettePanel::Sync() { Refresh(); }

void BitPalettePanel::OnPaint(wxPaintEvent& WXUNUSED(event))
{
    wxPaintDC dc(this);
    dc.SetBackground(wxBrush(GetBackgroundColour()));
    dc.Clear();

    int  color   = ActiveDrawColor();
    bool isKromo = IsKromoActive();
    bool isTrio  = IsTrioActive();
    int  sy      = (CHROMABAR_HT - BITPALETTE_SQ) / 2;

    static const int CB_SZ = 10;

    for (int p = 0; p < 24; p++) {
        int  bit    = 23 - p;
        bool locked = isKromo && IsKromoSkipBit(p);
        int  sx     = BitPosX(p);

        // Determine the "on" state for this position.
        bool isOn;
        if (isTrio)
            isOn = TrioGroupIsOn(p);   // whole group is on/off together
        else
            isOn = ((color >> bit) & 1) != 0;

        // Square: bit color fill + channel border.
        wxColour border = BitBorderColor(p);
        if (locked) border = wxColour(border.Red()/2, border.Green()/2, border.Blue()/2);
        dc.SetPen  (wxPen(border, 1));
        dc.SetBrush(wxBrush(BitColor(p)));
        dc.DrawRectangle(sx, sy, BITPALETTE_SQ, BITPALETTE_SQ);

        // Checkbox centered inside the square.
        int cbx = sx + (BITPALETTE_SQ - CB_SZ) / 2;
        int cby = sy + (BITPALETTE_SQ - CB_SZ) / 2;

        dc.SetPen  (wxPen(*wxWHITE, 1));
        dc.SetBrush(isOn ? *wxWHITE_BRUSH : *wxTRANSPARENT_BRUSH);
        dc.DrawRectangle(cbx, cby, CB_SZ, CB_SZ);

        if (isOn) {
            if (locked) {
                dc.SetPen(wxPen(wxColour(80, 80, 80), 1));
                dc.DrawLine(cbx + 2, cby + 5, cbx + 7, cby + 5);
            } else {
                dc.SetPen(wxPen(wxColour(40, 40, 40), 2));
                dc.DrawLine(cbx + 2, cby + 5, cbx + 4, cby + 7);
                dc.DrawLine(cbx + 4, cby + 7, cbx + 8, cby + 3);
            }
        }
    }

    // For TrioLife: draw group outlines over the boxes.
    // Groups: 0=R-MSB(1box), 1=R-mid(2boxes), 2=R-LSB(5boxes), then G, then B.
    if (isTrio) {
        // First position and box count for each of the 9 groups.
        static const int kTrioGroupStart[9] = { 0, 1, 3,  8,  9, 11, 16, 17, 19 };
        static const int kTrioGroupCount[9] = { 1, 2, 5,  1,  2,  5,  1,  2,  5 };

        for (int grp = 0; grp < 9; grp++) {
            int bi  = TrioBiForGroup(grp);
            int c24 = TrioGroupCombinedColor(bi);
            wxColour outlineColor((c24 >> 16) & 0xFF,
                                  (c24 >>  8) & 0xFF,
                                   c24        & 0xFF);

            int first = kTrioGroupStart[grp];
            int last  = first + kTrioGroupCount[grp] - 1;
            int x1    = BitPosX(first) - 1;
            int x2    = BitPosX(last)  + BITPALETTE_SQ + 1;
            int oy    = sy - 1;
            int ow    = x2 - x1;
            int oh    = BITPALETTE_SQ + 2;

            dc.SetPen(wxPen(outlineColor, 2));
            dc.SetBrush(*wxTRANSPARENT_BRUSH);
            dc.DrawRectangle(x1, oy, ow, oh);
        }
    }
}

int BitPalettePanel::HitTest(int x, int y)
{
    int sy = (CHROMABAR_HT - BITPALETTE_SQ) / 2;
    if (y < sy || y >= sy + BITPALETTE_SQ) return -1;
    for (int p = 0; p < 24; p++) {
        int sx = BitPosX(p);
        if (x >= sx && x < sx + BITPALETTE_SQ) return p;
    }
    return -1;
}

void BitPalettePanel::OnLeftDown(wxMouseEvent& event)
{
    int p = HitTest(event.GetX(), event.GetY());
    if (p < 0) { event.Skip(); return; }

    if (IsTrioActive()) {
        // Toggle the entire group (primary + all mirrors) as one unit.
        TrioToggleGroup(p);
    } else {
        bool isKromo = IsKromoActive();
        if (isKromo && IsKromoSkipBit(p)) return;
        ActiveDrawColor() ^= (1 << (23 - p));
        if (isKromo) ActiveDrawColor() = (ActiveDrawColor() | KROMO_BOOST_MASK) & 0xFEFEFE;
    }
    Refresh();
    if (m_onChange) m_onChange();
}

// ---------------------------------------------------------------------------
// Rule dialog
// ---------------------------------------------------------------------------

enum {
    ID_DRAWCOLOR_BTN = wxID_HIGHEST + 299,
    // Aggregate IDs — kept contiguous for EVT_COMMAND_RANGE
    ID_ALLCOLOR      = wxID_HIGHEST + 300,
    ID_ALLCYAN       = wxID_HIGHEST + 301,   // Green + Blue  (planes  0-15)
    ID_ALLMAGENTA    = wxID_HIGHEST + 302,   // Red + Blue    (planes  0-7 and 16-23)
    ID_ALLYELLOW     = wxID_HIGHEST + 303,   // Red + Green   (planes  8-23)
    ID_ALLRED        = wxID_HIGHEST + 304,
    ID_ALLGREEN      = wxID_HIGHEST + 305,
    ID_ALLBLUE       = wxID_HIGHEST + 306,
    // Individual plane IDs
    ID_PLANE_BASE    = wxID_HIGHEST + 310,
    ID_PLANE_LAST    = ID_PLANE_BASE + CLA_NUM_PLANES - 1,  // = +333
    // Rounding mode combo IDs (InterLife only)
    ID_ROUND_BASE    = wxID_HIGHEST + 360,
    ID_ROUND_LAST    = ID_ROUND_BASE + CLA_NUM_PLANES - 1,  // = +383
    // Aggregate InterLife controls
    ID_ALL_ROUND     = wxID_HIGHEST + 384,
    ID_ALL_MR        = wxID_HIGHEST + 385,
    ID_OUTER_SHIELD  = wxID_HIGHEST + 386,
    // Per-plane MR checkbox IDs
    ID_MR_BASE       = wxID_HIGHEST + 390,
    ID_MR_LAST       = ID_MR_BASE + CLA_NUM_PLANES - 1,     // = +413
    // ChromaBar buttons
    ID_CHROMA_SWATCH   = wxID_HIGHEST + 350,
    ID_CHROMA_RESTORE  = wxID_HIGHEST + 351,
    ID_CHROMA_RULES    = wxID_HIGHEST + 352,
    // Restore popup menu item IDs (default + up to kMaxColorHistory history entries).
    // HIST0..3 at +354..357 (legacy positions kept); HIST4..11 at +414..421.
    ID_RESTORE_DEFAULT = wxID_HIGHEST + 353,
    ID_RESTORE_HIST0   = wxID_HIGHEST + 354,
    ID_RESTORE_HIST1   = wxID_HIGHEST + 355,
    ID_RESTORE_HIST2   = wxID_HIGHEST + 356,
    ID_RESTORE_HIST3   = wxID_HIGHEST + 357,
    ID_RESTORE_HIST4   = wxID_HIGHEST + 414,
    ID_RESTORE_HIST5   = wxID_HIGHEST + 415,
    ID_RESTORE_HIST6   = wxID_HIGHEST + 416,
    ID_RESTORE_HIST7   = wxID_HIGHEST + 417,
    ID_RESTORE_HIST8   = wxID_HIGHEST + 418,
    ID_RESTORE_HIST9   = wxID_HIGHEST + 419,
    ID_RESTORE_HIST10  = wxID_HIGHEST + 420,
    ID_RESTORE_HIST11  = wxID_HIGHEST + 421,
    // Pinned colors (InterLife only) — always shown after the default.
    ID_RESTORE_PINNED0 = wxID_HIGHEST + 422,  // white
    ID_RESTORE_PINNED1 = wxID_HIGHEST + 423,  // gray (168,168,168)
};

// Aggregate definitions: mask bit i = 1 means plane i belongs to this group.
static const struct {
    const wxChar* label;
    wxWindowID    id;
    int           mask;
} kAggDefs[] = {
    { wxT("All Color Layers"),   ID_ALLCOLOR,   0x00FFFFFF },  // planes  0-23
    { wxT("All Cyan Layers"),    ID_ALLCYAN,    0x0000FFFF },  // planes  0-15 (G+B)
    { wxT("All Magenta Layers"), ID_ALLMAGENTA, 0x00FF00FF },  // planes  0-7 + 16-23 (R+B)
    { wxT("All Yellow Layers"),  ID_ALLYELLOW,  0x00FFFF00 },  // planes  8-23 (R+G)
    { wxT("All Red Layers"),     ID_ALLRED,     0x00FF0000 },  // planes 16-23
    { wxT("All Green Layers"),   ID_ALLGREEN,   0x0000FF00 },  // planes  8-15
    { wxT("All Blue Layers"),    ID_ALLBLUE,    0x000000FF },  // planes  0-7
};
static const int AGG_COUNT = 7;

class ChromaRuleDialog : public wxDialog
{
public:
    ChromaRuleDialog(wxWindow* parent, chromalifealgo* algo);
    virtual bool TransferDataFromWindow();

private:
    chromalifealgo*  m_algo;
    bool             m_updating;
    bool             m_isInter;   // true when editing InterLife rules

    wxBitmapButton*  m_drawColorBtn;
    BitPalettePanel* m_bitPanel;
    wxComboBox*      m_aggCb[AGG_COUNT];
    wxComboBox*      m_plane[CLA_NUM_PLANES];
    wxComboBox*      m_rndCb[CLA_NUM_PLANES];    // rounding mode combos, InterLife only
    wxCheckBox*      m_mrCb[CLA_NUM_PLANES];     // Majority Rules checkboxes, InterLife only
    wxStaticText*    m_satd[CLA_NUM_PLANES];     // SATD labels, InterLife only
    // Aggregate InterLife controls (Color Rules tab)
    wxComboBox*      m_allRndCb;      // set rounding for all planes
    wxCheckBox*      m_allMrCb;       // set MR for all planes
    wxCheckBox*      m_outerShieldCb; // outer-plane shielding toggle

    wxString GetAggregateRule(int mask);
    void     UpdateAggregates();
    void     UpdateSatdLabels();  // refresh SATD column (no-op unless m_isInter)

    void OnDrawColorBtn  (wxCommandEvent& event);
    void OnAggregateText (wxCommandEvent& event);
    void OnPlaneText     (wxCommandEvent& event);
    void OnRoundChoice   (wxCommandEvent& event);
    void OnAllRound      (wxCommandEvent& event);  // aggregate rounding
    void OnAllMr         (wxCommandEvent& event);  // aggregate MR
    void OnMrCheck       (wxCommandEvent& event);  // per-plane MR

    DECLARE_EVENT_TABLE()
};

BEGIN_EVENT_TABLE(ChromaRuleDialog, wxDialog)
    EVT_BUTTON(ID_DRAWCOLOR_BTN, ChromaRuleDialog::OnDrawColorBtn)
    EVT_COMMAND_RANGE(ID_ALLCOLOR, ID_ALLBLUE, wxEVT_TEXT,
                      ChromaRuleDialog::OnAggregateText)
    EVT_COMMAND_RANGE(ID_PLANE_BASE, ID_PLANE_LAST, wxEVT_TEXT,
                      ChromaRuleDialog::OnPlaneText)
    EVT_COMMAND_RANGE(ID_ROUND_BASE, ID_ROUND_LAST, wxEVT_COMBOBOX,
                      ChromaRuleDialog::OnRoundChoice)
    EVT_COMBOBOX(ID_ALL_ROUND, ChromaRuleDialog::OnAllRound)
    EVT_CHECKBOX(ID_ALL_MR,    ChromaRuleDialog::OnAllMr)
    EVT_COMMAND_RANGE(ID_MR_BASE, ID_MR_LAST, wxEVT_CHECKBOX,
                      ChromaRuleDialog::OnMrCheck)
END_EVENT_TABLE()

// ---------------------------------------------------------------------------

wxString ChromaRuleDialog::GetAggregateRule(int mask)
{
    wxString first;
    bool got = false;
    for (int p = 0; p < 24; p++) {
        if (!(mask & (1 << p))) continue;
        if (!m_plane[23 - p]) continue;  // no widget for this plane (e.g. KromoLife skip)
        wxString v = m_plane[23 - p]->GetValue();
        if (!got) { first = v; got = true; }
        else if (v != first) return wxT("Mixed");
    }
    return first;
}

void ChromaRuleDialog::UpdateAggregates()
{
    for (int i = 0; i < AGG_COUNT; i++)
        if (m_aggCb[i])
            m_aggCb[i]->SetValue(GetAggregateRule(kAggDefs[i].mask));
}

void ChromaRuleDialog::UpdateSatdLabels()
{
    if (!m_isInter) return;
    for (int i = 0; i < CLA_NUM_PLANES; i++) {
        if (!m_satd[i] || !m_plane[i]) continue;
        wxString satd = BsToSatd(m_plane[i]->GetValue().Trim());
        m_satd[i]->SetLabel(satd);
    }
}

void ChromaRuleDialog::OnDrawColorBtn(wxCommandEvent& WXUNUSED(event))
{
    int cur = ActiveDrawColor();
    wxColourData cdata;
    cdata.SetColour(wxColour((cur >> 16) & 0xFF,
                             (cur >>  8) & 0xFF,
                              cur        & 0xFF));
    cdata.SetChooseFull(true);
    wxColourDialog dlg(this, &cdata);
    if (dlg.ShowModal() == wxID_OK) {
        wxColour c = dlg.GetColourData().GetColour();
        int picked = ((int)c.Red() << 16) | ((int)c.Green() << 8) | (int)c.Blue();
        if (IsKromoActive()) picked = (picked | KROMO_BOOST_MASK) & 0xFEFEFE;
        if (IsTrioActive())  picked = TrioConvertColor(c.Red(), c.Green(), c.Blue());
        PushChromaColorHistory();
        ActiveDrawColor() = picked;
        m_drawColorBtn->SetBitmapLabel(MakeColorBitmap(ActiveDrawColor()));
        m_drawColorBtn->Refresh();
        m_bitPanel->Sync();
        UpdateChromaBarColor();
    }
}

void ChromaRuleDialog::OnAggregateText(wxCommandEvent& event)
{
    if (m_updating) return;
    m_updating = true;

    int srcId = event.GetId();
    for (int i = 0; i < AGG_COUNT; i++) {
        if (kAggDefs[i].id != srcId) continue;
        wxString rule = m_aggCb[i]->GetValue().Trim();
        if (!rule.IsEmpty() && rule != wxT("Mixed")) {
            for (int p = 0; p < 24; p++) {
                if (!(kAggDefs[i].mask & (1 << p))) continue;
                if (!m_plane[23 - p]) continue;
                m_plane[23 - p]->SetValue(rule);
            }
        }
        break;
    }
    UpdateAggregates();
    m_updating = false;
    UpdateSatdLabels();  // update SATD column after planes are synced
}

void ChromaRuleDialog::OnPlaneText(wxCommandEvent& WXUNUSED(event))
{
    if (m_updating) return;
    m_updating = true;
    UpdateAggregates();
    m_updating = false;
    UpdateSatdLabels();  // reflect new rule in SATD column
}

void ChromaRuleDialog::OnRoundChoice(wxCommandEvent& event)
{
    if (!m_isInter) return;
    int i = event.GetId() - ID_ROUND_BASE;
    if (i < 0 || i >= CLA_NUM_PLANES || !m_rndCb[i]) return;
    int sel = m_rndCb[i]->GetSelection();
    if (sel == wxNOT_FOUND) return;
    UpdateSatdLabels();
}

void ChromaRuleDialog::OnAllRound(wxCommandEvent& WXUNUSED(event))
{
    if (!m_isInter || !m_allRndCb) return;
    int sel = m_allRndCb->GetSelection();
    if (sel == wxNOT_FOUND) return;
    // Push selection to all per-plane rounding combos.
    for (int i = 0; i < CLA_NUM_PLANES; i++) {
        if (m_rndCb[i]) m_rndCb[i]->SetSelection(sel);
    }
    UpdateSatdLabels();
}

void ChromaRuleDialog::OnAllMr(wxCommandEvent& WXUNUSED(event))
{
    if (!m_isInter || !m_allMrCb) return;
    // Treat undetermined the same as "true" (first click from mixed state).
    bool val = (m_allMrCb->Get3StateValue() != wxCHK_UNCHECKED);
    for (int i = 0; i < CLA_NUM_PLANES; i++) {
        if (m_mrCb[i]) m_mrCb[i]->SetValue(val);
    }
}

void ChromaRuleDialog::OnMrCheck(wxCommandEvent& WXUNUSED(event))
{
    // Nothing special needed per-click; state is read in TransferDataFromWindow.
    // Update the aggregate checkbox to reflect possible mixed state.
    if (!m_isInter || !m_allMrCb) return;
    bool first = true, common = false, mixed = false;
    for (int i = 0; i < CLA_NUM_PLANES; i++) {
        if (!m_mrCb[i]) continue;
        bool v = m_mrCb[i]->GetValue();
        if (first) { common = v; first = false; }
        else if (v != common) { mixed = true; break; }
    }
    if (mixed) {
        // Switch to 3-state if not already.
        long style = m_allMrCb->GetWindowStyle();
        if (!(style & wxCHK_3STATE)) {
            // Can't change style at runtime easily; just leave it.
        }
        m_allMrCb->Set3StateValue(wxCHK_UNDETERMINED);
    } else {
        m_allMrCb->SetValue(common);
    }
}

// ---------------------------------------------------------------------------

ChromaRuleDialog::ChromaRuleDialog(wxWindow* parent, chromalifealgo* algo)
    : wxDialog(parent, wxID_ANY, wxEmptyString,
               wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , m_algo(algo)
    , m_updating(true)
    , m_isInter(dynamic_cast<interlifealgo*>(algo) != nullptr)
{
    bool isKromo = (dynamic_cast<kromolifealgo*>(algo) != nullptr);
    SetTitle(isKromo  ? _("Set KromoLife Rules")  :
             m_isInter ? _("Set InterLife Rules") :
                         _("Set ChromaLife Rules"));

    // Initialise all slots to nullptr; only used slots get widgets.
    for (int i = 0; i < AGG_COUNT; i++) m_aggCb[i] = nullptr;
    for (int i = 0; i < CLA_NUM_PLANES; i++) {
        m_plane[i] = nullptr;
        m_rndCb[i] = nullptr;
        m_mrCb[i]  = nullptr;
        m_satd[i]  = nullptr;
    }
    m_allRndCb      = nullptr;
    m_allMrCb       = nullptr;
    m_outerShieldCb = nullptr;

    wxArrayString choices = CommonRules();

    // Load initial plane rules
    wxString initRule[CLA_NUM_PLANES];
    for (int i = 0; i < CLA_NUM_PLANES; i++)
        initRule[i] = wxString(algo->getPlaneRule(23 - i), wxConvLocal);

    // Aggregate initial value — only consider planes that will have a combo widget.
    auto aggValue = [&](int mask) -> wxString {
        wxString first;
        bool got = false;
        for (int p = 0; p < 24; p++) {
            if (!(mask & (1 << p))) continue;
            int ui = 23 - p;   // index into m_plane[] / initRule[]
            if (isKromo && IsKromoSkipBit(ui)) continue;  // skip-plane has no widget
            wxString v = initRule[ui];
            if (!got) { first = v; got = true; }
            else if (v != first) return wxT("Mixed");
        }
        return first;
    };

    // ---- Draw Color section ----
    wxStaticBox*     colorBox   = new wxStaticBox(this, wxID_ANY, _("Draw Color"));
    wxStaticBoxSizer* colorSizer = new wxStaticBoxSizer(colorBox, wxHORIZONTAL);

    m_drawColorBtn = new wxBitmapButton(this, ID_DRAWCOLOR_BTN,
                                        MakeColorBitmap(ActiveDrawColor()));
    m_drawColorBtn->SetToolTip(_("Click to pick draw color"));
    colorSizer->Add(m_drawColorBtn, 0, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, 8);

    m_bitPanel = new BitPalettePanel(this, [this]() {
        m_drawColorBtn->SetBitmapLabel(MakeColorBitmap(ActiveDrawColor()));
        m_drawColorBtn->Refresh();
        UpdateChromaBarColor();
    });
    colorSizer->Add(m_bitPanel, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);

    // ---- Main notebook ----
    wxNotebook* nb = new wxNotebook(this, wxID_ANY);

    // -- Tab 1: Color Rules (aggregate combos) --
    // KromoLife omits Cyan/Magenta/Yellow aggregates; only 4 rows shown.
    wxPanel* colorRulesTab = new wxPanel(nb, wxID_ANY);
    {
        // Indices into kAggDefs[] that KromoLife exposes.
        static const int kKromoAggIdx[4] = { 0, 4, 5, 6 };
        int numAgg = isKromo ? 4 : AGG_COUNT;
        wxFlexGridSizer* grid = new wxFlexGridSizer(numAgg, 2, 4, 8);
        grid->AddGrowableCol(1, 1);
        if (isKromo) {
            for (int j = 0; j < 4; j++) {
                int i = kKromoAggIdx[j];
                grid->Add(
                    new wxStaticText(colorRulesTab, wxID_STATIC, kAggDefs[i].label),
                    0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
                m_aggCb[i] = new wxComboBox(colorRulesTab, kAggDefs[i].id,
                                            aggValue(kAggDefs[i].mask),
                                            wxDefaultPosition, wxSize(180, -1), choices);
                grid->Add(m_aggCb[i], 1, wxEXPAND);
            }
        } else {
            for (int i = 0; i < AGG_COUNT; i++) {
                grid->Add(
                    new wxStaticText(colorRulesTab, wxID_STATIC, kAggDefs[i].label),
                    0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
                m_aggCb[i] = new wxComboBox(colorRulesTab, kAggDefs[i].id,
                                            aggValue(kAggDefs[i].mask),
                                            wxDefaultPosition, wxSize(180, -1), choices);
                grid->Add(m_aggCb[i], 1, wxEXPAND);
            }
        }
        wxBoxSizer* s = new wxBoxSizer(wxVERTICAL);
        s->Add(grid, 0, wxEXPAND | wxALL, 8);

        // InterLife aggregate rounding/MR controls (below the rule combos).
        if (m_isInter) {
            interlifealgo* ilaRef = dynamic_cast<interlifealgo*>(algo);

            // Compute common rounding mode across all 24 planes.
            int commonRnd = ilaRef ? (int)ilaRef->getPlaneRoundMode(0) : 3;
            bool rndMixed = false;
            bool commonMR = ilaRef ? ilaRef->getMajorityRules(0) : true;
            bool mrMixed  = false;
            if (ilaRef) {
                for (int k = 1; k < CLA_NUM_PLANES; k++) {
                    if ((int)ilaRef->getPlaneRoundMode(k) != commonRnd) rndMixed = true;
                    if (ilaRef->getMajorityRules(k) != commonMR)         mrMixed  = true;
                }
            }

            wxArrayString rChoices;
            rChoices.Add(_("Round Up"));
            rChoices.Add(_("Favor Up"));
            rChoices.Add(_("Nearest Tenth"));
            rChoices.Add(_("Favor Down"));
            rChoices.Add(_("Round Down"));

            wxFlexGridSizer* aggInter = new wxFlexGridSizer(3, 2, 4, 8);
            aggInter->AddGrowableCol(1, 1);

            aggInter->Add(new wxStaticText(colorRulesTab, wxID_STATIC,
                                            _("Rounding (all planes):")),
                           0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
            m_allRndCb = new wxComboBox(colorRulesTab, ID_ALL_ROUND,
                                         rndMixed ? _("Mixed") : rChoices[commonRnd],
                                         wxDefaultPosition, wxSize(180, -1),
                                         rChoices, wxCB_READONLY);
            aggInter->Add(m_allRndCb, 1, wxEXPAND);

            aggInter->Add(new wxStaticText(colorRulesTab, wxID_STATIC,
                                            _("Majority Rules (all planes):")),
                           0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
            m_allMrCb = new wxCheckBox(colorRulesTab, ID_ALL_MR, wxEmptyString,
                                        wxDefaultPosition, wxDefaultSize,
                                        mrMixed ? wxCHK_3STATE|wxCHK_ALLOW_3RD_STATE_FOR_USER
                                                : 0);
            if (mrMixed)
                m_allMrCb->Set3StateValue(wxCHK_UNDETERMINED);
            else
                m_allMrCb->SetValue(commonMR);
            aggInter->Add(m_allMrCb, 0, wxALIGN_CENTER_VERTICAL);

            aggInter->Add(new wxStaticText(colorRulesTab, wxID_STATIC,
                                            _("Outer-plane shielding (k\xb1" "2 blocks k\xb1" "1):")),
                           0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
            m_outerShieldCb = new wxCheckBox(colorRulesTab, ID_OUTER_SHIELD, wxEmptyString);
            m_outerShieldCb->SetValue(interlifealgo::outerShielding);
            m_outerShieldCb->SetToolTip(
                _("When checked, if plane k±2 is locally active at a cell,\n"
                  "plane k±1 is ignored for that cell (prevents cascade from\n"
                  "two planes away). Off by default."));
            aggInter->Add(m_outerShieldCb, 0, wxALIGN_CENTER_VERTICAL);

            s->Add(new wxStaticLine(colorRulesTab), 0, wxEXPAND | wxLEFT | wxRIGHT, 8);
            s->Add(aggInter, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
        }

        colorRulesTab->SetSizer(s);
    }
    nb->AddPage(colorRulesTab, _("Color Rules"));

    // -- Tab 2: Bit-Plane Rules --
    // ChromaLife: 8 planes per channel (all 24).
    // KromoLife:  4 planes per channel (only the 12 active planes; skip planes auto-derived).
    wxPanel* planeTab = new wxPanel(nb, wxID_ANY);
    {
        wxNotebook* planeNb = new wxNotebook(planeTab, wxID_ANY);

        static const struct { const wxChar* name; int from; int to; } kChan[3] = {
            { wxT("Red"),    0,  8 },
            { wxT("Green"),  8, 16 },
            { wxT("Blue"),  16, 24 },
        };
        for (int c = 0; c < 3; c++) {
            // For KromoLife show only the first 4 (active planes); skip the last 4.
            int uiEnd = isKromo ? kChan[c].from + 4 : kChan[c].to;
            int rows  = uiEnd - kChan[c].from;

            wxPanel* chanPanel = new wxPanel(planeNb, wxID_ANY);
            wxBoxSizer* vs = new wxBoxSizer(wxVERTICAL);

            // InterLife: label | rule | round | MR | SATD
            int cols = m_isInter ? 5 : 2;
            wxFlexGridSizer* grid = new wxFlexGridSizer(rows, cols, 3, 8);
            grid->AddGrowableCol(1, 1);

            // Round mode choices (same order as InterRoundMode enum).
            wxArrayString roundChoices;
            roundChoices.Add(_("Round Up"));
            roundChoices.Add(_("Favor Up"));
            roundChoices.Add(_("Nearest Tenth"));
            roundChoices.Add(_("Favor Down"));
            roundChoices.Add(_("Round Down"));

            interlifealgo* ilaRef = m_isInter
                ? dynamic_cast<interlifealgo*>(m_algo) : nullptr;

            for (int i = kChan[c].from; i < uiEnd; i++) {
                const char* lbl = isKromo
                    ? s_kromoLabel[c][i - kChan[c].from]
                    : s_planeLabel[i];
                grid->Add(
                    new wxStaticText(chanPanel, wxID_STATIC,
                                     wxString(lbl, wxConvLocal)),
                    0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
                m_plane[i] = new wxComboBox(chanPanel, ID_PLANE_BASE + i,
                                            initRule[i],
                                            wxDefaultPosition, wxSize(180, -1), choices);
                grid->Add(m_plane[i], 1, wxEXPAND);
                if (m_isInter) {
                    int plane = 23 - i;

                    // Rounding combo
                    int rmIdx  = ilaRef ? (int)ilaRef->getPlaneRoundMode(plane) : 3;
                    m_rndCb[i] = new wxComboBox(chanPanel, ID_ROUND_BASE + i,
                                                roundChoices[rmIdx],
                                                wxDefaultPosition, wxSize(120, -1),
                                                roundChoices,
                                                wxCB_READONLY);
                    grid->Add(m_rndCb[i], 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 4);

                    // MR checkbox
                    bool mrVal = ilaRef ? ilaRef->getMajorityRules(plane) : true;
                    m_mrCb[i] = new wxCheckBox(chanPanel, ID_MR_BASE + i, _("MR"));
                    m_mrCb[i]->SetValue(mrVal);
                    m_mrCb[i]->SetToolTip(_("Majority Rules: use majority vote across 3 planes"));
                    grid->Add(m_mrCb[i], 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 4);

                    // SATD label
                    wxString satd = BsToSatd(initRule[i]);
                    m_satd[i] = new wxStaticText(chanPanel, wxID_STATIC, satd,
                                                  wxDefaultPosition, wxSize(130, -1));
                    grid->Add(m_satd[i], 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 4);
                }
            }
            vs->Add(grid, 0, wxEXPAND | wxALL, 6);
            if (isKromo)
                vs->Add(new wxStaticText(chanPanel, wxID_STATIC,
                                         _("(4 lower-nibble planes auto-derived)")),
                        0, wxLEFT | wxBOTTOM, 8);
            if (m_isInter) {
                vs->Add(new wxStaticText(chanPanel, wxID_STATIC,
                                         _("SATD: S=Stagnate  A=Activate  T=Toggle  D=Deactivate")),
                        0, wxLEFT, 8);
                vs->Add(new wxStaticText(chanPanel, wxID_STATIC,
                                         _("MR = Majority Rules: when all three neighboring planes are non-empty,\n"
                                           "uses majority vote per neighbor position instead of averaging.")),
                        0, wxLEFT | wxBOTTOM, 8);
            }
            chanPanel->SetSizer(vs);
            planeNb->AddPage(chanPanel, kChan[c].name);
        }

        wxBoxSizer* s = new wxBoxSizer(wxVERTICAL);
        s->Add(planeNb, 1, wxEXPAND | wxALL, 6);
        planeTab->SetSizer(s);
    }
    nb->AddPage(planeTab, _("Bit-Plane Rules"));

    // ---- Main layout ----
    wxBoxSizer* mainSizer = new wxBoxSizer(wxVERTICAL);
    mainSizer->Add(colorSizer, 0, wxEXPAND | wxALL, 8);
    mainSizer->Add(nb, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    mainSizer->Add(CreateStdDialogButtonSizer(wxOK | wxCANCEL),
                   0, wxEXPAND | wxBOTTOM | wxLEFT | wxRIGHT, 8);

    SetSizerAndFit(mainSizer);
    SetMinSize(GetSize());

    m_updating = false;
}

bool ChromaRuleDialog::TransferDataFromWindow()
{
    // Apply aggregates whose displayed value diverges from the plane-level aggregate.
    // Processing order (broad → narrow) means specific groups override broad ones.
    for (int i = 0; i < AGG_COUNT; i++) {
        if (!m_aggCb[i]) continue;  // not shown for this algorithm (e.g. KromoLife omits Cyan/Magenta/Yellow)
        wxString v = m_aggCb[i]->GetValue().Trim();
        if (v.IsEmpty() || v == wxT("Mixed")) continue;
        if (v != GetAggregateRule(kAggDefs[i].mask)) {
            for (int p = 0; p < 24; p++) {
                if (!(kAggDefs[i].mask & (1 << p))) continue;
                if (!m_plane[23 - p]) continue;  // no widget (KromoLife skip plane)
                m_plane[23 - p]->SetValue(v);
            }
        }
    }

    // Save per-plane rounding modes and MR flags (InterLife only) first,
    // so setPlaneRule can use the correct parser (NT vs standard B/S).
    interlifealgo* ila = dynamic_cast<interlifealgo*>(m_algo);
    if (ila) {
        // Outer-plane shielding toggle (global static).
        if (m_outerShieldCb)
            interlifealgo::outerShielding = m_outerShieldCb->GetValue();

        for (int i = 0; i < CLA_NUM_PLANES; i++) {
            if (m_rndCb[i]) {
                int sel = m_rndCb[i]->GetSelection();
                if (sel != wxNOT_FOUND)
                    ila->setPlaneRoundMode(23 - i, (InterRoundMode)sel);
            }
            if (m_mrCb[i])
                ila->setMajorityRules(23 - i, m_mrCb[i]->GetValue());
        }
    }

    for (int i = 0; i < CLA_NUM_PLANES; i++) {
        if (!m_plane[i]) continue;  // no widget for this slot
        wxString rule = m_plane[i]->GetValue().Trim();
        if (rule.IsEmpty() || rule == wxT("Mixed")) continue;
        int plane = 23 - i;
        const char* err = m_algo->setPlaneRule(plane, rule.mb_str(wxConvLocal));
        if (err) {
            Warning(wxString::Format(
                wxT("Invalid rule '%s' for plane %d (%s): %s"),
                rule, plane,
                wxString(s_planeLabel[i], wxConvLocal),
                wxString(err, wxConvLocal)));
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// ChangeChromaRule — public entry point called from the menu
// ---------------------------------------------------------------------------

bool ChangeChromaRule()
{
    chromalifealgo* cla = dynamic_cast<chromalifealgo*>(currlayer->algo);
    if (!cla) return false;

    ChromaRuleDialog dlg(wxGetApp().GetTopWindow(), cla);
    if (dlg.ShowModal() != wxID_OK) return false;
    return true;
}

// ---------------------------------------------------------------------------
// ChromaLife color bar — thin panel at the top of the right pane
// ---------------------------------------------------------------------------

// Default draw colors (must match the static initialisers in the .cpp files).
static const int kChromaDefaultColor = 0x7E07E0;
static const int kKromoDefaultColor  = 0x7F1FCF;  // lower nibbles already 0xF
static const int kInterDefaultColor  = 0x8A08C0;  // RGB(138, 8, 192)

static int DefaultDrawColor() {
    if (IsKromoActive()) return kKromoDefaultColor;
    if (IsInterActive()) return kInterDefaultColor;
    return kChromaDefaultColor;
}

// ---------------------------------------------------------------------------
// Per-algorithm draw-color Restore history.
// Index: 0=ChromaLife, 1=KromoLife, 2=InterLife.
// kMaxColorHistory slots per algorithm; history[ai][0] = most recent.
// ---------------------------------------------------------------------------

static const int kMaxColorHistory = 12;

// Menu IDs for the history popup, in slot order (slot 0 = most recent).
static const int kRestoreHistIds[kMaxColorHistory] = {
    ID_RESTORE_HIST0,  ID_RESTORE_HIST1,  ID_RESTORE_HIST2,  ID_RESTORE_HIST3,
    ID_RESTORE_HIST4,  ID_RESTORE_HIST5,  ID_RESTORE_HIST6,  ID_RESTORE_HIST7,
    ID_RESTORE_HIST8,  ID_RESTORE_HIST9,  ID_RESTORE_HIST10, ID_RESTORE_HIST11,
};

// Anchored colors: permanently pinned (⚓), can never be unpinned.
// The default draw color is always the first entry (shown via DefaultDrawColor()).
// White is the only other permanent anchor.
static const int kInterAnchored[]  = { 0xFFFFFF };
static const int kNumInterAnchored = 1;

// User-managed pinned colors (📌): shown after anchors, can be pinned/unpinned.
// Initial state: gray (168,168,168).
static int s_interUserPinned[kMaxColorHistory] = { 0xA8A8A8,0,0,0,0,0,0,0,0,0,0,0 };
static int s_numInterUserPinned = 1;

static bool IsInterAnchored(int c) {
    if (c == kInterDefaultColor) return true;
    for (int i = 0; i < kNumInterAnchored; i++) if (kInterAnchored[i] == c) return true;
    return false;
}
static bool IsInterUserPinned(int c) {
    for (int i = 0; i < s_numInterUserPinned; i++) if (s_interUserPinned[i] == c) return true;
    return false;
}
static void AddInterUserPinned(int c) {
    if (IsInterUserPinned(c) || IsInterAnchored(c)) return;
    if (s_numInterUserPinned < kMaxColorHistory) s_interUserPinned[s_numInterUserPinned++] = c;
}
static void RemoveInterUserPinned(int c) {
    for (int i = 0; i < s_numInterUserPinned; i++) {
        if (s_interUserPinned[i] == c) {
            for (int j = i; j < s_numInterUserPinned - 1; j++) s_interUserPinned[j] = s_interUserPinned[j+1];
            s_numInterUserPinned--;
            return;
        }
    }
}

// Pre-populated InterLife history (newest → oldest).
// Default 0x8A08C0 is always shown separately.
// White and gray are pinned (above), so not duplicated here.
static int s_colorHistory[3][kMaxColorHistory] = {
    // ChromaLife — no pre-populated history
    { 0,0,0,0,0,0,0,0,0,0,0,0 },
    // KromoLife — no pre-populated history
    { 0,0,0,0,0,0,0,0,0,0,0,0 },
    // InterLife — 8 pre-populated colors (newest first)
    { 0x8364C8,  // RGB(131,100,200) — tried as default
      0x660660,  // RGB(102,  6, 96) — tried as default
      0xFF8000,  // RGB(255,128,  0) — original orange
      0x484450,  // RGB( 72, 68, 80)
      0x804080,  // RGB(128, 64,128)
      0x80A080,  // RGB(128,160,128)
      0xA09FA0,  // RGB(160,159,160)
      0x100820,  // RGB( 16,  8, 32)
      0, 0, 0, 0 }
};
static int s_historyCount[3] = { 0, 0, 8 };

static int AlgoHistoryIndex() {
    if (IsKromoActive()) return 1;
    if (IsInterActive()) return 2;
    return 0;
}

// Record color in the history for the active algorithm.
// Duplicate adjacent entries are suppressed.
void PushChromaColorHistory() {
    int ai  = AlgoHistoryIndex();
    int cur = ActiveDrawColor();
    if (s_historyCount[ai] > 0 && s_colorHistory[ai][0] == cur) return;
    for (int i = kMaxColorHistory - 1; i > 0; i--)
        s_colorHistory[ai][i] = s_colorHistory[ai][i - 1];
    s_colorHistory[ai][0] = cur;
    if (s_historyCount[ai] < kMaxColorHistory) s_historyCount[ai]++;
}

// ---------------------------------------------------------------------------
// RestoreDialog — rich color restore / pin manager for InterLife.
//
// Replaces the simple wxMenu popup.  Rows show:
//   ⚓  permanently anchored color (default + white)  — badge not clickable
//   📌  user-pinned color          — clicking badge offers "Unpin"
//   ⬜  regular history color      — clicking badge offers "Pin"
//   ☑   the currently-active draw color (any kind)   — row not selectable
//
// Clicking the color swatch or label (for non-current rows) selects that
// color and closes the dialog.
// ---------------------------------------------------------------------------

class RestoreDialog : public wxDialog
{
public:
    int m_chosen = -1;   // set to color when user selects one

    RestoreDialog(wxWindow* parent)
        : wxDialog(parent, wxID_ANY, _("Restore Draw Color"),
                   wxDefaultPosition, wxDefaultSize,
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    {
        BuildEntries();

        wxBoxSizer* outer = new wxBoxSizer(wxVERTICAL);

        m_scroll = new wxScrolledWindow(this, wxID_ANY, wxDefaultPosition,
                                        wxSize(480, std::min((int)m_entries.size() * 28 + 16, 420)),
                                        wxVSCROLL);
        m_scroll->SetScrollRate(0, 6);
        outer->Add(m_scroll, 1, wxEXPAND | wxALL, 6);
        outer->Add(CreateButtonSizer(wxCLOSE), 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 6);

        SetSizer(outer);
        RebuildPanel();
        Fit();
        Centre();
    }

private:
    wxScrolledWindow* m_scroll;

    enum Kind { ANCHOR, PINNED, HISTORY };
    struct Entry { int color; Kind kind; bool isCurrent; };
    std::vector<Entry> m_entries;

    // Badge Unicode characters (built at runtime to avoid encoding issues).
    static wxString SymAnchor()  { return wxString() + wxChar(0x2693); }          // ⚓
    static wxString SymPinned()  { return wxString() + wxChar(0xD83D) + wxChar(0xDCCC); } // 📌
    static wxString SymHistory() { return wxString() + wxChar(0x2B1C); }          // ⬜
    static wxString SymCurrent() { return wxString() + wxChar(0x2611); }          // ☑

    wxString BadgeStr(const Entry& e) const {
        if (e.isCurrent)       return SymCurrent();
        if (e.kind == ANCHOR)  return SymAnchor();
        if (e.kind == PINNED)  return SymPinned();
        return SymHistory();
    }

    void BuildEntries() {
        m_entries.clear();
        int ai  = AlgoHistoryIndex();
        int cur = ActiveDrawColor();
        int def = DefaultDrawColor();

        auto seen = [&](int c) {
            for (auto& e : m_entries) if (e.color == c) return true;
            return false;
        };

        // 1. Default (always first, permanent anchor)
        m_entries.push_back({ def, ANCHOR, cur == def });

        // 2. Other anchored colors (white)
        for (int i = 0; i < kNumInterAnchored; i++) {
            int c = kInterAnchored[i];
            if (!seen(c)) m_entries.push_back({ c, ANCHOR, cur == c });
        }

        // 3. User-pinned colors
        for (int i = 0; i < s_numInterUserPinned; i++) {
            int c = s_interUserPinned[i];
            if (!seen(c)) m_entries.push_back({ c, PINNED, cur == c });
        }

        // 4. History
        for (int i = 0; i < s_historyCount[ai]; i++) {
            int c = s_colorHistory[ai][i];
            if (!seen(c)) m_entries.push_back({ c, HISTORY, cur == c });
        }

        // 5. Current draw color if it didn't appear above
        if (!seen(cur)) {
            Kind k = IsInterAnchored(cur) ? ANCHOR :
                     IsInterUserPinned(cur) ? PINNED : HISTORY;
            m_entries.push_back({ cur, k, true });
        }
    }

    void RebuildPanel() {
        m_scroll->DestroyChildren();
        wxFlexGridSizer* grid = new wxFlexGridSizer(3, 4, 0);
        grid->AddGrowableCol(2, 1);

        for (int i = 0; i < (int)m_entries.size(); i++) {
            const Entry& e = m_entries[i];
            bool selectable = !e.isCurrent;
            bool badgeActive = (e.kind != ANCHOR);

            // Column 1: badge button
            wxButton* badge = new wxButton(m_scroll, wxID_ANY, BadgeStr(e),
                                           wxDefaultPosition, wxSize(32, 22),
                                           wxBU_EXACTFIT | wxNO_BORDER);
            badge->Enable(badgeActive);
            if (badgeActive) {
                int ic = i;
                badge->Bind(wxEVT_BUTTON, [this, ic](wxCommandEvent&) { OnBadge(ic); });
            }
            grid->Add(badge, 0, wxALIGN_CENTER_VERTICAL | wxLEFT | wxTOP, 4);

            // Column 2: color swatch
            wxBitmapButton* swatch = new wxBitmapButton(m_scroll, wxID_ANY,
                                                        MakeColorBitmap(e.color, 44, 20));
            if (selectable) {
                int ic = i;
                swatch->Bind(wxEVT_BUTTON, [this, ic](wxCommandEvent&) { OnSelect(ic); });
                swatch->SetToolTip(_("Click to restore this color"));
            } else {
                swatch->Enable(false);
            }
            grid->Add(swatch, 0, wxALIGN_CENTER_VERTICAL | wxLEFT | wxTOP, 4);

            // Column 3: label
            int r = (e.color >> 16) & 0xFF;
            int g = (e.color >>  8) & 0xFF;
            int b =  e.color        & 0xFF;
            wxString lbl = wxString::Format(
                wxT("#%02X%02X%02X  \x97  RGB(%d,%d,%d)"), r, g, b, r, g, b);
            if (e.kind == ANCHOR && e.color == DefaultDrawColor())
                lbl = _("Default: ") + lbl;
            if (e.isCurrent) lbl += _("  \x97  current");
            wxStaticText* ltxt = new wxStaticText(m_scroll, wxID_ANY, lbl);
            if (selectable) {
                ltxt->SetCursor(wxCURSOR_HAND);
                int ic = i;
                ltxt->Bind(wxEVT_LEFT_UP, [this, ic](wxMouseEvent&) { OnSelect(ic); });
            }
            grid->Add(ltxt, 1, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT | wxTOP, 6);
        }

        m_scroll->SetSizer(grid);
        m_scroll->FitInside();
        m_scroll->Layout();
    }

    void OnBadge(int idx) {
        Entry& e = m_entries[idx];
        if (e.kind == ANCHOR) return;

        int r = (e.color >> 16) & 0xFF, g = (e.color >> 8) & 0xFF, b = e.color & 0xFF;
        wxString hex = wxString::Format(wxT("#%02X%02X%02X"), r, g, b);

        if (e.kind == PINNED) {
            if (wxMessageBox(
                    wxString::Format(_("Unpin %s?\n\nIt will stay in the list while it\nremains in history, then age out naturally."), hex),
                    _("Unpin Color"), wxYES_NO | wxICON_QUESTION, this) == wxYES) {
                RemoveInterUserPinned(e.color);
                BuildEntries();
                RebuildPanel();
            }
        } else {
            if (wxMessageBox(
                    wxString::Format(_("Pin %s?\n\nIt will always appear in this list\nand will not age out of history."), hex),
                    _("Pin Color"), wxYES_NO | wxICON_QUESTION, this) == wxYES) {
                AddInterUserPinned(e.color);
                BuildEntries();
                RebuildPanel();
            }
        }
    }

    void OnSelect(int idx) {
        m_chosen = m_entries[idx].color;
        EndModal(wxID_OK);
    }
};

// ---------------------------------------------------------------------------

class ChromaBar : public wxPanel
{
public:
    ChromaBar(wxWindow* parent, int x, int y, int wd);
    void UpdateSwatch();   // refreshes swatch bitmap and bit palette

private:
    wxBitmapButton*  m_swatch;
    BitPalettePanel* m_bits;

    void OnSwatchClick  (wxCommandEvent& event);
    void OnRestoreClick (wxCommandEvent& event);
    void OnRestoreMenu  (wxCommandEvent& event);
    void OnRulesClick   (wxCommandEvent& event);
    DECLARE_EVENT_TABLE()
};

BEGIN_EVENT_TABLE(ChromaBar, wxPanel)
    EVT_BUTTON(ID_CHROMA_SWATCH,   ChromaBar::OnSwatchClick)
    EVT_BUTTON(ID_CHROMA_RESTORE,  ChromaBar::OnRestoreClick)
    EVT_BUTTON(ID_CHROMA_RULES,    ChromaBar::OnRulesClick)
    EVT_MENU(ID_RESTORE_DEFAULT,  ChromaBar::OnRestoreMenu)
    EVT_MENU(ID_RESTORE_PINNED0, ChromaBar::OnRestoreMenu)
    EVT_MENU(ID_RESTORE_PINNED1, ChromaBar::OnRestoreMenu)
    EVT_COMMAND_RANGE(ID_RESTORE_HIST0, ID_RESTORE_HIST3,
                      wxEVT_MENU, ChromaBar::OnRestoreMenu)
    EVT_COMMAND_RANGE(ID_RESTORE_HIST4, ID_RESTORE_HIST11,
                      wxEVT_MENU, ChromaBar::OnRestoreMenu)
END_EVENT_TABLE()

ChromaBar::ChromaBar(wxWindow* parent, int x, int y, int wd)
    : wxPanel(parent, wxID_ANY, wxPoint(x, y), wxSize(wd, CHROMABAR_HT))
{
    SetBackgroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_BTNFACE));

    wxBoxSizer* sizer = new wxBoxSizer(wxHORIZONTAL);

    sizer->Add(new wxStaticText(this, wxID_STATIC, _("Draw color:")),
               0, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, 6);

    m_swatch = new wxBitmapButton(this, ID_CHROMA_SWATCH,
                                  MakeColorBitmap(ActiveDrawColor(), 48, 16));
    m_swatch->SetToolTip(_("Click to pick the draw color"));
    sizer->Add(m_swatch, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    m_bits = new BitPalettePanel(this, [this]() {
        m_swatch->SetBitmapLabel(MakeColorBitmap(ActiveDrawColor(), 48, 16));
        m_swatch->Refresh();
    });
    sizer->Add(m_bits, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    wxButton* resetBtn = new wxButton(this, ID_CHROMA_RESTORE,
                                      _("Restore ") + wxChar(0x25BC),
                                      wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    resetBtn->SetToolTip(_("Restore a previous draw color (default or recent)"));
    sizer->Add(resetBtn, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);

    wxButton* rulesBtn = new wxButton(this, ID_CHROMA_RULES, _("Set Rules"),
                                      wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    rulesBtn->SetToolTip(_("Open the rule editor for this algorithm"));
    sizer->Add(rulesBtn, 0, wxALIGN_CENTER_VERTICAL);

    SetSizer(sizer);
}

void ChromaBar::UpdateSwatch()
{
    m_swatch->SetBitmapLabel(MakeColorBitmap(ActiveDrawColor(), 48, 16));
    m_swatch->Refresh();
    m_bits->Sync();
}

void ChromaBar::OnSwatchClick(wxCommandEvent& WXUNUSED(event))
{
    wxColourData cdata;
    int cur = ActiveDrawColor();
    cdata.SetColour(wxColour((cur >> 16) & 0xFF,
                             (cur >>  8) & 0xFF,
                              cur        & 0xFF));
    cdata.SetChooseFull(true);
    wxColourDialog dlg(this, &cdata);
    if (dlg.ShowModal() == wxID_OK) {
        wxColour c = dlg.GetColourData().GetColour();
        int picked = ((int)c.Red() << 16) | ((int)c.Green() << 8) | (int)c.Blue();
        if (IsKromoActive()) picked = (picked | KROMO_BOOST_MASK) & 0xFEFEFE;
        if (IsTrioActive())  picked = TrioConvertColor(c.Red(), c.Green(), c.Blue());
        PushChromaColorHistory();
        ActiveDrawColor() = picked;
        UpdateSwatch();
    }
}

void ChromaBar::OnRestoreClick(wxCommandEvent& WXUNUSED(event))
{
    // InterLife uses a rich dialog with badge symbols and pin management.
    if (IsInterActive()) {
        RestoreDialog dlg(this);
        if (dlg.ShowModal() == wxID_OK && dlg.m_chosen >= 0) {
            PushChromaColorHistory();
            ActiveDrawColor() = dlg.m_chosen;
            UpdateSwatch();
        }
        return;
    }

    // Other algorithms: simple popup menu (default + history).
    int ai       = AlgoHistoryIndex();
    int defColor = DefaultDrawColor();
    int curColor = ActiveDrawColor();

    // Collect the unique colors to show (default first, then history).
    static const int kMaxShown = 1 + kMaxColorHistory;
    int shown   [kMaxShown];
    int shownId [kMaxShown];
    int shownCount = 0;

    auto alreadyShown = [&](int c) {
        for (int i = 0; i < shownCount; i++) if (shown[i] == c) return true;
        return false;
    };

    // Default always first (unless it IS the current color).
    if (defColor != curColor) {
        shown  [shownCount] = defColor;
        shownId[shownCount] = ID_RESTORE_DEFAULT;
        shownCount++;
    }

    // History entries (skip current color and duplicates).
    int histIdx = 0;
    for (int i = 0; i < s_historyCount[ai] && shownCount < kMaxShown; i++) {
        int c = s_colorHistory[ai][i];
        if (c != curColor && !alreadyShown(c)) {
            shown  [shownCount] = c;
            shownId[shownCount] = kRestoreHistIds[histIdx++];
            shownCount++;
        }
    }

    if (shownCount == 0) return;

    wxMenu menu;
    for (int i = 0; i < shownCount; i++) {
        int c = shown[i];
        wxString label = wxString::Format(
            wxT("#%02X%02X%02X  \x97  RGB(%d,%d,%d)"),
            (c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF,
            (c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
        if (shownId[i] == ID_RESTORE_DEFAULT) label = _("Default: ") + label;
        wxMenuItem* it = new wxMenuItem(&menu, shownId[i], label);
        it->SetBitmap(MakeColorBitmap(c, 40, 16));
        menu.Append(it);
    }

    PopupMenu(&menu);
}

void ChromaBar::OnRestoreMenu(wxCommandEvent& event)
{
    // Rebuild the exact same shown[]/shownId[] list as OnRestoreClick so we can
    // map the incoming menu ID back to a color.
    int ai       = AlgoHistoryIndex();
    int defColor = DefaultDrawColor();
    int curColor = ActiveDrawColor();
    int id       = event.GetId();

    static const int kMaxShown = 1 + kMaxColorHistory;
    int shown   [kMaxShown];
    int shownId [kMaxShown];
    int shownCount = 0;

    auto alreadyShown = [&](int c) {
        for (int i = 0; i < shownCount; i++) if (shown[i] == c) return true;
        return false;
    };

    if (defColor != curColor) {
        shown  [shownCount] = defColor;
        shownId[shownCount] = ID_RESTORE_DEFAULT;
        shownCount++;
    }

    int histIdx = 0;
    for (int i = 0; i < s_historyCount[ai] && shownCount < kMaxShown; i++) {
        int c = s_colorHistory[ai][i];
        if (c != curColor && !alreadyShown(c)) {
            shown  [shownCount] = c;
            shownId[shownCount] = kRestoreHistIds[histIdx++];
            shownCount++;
        }
    }

    int newColor = -1;
    for (int i = 0; i < shownCount; i++) {
        if (shownId[i] == id) { newColor = shown[i]; break; }
    }
    if (newColor < 0) return;

    PushChromaColorHistory();
    ActiveDrawColor() = newColor;
    if (IsKromoActive()) ActiveDrawColor() = (ActiveDrawColor() | KROMO_BOOST_MASK) & 0xFEFEFE;
    UpdateSwatch();
}

void ChromaBar::OnRulesClick(wxCommandEvent& WXUNUSED(event))
{
    ChangeChromaRule();
    UpdateSwatch();  // draw color may have changed inside the dialog
}

// ---------------------------------------------------------------------------
// Public bar API
// ---------------------------------------------------------------------------

static ChromaBar* chromabarptr    = nullptr;
static bool       chromabar_visible = false;

void CreateChromaBar(wxWindow* parent)
{
    int wd, ht;
    parent->GetClientSize(&wd, &ht);
    chromabarptr = new ChromaBar(parent, 0, 0, wd);
    chromabarptr->Show(false);
    chromabar_visible = false;
}

int ChromaBarHeight()
{
    return chromabar_visible ? CHROMABAR_HT : 0;
}

void ResizeChromaBar(int wd, int y)
{
    if (chromabarptr && chromabar_visible)
        chromabarptr->SetSize(0, y, wd, CHROMABAR_HT);
}

void ShowChromaBar(bool show)
{
    if (!chromabarptr) return;
    if (chromabar_visible == show) return;
    chromabar_visible = show;
    chromabarptr->Show(show);
}

void UpdateChromaBarColor()
{
    if (chromabarptr) chromabarptr->UpdateSwatch();
}
