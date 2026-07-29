#pragma once
#include <windows.h>

// FullscreenDetector mengecek apakah window foreground saat ini adalah
// aplikasi "true fullscreen" (game, video player, dsb.) yang menutupi
// seluruh area monitor tanpa border/titlebar.
//
// Kenapa ini penting untuk PC kentang: kalau user lagi main game atau nonton
// video fullscreen, wallpaper yang tetap render di belakang cuma buang-buang
// CPU/GPU yang seharusnya dipakai penuh oleh aplikasi tersebut. Jadi begitu
// fullscreen app terdeteksi aktif, main loop di main.cpp berhenti total
// memanggil Tick() sampai app itu ditutup/di-minimize.
class FullscreenDetector {
public:
    // hostHwnd = handle window render kita sendiri, supaya tidak salah
    // mendeteksi window kita sendiri sebagai "aplikasi fullscreen lain".
    static bool IsForegroundFullscreen(HWND hostHwnd);
};
