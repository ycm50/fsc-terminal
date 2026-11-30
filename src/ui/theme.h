// Colour palettes and terminal colour resolution.
#pragma once

#include "core/win.h"

#include "terminal/screen.h"

namespace fsc::ui {

struct Palette {
  COLORREF background;
  COLORREF background_alt;
  COLORREF background_panel;
  COLORREF border;
  COLORREF text;
  COLORREF text_dim;
  COLORREF accent;
  COLORREF accent_dim;
  COLORREF selection;
  // Legible text on top of the selection fill.
  COLORREF selection_text;
  COLORREF cursor;
  COLORREF danger;
  COLORREF success;
  COLORREF table_alt;
};

const Palette& dark_palette();
const Palette& light_palette();
const Palette& palette(bool dark_theme);
bool is_dark_theme();

// 256 colour xterm palette.
COLORREF ansi_color(int index, bool dark_theme);

// Resolve a cell's effective foreground/background honouring reverse video.
void resolve_colors(const Attr& attr, bool dark_theme, COLORREF* fg, COLORREF* bg);

}  // namespace fsc::ui
