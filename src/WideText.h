#pragma once
#ifdef _WIN32

#include <windows.h>
#include <string>

// Between UTF-8, which the program uses, and UTF-16, which Windows wants.
namespace WideText {
    inline std::wstring FromUtf8(const std::string& text) {
        const int length = static_cast<int>(text.size());
        const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), length, nullptr, 0);
        std::wstring wide(size, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), length, wide.data(), size);
        return wide;
    }

    inline std::string ToUtf8(const std::wstring& wide) {
        const int length = static_cast<int>(wide.size());
        const int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), length, nullptr, 0, nullptr, nullptr);
        std::string text(size, '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), length, text.data(), size, nullptr, nullptr);
        return text;
    }
}

#endif
