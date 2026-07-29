#include "ui/TrayIcon.h"
#include <shellapi.h>
#include <commdlg.h>

namespace {

// WM_APP+1 dipakai sebagai pesan callback tray icon (konvensi umum Win32).
constexpr UINT kTrayCallbackMessage = WM_APP + 1;

constexpr UINT kMenuIdChangeFile = 1001;
constexpr UINT kMenuIdExit = 1002;
constexpr UINT_PTR kTrayIconId = 1;

// Base ID untuk item submenu "per layar" -- satu ID per monitor, dihitung
// sebagai kMenuIdMonitorBase + index monitor. 2000 dipilih supaya jauh dari
// ID menu lain dan cukup ruang (sampai 900-an monitor, jauh lebih dari cukup).
constexpr UINT kMenuIdMonitorBase = 2000;

const wchar_t* kWindowClassName = L"WallpaperEngineTrayWnd";

} // namespace

TrayIcon::~TrayIcon() {
    if (m_iconAdded) {
        Shell_NotifyIconW(NIM_DELETE, &m_nid);
    }
    if (m_hwnd != nullptr) {
        DestroyWindow(m_hwnd);
    }
}

LRESULT CALLBACK TrayIcon::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    TrayIcon* self = nullptr;

    if (msg == WM_NCCREATE) {
        // Simpan pointer TrayIcon di GWLP_USERDATA supaya WndProc statis
        // ini bisa balik ke method non-statis (pola umum thunking Win32).
        auto* createStruct = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<TrayIcon*>(createStruct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<TrayIcon*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self != nullptr) {
        return self->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT TrayIcon::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case kTrayCallbackMessage:
            // lParam berisi pesan mouse asli (sesuai konvensi Shell_NotifyIcon
            // dengan uVersion default) -- klik kanan atau tombol menu
            // keyboard sama-sama harus memunculkan context menu.
            if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                ShowContextMenu(hwnd);
            }
            return 0;

        case WM_COMMAND: {
            UINT id = LOWORD(wParam);
            if (id == kMenuIdChangeFile) {
                m_pickerTargetMonitor = -1; // mode "semua monitor"
                OpenFilePicker(hwnd);
                return 0;
            }
            if (id == kMenuIdExit) {
                // Post WM_QUIT ke thread ini (thread yang sama dengan
                // main loop, karena TrayIcon tidak pakai thread
                // terpisah) supaya main loop keluar dengan bersih lewat
                // jalur normal, bukan ExitProcess mendadak.
                PostQuitMessage(0);
                return 0;
            }
            if (id >= kMenuIdMonitorBase && id < kMenuIdMonitorBase + m_monitorLabels.size()) {
                m_pickerTargetMonitor = static_cast<int>(id - kMenuIdMonitorBase);
                OpenFilePicker(hwnd);
                return 0;
            }
            return 0;
        }

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

bool TrayIcon::Create(HINSTANCE hInstance, const wchar_t* tooltip) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = &TrayIcon::WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = kWindowClassName;
    RegisterClassExW(&wc);

    // HWND_MESSAGE: window "pesan-saja" -- tidak pernah tampil di layar,
    // tidak muncul di Alt+Tab/taskbar, dan tidak ikut proses enumerasi
    // top-level window (jadi tidak mengganggu FullscreenDetector atau trik
    // WorkerW di DesktopHost). Pas untuk sekadar nampung callback tray icon.
    m_hwnd = CreateWindowExW(
        0, kWindowClassName, L"", 0,
        0, 0, 0, 0,
        HWND_MESSAGE, nullptr, hInstance, this);

    if (m_hwnd == nullptr) {
        return false;
    }

    m_nid.cbSize = sizeof(NOTIFYICONDATAW);
    m_nid.hWnd = m_hwnd;
    m_nid.uID = kTrayIconId;
    m_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    m_nid.uCallbackMessage = kTrayCallbackMessage;
    // Ikon default bawaan Windows -- cukup untuk sekarang, aset .ico custom
    // bisa menyusul belakangan tanpa mengubah logic tray sama sekali.
    m_nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcsncpy_s(m_nid.szTip, tooltip, _TRUNCATE);

    m_iconAdded = Shell_NotifyIconW(NIM_ADD, &m_nid) != FALSE;
    return m_iconAdded;
}

void TrayIcon::SetMonitorLabels(std::vector<std::wstring> labels) {
    m_monitorLabels = std::move(labels);
}

void TrayIcon::ShowContextMenu(HWND hwnd) {
    POINT cursorPos{};
    GetCursorPos(&cursorPos);

    HMENU menu = CreatePopupMenu();
    if (menu == nullptr) {
        return;
    }

    AppendMenuW(menu, MF_STRING, kMenuIdChangeFile, L"Ganti Wallpaper...");

    // Submenu "per layar" cuma ditambahkan kalau memang ada lebih dari satu
    // monitor -- di setup single-monitor (mayoritas kasus) menu tetap persis
    // seperti sebelum fitur multi-monitor ada, tidak ada submenu nganggur
    // yang membingungkan.
    HMENU monitorMenu = nullptr;
    if (m_monitorLabels.size() > 1) {
        monitorMenu = CreatePopupMenu();
        if (monitorMenu != nullptr) {
            for (size_t i = 0; i < m_monitorLabels.size(); ++i) {
                AppendMenuW(monitorMenu, MF_STRING,
                            kMenuIdMonitorBase + static_cast<UINT>(i),
                            m_monitorLabels[i].c_str());
            }
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(monitorMenu),
                        L"Ganti Wallpaper per Layar");
        }
    }

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuIdExit, L"Keluar");

    // SetForegroundWindow + post WM_NULL sesudahnya: workaround klasik biar
    // TrackPopupMenu benar-benar tertutup kalau user klik di luar area menu
    // (tanpa ini, menu bisa "nyangkut" terbuka kalau window tidak pernah
    // jadi foreground yang sesungguhnya, karena ini window pesan-saja).
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, cursorPos.x, cursorPos.y, 0, hwnd, nullptr);
    PostMessageW(hwnd, WM_NULL, 0, 0);

    // DestroyMenu(menu) otomatis ikut men-destroy submenu (monitorMenu) yang
    // dilekatkan lewat MF_POPUP -- tidak perlu destroy manual terpisah.
    DestroyMenu(menu);
}

void TrayIcon::OpenFilePicker(HWND hwnd) {
    wchar_t fileBuffer[MAX_PATH] = L"";

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(OPENFILENAMEW);
    ofn.hwndOwner = hwnd;
    // Filter mencakup gambar/GIF dan ekstensi video umum -- daftar ekstensi
    // video ini harus selaras dengan IsVideoExtension() di main.cpp supaya
    // file yang lolos dipilih di sini juga terdeteksi benar sebagai video.
    ofn.lpstrFilter =
        L"Semua Wallpaper\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.mp4;*.webm;*.wmv;*.avi;*.mov\0"
        L"Gambar & GIF\0*.png;*.jpg;*.jpeg;*.bmp;*.gif\0"
        L"Video\0*.mp4;*.webm;*.wmv;*.avi;*.mov\0"
        L"Semua File\0*.*\0";
    ofn.lpstrFile = fileBuffer;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = L"Pilih Wallpaper (Gambar, GIF, atau Video)";
    // OFN_NOCHANGEDIR: dialog file suka diam-diam mengubah current
    // directory proses -- kita cegah supaya tidak mengacaukan path relatif
    // lain (misal path di config.ini yang sudah ada).
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    // GetOpenFileNameW itu modal/blocking, jadi aman dipanggil langsung di
    // sini tanpa thread terpisah -- sama seperti MessageBoxW, main loop
    // otomatis "tertahan" sampai dialog ini ditutup oleh user.
    if (GetOpenFileNameW(&ofn) == FALSE) {
        return;
    }

    if (m_pickerTargetMonitor >= 0) {
        if (onFileChosenForMonitor) {
            onFileChosenForMonitor(static_cast<size_t>(m_pickerTargetMonitor), fileBuffer);
        }
    } else if (onFileChosen) {
        onFileChosen(fileBuffer);
    }
}
