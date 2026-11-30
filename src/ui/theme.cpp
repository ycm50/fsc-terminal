#include <algorithm>
#include "ui/theme.h"

#include <cstdlib>

namespace fsc::ui {
namespace {

const Palette kDark{
    RGB(24, 26, 30),      // background
    RGB(30, 32, 38),      // background_alt
    RGB(36, 38, 45),      // background_panel
    RGB(52, 55, 64),      // border
    RGB(219, 222, 230),   // text
    RGB(140, 146, 160),   // text_dim
    RGB(74, 144, 226),    // accent
    RGB(52, 100, 160),    // accent_dim
    RGB(58, 78, 110),     // selection
    RGB(255, 255, 255),   // selection_text
    RGB(220, 220, 220),   // cursor
    RGB(232, 92, 92),     // danger
    RGB(96, 186, 122),    // success
    RGB(29, 31, 37),      // table_alt
};

const Palette kLight{
    RGB(255, 255, 255), RGB(246, 247, 249), RGB(238, 240, 244), RGB(210, 214, 222),
    RGB(32, 34, 38),    RGB(110, 116, 128), RGB(28, 110, 210),   RGB(150, 190, 235),
    RGB(196, 219, 245), RGB(0, 0, 0),       RGB(30, 30, 30),    RGB(198, 60, 60),
    RGB(38, 140, 74),    RGB(248, 249, 251),
};

bool g_dark = true;

COLORREF xterm_color(int index) {
  static const COLORREF base[16] = {
      RGB(0, 0, 0),       RGB(205, 49, 49),   RGB(13, 188, 121),  RGB(229, 229, 16),
      RGB(36, 114, 200),  RGB(188, 63, 188),  RGB(17, 168, 205),  RGB(229, 229, 229),
      RGB(102, 102, 102), RGB(241, 76, 76),   RGB(35, 209, 139),  RGB(245, 245, 67),
      RGB(59, 142, 234),  RGB(214, 112, 214), RGB(41, 184, 219),  RGB(255, 255, 255)};
  if (index < 0) return base[7];
  if (index < 16) return base[index];
  if (index < 232) {
    const int i = index - 16;
    const int r = i / 36;
    const int g = (i % 36) / 6;
    const int b = i % 6;
    auto level = [](int value) {
      return value == 0 ? 0 : 55 + value * 40;
    };
    return RGB(level(r), level(g), level(b));
  }
  const int gray = 8 + (index - 232) * 10;
  return RGB(gray, gray, gray);
}

}  // namespace

const Palette& dark_palette() { return kDark; }
const Palette& light_palette() { return kLight; }
const Palette& palette(bool dark_theme) { return dark_theme ? kDark : kLight; }
bool is_dark_theme() { return g_dark; }

COLORREF ansi_color(int index, bool dark_theme) {
  if (!dark_theme) {
    // Slightly darker variants for legibility on white.
    if (index == 7) return RGB(60, 60, 60);
    if (index == 15) return RGB(0, 0, 0);
  }
  return xterm_color(index);
}

void resolve_colors(const Attr& attr, bool dark_theme, COLORREF* fg, COLORREF* bg) {
  const Palette& colors = palette(dark_theme);
  auto resolve_one = [&](const Color& color, bool is_foreground) {
    switch (color.kind) {
      case Color::Kind::Indexed: return ansi_color(color.index, dark_theme);
      case Color::Kind::Rgb: return RGB(color.r, color.g, color.b);
      case Color::Kind::Default: break;
    }
    return is_foreground ? colors.text : colors.background;
  };
  COLORREF foreground = resolve_one(attr.fg, true);
  COLORREF background = resolve_one(attr.bg, false);
  if (attr.reverse()) std::swap(foreground, background);
  if (attr.dim()) {
    foreground = RGB((GetRValue(foreground) + 40) / 2 + 20, (GetGValue(foreground) + 40) / 2 + 20,
                     (GetBValue(foreground) + 40) / 2 + 20);
  }
  *fg = foreground;
  *bg = background;
}

}  // namespace fsc::ui
