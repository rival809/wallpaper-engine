#pragma once
#include "renderer/IRenderer.h"
#include <d2d1.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

// Merender gambar statis (jpg/png/bmp) atau GIF animasi, memakai WIC untuk
// decode dan Direct2D untuk gambar ke layar. Dipilih dibanding software
// blit manual karena Direct2D pakai GPU dan hemat CPU di hardware minim.
//
// Untuk GIF: semua frame di-decode & di-composite sekali di awal (bukan
// re-decode tiap loop), lalu disimpan sebagai daftar bitmap siap-tampil.
// Trade-off: sedikit lebih banyak memory dipakai untuk cache frame, tapi
// CPU tetap idle selama playback -- cocok untuk PC kentang yang lebih
// sering kekurangan CPU/GPU headroom daripada RAM.
class ImageRenderer : public IRenderer {
public:
    explicit ImageRenderer(std::wstring path, bool isAnimatedGif);
    ~ImageRenderer() override;

    bool Initialize(HWND hwnd) override;
    bool Tick(double deltaSeconds) override;
    int GetTargetFps() const override;
    void Resize(int width, int height) override;

private:
    struct GifFrame {
        ComPtr<ID2D1Bitmap> bitmap;
        double delaySeconds = 0.1;
    };

    bool LoadStaticImage();
    bool LoadAnimatedGif();
    void DrawCurrentFrame();

    std::wstring m_path;
    bool m_isAnimatedGif;

    HWND m_hwnd = nullptr;
    ComPtr<ID2D1Factory> m_d2dFactory;
    ComPtr<ID2D1HwndRenderTarget> m_renderTarget;
    ComPtr<IWICImagingFactory> m_wicFactory;

    // Jalur gambar statis
    ComPtr<ID2D1Bitmap> m_staticBitmap;

    // Jalur GIF animasi
    std::vector<GifFrame> m_gifFrames;
    size_t m_currentFrame = 0;
    double m_frameAccumulator = 0.0;

    int m_width = 0;
    int m_height = 0;
};
