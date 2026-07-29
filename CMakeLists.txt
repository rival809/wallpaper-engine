cmake_minimum_required(VERSION 3.20)
project(wallpaper-engine LANGUAGES CXX)

if(NOT WIN32)
  message(FATAL_ERROR "wallpaper-engine hanya mendukung Windows saat ini.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(wallpaper-engine WIN32
  src/main.cpp
  src/core/DesktopHost.cpp
  src/core/FullscreenDetector.cpp
  src/core/MonitorInfo.cpp
  src/renderer/ImageRenderer.cpp
  src/renderer/VideoRenderer.cpp
  src/config/Config.cpp
  src/ui/TrayIcon.cpp
)

target_include_directories(wallpaper-engine PRIVATE src)

target_link_libraries(wallpaper-engine PRIVATE
  d2d1
  dwrite
  windowscodecs
  ole32
  shcore
  shell32
  user32
  gdi32
  comdlg32
  mf
  mfplat
  mfreadwrite
  mfuuid
)

target_compile_definitions(wallpaper-engine PRIVATE
  UNICODE
  _UNICODE
  WIN32_LEAN_AND_MEAN
  NOMINMAX
)
