#pragma once

// Test-only: print the real settings window and its owned Direct2D popup
// into one physical-pixel bitmap, even on a non-composited test desktop.
inline bool SaveTrialFrame(HWND settings,
                           HWND panel,
                           const settings::fs::path& path) {
  RECT main{}, popup{}, frame{};
  if (!GetWindowRect(settings, &main) || !GetWindowRect(panel, &popup))
    return false;
  UnionRect(&frame, &main, &popup);
  const auto width = frame.right - frame.left;
  const auto height = frame.bottom - frame.top;
  BITMAPINFO info{};
  auto& dib = info.bmiHeader;
  dib.biSize = sizeof(dib);
  dib.biWidth = width;
  dib.biHeight = -height;
  dib.biPlanes = 1;
  dib.biBitCount = 32;
  void* pixels = nullptr;
  HDC dc = CreateCompatibleDC(nullptr);
  HBITMAP bitmap =
      CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
  if (!dc || !bitmap) {
    if (dc)
      DeleteDC(dc);
    if (bitmap)
      DeleteObject(bitmap);
    return false;
  }
  auto old = SelectObject(dc, bitmap);
  RECT bounds{0, 0, width, height};
  FillRect(dc, &bounds, GetSysColorBrush(COLOR_3DFACE));
  // PrintWindow owns its DC origin; copy its output at the actual
  // physical offset when the popup extends above the settings window.
  const int mainWidth = main.right - main.left;
  const int mainHeight = main.bottom - main.top;
  const HDC mainDC = CreateCompatibleDC(dc);
  const HBITMAP mainBitmap = CreateCompatibleBitmap(dc, mainWidth, mainHeight);
  bool mainDrawn = false;
  if (mainDC && mainBitmap) {
    const auto mainOld = SelectObject(mainDC, mainBitmap);
    mainDrawn = PrintWindow(settings, mainDC, 2) &&
                BitBlt(dc, main.left - frame.left, main.top - frame.top,
                       mainWidth, mainHeight, mainDC, 0, 0, SRCCOPY);
    SelectObject(mainDC, mainOld);
  }
  if (mainBitmap)
    DeleteObject(mainBitmap);
  if (mainDC)
    DeleteDC(mainDC);
  SetViewportOrgEx(dc, popup.left - frame.left, popup.top - frame.top, nullptr);
  const bool popupDrawn = SendMessageW(
      panel, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
  GdiFlush();
  bool saved = false;
  if (mainDrawn && popupDrawn) {
    BITMAPFILEHEADER header{};
    header.bfType = 0x4d42;
    header.bfOffBits = sizeof(header) + sizeof(dib);
    dib.biSizeImage = width * height * 4;
    header.bfSize = header.bfOffBits + dib.biSizeImage;
    std::ofstream output(path, std::ios::binary);
    output.write(reinterpret_cast<const char*>(&header), sizeof(header));
    output.write(reinterpret_cast<const char*>(&dib), sizeof(dib));
    output.write(static_cast<const char*>(pixels), dib.biSizeImage);
    saved = output.good();
  }
  SelectObject(dc, old);
  DeleteObject(bitmap);
  DeleteDC(dc);
  return saved;
}
