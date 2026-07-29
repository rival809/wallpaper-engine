#pragma once
#include "renderer/IRenderer.h"
#include <d2d1.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <string>

using Microsoft::WRL::ComPtr;

// Merender video (mp4/webm/dll) memakai Media Foundation Source Reader untuk
// decode (hardware-accelerated lewat internal video processor bawaan Windows)
// dan Direct2D untuk gambar ke layar -- tanpa runtime tambahan (ffmpeg dsb.),
// selaras dengan prinsip "ringan" project ini karena Media Foundation sudah
// built-in di semua Windows modern.
//
// Pendekatan: source reader dikonfigurasi supaya output-nya RGB32 (bukan
// NV12 native), jadi konversi warna YUV->RGB didelegasikan ke internal video
// processor Media Foundation, bukan ditulis manual di sini. Trade-off: sedikit
// overhead konversi dibanding pakai NV12+shader langsung, tapi jauh lebih
// sederhana dan tetap hardware-accelerated -- cocok untuk lingkup project ini.
class VideoRenderer : public IRenderer {
public:
    explicit VideoRenderer(std::wstring path);
    ~VideoRenderer() override;

    bool Initialize(HWND hwnd) override;
    bool Tick(double deltaSeconds) override;
    int GetTargetFps() const override;
    void Resize(int width, int height) override;

private:
    bool OpenVideo();
    bool ReadAndDrawNextFrame();
    void SeekToStart();

    std::wstring m_path;

    HWND m_hwnd = nullptr;
    ComPtr<ID2D1Factory> m_d2dFactory;
    ComPtr<ID2D1HwndRenderTarget> m_renderTarget;
    ComPtr<ID2D1Bitmap> m_frameBitmap;

    ComPtr<IMFSourceReader> m_sourceReader;

    UINT32 m_videoWidth = 0;
    UINT32 m_videoHeight = 0;

    // Frame rate native video, dibaca dari MF_MT_FRAME_RATE. Dipakai sebagai
    // GetTargetFps() supaya Tick() tidak over/under-sample dibanding sumber
    // aslinya. Fallback ke 30 kalau atribut tidak tersedia (jarang terjadi,
    // tapi beberapa container/codec tidak selalu mengekspos ini).
    int m_nativeFps = 30;

    // Apakah MFStartup berhasil -- dipakai supaya destruktor tidak memanggil
    // MFShutdown kalau Initialize gagal sebelum sempat MFStartup.
    bool m_mfStarted = false;

    int m_width = 0;
    int m_height = 0;
};
