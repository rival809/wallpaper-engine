#pragma once
#include <windows.h>

// Interface umum untuk semua tipe renderer wallpaper (gambar, gif, video,
// shader, web). Menjaga main loop tetap sama terlepas dari tipe wallpaper
// yang aktif, dan memastikan cuma satu renderer yang hidup di satu waktu
// (hemat memory/CPU untuk PC kentang).
class IRenderer {
public:
    virtual ~IRenderer() = default;

    // Inisialisasi resource render (device, target, load asset).
    virtual bool Initialize(HWND hwnd) = 0;

    // Dipanggil tiap tick sesuai target frame rate renderer ini.
    // Mengembalikan false kalau renderer tidak butuh redraw (mis. gambar
    // statis setelah frame pertama) supaya main loop bisa idle/hemat CPU.
    virtual bool Tick(double deltaSeconds) = 0;

    // Frame rate yang diinginkan renderer ini. Renderer gambar statis bisa
    // minta 1fps atau bahkan 0 (render sekali saja).
    virtual int GetTargetFps() const = 0;

    virtual void Resize(int width, int height) = 0;
};
