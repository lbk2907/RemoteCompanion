#pragma once
#include <optional>
#include <string>

class Clipboard {
public:
    // Empty when there is no text on the clipboard; no value when another program is using it.
    static std::optional<std::string> GetText();
    // False when the clipboard could not be changed.
    static bool SetText(const std::string& text);
};
