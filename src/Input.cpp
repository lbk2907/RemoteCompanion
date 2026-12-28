#include "Input.h"
#include "Config.h"
#include <atomic>
#include <iostream>

extern std::atomic<bool> g_shutdown;

#ifdef _WIN32
#include "WideText.h"
#include <vector>

namespace {
    struct TypedCharacter {
        std::wstring text;
        int cells;  // the places it takes on the screen: two for a Chinese character
    };

    // The keyboard itself, also when the program's input comes from a file.
    HANDLE Keyboard() {
        static const HANDLE keyboard = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE,
                                                   FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                                                   nullptr);
        return keyboard;
    }

    // What a key types, or 0 for one that types nothing, such as an arrow key.
    wchar_t CharacterOf(const INPUT_RECORD& input) {
        if (input.EventType != KEY_EVENT) return 0;
        const auto& key = input.Event.KeyEvent;
        // One that is typed as a number with Alt held down comes when Alt is let go.
        return key.bKeyDown || key.wVirtualKeyCode == VK_MENU ? key.uChar.UnicodeChar : 0;
    }

    CONSOLE_SCREEN_BUFFER_INFO ScreenInfo() {
        CONSOLE_SCREEN_BUFFER_INFO info = {};
        GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info);
        return info;
    }

    // Shows a character and returns the places it took.
    int Show(const std::wstring& character) {
        const COORD before = ScreenInfo().dwCursorPosition;
        std::cout << WideText::ToUtf8(character) << std::flush;
        const auto info = ScreenInfo();
        const COORD after = info.dwCursorPosition;
        const int cells = (after.Y - before.Y) * info.dwSize.X + after.X - before.X;
        return cells >= 0 ? cells : cells + info.dwSize.X;  // less than 0 when the screen moved up by a line
    }

    // Takes the last character away. "\b" is not enough: over a Chinese character it goes back two places at once, and
    // it never goes back to the line above.
    void Erase(int cells) {
        const HANDLE screen = GetStdHandle(STD_OUTPUT_HANDLE);
        const auto info = ScreenInfo();
        COORD start = info.dwCursorPosition;
        start.X = static_cast<SHORT>(start.X - cells);
        if (start.X < 0 && start.Y > 0) {
            start.X = static_cast<SHORT>(start.X + info.dwSize.X);
            start.Y--;
        }
        SetConsoleCursorPosition(screen, start);
        std::cout << std::string(cells, ' ') << std::flush;
        SetConsoleCursorPosition(screen, start);
    }
}

static bool ReadLineImpl(std::string& out, bool allowEscape) {
    out.clear();
    const HANDLE keyboard = Keyboard();
    if (keyboard == INVALID_HANDLE_VALUE) return false;

    std::vector<TypedCharacter> line;
    std::wstring firstHalf;  // of a character that comes in two, such as an emoji
    while (!g_shutdown) {
        if (WaitForSingleObject(keyboard, Config::INPUT_TIMEOUT_MS) == WAIT_TIMEOUT) continue;
        INPUT_RECORD input;
        DWORD count = 0;
        if (!ReadConsoleInputW(keyboard, &input, 1, &count)) return false;
        const wchar_t ch = count == 1 ? CharacterOf(input) : 0;
        if (ch == 0) continue;

        if (ch == L'\r') {
            for (const auto& character : line) out += WideText::ToUtf8(character.text);
            std::cout << std::endl;
            return true;
        }
        if (ch == 3) {
            std::cout << std::endl;
            g_shutdown = true;
            return false;
        }
        if (allowEscape && ch == 27) {
            std::cout << std::endl;
            return false;
        }

        // A key that is held down can come as one event with a count.
        for (int i = 0; i < input.Event.KeyEvent.wRepeatCount; i++) {
            if (ch == L'\b') {
                if (line.empty()) break;
                Erase(line.back().cells);
                line.pop_back();
            } else if (IS_HIGH_SURROGATE(ch)) {
                firstHalf = ch;
            } else if (ch >= L' ' && ch != 127) {
                const std::wstring character = IS_LOW_SURROGATE(ch) ? firstHalf + ch : std::wstring(1, ch);
                firstHalf.clear();
                line.push_back({character, Show(character)});
            }
        }
    }
    return false;
}

bool Input::ReadLine(std::string& out) {
    return ReadLineImpl(out, false);
}

bool Input::ReadLineWithEscape(std::string& out) {
    return ReadLineImpl(out, true);
}

#else
#include <unistd.h>
#include <sys/select.h>

bool Input::ReadLine(std::string& out) {
    out.clear();
    while (!g_shutdown) {
        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(STDIN_FILENO, &readfds);
        struct timeval timeout { 0, 100000 };
        if (select(STDIN_FILENO + 1, &readfds, nullptr, nullptr, &timeout) > 0) {
            if (std::getline(std::cin, out)) return true;
            return false;
        }
    }
    return false;
}

bool Input::ReadLineWithEscape(std::string& out) {
    return Input::ReadLine(out);
}

#endif
