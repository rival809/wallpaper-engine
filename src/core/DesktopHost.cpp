#include "core/DesktopHost.h"

namespace {

// Iterasi semua top-level window untuk mencari WorkerW yang menjadi
// "saudara" dari SHELLDLL_DefView (window yang menampung ikon desktop).
// Window WorkerW itulah yang perlu kita jadikan parent.
struct FindWorkerWContext {
    HWND result = nullptr;
};

BOOL CALLBACK EnumWindowsProcFindWorkerW(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<FindWorkerWContext*>(lParam);

    HWND shellView = FindWindowExW(hwnd, nullptr, L"SHELLDLL_DefView", nullptr);
    if (shellView != nullptr) {
        // WorkerW target ada setelah window ini di Z-order, sebagai sibling.
        HWND worker = FindWindowExW(nullptr, hwnd, L"WorkerW", nullptr);
        if (worker != nullptr) {
            ctx->result = worker;
            return FALSE; // stop enumeration
        }
    }
    return TRUE;
}

} // namespace

DesktopHost::~DesktopHost() {
    if (m_hwnd != nullptr) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
}

LRESULT CALLBACK DesktopHost::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        case WM_ERASEBKGND:
            // Renderer yang menggambar background, bukan default handler,
            // supaya tidak ada flicker/beban CPU ekstra.
            return 1;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

HWND DesktopHost::FindTargetWorkerW() {
    // Trik klasik: minta Progman membuat WorkerW di belakang ikon desktop.
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (progman == nullptr) {
        return nullptr;
    }

    // 0x052C adalah pesan tidak terdokumentasi resmi yang membuat Explorer
    // men-spawn window WorkerW. Timeout dipasang supaya tidak hang kalau
    // Explorer tidak merespons.
    SendMessageTimeoutW(progman, 0x052C, 0, 0, SMTO_NORMAL, 1000, nullptr);

    FindWorkerWContext ctx;
    EnumWindows(EnumWindowsProcFindWorkerW, reinterpret_cast<LPARAM>(&ctx));
    return ctx.result;
}

bool DesktopHost::Create(HINSTANCE hInstance, int x, int y, int width, int height) {
    const wchar_t* className = L"WallpaperEngineRenderHost";

    // RegisterClassExW dipanggil ulang tiap instance DesktopHost (satu per
    // monitor sekarang) -- aman karena dipanggil dengan class name yang
    // sama persis, dan Windows cukup mengembalikan error "sudah terdaftar"
    // yang kita abaikan (perilaku ini sudah sama seperti sebelumnya, cuma
    // sekarang bisa terjadi lebih dari sekali per proses).
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = &DesktopHost::WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = className;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    m_hwnd = CreateWindowExW(
        0, className, L"Wallpaper Engine",
        WS_POPUP | WS_VISIBLE,
        x, y, width, height,
        nullptr, nullptr, hInstance, nullptr);

    if (m_hwnd == nullptr) {
        return false;
    }

    // Trik WorkerW ini idempotent per dokumentasi tidak resmi yang dipakai
    // banyak wallpaper tool sejenis -- mengirim pesan 0x052C ke Progman lagi
    // untuk instance DesktopHost kedua/ketiga (monitor lain) aman saja,
    // Explorer cukup memastikan WorkerW yang sama tetap ada, tidak membuat
    // WorkerW baru per panggilan. Jadi tiap DesktopHost cukup lakukan
    // pencarian WorkerW-nya sendiri secara independen.
    m_workerW = FindTargetWorkerW();
    if (m_workerW == nullptr) {
        // Fallback: tetap tampil sebagai window normal paling belakang
        // supaya engine tidak gagal total di build Explorer yang tidak
        // mendukung trik WorkerW (jarang terjadi, tapi tetap dijaga).
        SetWindowPos(m_hwnd, HWND_BOTTOM, x, y, width, height, SWP_NOACTIVATE);
        return false;
    }

    SetParent(m_hwnd, m_workerW);
    // SetParent() mengubah koordinat window jadi relatif terhadap parent
    // baru (WorkerW), yang basisnya juga virtual desktop origin -- jadi
    // reposisi ulang di sini supaya monitor dengan origin negatif/non-nol
    // tetap berada di tempat yang benar setelah reparenting.
    SetWindowPos(m_hwnd, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    return true;
}
