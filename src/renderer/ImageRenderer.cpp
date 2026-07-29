#include "renderer/ImageRenderer.h"
#include <algorithm>

ImageRenderer::ImageRenderer(std::wstring path, bool isAnimatedGif)
    : m_path(std::move(path)), m_isAnimatedGif(isAnimatedGif) {}

ImageRenderer::~ImageRenderer() = default;

bool ImageRenderer::Initialize(HWND hwnd) {
    m_hwnd = hwnd;

    RECT rc{};
    GetClientRect(hwnd, &rc);
    m_width = rc.right - rc.left;
    m_height = rc.bottom - rc.top;

    HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m_d2dFactory.GetAddressOf());
    if (FAILED(hr)) return false;

    hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                           IID_PPV_ARGS(m_wicFactory.GetAddressOf()));
    if (FAILED(hr)) return false;

    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties();
    D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps = D2D1::HwndRenderTargetProperties(
        hwnd, D2D1::SizeU(static_cast<UINT32>(m_width), static_cast<UINT32>(m_height)));

    hr = m_d2dFactory->CreateHwndRenderTarget(rtProps, hwndProps, m_renderTarget.GetAddressOf());
    if (FAILED(hr)) return false;

    bool loaded = m_isAnimatedGif ? LoadAnimatedGif() : LoadStaticImage();
    if (!loaded) return false;

    DrawCurrentFrame();
    return true;
}

bool ImageRenderer::LoadStaticImage() {
    ComPtr<IWICBitmapDecoder> decoder;
    HRESULT hr = m_wicFactory->CreateDecoderFromFilename(
        m_path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.GetAddressOf());
    if (FAILED(hr)) return false;

    ComPtr<IWICBitmapFrameDecode> frame;
    hr = decoder->GetFrame(0, frame.GetAddressOf());
    if (FAILED(hr)) return false;

    ComPtr<IWICFormatConverter> converter;
    hr = m_wicFactory->CreateFormatConverter(converter.GetAddressOf());
    if (FAILED(hr)) return false;

    hr = converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA,
                                WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) return false;

    hr = m_renderTarget->CreateBitmapFromWicBitmap(converter.Get(), nullptr, m_staticBitmap.GetAddressOf());
    return SUCCEEDED(hr);
}

bool ImageRenderer::LoadAnimatedGif() {
    ComPtr<IWICBitmapDecoder> decoder;
    HRESULT hr = m_wicFactory->CreateDecoderFromFilename(
        m_path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.GetAddressOf());
    if (FAILED(hr)) return false;

    UINT frameCount = 0;
    decoder->GetFrameCount(&frameCount);
    if (frameCount == 0) return false;

    // NOTE (roadmap): implementasi ini men-decode tiap frame GIF sebagai
    // gambar penuh tanpa menangani semua metode disposal GIF89a (restore-to-
    // background / restore-to-previous). Cukup untuk mayoritas GIF wallpaper
    // sederhana; GIF dengan transparansi parsial antar-frame yang kompleks
    // bisa terlihat sedikit berbeda dibanding GIF asli. Perbaikan penuh via
    // frame compositing masuk roadmap.
    m_gifFrames.reserve(frameCount);

    for (UINT i = 0; i < frameCount; ++i) {
        ComPtr<IWICBitmapFrameDecode> frame;
        hr = decoder->GetFrame(i, frame.GetAddressOf());
        if (FAILED(hr)) continue;

        ComPtr<IWICFormatConverter> converter;
        hr = m_wicFactory->CreateFormatConverter(converter.GetAddressOf());
        if (FAILED(hr)) continue;

        hr = converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA,
                                    WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
        if (FAILED(hr)) continue;

        GifFrame gf;
        hr = m_renderTarget->CreateBitmapFromWicBitmap(converter.Get(), nullptr, gf.bitmap.GetAddressOf());
        if (FAILED(hr)) continue;

        // Baca delay frame dari metadata (dalam satuan 1/100 detik).
        ComPtr<IWICMetadataQueryReader> metadata;
        double delaySeconds = 0.1;
        if (SUCCEEDED(frame->GetMetadataQueryReader(metadata.GetAddressOf()))) {
            PROPVARIANT prop;
            PropVariantInit(&prop);
            if (SUCCEEDED(metadata->GetMetadataByName(L"/grctlext/Delay", &prop)) && prop.vt == VT_UI2) {
                delaySeconds = std::max(0.02, prop.uiVal / 100.0);
            }
            PropVariantClear(&prop);
        }
        gf.delaySeconds = delaySeconds;

        m_gifFrames.push_back(std::move(gf));
    }

    return !m_gifFrames.empty();
}

void ImageRenderer::DrawCurrentFrame() {
    if (!m_renderTarget) return;

    m_renderTarget->BeginDraw();
    m_renderTarget->Clear(D2D1::ColorF(D2D1::ColorF::Black));

    D2D1_SIZE_F targetSize = m_renderTarget->GetSize();
    D2D1_RECT_F destRect = D2D1::RectF(0, 0, targetSize.width, targetSize.height);

    if (m_isAnimatedGif && !m_gifFrames.empty()) {
        m_renderTarget->DrawBitmap(m_gifFrames[m_currentFrame].bitmap.Get(), destRect);
    } else if (m_staticBitmap) {
        m_renderTarget->DrawBitmap(m_staticBitmap.Get(), destRect);
    }

    m_renderTarget->EndDraw();
}

bool ImageRenderer::Tick(double deltaSeconds) {
    if (!m_isAnimatedGif || m_gifFrames.size() <= 1) {
        // Gambar statis (atau GIF satu frame): tidak perlu redraw lagi
        // setelah frame pertama. Ini yang bikin idle CPU ~0%.
        return false;
    }

    m_frameAccumulator += deltaSeconds;
    const double currentDelay = m_gifFrames[m_currentFrame].delaySeconds;

    if (m_frameAccumulator >= currentDelay) {
        m_frameAccumulator -= currentDelay;
        m_currentFrame = (m_currentFrame + 1) % m_gifFrames.size();
        DrawCurrentFrame();
        return true;
    }

    return false;
}

int ImageRenderer::GetTargetFps() const {
    // GIF wallpaper jarang butuh lebih dari 15fps untuk terlihat mulus dan
    // hemat CPU/GPU. Gambar statis tidak butuh tick sama sekali.
    return m_isAnimatedGif ? 15 : 0;
}

void ImageRenderer::Resize(int width, int height) {
    m_width = width;
    m_height = height;
    if (m_renderTarget) {
        m_renderTarget->Resize(D2D1::SizeU(static_cast<UINT32>(width), static_cast<UINT32>(height)));
        DrawCurrentFrame();
    }
}
