#pragma once
#include <windows.h>
#include <string>
#include <vector>

// Deskripsi satu monitor fisik yang terdeteksi lewat EnumDisplayMonitors.
// rcMonitor dipakai apa adanya dari GetMonitorInfoW -- ini koordinat
// "virtual desktop", jadi bisa negatif kalau monitor itu diposisikan di
// kiri/atas monitor primary (mis. layar kedua ditaruh di sebelah kiri).
struct MonitorInfo {
    std::wstring deviceName; // contoh: "\\.\DISPLAY1", dipakai buat cocokkan
                              // per-monitor override di config.ini
    RECT rcMonitor{};        // posisi + ukuran di koordinat virtual desktop
    bool isPrimary = false;
};

// Enumerasi semua monitor aktif. Dipakai sekali saat startup -- app ini
// belum handle hot-plug monitor (colot/cabut monitor saat app jalan), yang
// selaras dengan prinsip "keep it simple" untuk target PC kentang. Kalau
// user colot/cabut monitor, restart app sudah cukup.
std::vector<MonitorInfo> EnumerateMonitors();
