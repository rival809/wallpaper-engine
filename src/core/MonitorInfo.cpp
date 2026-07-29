#include "core/MonitorInfo.h"

namespace {

BOOL CALLBACK EnumMonitorsProc(HMONITOR hMonitor, HDC, LPRECT, LPARAM lParam) {
    auto* result = reinterpret_cast<std::vector<MonitorInfo>*>(lParam);

    // MONITORINFOEXW (bukan MONITORINFO biasa) supaya dapat szDevice --
    // itu identifier stabil ("\\.\DISPLAY1" dst.) yang dipakai buat mencocokkan
    // section per-monitor di config.ini, karena index monitor bisa berubah-ubah
    // urutannya antar boot sedangkan szDevice relatif stabil.
    MONITORINFOEXW info{};
    info.cbSize = sizeof(MONITORINFOEXW);
    if (!GetMonitorInfoW(hMonitor, &info)) {
        return TRUE; // lanjut ke monitor berikutnya, jangan gagal total
    }

    MonitorInfo mi;
    mi.deviceName = info.szDevice;
    mi.rcMonitor = info.rcMonitor;
    mi.isPrimary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
    result->push_back(mi);
    return TRUE;
}

} // namespace

std::vector<MonitorInfo> EnumerateMonitors() {
    std::vector<MonitorInfo> monitors;
    EnumDisplayMonitors(nullptr, nullptr, EnumMonitorsProc, reinterpret_cast<LPARAM>(&monitors));
    return monitors;
}
