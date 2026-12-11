#pragma once
#include <windows.h>

// Called on an export worker. The caller owns every buffer until the call returns.
using ExportClipFn = BOOL (WINAPI*)(const wchar_t* input, const wchar_t* output,
    double start, double end, BOOL autoNumber, wchar_t* result, size_t capacity);
