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

bool fullscreenOn(HMONITOR mon, std::wstring* who) {
    Scan s{mon, {sizeof(MONITORINFO)}, GetCurrentProcessId(), nullptr};
    if (!GetMonitorInfoW(mon, &s.mi)) return false;
    EnumWindows(visit, (LPARAM)&s);
    if (s.hit && who) { wchar_t b[128] = L""; GetClassNameW(s.hit, b, 128); *who = b; }
    return s.hit != nullptr;
}
