# Wallpaper Engine Ringan (Potato Edition)

Wallpaper engine untuk Windows yang dioptimalkan untuk PC spek rendah ("kentang").
Menampilkan gambar statis, GIF, video, shader 2D, dan (opsional) wallpaper
berbasis web di belakang ikon desktop — mirip Wallpaper Engine, tapi jauh
lebih hemat resource.

## Prinsip Desain

1. **Native dulu, web belakangan.** Jalur render default (gambar/GIF/video/shader)
   memakai Win32 + Direct2D/Direct3D11 + Media Foundation bawaan Windows — tanpa
   runtime tambahan, memory footprint kecil, cocok untuk GPU integrated/RAM 4GB.
2. **Web wallpaper itu opsional & berat.** Renderer HTML/CSS/JS memakai WebView2
   (Edge Chromium runtime). Ini paling boros resource, jadi hanya dimuat saat
   user benar-benar memilih wallpaper berjenis web — tidak pernah jadi default.
3. **Satu wallpaper aktif = satu renderer aktif.** Renderer lain tidak diinisialisasi
   sama sekali, supaya idle memory/CPU tetap minim.
4. **Auto-pause.** Rendering berhenti (drop ke 0% CPU) saat window lain fullscreen
   atau saat user sedang gaming — fitur wajib untuk PC kentang.

## Arsitektur

```
src/
  core/        -> DesktopHost: trik WorkerW, taruh window render di belakang ikon desktop
  renderer/    -> IRenderer (interface) + implementasi per tipe wallpaper
    ImageRenderer     -> gambar statis & GIF (WIC + Direct2D)
    VideoRenderer      -> video mp4/webm (Media Foundation, hardware decode)
    ShaderRenderer      -> shader HLSL 2D (Direct3D11)                         [roadmap]
    WebRenderer          -> HTML/CSS/JS (WebView2, opsional/berat)             [roadmap]
  config/      -> baca/tulis pengaturan wallpaper aktif (INI sederhana)
  ui/          -> TrayIcon: ikon system tray + menu ganti wallpaper
  main.cpp     -> entry point, pilih renderer sesuai config, main loop
```

## Status

- [x] Skeleton project + CMake
- [x] DesktopHost (WorkerW injection)
- [x] ImageRenderer (gambar statis + GIF)
- [x] VideoRenderer (Media Foundation)
- [ ] ShaderRenderer (Direct3D11 HLSL)
- [ ] WebRenderer (WebView2, opsional)
- [x] Tray icon + UI pemilih wallpaper
- [x] Auto-pause saat fullscreen app aktif
- [x] Multi-monitor support

## Build

Butuh: Visual Studio 2022 (Desktop C++ workload) atau CMake + MSVC, Windows SDK.

```
cmake -B build -S .
cmake --build build --config Release
```

Hasil binary: `build/Release/wallpaper-engine.exe`

## Menjalankan

```
wallpaper-engine.exe --image path\ke\gambar.jpg
wallpaper-engine.exe --gif path\ke\animasi.gif
wallpaper-engine.exe --video path\ke\video.mp4
wallpaper-engine.exe --config path\ke\config.ini
```

Setelah jalan, klik kanan ikon di system tray untuk ganti wallpaper (gambar,
GIF, atau video) lewat dialog pemilih file ("Ganti Wallpaper...") atau keluar
dari aplikasi ("Keluar"). Pilihan otomatis disimpan ke `config.ini` di sebelah exe, jadi
kalau dijalankan lagi tanpa argumen (mis. lewat shortcut Startup), wallpaper
terakhir otomatis dimuat lagi.

## Multi-monitor

Secara default, satu wallpaper yang sama melebar (dipakai apa adanya) ke
**semua** monitor yang terdeteksi -- ini perilaku default/fallback yang
menjaga kompatibilitas dengan `config.ini` lama, jadi user satu monitor tidak
perlu mengubah apa pun.

Tiap monitor mendapat window render dan renderer-nya sendiri (device Direct2D
terpisah per monitor) supaya monitor dengan video bisa jalan berdampingan
dengan monitor lain yang menampilkan gambar statis, masing-masing dengan
target FPS sendiri.

Untuk wallpaper yang berbeda per monitor, tambahkan section `[\\.\DISPLAYn]`
di `config.ini` (nama device sesuai output Windows, biasanya `\\.\DISPLAY1`,
`\\.\DISPLAY2`, dst. -- juga terlihat di submenu tray "Ganti Wallpaper per
Layar"):

```
; Default/fallback untuk monitor yang tidak punya section sendiri
type=image
path=C:\default.jpg

[\\.\DISPLAY2]
type=gif
path=C:\monitor2.gif
```

Key yang tidak dituliskan di sebuah section monitor otomatis mewarisi nilai
dari section default di atasnya (mis. section `[\\.\DISPLAY2]` yang cuma
punya `path=` tetap ikut `fps=` dari default).

Lewat tray icon, klik kanan lalu pilih "Ganti Wallpaper..." untuk mengganti
wallpaper di semua monitor sekaligus (dan menghapus override per-monitor yang
ada), atau "Ganti Wallpaper per Layar" untuk memilih satu monitor spesifik.

## Kenapa ringan untuk "PC kentang"

- Tidak ada Electron/Chromium sebagai jalur default — WebView2 cuma dipakai kalau
  wallpaper-nya memang web-based, dan itu pun bisa di-uninstall/skip.
- Decode video pakai Media Foundation = hardware accelerated, bukan software decode.
- GIF/gambar dirender lewat Direct2D, bukan re-render tiap frame dari CPU.
- Frame rate wallpaper bisa dibatasi (default 30fps, bisa turun ke 15fps) untuk
  hemat GPU/baterai di laptop lawas.
- Auto-pause total saat ada aplikasi fullscreen (misal lagi main game).
