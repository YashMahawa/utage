// Windows: a borderless window above everything, a tray icon and a system-wide shortcut.
#include "win.hpp"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include "../romanisation/romanise.hpp"
#include "platform.hpp"
#include "util.hpp"
#include "stb_image.h"
#include <SDL3/SDL.h>
#include <atomic>
#include <dwmapi.h>
#include <future>
#include <memory>
#include <psapi.h>
#include <shellscalingapi.h>
#include <shlobj.h>
#include <thread>

static fs::path known(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    fs::path r = SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &p)) ? fs::path(p) : fs::temp_directory_path();
    CoTaskMemFree(p);
    return r;
}
static std::wstring exePath() { std::wstring w(32768, 0); w.resize(GetModuleFileNameW(nullptr, w.data(), DWORD(w.size()))); return w; }
fs::path configDir() { static const fs::path p = known(FOLDERID_RoamingAppData) / "Utage"; return p; }
fs::path cacheDir() { static const fs::path p = known(FOLDERID_LocalAppData) / "Utage" / "Cache"; return p; }
fs::path assetPath(const std::string& name) {
    static const fs::path dir = [] {
        std::error_code ec;
        const fs::path exe = fs::path(exePath()).parent_path();
        for (const fs::path& p : {exe / "assets", exe, fs::path(UTAGE_SOURCE_ASSETS)}) if (fs::exists(p / "GoogleSansFlex.ttf", ec)) return p;
        return exe;
    }();
    return dir / name;
}

namespace plat {
// ---- one running copy ----
static std::thread worker;
static std::atomic<bool> closing{false};
static HANDLE first = INVALID_HANDLE_VALUE;
static std::wstring pipeName() { DWORD s = 0; ProcessIdToSessionId(GetCurrentProcessId(), &s); return L"\\\\.\\pipe\\dev.agichaos.utage-" + std::to_wstring(s); }
static HANDLE makePipe(bool only) {
    return CreateNamedPipeW(pipeName().c_str(), PIPE_ACCESS_DUPLEX | (only ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0), PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 4, 65536, 1024, 0, nullptr);
}
static HANDLE dial() {
    for (int i = 0; i < 20; i++) {
        HANDLE h = CreateFileW(pipeName().c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE || GetLastError() != ERROR_PIPE_BUSY) return h;
        WaitNamedPipeW(pipeName().c_str(), 200);
    }
    return INVALID_HANDLE_VALUE;
}
bool send(const std::string& cmd, std::string& reply) {
    const DWORD out = GetFileType(GetStdHandle(STD_OUTPUT_HANDLE));
    if ((out == FILE_TYPE_UNKNOWN || out == FILE_TYPE_CHAR) && AttachConsole(ATTACH_PARENT_PROCESS)) { // started from a terminal: answer there
        FILE* f;
        freopen_s(&f, "CONOUT$", "w", stdout);
        freopen_s(&f, "CONOUT$", "w", stderr);
    }
    HANDLE h = dial();
    if (h == INVALID_HANDLE_VALUE) return false;
    AllowSetForegroundWindow(ASFW_ANY); // the running copy may come to the front in our place
    DWORD n = 0;
    WriteFile(h, cmd.data(), DWORD(cmd.size()), &n, nullptr);
    char b[4096];
    for (;;) {
        const BOOL ok = ReadFile(h, b, sizeof b, &n, nullptr);
        if (!ok && GetLastError() != ERROR_MORE_DATA) break;
        reply.append(b, n);
    }
    CloseHandle(h);
    return true;
}
bool listen(std::function<std::string(const std::string&)> onCommand) {
    command = onCommand;
    for (int i = 0; i < 40; i++) { // a copy that is still closing keeps the name until it is gone
        first = makePipe(true);
        if (first != INVALID_HANDLE_VALUE) break;
        HANDLE h = dial();
        if (h != INVALID_HANDLE_VALUE) { CloseHandle(h); return false; }
        Sleep(100);
    }
    if (first == INVALID_HANDLE_VALUE) return false;
    closing = false;
    worker = std::thread([onCommand] {
        HANDLE h = first;
        while (!closing) {
            if (ConnectNamedPipe(h, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED) {
                char b[256]; DWORD n = 0;
                if (!closing && ReadFile(h, b, sizeof b, &n, nullptr) && n) {
                    const std::string line(b, n);
                    auto done = std::make_shared<std::promise<std::string>>();
                    auto result = done->get_future();
                    runOnMain([=] { done->set_value(onCommand(line)); });
                    const std::string out = result.wait_for(std::chrono::seconds(3)) == std::future_status::ready ? result.get() : "busy";
                    WriteFile(h, out.data(), DWORD(out.size()), &n, nullptr);
                    FlushFileBuffers(h);
                }
            }
            DisconnectNamedPipe(h);
        }
        CloseHandle(h);
    });
    return true;
}
void stopListening() {
    if (!worker.joinable()) return;
    closing = true;
    HANDLE h = dial(); // wakes the thread
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    worker.join();
}

// ---- windows ----
static HWND native(SDL_Window* w) { return static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr)); }
static DWORD mainThread;
static HWND before;   // who had the keyboard before the player opened
static HWND settingsWindow;
static std::function<void()> onHot;
constexpr int kHot = 0x5574;

bool needsEvents() { return true; }
bool displayLost() { return false; }
bool restarts() { return false; }
void beforeVideo() {
    SetCurrentProcessExplicitAppUserModelID(L"dev.agichaos.utage");
    SDL_SetHint(SDL_HINT_WINDOWS_CLOSE_ON_ALT_F4, "1");
}
static bool SDLCALL onMessage(void*, MSG* msg) {
    if (msg->message == WM_HOTKEY && msg->wParam == kHot) { runOnMain([] { if (onHot) onHot(); }); return false; }
    return true;
}
void afterVideo() {
    mainThread = GetCurrentThreadId();
    SDL_SetWindowsMessageHook(onMessage, nullptr);
    int w = 0, h = 0, n = 0;
    const std::string png = readFile(assetPath("icon.png"));
    stbi_uc* px = png.empty() ? nullptr : stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(png.data()), int(png.size()), &w, &h, &n, 4);
    SDL_Surface* icon = px ? SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, px, w * 4) : nullptr;
    if (SDL_Tray* tray = SDL_CreateTray(icon, "Utage")) {
        SDL_TrayMenu* menu = SDL_CreateTrayMenu(tray);
        auto add = [&](const char* label, const char* c) {
            SDL_SetTrayEntryCallback(SDL_InsertTrayEntryAt(menu, -1, label, SDL_TRAYENTRY_BUTTON), [](void* u, SDL_TrayEntry*) { const std::string s = static_cast<const char*>(u); runOnMain([s] { if (command) command(s); }); }, const_cast<char*>(c));
        };
        add("Open player", "toggle"); add("Settings", "settings");
        SDL_InsertTrayEntryAt(menu, -1, nullptr, 0);
        add("Quit Utage", "quit");
    }
    SDL_DestroySurface(icon);
    stbi_image_free(px);
}
void waitEvents(double seconds) { MsgWaitForMultipleObjectsEx(0, nullptr, DWORD(seconds * 1000), QS_ALLINPUT, MWMO_INPUTAVAILABLE); }
void wakeEvents() { if (mainThread) PostThreadMessageW(mainThread, WM_NULL, 0, 0); }
void presence(bool window) { if (!window) settingsWindow = nullptr; }
void dress(SDL_Window* w, float r, float g, float b) {
    HWND h = settingsWindow = native(w);
    const BOOL dark = 0.3f * r + 0.6f * g + 0.1f * b < 0.45f;
    const COLORREF c = RGB(BYTE(r * 255 + 0.5f), BYTE(g * 255 + 0.5f), BYTE(b * 255 + 0.5f));
    DwmSetWindowAttribute(h, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    DwmSetWindowAttribute(h, 35 /* DWMWA_CAPTION_COLOR, Windows 11 */, &c, sizeof c);
}
SDL_Window* openOverlay(int choice) {
    int n = 0;
    SDL_DisplayID* ds = SDL_GetDisplays(&n);
    SDL_DisplayID d = choice > 0 && choice <= n ? ds[choice - 1] : 0;
    SDL_free(ds);
    if (!d) { float x, y; SDL_GetGlobalMouseState(&x, &y); const SDL_Point p{int(x), int(y)}; d = SDL_GetDisplayForPoint(&p); }
    if (!d) d = SDL_GetPrimaryDisplay();
    SDL_Rect a{0, 0, 1920, 1080};
    SDL_GetDisplayBounds(d, &a);
    before = GetForegroundWindow();
    SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetStringProperty(p, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "Utage");
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_X_NUMBER, a.x); SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_Y_NUMBER, a.y);
    // One row taller than the screen: drivers take an exact fit for a full-screen game and stop drawing the desktop behind it.
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, a.w); SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, a.h + 1);
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, Sint64(SDL_WINDOW_OPENGL | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_TRANSPARENT | SDL_WINDOW_BORDERLESS | SDL_WINDOW_ALWAYS_ON_TOP | SDL_WINDOW_UTILITY | SDL_WINDOW_HIDDEN));
    SDL_Window* w = SDL_CreateWindowWithProperties(p);
    SDL_DestroyProperties(p);
    if (!w) return nullptr;
    const int none = 1; // no rounded corners, border or system fade on a full screen
    const BOOL off = TRUE; const COLORREF noBorder = 0xFFFFFFFE;
    DwmSetWindowAttribute(native(w), 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &none, sizeof none);
    DwmSetWindowAttribute(native(w), 34 /* DWMWA_BORDER_COLOR */, &noBorder, sizeof noBorder);
    DwmSetWindowAttribute(native(w), DWMWA_TRANSITIONS_FORCEDISABLED, &off, sizeof off);
    return w;
}
void closeOverlay(SDL_Window* w) {
    const bool had = GetForegroundWindow() == native(w);
    if (had && before && IsWindow(before)) SetForegroundWindow(before);
    before = nullptr;
    SDL_DestroyWindow(w);
}
void focusOverlay(SDL_Window* w) { SDL_RaiseWindow(w); SetForegroundWindow(native(w)); SetFocus(native(w)); }
// Some PCs, mostly ARM laptops, virtual machines and remote sessions, have no OpenGL driver. Edge comes with
// every Windows 10 and 11 and carries ANGLE, which turns OpenGL ES into DirectX. Once loaded, SDL finds it by name.
void otherGl() {
    if (GetModuleHandleW(L"libEGL.dll")) return;
    for (const wchar_t* root : {L"%ProgramFiles(x86)%", L"%ProgramFiles%"}) for (const wchar_t* app : {L"\\Microsoft\\EdgeWebView\\Application\\", L"\\Microsoft\\Edge\\Application\\", L"\\Microsoft\\EdgeCore\\"}) {
        wchar_t base[MAX_PATH];
        if (!ExpandEnvironmentStringsW(root, base, MAX_PATH)) continue;
        const std::wstring dir = std::wstring(base) + app;
        WIN32_FIND_DATAW f;
        HANDLE h = FindFirstFileW((dir + L"*").c_str(), &f);
        if (h == INVALID_HANDLE_VALUE) continue;
        bool got = false;
        do {
            if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !iswdigit(f.cFileName[0])) continue;
            const std::wstring v = dir + f.cFileName;
            got = LoadLibraryExW((v + L"\\libGLESv2.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH) && LoadLibraryExW((v + L"\\libEGL.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        } while (!got && FindNextFileW(h, &f));
        FindClose(h);
        if (got) return;
    }
}
void beforeFrame(SDL_Window*) {}
// Windows shows a new window before anything is drawn in it, which flashes black or white.
static HWND veiled; static int drawn;
static void cloak(HWND h, BOOL on) { DwmSetWindowAttribute(h, DWMWA_CLOAK, &on, sizeof on); }
void veil(SDL_Window* w) { if (veiled) cloak(veiled, FALSE); veiled = native(w); drawn = 0; cloak(veiled, TRUE); }
void afterFrame(SDL_Window* w) { if (veiled && native(w) == veiled && ++drawn > 1) { cloak(veiled, FALSE); veiled = nullptr; } }
void setOpaque(SDL_Window*, bool) {}
std::vector<Snapshot> snapshots() {
    std::vector<Snapshot> out;
    int n = 0;
    SDL_DisplayID* ds = SDL_GetDisplays(&n);
    HDC screen = GetDC(nullptr);
    for (int i = 0; i < n; i++) {
        SDL_Rect a;
        if (!SDL_GetDisplayBounds(ds[i], &a) || a.w < 16 || a.h < 16) continue;
        Snapshot s; s.display = ds[i]; s.w = 480; s.h = std::max(16, 480 * a.h / a.w);
        BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), s.w, -s.h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* bits = nullptr;
        HDC mem = CreateCompatibleDC(screen);
        HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        HGDIOBJ old = bmp ? SelectObject(mem, bmp) : nullptr;
        if (bmp) SetStretchBltMode(mem, HALFTONE);
        if (bmp && StretchBlt(mem, 0, 0, s.w, s.h, screen, a.x, a.y, a.w, a.h, SRCCOPY)) {
            GdiFlush();
            const auto* p = static_cast<const uint8_t*>(bits);
            s.px.resize(size_t(s.w) * size_t(s.h) * 4);
            for (size_t k = 0; k < s.px.size(); k += 4) { s.px[k] = p[k + 2]; s.px[k + 1] = p[k + 1]; s.px[k + 2] = p[k]; s.px[k + 3] = 255; }
            out.push_back(std::move(s));
        }
        if (old) SelectObject(mem, old);
        if (bmp) DeleteObject(bmp);
        DeleteDC(mem);
    }
    ReleaseDC(nullptr, screen);
    SDL_free(ds);
    return out;
}

// ---- shortcut ----
static UINT keyCode(const std::string& k) {
    if (k.size() == 1 && isalnum(static_cast<unsigned char>(k[0]))) return UINT(toupper(static_cast<unsigned char>(k[0])));
    if (k.size() > 1 && k[0] == 'F' && isdigit(static_cast<unsigned char>(k[1]))) return VK_F1 + UINT(atoi(k.c_str() + 1)) - 1;
    static const std::pair<const char*, UINT> named[] = {{"Space", VK_SPACE}, {"Return", VK_RETURN}, {"Tab", VK_TAB}, {"Left", VK_LEFT}, {"Right", VK_RIGHT}, {"Up", VK_UP}, {"Down", VK_DOWN}, {"Home", VK_HOME}, {"End", VK_END},
        {"PageUp", VK_PRIOR}, {"PageDown", VK_NEXT}, {"Insert", VK_INSERT}, {"Delete", VK_DELETE}, {"Pause", VK_PAUSE}};
    for (auto& [n, v] : named) if (k == n) return v;
    if (const std::wstring w = wide(k); w.size() == 1) if (const SHORT v = VkKeyScanW(w[0]); v != -1) return UINT(v & 0xFF);
    return 0;
}
Hotkey setHotkey(const std::string& combo, std::function<void()> pressed) {
    UnregisterHotKey(nullptr, kHot);
    onHot = std::move(pressed);
    if (combo.empty()) return Hotkey::Active;
    const Combo c = parseCombo(combo);
    const UINT k = keyCode(c.key);
    const UINT mods = MOD_NOREPEAT | (c.ctrl ? MOD_CONTROL : 0) | (c.alt ? MOD_ALT : 0) | (c.shift ? MOD_SHIFT : 0) | (c.super ? MOD_WIN : 0);
    return k && RegisterHotKey(nullptr, kHot, mods, k) ? Hotkey::Active : Hotkey::Taken;
}
void pumpHotkeys() {}

// ---- life cycle ----
static const wchar_t* kRun = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
bool startAtLogin() { return RegGetValueW(HKEY_CURRENT_USER, kRun, L"Utage", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS; }
void setStartAtLogin(bool on) {
    if (!on) { RegDeleteKeyValueW(HKEY_CURRENT_USER, kRun, L"Utage"); return; }
    const std::wstring v = L"\"" + exePath() + L"\" --background";
    RegSetKeyValueW(HKEY_CURRENT_USER, kRun, L"Utage", REG_SZ, v.c_str(), DWORD((v.size() + 1) * sizeof(wchar_t)));
}
bool freshBackground() {
    stopListening();
    std::wstring line = L"\"" + exePath() + L"\" --background";
    STARTUPINFOW si{}; si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return true;
}
bool reduceMotion() {
    static double asked = -10; static BOOL on = TRUE;
    if (now() - asked > 2) { asked = now(); SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0); }
    return !on;
}
std::vector<Reading> japanese(const std::string& text) {
    std::vector<Reading> out;
    try {
        thread_local const bool ready = [] { try { winrt::init_apartment(); } catch (...) {} return true; }(); (void)ready;
        const auto words = winrt::Windows::Globalization::JapanesePhoneticAnalyzer::GetWords(winrt::to_hstring(text)); // null beyond 100 characters
        if (!words) return out;
        size_t at = 0;
        for (const auto& w : words) {
            const size_t n = toU32(winrt::to_string(w.DisplayText())).size();
            out.push_back({at, at + n, trim(utage::romanize(winrt::to_string(w.YomiText()), "und"))});
            at += n;
        }
    } catch (...) { out.clear(); }
    return out;
}
void trimMemory() { HeapCompact(GetProcessHeap(), 0); }
size_t residentMemory() { PROCESS_MEMORY_COUNTERS_EX c{}; c.cb = sizeof c; return GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), sizeof c) ? c.PrivateUsage : 0; }

// ---- updates ----
fs::path updateTarget() {
#ifdef UTAGE_RELEASE
    std::error_code ec;
    const fs::path dir = fs::path(exePath()).parent_path();
    if (fs::exists(dir / "unins000.exe", ec)) return dir; // an installed copy; an unpacked one is the person's own
#endif
    return {};
}
const char* updateFile() {
#ifdef _M_ARM64
    return "Utage-windows-arm64-setup.exe";
#else
    return "Utage-windows-x64-setup.exe";
#endif
}
// The installer waits for this process to end, replaces the files and starts Utage again.
bool applyUpdate(const fs::path& file, bool window) {
    std::wstring line = L"\"" + file.wstring() + L"\" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /UPDATE=" + (window ? L"settings" : L"background");
    STARTUPINFOW si{}; si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(file.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return true;
}
}
