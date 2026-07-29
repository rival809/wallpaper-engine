#pragma once
#include <windows.h>

// DesktopHost membuat window fullscreen dan menempatkannya di belakang
// ikon-ikon desktop, memakai trik WorkerW yang sama dipakai Wallpaper Engine
// dan tools sejenis:
//   1. Kirim pesan 0x052C ke window "Progman" supaya Explorer membuat
//      window "WorkerW" tersembunyi sebagai host wallpaper.
//   2. Cari WorkerW yang jadi "saudara" dari window pemegang ikon desktop
//      (SHELLDLL_DefView).
//   3. SetParent() window render kita ke WorkerW tersebut.
//
// Hasilnya: window kita tampil di belakang ikon desktop, di depan wallpaper
// statis bawaan Windows, dan otomatis ikut ter-minimize saat user klik
// "Show Desktop".
class DesktopHost {
public:
    DesktopHost() = default;
    ~DesktopHost();

    // Membuat window render dan menempatkannya di belakang desktop icons.
    // x/y adalah origin di koordinat virtual desktop (bisa negatif untuk
    // monitor yang diposisikan di kiri/atas monitor primary) -- dibutuhkan
    // supaya window render tiap monitor menempati posisi fisik monitor
    // tersebut, bukan cuma (0,0) seperti asumsi lama single-monitor.
    // Mengembalikan false kalau gagal menemukan WorkerW yang sesuai.
    bool Create(HINSTANCE hInstance, int x, int y, int width, int height);

    HWND GetWindowHandle() const { return m_hwnd; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    HWND FindTargetWorkerW();

    HWND m_hwnd = nullptr;
    HWND m_workerW = nullptr;
};
