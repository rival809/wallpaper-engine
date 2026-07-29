#include "core/FullscreenDetector.h"

namespace {

// Kelas-kelas window milik shell/explorer yang harus diabaikan supaya
// desktop kosong (atau taskbar) tidak salah kedetek sebagai "fullscreen app".
bool IsShellWindowClass(HWND hwnd) {
    wchar_t className[256]{};
    if (GetClassNameW(hwnd, className, ARRAYSIZE(className)) == 0) {
        return false;
    }

    static const wchar_t* kShellClasses[] = {
        L"Progman",
        L"WorkerW",
        L"Shell_TrayWnd",
        L"Shell_SecondaryTrayWnd",
        L"SHELLDLL_DefView",
        L"WallpaperEngineRenderHost", // jaga-jaga kalau ada window lain dari kita
    };

    for (const wchar_t* shellClass : kShellClasses) {
        if (lstrcmpW(className, shellClass) == 0) {
            return true;
        }
    }
    return false;
}

} // namespace

bool FullscreenDetector::IsForegroundFullscreen(HWND hostHwnd) {
    HWND foreground = GetForegroundWindow();
    if (foreground == nullptr) {
        return false;
    }

    // Window kita sendiri tidak boleh dianggap "aplikasi fullscreen lain".
    if (foreground == hostHwnd) {
        return false;
    }

    // Desktop/taskbar/explorer bukan target auto-pause.
    if (IsShellWindowClass(foreground)) {
        return false;
    }

    // Window minimize/hidden jelas bukan fullscreen aktif.
    if (!IsWindowVisible(foreground) || IsIconic(foreground)) {
        return false;
    }

    RECT windowRect{};
    if (!GetWindowRect(foreground, &windowRect)) {
        return false;
    }

    HMONITOR monitor = MonitorFromWindow(foreground, MONITOR_DEFAULTTONEAREST);
    if (monitor == nullptr) {
        return false;
    }

    MONITORINFO monitorInfo{};
    monitorInfo.cbSize = sizeof(MONITORINFO);
    if (!GetMonitorInfoW(monitor, &monitorInfo)) {
        return false;
    }

    // Window dianggap "true fullscreen" kalau rect-nya persis menutupi
    // seluruh area monitor tempat dia berada (bukan cuma maximized biasa,
    // yang masih menyisakan taskbar).
    const bool coversMonitor =
        windowRect.left <= monitorInfo.rcMonitor.left &&
        windowRect.top <= monitorInfo.rcMonitor.top &&
        windowRect.right >= monitorInfo.rcMonitor.right &&
        windowRect.bottom >= monitorInfo.rcMonitor.bottom;

    if (!coversMonitor) {
        return false;
    }

    // Cek tambahan: window fullscreen borderless/exclusive biasanya tidak
    // punya caption/border. Maximized window normal (WS_CAPTION) yang
    // kebetulan menutupi seluruh monitor (jarang, tapi bisa terjadi di
    // beberapa laptop tanpa taskbar) tetap kita anggap bukan target
    // auto-pause supaya tidak salah pause saat user cuma maximize app biasa.
    LONG_PTR style = GetWindowLongPtrW(foreground, GWL_STYLE);
    if ((style & WS_CAPTION) != 0) {
        return false;
    }

    return true;
}
