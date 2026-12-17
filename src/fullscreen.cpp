#include "fullscreen.h"
#include <dwmapi.h>

struct Scan { HMONITOR mon; MONITORINFO mi; DWORD self; HWND hit; };

static BOOL CALLBACK visit(HWND h, LPARAM lp) {
    auto& s = *(Scan*)lp;
    if (!IsWindowVisible(h) || IsIconic(h)) return TRUE;
    // Оверлеи (NVIDIA, Discord и подобные) прозрачны для мыши или не берут фокус - это не игра.
    const LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE), style = GetWindowLongPtrW(h, GWL_STYLE);
    if (ex & (WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE) || style & WS_CHILD) return TRUE;
    RECT r;
    if (!GetWindowRect(h, &r)) return TRUE;
    const RECT& m = s.mi.rcMonitor; const RECT& w = s.mi.rcWork;
    const bool coversWork = r.left <= w.left && r.top <= w.top && r.right >= w.right && r.bottom >= w.bottom;
    if (!coversWork) return TRUE;   // обычное окно поверх игры не мешает проверке
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == s.self) return TRUE;
    int cloaked = 0;
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    if (cloaked) return TRUE;
    wchar_t cls[64] = L"";
    GetClassNameW(h, cls, 64);
    if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW")) return FALSE;  // дошли до рабочего стола
    if (wcsstr(cls, L"XamlExplorerHost") || wcsstr(cls, L"MultitaskingView") || wcsstr(cls, L"ForegroundStaging")) return TRUE;  // Alt+Tab
    const bool coversAll = r.left <= m.left && r.top <= m.top && r.right >= m.right && r.bottom >= m.bottom;
    const bool maximized = IsZoomed(h) && (style & (WS_CAPTION | WS_THICKFRAME));
    if (coversAll && !maximized) s.hit = h;
    return FALSE;                   // первое окно, закрывшее рабочую область, решает всё
}

HWND fullscreenOn(HMONITOR mon) {
    Scan s{mon, {sizeof(MONITORINFO)}, GetCurrentProcessId(), nullptr};
    if (!GetMonitorInfoW(mon, &s.mi)) return nullptr;
    EnumWindows(visit, (LPARAM)&s);
    return s.hit;
}

FullKind fullscreenKind(HWND h, std::wstring& exe) {
    DWORD pid = 0, n = MAX_PATH;
    GetWindowThreadProcessId(h, &pid);
    wchar_t b[MAX_PATH] = L"";
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) { QueryFullProcessImageNameW(p, 0, b, &n); CloseHandle(p); }
    exe = b;
    exe = exe.substr(exe.find_last_of(L'\\') + 1);
    CharLowerW(exe.data());
    for (auto x : {L"chrome.exe", L"msedge.exe", L"firefox.exe", L"browser.exe", L"opera.exe", L"brave.exe", L"vivaldi.exe"}) if (exe == x) return FullKind::Browser;
    for (auto x : {L"vlc.exe", L"mpc-hc64.exe", L"mpc-hc.exe", L"mpc-be64.exe", L"mpv.exe", L"potplayermini64.exe", L"potplayer64.exe", L"potplayermini.exe",
                   L"kmplayer64.exe", L"wmplayer.exe", L"microsoft.media.player.exe", L"video.ui.exe", L"smplayer.exe"}) if (exe == x) return FullKind::VideoPlayer;
    return FullKind::Game;
}
