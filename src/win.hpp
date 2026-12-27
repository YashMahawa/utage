#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>
#include <string_view>
inline std::wstring wide(std::string_view s) { std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size())); return w; }
inline std::string narrow(std::wstring_view s) { std::string r(size_t(WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr)), 0); WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), r.data(), int(r.size()), nullptr, nullptr); return r; }
