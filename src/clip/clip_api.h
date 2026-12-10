#pragma once
#include <windows.h>

// All pointers are borrowed for this single synchronous call on the player's UI thread.
struct ClipSourceV1 {
    const wchar_t* path;
    double position;
    double duration;
    void* context;
    bool (*seek)(void* context, double seconds);
};

using ShowClipEditorFn = void (WINAPI*)(HMODULE, HWND, const ClipSourceV1*);
