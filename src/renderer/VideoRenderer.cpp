#include "renderer/VideoRenderer.h"
#include <mfapi.h>
#include <mferror.h>
#include <propidl.h>

VideoRenderer::VideoRenderer(std::wstring path) : m_path(std::move(path)) {}

VideoRenderer::~VideoRenderer() {
    // Lepas semua objek Media Foundation dulu (reader dsb.) sebelum
    // MFShutdown, supaya urutan release-nya aman. MFStartup/MFShutdown per
    // Microsoft docs aman dipanggil berpasangan per-instance seperti ini --
    // MF internal sudah reference-counted, jadi tidak perlu bookkeeping
    // static tambahan di level aplikasi.
    m_sourceReader.Reset();
    m_frameBitmap.Reset();
    m_renderTarget.Reset();
    m_d2dFactory.Reset();
    if (m_mfStarted) {
        MFShutdown();
    }
}

bool VideoRenderer::Initialize(HWND hwnd) {
    m_hwnd = hwnd;

    RECT rc{};
    GetClientRect(hwnd, &rc);
    m_width = rc.right - rc.left;
    m_height = rc.bottom - rc.top;

    HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m_d2dFactory.GetAddressOf());
    if (FAILED(hr)) return false;

    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties();
    D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps = D2D1::HwndRenderTargetProperties(
        hwnd, D2D1::SizeU(static_cast<UINT32>(m_width), static_cast<UINT32>(m_height)));

    hr = m_d2dFactory->CreateHwndRenderTarget(rtProps, hwndProps, m_renderTarget.GetAddressOf());
    if (FAILED(hr)) return false;

    hr = MFStartup(MF_VERSION);
    if (FAILED(hr)) return false;
    m_mfStarted = true;

    if (!OpenVideo()) return false;

    // Render frame pertama langsung di Initialize supaya tidak ada window
    // hitam kosong sebelum main loop sempat memanggil Tick() pertama kali.
    ReadAndDrawNextFrame();
    return true;
}

bool VideoRenderer::OpenVideo() {
    ComPtr<IMFAttributes> attributes;
    HRESULT hr = MFCreateAttributes(attributes.GetAddressOf(), 1);
    if (FAILED(hr)) return false;

    // Aktifkan video processing internal Media Foundation supaya konversi
    // format sumber (NV12/YUV/dll., tergantung codec) ke RGB32 didelegasikan
    // ke MF sendiri -- ini yang membuat SetCurrentMediaType(RGB32) di bawah
    // bisa berhasil untuk hampir semua video, tanpa kita menulis konversi
    // warna manual.
    attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);

    hr = MFCreateSourceReaderFromURL(m_path.c_str(), attributes.Get(), m_sourceReader.GetAddressOf());
    if (FAILED(hr)) return false;

    // Kita hanya butuh stream video pertama -- audio (kalau ada) sengaja
    // tidak diaktifkan karena wallpaper video di sini tidak punya output
    // suara (dan mematikannya juga menghemat sedikit CPU decode).
    m_sourceReader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
    m_sourceReader->SetStreamSelection(MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);

    ComPtr<IMFMediaType> outputType;
    hr = MFCreateMediaType(outputType.GetAddressOf());
    if (FAILED(hr)) return false;
    outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    outputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);

    hr = m_sourceReader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, outputType.Get());
    if (FAILED(hr)) return false;

    ComPtr<IMFMediaType> currentType;
    hr = m_sourceReader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, currentType.GetAddressOf());
    if (FAILED(hr)) return false;

    MFGetAttributeSize(currentType.Get(), MF_MT_FRAME_SIZE, &m_videoWidth, &m_videoHeight);
    if (m_videoWidth == 0 || m_videoHeight == 0) return false;

    UINT32 fpsNum = 0, fpsDenom = 0;
    if (SUCCEEDED(MFGetAttributeRatio(currentType.Get(), MF_MT_FRAME_RATE, &fpsNum, &fpsDenom)) && fpsDenom != 0) {
        int fps = static_cast<int>((fpsNum + fpsDenom / 2) / fpsDenom); // dibulatkan
        if (fps > 0) m_nativeFps = fps;
    }
    // Kalau atribut frame rate tidak tersedia (jarang, tapi ada container
    // yang tidak mengekspos ini), m_nativeFps tetap di default 30 dari
    // deklarasi member.

    // Bitmap frame dibuat sekali di sini dengan ukuran native video, lalu
    // di-update tiap Tick() lewat CopyFromMemory -- jauh lebih hemat
    // dibanding create/destroy ID2D1Bitmap baru tiap frame (30-60x/detik).
    D2D1_BITMAP_PROPERTIES bitmapProps = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    hr = m_renderTarget->CreateBitmap(
        D2D1::SizeU(m_videoWidth, m_videoHeight), nullptr, 0, bitmapProps, m_frameBitmap.GetAddressOf());
    return SUCCEEDED(hr);
}

bool VideoRenderer::ReadAndDrawNextFrame() {
    if (!m_sourceReader) return false;

    DWORD streamIndex = 0;
    DWORD flags = 0;
    LONGLONG timestamp = 0;
    ComPtr<IMFSample> sample;

    // ReadSample sinkron: aman di sini karena main loop sudah menggerbang
    // cadence pemanggilan Tick() lewat GetTargetFps(), jadi tidak ada risiko
    // blocking berlebihan untuk file video lokal biasa (bukan network stream).
    HRESULT hr = m_sourceReader->ReadSample(
        MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &streamIndex, &flags, &timestamp, sample.GetAddressOf());
    if (FAILED(hr)) return false;

    if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
        // Video habis -- loop balik ke awal. Frame pertama hasil loop baru
        // benar-benar digambar di panggilan Tick() berikutnya (skip satu
        // tick saja, tidak terlihat pada playback normal).
        SeekToStart();
        return false;
    }

    if (!sample) {
        // Kadang ReadSample sukses tapi tidak menghasilkan sample (mis. gap
        // di stream) -- bukan error, coba lagi di tick berikutnya.
        return false;
    }

    ComPtr<IMFMediaBuffer> buffer;
    hr = sample->ConvertToContiguousBuffer(buffer.GetAddressOf());
    if (FAILED(hr)) return false;

    BYTE* data = nullptr;
    DWORD maxLen = 0, curLen = 0;
    hr = buffer->Lock(&data, &maxLen, &curLen);
    if (FAILED(hr)) return false;

    // Stride default RGB32 tight-packed sebagai fallback; dicoba dulu baca
    // MF_MT_DEFAULT_STRIDE dari media type aktif karena beberapa decoder
    // mengeluarkan buffer dengan padding row (stride != width*4).
    LONG stride = static_cast<LONG>(m_videoWidth) * 4;
    ComPtr<IMFMediaType> currentType;
    if (SUCCEEDED(m_sourceReader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, currentType.GetAddressOf()))) {
        UINT32 strideU = 0;
        if (SUCCEEDED(currentType->GetUINT32(MF_MT_DEFAULT_STRIDE, &strideU))) {
            // Nilai UINT32 ini secara semantik adalah LONG (bisa negatif
            // untuk bitmap bottom-up) -- reinterpret bit-nya, bukan cast nilai.
            stride = static_cast<LONG>(strideU);
        }
    }

    const BYTE* srcData = data;
    UINT32 pitch = static_cast<UINT32>(stride);
    if (stride < 0) {
        // Bitmap bottom-up: baris pertama di memori adalah baris paling
        // bawah gambar. Geser pointer sumber ke baris teratas lalu pakai
        // stride positif, supaya CopyFromMemory tetap membaca top-down.
        srcData = data + (static_cast<LONGLONG>(m_videoHeight) - 1) * stride;
        pitch = static_cast<UINT32>(-stride);
    }

    if (m_frameBitmap) {
        D2D1_RECT_U destRect = D2D1::RectU(0, 0, m_videoWidth, m_videoHeight);
        m_frameBitmap->CopyFromMemory(&destRect, srcData, pitch);
    }

    buffer->Unlock();

    if (!m_renderTarget || !m_frameBitmap) return false;

    m_renderTarget->BeginDraw();
    m_renderTarget->Clear(D2D1::ColorF(D2D1::ColorF::Black));
    D2D1_SIZE_F targetSize = m_renderTarget->GetSize();
    m_renderTarget->DrawBitmap(m_frameBitmap.Get(), D2D1::RectF(0, 0, targetSize.width, targetSize.height));
    m_renderTarget->EndDraw();

    return true;
}

void VideoRenderer::SeekToStart() {
    PROPVARIANT var;
    PropVariantInit(&var);
    var.vt = VT_I8;
    var.hVal.QuadPart = 0;
    m_sourceReader->SetCurrentPosition(GUID_NULL, var);
    PropVariantClear(&var);
}

bool VideoRenderer::Tick(double /*deltaSeconds*/) {
    return ReadAndDrawNextFrame();
}

int VideoRenderer::GetTargetFps() const {
    return m_nativeFps;
}

void VideoRenderer::Resize(int width, int height) {
    m_width = width;
    m_height = height;
    if (!m_renderTarget) return;

    m_renderTarget->Resize(D2D1::SizeU(static_cast<UINT32>(width), static_cast<UINT32>(height)));

    // Redraw pakai frame video yang sudah ter-decode terakhir (tidak baca
    // sample baru dari source reader) supaya resize window tidak ikut
    // memajukan posisi playback.
    if (m_frameBitmap) {
        m_renderTarget->BeginDraw();
        m_renderTarget->Clear(D2D1::ColorF(D2D1::ColorF::Black));
        D2D1_SIZE_F targetSize = m_renderTarget->GetSize();
        m_renderTarget->DrawBitmap(m_frameBitmap.Get(), D2D1::RectF(0, 0, targetSize.width, targetSize.height));
        m_renderTarget->EndDraw();
    }
}
