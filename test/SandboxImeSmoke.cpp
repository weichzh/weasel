// Run only in a disposable Windows Sandbox after installing the personal
// package and applying the Xiaohe layout. Exercise a real TSF RichEdit client.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <msctf.h>
#include <richedit.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <fstream>
#include <string>
#include <string_view>

using Microsoft::WRL::ComPtr;

class HostCandidateSink final
    : public Microsoft::WRL::RuntimeClass<
          Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
          ITfUIElementSink> {
 public:
  STDMETHODIMP BeginUIElement(DWORD id, BOOL* show) override {
    elementId = id;
    *show = FALSE;
    return S_OK;
  }
  STDMETHODIMP UpdateUIElement(DWORD) override { return S_OK; }
  STDMETHODIMP EndUIElement(DWORD) override { return S_OK; }
  DWORD elementId = TF_INVALID_UIELEMENTID;
};

int main(int argc, char** argv) {
  const bool host = argc == 2 && std::string_view(argv[1]) == "--host";
  wchar_t name[256]{};
  DWORD size = ARRAYSIZE(name);
  if (!GetUserNameW(name, &size) || _wcsicmp(name, L"WDAGUtilityAccount") ||
      GetFileAttributesW(L"C:\\test-output") == INVALID_FILE_ATTRIBUTES)
    return 2;
  std::ofstream out(host ? L"C:\\test-output\\host-typing.txt"
                         : L"C:\\test-output\\typing.txt");
  if (!out || FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
    return 2;
  ComPtr<ITfThreadMgr> manager;
  ComPtr<ITfThreadMgrEx> managerEx;
  ComPtr<ITfInputProcessorProfileMgr> profiles;
  TfClientId id;
  if (FAILED(CoCreateInstance(CLSID_TF_ThreadMgr, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&manager))) ||
      FAILED(manager.As(&managerEx)) ||
      FAILED(managerEx->ActivateEx(&id,
                                   host ? TF_TMAE_UIELEMENTENABLEDONLY : 0)) ||
      FAILED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr,
                              CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&profiles))))
    return 3;
  ComPtr<ITfKeystrokeMgr> keys;
  ComPtr<ITfUIElementMgr> elements;
  ComPtr<ITfSource> source;
  auto sink = Microsoft::WRL::Make<HostCandidateSink>();
  DWORD sinkCookie = TF_INVALID_COOKIE;
  if (FAILED(manager.As(&keys)) || FAILED(manager.As(&elements)) ||
      (host && (FAILED(manager.As(&source)) ||
                FAILED(source->AdviseSink(IID_ITfUIElementSink, sink.Get(),
                                          &sinkCookie)))) ||
      !LoadLibraryW(L"msftedit.dll"))
    return 3;

  HWND window = CreateWindowExW(0, L"STATIC", L"万象 · 输入验收",
                                WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 680,
                                320, nullptr, nullptr, nullptr, nullptr);
  HWND edit = CreateWindowExW(WS_EX_CLIENTEDGE, MSFTEDIT_CLASS, L"",
                              WS_CHILD | WS_VISIBLE | ES_MULTILINE, 20, 20, 580,
                              180, window, nullptr, nullptr, nullptr);
  if (!window || !edit)
    return 4;
  SendMessageW(edit, EM_SETEDITSTYLE, SES_USECTF, SES_USECTF);
  SetForegroundWindow(window);
  SetFocus(edit);
  const auto pump = [&](DWORD milliseconds) {
    const auto until = GetTickCount64() + milliseconds;
    MSG msg{};
    do {
      while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        BOOL eaten = FALSE;
        if (msg.message == WM_KEYDOWN &&
            SUCCEEDED(keys->TestKeyDown(msg.wParam, msg.lParam, &eaten)) &&
            eaten && SUCCEEDED(keys->KeyDown(msg.wParam, msg.lParam, &eaten)) &&
            eaten)
          continue;
        if (msg.message == WM_KEYUP &&
            SUCCEEDED(keys->TestKeyUp(msg.wParam, msg.lParam, &eaten)) &&
            eaten && SUCCEEDED(keys->KeyUp(msg.wParam, msg.lParam, &eaten)) &&
            eaten)
          continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
      const auto now = GetTickCount64();
      if (now >= until)
        break;
      MsgWaitForMultipleObjectsEx(0, nullptr, static_cast<DWORD>(until - now),
                                  QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    } while (true);
  };
  pump(300);
  // A WSB command starts outside Explorer's foreground input queue. Click
  // the test's own visible editor, just as a user would before typing.
  if (GetForegroundWindow() != window) {
    POINT point{12, 12};
    ClientToScreen(edit, &point);
    if (WindowFromPoint(point) != edit || !SetCursorPos(point.x, point.y))
      return 4;
    INPUT click[2]{};
    click[0].type = click[1].type = INPUT_MOUSE;
    click[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    click[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    if (SendInput(2, click, sizeof(INPUT)) != 2)
      return 4;
    pump(250);
  }
  CLSID service{};
  GUID profile{};
  CLSIDFromString(L"{A3F4CDED-B1E9-41EE-9CA6-7B4D0DE6CB0A}", &service);
  CLSIDFromString(L"{3D02CAB6-2B8E-4781-BA20-1C9267529467}", &profile);
  HRESULT hr = profiles->ActivateProfile(
      TF_PROFILETYPE_INPUTPROCESSOR, 0x0804, service, profile, nullptr,
      TF_IPPMF_FORPROCESS | TF_IPPMF_ENABLEPROFILE);
  out << "ActivateProfile: 0x" << std::hex << hr << std::endl;
  if (FAILED(hr))
    return 5;
  pump(500);
  TF_INPUTPROCESSORPROFILE active{};
  hr = profiles->GetActiveProfile(GUID_TFCAT_TIP_KEYBOARD, &active);
  if (FAILED(hr) || active.clsid != service || active.guidProfile != profile)
    return 5;

  const auto sendKeys = [&](std::wstring_view sequence) {
    for (auto key : sequence) {
      if (GetForegroundWindow() != window || GetFocus() != edit) {
        wchar_t cls[256]{};
        GetClassNameW(GetForegroundWindow(), cls, ARRAYSIZE(cls));
        out << "Editor focus: " << (GetFocus() == edit) << "; foreground: ";
        for (const auto* at = cls; *at; ++at)
          out << char(*at);
        out << std::endl;
        return false;
      }
      INPUT events[2]{};
      for (auto& event : events) {
        event.type = INPUT_KEYBOARD;
        event.ki.wVk = key;
      }
      events[1].ki.dwFlags = KEYEVENTF_KEYUP;
      if (SendInput(2, events, sizeof(INPUT)) != 2) {
        out << "SendInput failed: " << GetLastError() << std::endl;
        return false;
      }
      pump(120);
    }
    return true;
  };
  const auto expect = [&](const std::wstring& expected) {
    const auto deadline = GetTickCount64() + 3000;
    wchar_t value[1024]{};
    do {
      GetWindowTextW(edit, value, ARRAYSIZE(value));
      if (value == expected)
        return true;
      pump(80);
    } while (GetTickCount64() < deadline);
    out << "Actual UTF-16:";
    for (const auto* at = value; *at; ++at)
      out << ' ' << std::hex << static_cast<int>(*at);
    out << std::endl;
    return false;
  };
  if (!sendKeys(L"NIHC ") || !expect(L"你好"))
    return 6;
  out << "nihc + Space -> 你好" << std::endl;
  SetWindowTextW(edit, L"");
  const auto candidates = [&] {
    ComPtr<ITfCandidateListUIElementBehavior> page;
    if (host) {
      ComPtr<ITfUIElement> element;
      if (SUCCEEDED(elements->GetUIElement(sink->elementId, &element)) &&
          element)
        element.As(&page);
    } else {
      ComPtr<IEnumTfUIElements> items;
      if (SUCCEEDED(elements->EnumUIElements(&items))) {
        ComPtr<ITfUIElement> element;
        ULONG fetched = 0;
        while (items->Next(1, &element, &fetched) == S_OK) {
          if (SUCCEEDED(element.As(&page)))
            break;
          element.Reset();
        }
      }
    }
    return page;
  };
  const auto candidate = [](ITfCandidateListUIElement* page, UINT index) {
    BSTR text = nullptr;
    if (!page || FAILED(page->GetString(index, &text)) || !text)
      return std::wstring{};
    std::wstring result(text, SysStringLen(text));
    SysFreeString(text);
    return result;
  };
  if (!sendKeys(L"UI"))
    return 7;
  const auto first = candidate(candidates().Get(), 0);
  if (!sendKeys(std::wstring(1, wchar_t(VK_OEM_PLUS))))
    return 7;
  auto page = candidates();
  const auto second = candidate(page.Get(), 1);
  if (first.empty() || first == candidate(page.Get(), 0) || second.empty()) {
    out << "No distinct second page in the active TSF element." << std::endl;
    return 7;
  }
  // Personal learning can promote yesterday's second-page choice. Read the
  // real page before selecting; the text committed must exactly match it.
  if (host) {
    BOOL shown = TRUE;
    if (page->IsShown(&shown) != S_OK || shown)
      return 8;
    hr = page->SetSelection(1);
    out << "Host SetSelection: 0x" << std::hex << hr << std::endl;
    if (hr != S_OK)
      return 8;
    hr = page->Finalize();
    out << "Host Finalize: 0x" << std::hex << hr << std::endl;
    if (hr != S_OK)
      return 8;
  } else if (!sendKeys(L"2")) {
    return 7;
  }
  if (!expect(second))
    return 9;
  out << "Second-page item 2 committed by " << (host ? "host" : "keyboard")
      << " (UTF-16):";
  for (const wchar_t c : second)
    out << ' ' << std::hex << static_cast<int>(c);
  out << std::endl;
  if (source)
    source->UnadviseSink(sinkCookie);
  DestroyWindow(window);
  manager->Deactivate();
  return 0;
}
