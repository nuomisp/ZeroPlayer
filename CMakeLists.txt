cmake_minimum_required(VERSION 3.20)
project(ZeroPlayer VERSION 0.5.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(ZeroPlayer WIN32
    src/main.cpp
    src/windows_playback.h
    src/review_media.h
    src/recycle_file.h
    src/playback_policy.h
    src/seek_preview.h
    src/extension_api.h
    src/mpv_client.h
    src/player_layout.h
    src/hud_overlay.h
    src/lazy_panels.h
    src/app.rc
    src/app.manifest
)

target_include_directories(ZeroPlayer PRIVATE src)

if(MSVC)
    target_compile_options(ZeroPlayer PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/permissive->")
endif()

target_link_libraries(ZeroPlayer PRIVATE
    user32 gdi32 windowsapp oleaut32 uuid shell32 shlwapi comdlg32 dwmapi ole32 d2d1 dwrite advapi32
)

add_library(ZeroClip MODULE src/clip/clip.cpp src/clip/clip.rc)
target_include_directories(ZeroClip PRIVATE src/clip)
if(MSVC)
    target_compile_options(ZeroClip PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/permissive->")
endif()
add_dependencies(ZeroPlayer ZeroClip)
