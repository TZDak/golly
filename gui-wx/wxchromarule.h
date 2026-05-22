// This file is part of Golly.
// See docs/License.html for the copyright notice.

#ifndef _WXCHROMARULE_H_
#define _WXCHROMARULE_H_

// Show the ChromaLife rule dialog (also contains draw-color picker).
// Returns true if any rule or color changed.
bool ChangeChromaRule();

// ChromaLife draw-color bar -- thin panel shown in the layer-bar area
// when ChromaLife is the current algorithm.
void CreateChromaBar(wxWindow* parent);
int  ChromaBarHeight();          // 0 when hidden
void ResizeChromaBar(int wd, int y);
void ShowChromaBar(bool show);
void UpdateChromaBarColor();     // call after drawColor changes

// Record the current active draw color in the per-algorithm Restore history.
// Call BEFORE assigning a new draw color so the old value is captured.
void PushChromaColorHistory();

#endif
