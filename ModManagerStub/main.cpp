// Reconstructed from "Raging Blast 2 Mod Manager.exe" (WinMain at 0x140001000).
// Behaviour follows the binary; names and layout are not the author's.
#include <windows.h>
#include <string>

static const wchar_t kTitle[] = L"Raging Blast 2 Mod Manager";

static std::wstring ExeFolder() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (n == 0) return {};
        if (n < path.size()) { path.resize(n); break; }
        path.resize(path.size() * 2);
    }
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

// The raw command line after argv[0], so the original quoting is kept.
static const wchar_t* Arguments() {
    const wchar_t* p = GetCommandLineW();
    for (bool quoted = false; *p && (quoted || (*p != L' ' && *p != L'\t')); ++p)
        if (*p == L'"') quoted = !quoted;
    while (*p == L' ' || *p == L'\t') ++p;
    return p;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    const std::wstring folder = ExeFolder();
    const std::wstring target = folder + L"\\Mod Manager\\Raging Blast 2 Mod Manager.exe";
    if (GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(nullptr,
                    L"The Mod Manager folder is missing from the game folder.\n\n"
                    L"Open Raging Blast 2 Launcher.exe and update the game, then try again.",
                    kTitle, MB_ICONWARNING);
        return 1;
    }
    std::wstring command = L"\"" + target + L"\"";
    const std::wstring args = Arguments();
    if (!args.empty()) command += L" " + args;

    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(target.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        folder.c_str(), &si, &pi)) {
        const std::wstring text = L"The Mod Manager could not be started (error " +
                                  std::to_wstring(GetLastError()) + L").";
        MessageBoxW(nullptr, text.c_str(), kTitle, MB_ICONERROR);
        return 1;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
