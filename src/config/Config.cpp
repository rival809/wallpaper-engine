#include "config/Config.h"
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <algorithm>

namespace {

// Satu section INI: key=value biasa. Section kosong ("") adalah section
// "global" tanpa header [xxx] -- ini yang dipakai config.ini lama sebelum
// multi-monitor ada, jadi tetap kebaca persis sama seperti dulu.
struct IniSection {
    std::unordered_map<std::wstring, std::wstring> values;
};

// Parser INI minimal dengan section-awareness. Line "[nama]" membuka
// section baru; key=value sesudahnya masuk ke section itu sampai section
// berikutnya atau EOF. Sengaja tidak pakai library INI pihak ketiga --
// formatnya simpel banget, cukup parser tangan sendiri (selaras prinsip
// "ringan" project ini).
std::vector<std::pair<std::wstring, IniSection>> ParseIniSections(std::wifstream& file) {
    std::vector<std::pair<std::wstring, IniSection>> sections;
    // Section global (tanpa header) selalu ada di index 0, dipakai untuk
    // key=value yang muncul sebelum [section] pertama -- ini yang menjaga
    // backward compatibility dengan config.ini format lama.
    sections.emplace_back(L"", IniSection{});

    std::wstring line;
    while (std::getline(file, line)) {
        // Buang whitespace/carriage-return trailing (file yang disave di
        // Windows editor lain kadang punya \r tersisa kalau dibaca mode teks
        // tertentu).
        while (!line.empty() && (line.back() == L'\r' || line.back() == L' ' || line.back() == L'\t')) {
            line.pop_back();
        }
        if (line.empty() || line[0] == L';' || line[0] == L'#') continue;

        if (line.front() == L'[' && line.back() == L']' && line.size() >= 2) {
            std::wstring sectionName = line.substr(1, line.size() - 2);
            sections.emplace_back(sectionName, IniSection{});
            continue;
        }

        auto eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring key = line.substr(0, eq);
        std::wstring value = line.substr(eq + 1);
        sections.back().second.values[key] = value;
    }
    return sections;
}

Config::WallpaperType ParseType(const std::wstring& s) {
    if (s == L"gif") return Config::WallpaperType::Gif;
    if (s == L"video") return Config::WallpaperType::Video;
    if (s == L"shader") return Config::WallpaperType::Shader;
    if (s == L"web") return Config::WallpaperType::Web;
    return Config::WallpaperType::Image;
}

const wchar_t* TypeToString(Config::WallpaperType type) {
    switch (type) {
        case Config::WallpaperType::Gif: return L"gif";
        case Config::WallpaperType::Video: return L"video";
        case Config::WallpaperType::Shader: return L"shader";
        case Config::WallpaperType::Web: return L"web";
        default: return L"image";
    }
}

// Terapkan key=value dari satu section ke target type/path/fps -- dipakai
// baik untuk section global maupun tiap section per-monitor, supaya logic
// parsing key yang sama tidak diduplikasi.
void ApplySectionValues(const IniSection& section, Config::WallpaperType& type,
                         std::wstring& path, int& fps) {
    if (auto it = section.values.find(L"type"); it != section.values.end()) {
        type = ParseType(it->second);
    }
    if (auto it = section.values.find(L"path"); it != section.values.end()) {
        path = it->second;
    }
    if (auto it = section.values.find(L"fps"); it != section.values.end()) {
        try {
            fps = std::stoi(it->second);
        } catch (...) {
            fps = -1;
        }
    }
}

} // namespace

bool Config::LoadFromFile(const std::wstring& filePath, Config& outConfig) {
    std::wifstream file(filePath);
    if (!file.is_open()) return false;

    auto sections = ParseIniSections(file);

    outConfig.monitorOverrides.clear();

    for (auto& [name, section] : sections) {
        if (name.empty()) {
            // Section global/default -- persis format config.ini lama,
            // key=value tanpa header section sama sekali.
            ApplySectionValues(section, outConfig.type, outConfig.path, outConfig.targetFpsOverride);
        } else {
            // Section per-monitor, mis. "[\\.\DISPLAY2]". Mulai dari nilai
            // default global supaya monitor override tidak wajib menulis
            // ulang semua key -- misal cuma mau ganti "path" tapi "fps" ikut
            // default global.
            MonitorOverride ov;
            ov.deviceName = name;
            ov.type = outConfig.type;
            ov.path = outConfig.path;
            ov.targetFpsOverride = outConfig.targetFpsOverride;
            ApplySectionValues(section, ov.type, ov.path, ov.targetFpsOverride);
            outConfig.monitorOverrides.push_back(std::move(ov));
        }
    }
    return true;
}

bool Config::SaveToFile(const std::wstring& filePath, const Config& config) {
    std::wofstream file(filePath, std::ios::trunc);
    if (!file.is_open()) return false;

    // Section global ditulis tanpa header -- sama seperti sebelumnya,
    // supaya config.ini yang cuma pakai wallpaper tunggal (tanpa override
    // per-monitor) tetap identik formatnya seperti sebelum fitur ini ada.
    file << L"type=" << TypeToString(config.type) << L"\n";
    file << L"path=" << config.path << L"\n";
    if (config.targetFpsOverride > 0) {
        file << L"fps=" << config.targetFpsOverride << L"\n";
    }

    for (const auto& ov : config.monitorOverrides) {
        file << L"\n[" << ov.deviceName << L"]\n";
        file << L"type=" << TypeToString(ov.type) << L"\n";
        file << L"path=" << ov.path << L"\n";
        if (ov.targetFpsOverride > 0) {
            file << L"fps=" << ov.targetFpsOverride << L"\n";
        }
    }
    return true;
}
