#include "NvdaController.h"
#include "Debug.h"

#ifdef _WIN32
#include <windows.h>
#endif

std::string NvdaController::ToSsml(const std::string& text) {
    std::string ssml = "<speak>";
    for (const char c : text) {
        switch (c) {
            case '&': ssml += "&amp;"; break;
            case '<': ssml += "&lt;"; break;
            case '>': ssml += "&gt;"; break;
            default:
                if (static_cast<unsigned char>(c) >= 0x20 || c == '\t' || c == '\n' || c == '\r') ssml += c;
        }
    }
    return ssml + "</speak>";
}

#ifdef _WIN32

namespace {
    constexpr int SYMBOL_LEVEL_NONE = 0;
    constexpr int PRIORITY_NORMAL = 0;

    using TestIfRunning = DWORD(__stdcall*)();
    using SpeakText = DWORD(__stdcall*)(const wchar_t* text);
    using SpeakSsml = DWORD(__stdcall*)(const wchar_t* ssml, int symbolLevel, int priority, BYTE asynchronous);
    using CancelSpeech = DWORD(__stdcall*)();

    struct Client {
        TestIfRunning testIfRunning = nullptr;
        SpeakText speakText = nullptr;
        SpeakSsml speakSsml = nullptr;
        CancelSpeech cancelSpeech = nullptr;

        Client() {
            wchar_t path[MAX_PATH];
            const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
            if (length == 0 || length == MAX_PATH) return;
            std::wstring dll(path, length);
            dll.erase(dll.find_last_of(L'\\') + 1);
            dll += L"nvdaControllerClient.dll";

            const HMODULE module = LoadLibraryW(dll.c_str());
            if (!module) {
                DEBUG_ERROR("SPEECH", "nvdaControllerClient.dll is not beside the program");
                return;
            }
            testIfRunning = reinterpret_cast<TestIfRunning>(GetProcAddress(module, "nvdaController_testIfRunning"));
            speakText = reinterpret_cast<SpeakText>(GetProcAddress(module, "nvdaController_speakText"));
            speakSsml = reinterpret_cast<SpeakSsml>(GetProcAddress(module, "nvdaController_speakSsml"));
            cancelSpeech = reinterpret_cast<CancelSpeech>(GetProcAddress(module, "nvdaController_cancelSpeech"));
        }
    };

    const Client& GetClient() {
        static const Client client;
        return client;
    }

    std::wstring ToWide(const std::string& text) {
        const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
        std::wstring wide(size, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), wide.data(), size);
        return wide;
    }
}

bool NvdaController::IsRunning() {
    const auto& client = GetClient();
    return client.testIfRunning && client.testIfRunning() == ERROR_SUCCESS;
}

bool NvdaController::Speak(const std::string& text, bool interrupt) {
    const auto& client = GetClient();
    if (interrupt) Cancel();

    if (client.speakSsml) {
        const DWORD status = client.speakSsml(ToWide(ToSsml(text)).c_str(), SYMBOL_LEVEL_NONE,
                                              PRIORITY_NORMAL, TRUE);
        if (status == ERROR_SUCCESS) return true;
        // An NVDA older than 2024.1 has no SSML: it gets the plain text below.
    }
    return client.speakText && client.speakText(ToWide(text).c_str()) == ERROR_SUCCESS;
}

void NvdaController::Cancel() {
    const auto& client = GetClient();
    if (client.cancelSpeech) client.cancelSpeech();
}

#else

bool NvdaController::IsRunning() { return false; }
bool NvdaController::Speak(const std::string&, bool) { return false; }
void NvdaController::Cancel() {}

#endif
