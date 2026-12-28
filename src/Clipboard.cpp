#include "Clipboard.h"

#ifdef _WIN32
#include <windows.h>

// Only one program can have the clipboard open. The others need it for a moment only, so it is worth trying again.
static bool OpenWhenFree() {
    constexpr int TRIES = 20;
    constexpr DWORD TRY_EVERY_MS = 25;
    for (int i = 0; i < TRIES; i++) {
        if (OpenClipboard(nullptr)) return true;
        Sleep(TRY_EVERY_MS);
    }
    return false;
}

std::optional<std::string> Clipboard::GetText() {
    if (!OpenWhenFree()) return std::nullopt;
    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    if (!hData) { CloseClipboard(); return ""; }
    wchar_t* pwstr = static_cast<wchar_t*>(GlobalLock(hData));
    if (!pwstr) { CloseClipboard(); return ""; }
    int size = WideCharToMultiByte(CP_UTF8, 0, pwstr, -1, nullptr, 0, nullptr, nullptr);
    std::string result;
    if (size > 1) {
        result.resize(size - 1);
        WideCharToMultiByte(CP_UTF8, 0, pwstr, -1, result.data(), size, nullptr, nullptr);
    }
    GlobalUnlock(hData);
    CloseClipboard();
    return result;
}

bool Clipboard::SetText(const std::string& text) {
    int wsize = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (wsize <= 0) return false;
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, static_cast<SIZE_T>(wsize) * sizeof(wchar_t));
    if (!hMem) return false;
    wchar_t* pwstr = static_cast<wchar_t*>(GlobalLock(hMem));
    if (!pwstr) { GlobalFree(hMem); return false; }
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, pwstr, wsize);
    GlobalUnlock(hMem);
    if (!OpenWhenFree()) { GlobalFree(hMem); return false; }
    EmptyClipboard();
    const bool done = SetClipboardData(CF_UNICODETEXT, hMem) != nullptr;
    if (!done) GlobalFree(hMem);
    CloseClipboard();
    return done;
}

#else

#include <cstdio>
#include <array>

static std::string RunPipeOut(const char* cmd) {
    std::string result;
    FILE* pipe = popen(cmd, "r");
    if (!pipe) return result;
    std::array<char, 512> buf;
    while (fgets(buf.data(), static_cast<int>(buf.size()), pipe))
        result += buf.data();
    pclose(pipe);
    return result;
}

static bool RunPipeIn(const char* cmd, const std::string& data) {
    FILE* pipe = popen(cmd, "w");
    if (!pipe) return false;
    fwrite(data.c_str(), 1, data.size(), pipe);
    return pclose(pipe) == 0;
}

std::optional<std::string> Clipboard::GetText() {
    std::string result = RunPipeOut("xclip -selection clipboard -o 2>/dev/null");
    if (result.empty()) result = RunPipeOut("xsel --clipboard --output 2>/dev/null");
    return result;
}

bool Clipboard::SetText(const std::string& text) {
    return RunPipeIn("xclip -selection clipboard 2>/dev/null", text) ||
           RunPipeIn("xsel --clipboard --input 2>/dev/null", text);
}

#endif
