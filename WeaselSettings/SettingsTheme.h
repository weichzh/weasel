#pragma once

#include <windows.h>

#include <string>

namespace settings {
namespace theme {
inline bool HighContrast() {
  HIGHCONTRASTW contrast{sizeof(contrast)};
  return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast,
                               0) &&
         (contrast.dwFlags & HCF_HIGHCONTRASTON);
}

inline void DrawFocus(const DRAWITEMSTRUCT& item) {
  if ((item.itemState & ODS_FOCUS) &&
      !(item.itemState & (ODS_DISABLED | ODS_NOFOCUSRECT))) {
    RECT rect = item.rcItem;
    const int inset = MulDiv(3, GetDpiForWindow(item.hwndItem), 96);
    InflateRect(&rect, -inset, -inset);
    DrawFocusRect(item.hDC, &rect);
  }
}

inline void DrawSecondary(const DRAWITEMSTRUCT& item, bool quiet) {
  const bool hc = HighContrast();
  const bool disabled = (item.itemState & ODS_DISABLED) != 0;
  const bool pressed = !disabled && (item.itemState & ODS_SELECTED);
  const COLORREF surface = hc      ? GetSysColor(COLOR_WINDOW)
                           : quiet ? RGB(241, 245, 242)
                                   : RGB(255, 255, 255);
  const COLORREF fill =
      hc         ? GetSysColor(pressed ? COLOR_HIGHLIGHT : COLOR_WINDOW)
      : pressed  ? RGB(221, 233, 226)
      : quiet    ? surface
      : disabled ? RGB(240, 243, 241)
                 : RGB(249, 250, 249);
  const COLORREF edge =
      hc         ? GetSysColor(disabled ? COLOR_GRAYTEXT : COLOR_WINDOWTEXT)
      : disabled ? RGB(207, 215, 210)
                 : RGB(151, 170, 157);
  const COLORREF ink = hc         ? GetSysColor(disabled  ? COLOR_GRAYTEXT
                                                : pressed ? COLOR_HIGHLIGHTTEXT
                                                          : COLOR_WINDOWTEXT)
                       : disabled ? RGB(92, 102, 96)
                       : quiet    ? RGB(68, 88, 77)
                                  : RGB(35, 57, 46);
  const int saved = SaveDC(item.hDC);
  RECT rect = item.rcItem;
  SelectObject(item.hDC, GetStockObject(DC_BRUSH));
  SetDCBrushColor(item.hDC, surface);
  FillRect(item.hDC, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
  SelectObject(item.hDC, GetStockObject(DC_PEN));
  SetDCBrushColor(item.hDC, fill);
  SetDCPenColor(item.hDC, quiet && !hc ? fill : edge);
  const int corner = MulDiv(12, GetDpiForWindow(item.hwndItem), 96);
  RoundRect(item.hDC, rect.left, rect.top, rect.right, rect.bottom, corner,
            corner);

  std::wstring label(GetWindowTextLengthW(item.hwndItem) + 1, L'\0');
  const int length = GetWindowTextW(item.hwndItem, label.data(),
                                    static_cast<int>(label.size()));
  if (const auto font = SendMessageW(item.hwndItem, WM_GETFONT, 0, 0))
    SelectObject(item.hDC, reinterpret_cast<HFONT>(font));
  SetTextColor(item.hDC, ink);
  SetBkMode(item.hDC, TRANSPARENT);
  DrawTextW(item.hDC, label.c_str(), length, &rect,
            DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
  DrawFocus(item);
  RestoreDC(item.hDC, saved);
}
}  // namespace theme

// Call from the BS_OWNERDRAW button's WM_DRAWITEM handler.
inline void DrawSecondaryAction(const DRAWITEMSTRUCT& item) {
  theme::DrawSecondary(item, false);
}
}  // namespace settings
