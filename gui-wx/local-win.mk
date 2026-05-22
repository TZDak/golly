# local-win.mk — machine-specific settings for Golly on Windows.
# Generated for: wxWidgets 3.3.2 static x64 build with MSVC 2022.

# wxWidgets build configuration defaults (we override below):
!include "C:\wxWidgets-src\build\msw\config.vc"

# --- Build options (must match how wxWidgets was compiled) ---
BUILD              = release
SHARED             = 0
UNICODE            = 1
DEBUG_FLAG         = 0
DEBUG_INFO         = 0
DEBUG_RUNTIME_LIBS = 0
RUNTIME_LIBS       = static
TARGET_CPU         = X64

# --- wxWidgets location ---
WX_DIR     = C:\wxWidgets-src
WX_RELEASE = 33

# --- Python (comment out if Python scripting not needed) ---
PYTHON_INCLUDE = /I"C:\Program Files\Python312\include"

# --- Sound (comment out to disable) ---
### ENABLE_SOUND = 1

# --- Extra CXX flags ---
EXTRACXXFLAGS =
