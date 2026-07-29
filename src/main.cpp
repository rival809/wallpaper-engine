#include <windows.h>
#include <shellscalingapi.h>
#include <shellapi.h>
#include <memory>
#include <chrono>
#include <string>
#include <vector>
#include <cwctype>

#include "core/DesktopHost.h"
#include "core/FullscreenDetector.h"
#include "core/MonitorInfo.h"
#include "renderer/IRenderer.h"
#include "renderer/ImageRenderer.h"
#include "renderer/VideoRenderer.h"
#include "config/Config.h"
#include "ui/TrayIcon.h"

namespace {

std::vector<std::wstring> SplitCommandLine() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args;
    if (argv != nullptr) {
        for (int i = 1; i < argc; ++i) {
            args.emplace_back(argv[i]);
        }
        LocalFree(argv);
    }
    return args;
}

// Parsing argumen sederhana: --image <path> | --gif <path> | --video <path> | --config <path>
bool BuildConfigFromArgs(const std::vector<std::wstring>& args, Config& outConfig) {
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == L"--image" && i + 1 < args.size()) {
            outConfig.type = Config::WallpaperType::Image;
            outConfig.path = args[i + 1];
            return true;
        }
        if (args[i] == L"--gif" && i + 1 < args.size()) {
            outConfig.type = Config::WallpaperType::Gif;
            outConfig.path = args[i + 1];
            return true;
        }
        if (args[i] == L"--video" && i + 1 < args.size()) {
            outConfig.type = Config::WallpaperType::Video;
            outConfig.path = args[i + 1];
            return true;
        }
        if (args[i] == L"--config" && i + 1 < args.size()) {
            return Config::LoadFromFile(args[i + 1], outConfig);
        }
    }
    return false;
}

// Path config.ini default: sebelah exe. Dipakai untuk auto-load saat
// start tanpa argumen (misal lewat shortcut Startup folder), dan sebagai
// tempat menyimpan pilihan wallpaper terakhir lewat tray icon.
std::wstring GetDefaultConfigPath() {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring path(exePath);
    auto lastSlash = path.find_last_of(L"\\/");
    if (lastSlash == std::wstring::npos) {
        return L"config.ini";
    }
    return path.substr(0, lastSlash + 1) + L"config.ini";
}

bool HasExtensionIgnoreCase(const std::wstring& path, const wchar_t* ext) {
    size_t extLen = wcslen(ext);
    if (path.size() < extLen) return false;
    std::wstring tail = path.substr(path.size() - extLen);
    for (wchar_t& c : tail) c = static_cast<wchar_t>(towlower(c));
    std::wstring extLower(ext);
    for (wchar_t& c : extLower) c = static_cast<wchar_t>(towlower(c));
    return tail == extLower;
}

// Dipakai saat user memilih file lewat tray icon: menentukan apakah file
// yang dipilih itu video, supaya kita tahu harus bikin VideoRenderer bukan
// ImageRenderer. Daftar ekstensi sengaja dibatasi ke yang paling umum --
// cukup untuk mayoritas kasus, tanpa perlu sniff isi file (lebih berat).
bool IsVideoExtension(const std::wstring& path) {
    static const wchar_t* kVideoExtensions[] = {
        L".mp4", L".webm", L".wmv", L".avi", L".mov"
    };
    for (const wchar_t* ext : kVideoExtensions) {
        if (HasExtensionIgnoreCase(path, ext)) return true;
    }
    return false;
}

Config::WallpaperType DetectTypeFromPath(const std::wstring& path) {
    if (IsVideoExtension(path)) return Config::WallpaperType::Video;
    if (HasExtensionIgnoreCase(path, L".gif")) return Config::WallpaperType::Gif;
    return Config::WallpaperType::Image;
}

std::unique_ptr<IRenderer> CreateRendererFromConfig(Config::WallpaperType type, const std::wstring& path) {
    switch (type) {
        case Config::WallpaperType::Image:
            return std::make_unique<ImageRenderer>(path, /*isAnimatedGif=*/false);
        case Config::WallpaperType::Gif:
            return std::make_unique<ImageRenderer>(path, /*isAnimatedGif=*/true);
        case Config::WallpaperType::Video:
            return std::make_unique<VideoRenderer>(path);
        case Config::WallpaperType::Shader:
        case Config::WallpaperType::Web:
            // Roadmap: belum diimplementasikan.
            return nullptr;
    }
    return nullptr;
}

// Cari override wallpaper untuk monitor tertentu (dicocokkan lewat
// deviceName). Kalau tidak ada, fallback ke type/path/fps global -- inilah
// yang membuat "wallpaper melebar ke semua monitor" jadi default/fallback
// perilaku, dan per-monitor override jadi enhancement opsional.
struct MonitorWallpaperSpec {
    Config::WallpaperType type;
    std::wstring path;
    int targetFpsOverride;
};

MonitorWallpaperSpec ResolveSpecForMonitor(const Config& config, const std::wstring& deviceName) {
    for (const auto& ov : config.monitorOverrides) {
        if (ov.deviceName == deviceName) {
            return { ov.type, ov.path, ov.targetFpsOverride };
        }
    }
    return { config.type, config.path, config.targetFpsOverride };
}

// Satu "unit" render: satu monitor fisik = satu DesktopHost (window sendiri)
// + satu renderer sendiri + timing sendiri. Dikumpulkan dalam vector di
// main loop supaya tiap monitor bisa punya wallpaper & target FPS berbeda
// (video di monitor 1, gambar statis di monitor 2, dst.) tanpa saling
// mengganggu. Bukan struct trivially-copyable (DesktopHost & IRenderer unik
// per instance), jadi dipegang lewat unique_ptr di dalam vector.
struct MonitorEntry {
    std::wstring deviceName;
    RECT rect{};
    std::unique_ptr<DesktopHost> host;
    std::unique_ptr<IRenderer> renderer;

    Config::WallpaperType type = Config::WallpaperType::Image;
    std::wstring path;
    int targetFpsOverride = -1;

    int targetFps = 0;
    bool needsTicking = false;
    std::chrono::duration<double> frameInterval{0};
    std::chrono::steady_clock::time_point lastTime;

    void RecomputeTiming() {
        targetFps = targetFpsOverride > 0 ? targetFpsOverride : renderer->GetTargetFps();
        // targetFps == 0 berarti render sekali saja (gambar statis) -- entry
        // ini tidak perlu di-Tick() berulang, hemat CPU untuk monitor yang
        // cuma menampilkan gambar diam sementara monitor lain main video.
        needsTicking = targetFps > 0;
        frameInterval = needsTicking
            ? std::chrono::duration<double>(1.0 / static_cast<double>(targetFps))
            : std::chrono::duration<double>(0);
        lastTime = std::chrono::steady_clock::now();
    }
};

// Membuat (atau mengganti) renderer sebuah MonitorEntry sesuai spec baru.
// Mengembalikan false kalau renderer baru gagal dimuat -- caller sebaiknya
// tidak menyentuh entry yang lama kalau ini gagal.
bool ApplySpecToEntry(MonitorEntry& entry,
                      Config::WallpaperType type, const std::wstring& path, int fpsOverride) {
    auto newRenderer = CreateRendererFromConfig(type, path);
    if (!newRenderer || !newRenderer->Initialize(entry.host->GetWindowHandle())) {
        return false;
    }
    // Renderer lama sengaja di-destroy (lewat reset) sebelum yang baru
    // dipakai -- selaras dengan prinsip "satu wallpaper aktif per monitor =
    // satu renderer aktif" supaya tidak ada dua device Direct2D hidup
    // bersamaan untuk monitor yang sama, boros memory/GPU di PC kentang.
    entry.renderer.reset();
    entry.renderer = std::move(newRenderer);
    entry.type = type;
    entry.path = path;
    entry.targetFpsOverride = fpsOverride;
    entry.RecomputeTiming();
    return true;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int) {
    // Supaya rendering tidak buram di monitor high-DPI, sekaligus
    // menghindari Windows melakukan bitmap scaling yang boros GPU.
    SetProcessDpiAwareness(PROCESS_PER_MONITOR_DPI_AWARE);

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    Config config;
    auto args = SplitCommandLine();
    bool haveConfig = BuildConfigFromArgs(args, config);
    if (!haveConfig) {
        // Tidak ada argumen command line -- coba fallback ke config.ini di
        // sebelah exe, hasil pilihan terakhir lewat tray icon (atau dibuat
        // manual). Ini yang bikin app bisa langsung jalan dari shortcut
        // Startup tanpa perlu argumen apa pun.
        haveConfig = Config::LoadFromFile(GetDefaultConfigPath(), config);
    }
    if (!haveConfig) {
        MessageBoxW(nullptr,
            L"Penggunaan:\n"
            L"  wallpaper-engine.exe --image <path>\n"
            L"  wallpaper-engine.exe --gif <path>\n"
            L"  wallpaper-engine.exe --video <path>\n"
            L"  wallpaper-engine.exe --config <path-ke-config.ini>\n\n"
            L"Setelah dijalankan, klik kanan ikon di system tray untuk\n"
            L"ganti wallpaper tanpa command line.",
            L"Wallpaper Engine", MB_OK | MB_ICONINFORMATION);
        CoUninitialize();
        return 1;
    }

    // Enumerasi monitor sekali di awal -- app ini tidak menangani hot-plug
    // monitor saat berjalan (selaras prinsip "keep it simple" untuk PC
    // kentang; restart app cukup kalau user colot/cabut monitor).
    auto monitors = EnumerateMonitors();
    if (monitors.empty()) {
        // Fallback ekstrem (seharusnya nyaris tidak pernah terjadi): anggap
        // satu monitor primary di (0,0) seukuran SM_CXSCREEN/SM_CYSCREEN,
        // sama seperti perilaku single-monitor sebelum fitur ini ada.
        MonitorInfo fallback;
        fallback.deviceName = L"\\\\.\\DISPLAY1";
        fallback.rcMonitor = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        fallback.isPrimary = true;
        monitors.push_back(fallback);
    }

    std::vector<MonitorEntry> entries;
    entries.reserve(monitors.size());
    for (const auto& mon : monitors) {
        MonitorEntry entry;
        entry.deviceName = mon.deviceName;
        entry.rect = mon.rcMonitor;
        entry.host = std::make_unique<DesktopHost>();

        int width = mon.rcMonitor.right - mon.rcMonitor.left;
        int height = mon.rcMonitor.bottom - mon.rcMonitor.top;
        entry.host->Create(hInstance, mon.rcMonitor.left, mon.rcMonitor.top, width, height);

        MonitorWallpaperSpec spec = ResolveSpecForMonitor(config, mon.deviceName);
        entry.renderer = CreateRendererFromConfig(spec.type, spec.path);
        if (!entry.renderer || !entry.renderer->Initialize(entry.host->GetWindowHandle())) {
            MessageBoxW(nullptr,
                (L"Gagal memuat wallpaper untuk monitor " + mon.deviceName +
                 L". Cek path/tipe file.").c_str(),
                L"Wallpaper Engine", MB_OK | MB_ICONERROR);
            CoUninitialize();
            return 1;
        }
        entry.type = spec.type;
        entry.path = spec.path;
        entry.targetFpsOverride = spec.targetFpsOverride;
        entry.RecomputeTiming();

        entries.push_back(std::move(entry));
    }

    // Saat ada aplikasi fullscreen aktif (misal lagi gaming), kita tidak perlu
    // cek status sesering target FPS -- toh user lagi fokus ke app lain, jadi
    // polling tiap 500ms saja sudah cukup responsif sekaligus hemat CPU.
    const auto pausedPollInterval = std::chrono::milliseconds(500);

    // Tray icon: cara utama user ganti wallpaper sehari-hari tanpa command
    // line. Dibuat setelah semua renderer pertama berhasil, supaya kalau
    // tray gagal dibuat (jarang, tapi mungkin di lingkungan aneh) wallpaper
    // tetap jalan -- tray cuma fitur tambahan, bukan syarat render.
    TrayIcon tray;
    tray.Create(hInstance, L"Wallpaper Engine");

    // Label submenu "per layar", mis. "Layar 1 (\\.\DISPLAY1)" -- index di
    // sini harus selaras urutan `entries`, karena TrayIcon membalikkan index
    // itu apa adanya lewat onFileChosenForMonitor.
    {
        std::vector<std::wstring> labels;
        labels.reserve(entries.size());
        for (size_t i = 0; i < entries.size(); ++i) {
            labels.push_back(L"Layar " + std::to_wstring(i + 1) + L" (" + entries[i].deviceName + L")");
        }
        tray.SetMonitorLabels(std::move(labels));
    }

    tray.onFileChosen = [&](const std::wstring& path) {
        // Mode "semua monitor" (perilaku lama/default): satu file yang sama
        // dipakai melebar ke semua monitor, dan override per-monitor yang
        // mungkin ada sebelumnya sengaja dihapus -- user yang memilih lewat
        // menu utama ini jelas mau balik ke satu wallpaper seragam.
        Config::WallpaperType type = DetectTypeFromPath(path);

        bool allOk = true;
        for (auto& entry : entries) {
            if (!ApplySpecToEntry(entry, type, path, config.targetFpsOverride)) {
                allOk = false;
            }
        }
        if (!allOk) {
            MessageBoxW(nullptr, L"Gagal memuat wallpaper baru di salah satu monitor. Cek path/tipe file.",
                        L"Wallpaper Engine", MB_OK | MB_ICONERROR);
            // Sengaja tidak return -- monitor yang berhasil tetap dipakai,
            // monitor yang gagal tetap dengan renderer lamanya (ApplySpecToEntry
            // tidak menyentuh entry kalau gagal load).
        }

        config.type = type;
        config.path = path;
        config.monitorOverrides.clear();
        Config::SaveToFile(GetDefaultConfigPath(), config);
    };

    tray.onFileChosenForMonitor = [&](size_t monitorIndex, const std::wstring& path) {
        if (monitorIndex >= entries.size()) return;
        auto& entry = entries[monitorIndex];
        Config::WallpaperType type = DetectTypeFromPath(path);

        if (!ApplySpecToEntry(entry, type, path, entry.targetFpsOverride)) {
            MessageBoxW(nullptr, L"Gagal memuat wallpaper baru. Cek path/tipe file.",
                        L"Wallpaper Engine", MB_OK | MB_ICONERROR);
            return;
        }

        // Simpan sebagai override khusus monitor ini di config.ini, supaya
        // monitor lain tidak ikut berubah dan pilihan ini bertahan setelah
        // restart. Kalau sudah ada override lama untuk monitor ini, timpa;
        // kalau belum, tambahkan entry baru.
        bool found = false;
        for (auto& ov : config.monitorOverrides) {
            if (ov.deviceName == entry.deviceName) {
                ov.type = type;
                ov.path = path;
                found = true;
                break;
            }
        }
        if (!found) {
            Config::MonitorOverride ov;
            ov.deviceName = entry.deviceName;
            ov.type = type;
            ov.path = path;
            ov.targetFpsOverride = -1;
            config.monitorOverrides.push_back(std::move(ov));
        }
        Config::SaveToFile(GetDefaultConfigPath(), config);
    };

    MSG msg{};
    while (true) {
        bool anyNeedsTicking = false;
        for (const auto& entry : entries) {
            if (entry.needsTicking) {
                anyNeedsTicking = true;
                break;
            }
        }

        if (anyNeedsTicking) {
            // Loop dengan sedikit sleep supaya tidak busy-wait (hemat CPU).
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) {
                    CoUninitialize();
                    return static_cast<int>(msg.wParam);
                }
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }

            // Auto-pause berlaku global: kalau ADA aplikasi fullscreen aktif
            // di monitor MANAPUN, semua renderer di semua monitor dipause
            // sekaligus -- ini perilaku paling sederhana yang tetap benar,
            // karena GetForegroundWindow() itu sendiri sudah global (tidak
            // per-monitor), jadi cukup dicek sekali per iterasi loop, bukan
            // per monitor.
            if (FullscreenDetector::IsForegroundFullscreen(nullptr)) {
                Sleep(static_cast<DWORD>(pausedPollInterval.count()));
                auto now = std::chrono::steady_clock::now();
                for (auto& entry : entries) {
                    entry.lastTime = now; // reset biar delta tidak "meloncat" pas resume
                }
                continue;
            }

            auto now = std::chrono::steady_clock::now();
            for (auto& entry : entries) {
                if (!entry.needsTicking) continue;
                std::chrono::duration<double> delta = now - entry.lastTime;
                if (delta >= entry.frameInterval) {
                    entry.renderer->Tick(delta.count());
                    entry.lastTime = now;
                }
            }
            Sleep(1);
        } else {
            // Semua monitor gambar statis: tunggu pesan Windows saja, tanpa
            // polling -- identik dengan perilaku single-monitor sebelumnya.
            BOOL got = GetMessageW(&msg, nullptr, 0, 0);
            if (got <= 0) {
                CoUninitialize();
                return static_cast<int>(msg.wParam);
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}
