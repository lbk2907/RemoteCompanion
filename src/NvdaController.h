#pragma once
#include <string>

// NVDA's own controller client, nvdaControllerClient.dll. Prism uses the same way into NVDA but cannot pass on a
// symbol level, and without one NVDA adds its own symbols to a text that already has the remote computer's.
namespace NvdaController {
    bool IsRunning();
    // False when NVDA did not take the text.
    bool Speak(const std::string& text, bool interrupt);
    void Cancel();

    // The text as an SSML document. Characters that XML has no place for are left out.
    std::string ToSsml(const std::string& text);
}
