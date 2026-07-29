#pragma once
#include <windows.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <functional>

// Ikon system tray + menu klik-kanan, supaya user bisa ganti wallpaper
// sehari-hari tanpa perlu command line. Sengaja dipisah jadi window
// "pesan-saja" (HWND_MESSAGE) miliknya sendiri, bukan numpang di WndProc
// DesktopHost -- soalnya DesktopHost punya urusan sendiri yang cukup rumit
// (trik WorkerW, reparenting) dan kita tidak mau logic tray/menu ikut
// nyangkut di sana kalau nanti WorkerW window-nya di-destroy/rebuild.
//
// Multi-monitor: satu tray icon tetap cukup untuk semua monitor (tidak perlu
// satu tray per monitor -- itu cuma bikin taskbar penuh tanpa manfaat nyata).
// "Ganti Wallpaper..." lama dipertahankan apa adanya (melebar ke semua
// monitor, perilaku default/lama), dan ditambah submenu baru "Ganti Wallpaper
// per Layar" untuk pilih monitor spesifik -- opsional, aditif, tidak
// mengganggu user yang cuma pakai satu monitor.
class TrayIcon {
public:
    TrayIcon() = default;
    ~TrayIcon();

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    // Membuat window pesan-saja + mendaftarkan ikon ke tray. tooltip
    // ditampilkan saat mouse hover di atas ikon.
    bool Create(HINSTANCE hInstance, const wchar_t* tooltip);

    // Daftar label monitor yang ditampilkan di submenu "Ganti Wallpaper per
    // Layar" (mis. "Layar 1", "Layar 2"). Dipanggil sekali oleh main.cpp
    // setelah EnumerateMonitors(), sebelum context menu pertama kali
    // ditampilkan. Index di sini adalah index yang dipakai balik lewat
    // onFileChosenForMonitor.
    void SetMonitorLabels(std::vector<std::wstring> labels);

    // Dipanggil (secara sinkron, dari dalam WndProc) begitu user selesai
    // memilih file lewat dialog "Ganti Wallpaper..." (mode "semua monitor").
    // GetOpenFileNameW itu modal/blocking, jadi tidak perlu threading/queue
    // tambahan -- caller (main.cpp) bisa langsung swap renderer di sini.
    std::function<void(const std::wstring& path)> onFileChosen;

    // Sama seperti onFileChosen, tapi untuk mode "per layar" -- monitorIndex
    // sesuai urutan labels yang diberikan lewat SetMonitorLabels.
    std::function<void(size_t monitorIndex, const std::wstring& path)> onFileChosenForMonitor;

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    void ShowContextMenu(HWND hwnd);
    void OpenFilePicker(HWND hwnd);

    HWND m_hwnd = nullptr;
    NOTIFYICONDATAW m_nid{};
    bool m_iconAdded = false;

    std::vector<std::wstring> m_monitorLabels;

    // State sederhana: monitor mana yang lagi jadi target file picker saat
    // ini. -1 berarti mode "semua monitor" (perilaku lama). Dipakai supaya
    // OpenFilePicker() satu fungsi saja bisa melayani kedua mode tanpa
    // duplikasi logic dialog.
    int m_pickerTargetMonitor = -1;
};
