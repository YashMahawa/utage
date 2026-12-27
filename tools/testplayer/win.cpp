// A silent stand-in for a music app: announces one song to Windows and logs what it is told to do.
#include <windows.h>
#include <systemmediatransportcontrolsinterop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <chrono>
#include <cstdio>
using namespace winrt::Windows::Media;
using Clock = std::chrono::steady_clock;
static SystemMediaTransportControls smtc{nullptr};
static double base = 40, length = 200; static auto since = Clock::now(); static bool playing = true;
static double position() { return base + (playing ? std::chrono::duration<double>(Clock::now() - since).count() : 0); }
static winrt::Windows::Foundation::TimeSpan span(double s) { return std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(std::chrono::duration<double>(s)); }
static void tell() {
    smtc.PlaybackStatus(playing ? MediaPlaybackStatus::Playing : MediaPlaybackStatus::Paused);
    SystemMediaTransportControlsTimelineProperties t;
    t.StartTime(span(0)); t.MinSeekTime(span(0)); t.EndTime(span(length)); t.MaxSeekTime(span(length)); t.Position(span(position()));
    smtc.UpdateTimelineProperties(t);
}
static FILE* out;
static void say(const char* s) { fprintf(out, "%s %.1f\n", s, position()); fflush(out); }
int main(int argc, char** argv) {
    out = argc > 2 ? fopen(argv[2], "w") : stdout;
    winrt::init_apartment();
    WNDCLASSW c{}; c.lpfnWndProc = DefWindowProcW; c.lpszClassName = L"UtageTestPlayer"; c.hInstance = GetModuleHandleW(nullptr);
    RegisterClassW(&c);
    HWND w = CreateWindowW(c.lpszClassName, L"Test player", WS_OVERLAPPED, 0, 0, 10, 10, nullptr, nullptr, c.hInstance, nullptr);
    auto f = winrt::get_activation_factory<SystemMediaTransportControls, ISystemMediaTransportControlsInterop>();
    winrt::check_hresult(f->GetForWindow(w, winrt::guid_of<SystemMediaTransportControls>(), winrt::put_abi(smtc)));
    smtc.IsEnabled(true); smtc.IsPlayEnabled(true); smtc.IsPauseEnabled(true); smtc.IsNextEnabled(true); smtc.IsPreviousEnabled(true);
    smtc.ButtonPressed([](auto&&, SystemMediaTransportControlsButtonPressedEventArgs const& e) {
        const auto b = e.Button();
        if (b == SystemMediaTransportControlsButton::Play || b == SystemMediaTransportControlsButton::Pause) { base = position(); since = Clock::now(); playing = b == SystemMediaTransportControlsButton::Play; tell(); say(playing ? "play" : "pause"); }
        else say(b == SystemMediaTransportControlsButton::Next ? "next" : "other");
    });
    smtc.PlaybackPositionChangeRequested([](auto&&, PlaybackPositionChangeRequestedEventArgs const& e) { base = std::chrono::duration<double>(e.RequestedPlaybackPosition()).count(); since = Clock::now(); tell(); say("seek"); });
    auto d = smtc.DisplayUpdater();
    d.Type(MediaPlaybackType::Music);
    d.MusicProperties().Title(L"Blinding Lights"); d.MusicProperties().Artist(L"The Weeknd"); d.MusicProperties().AlbumTitle(L"After Hours");
    if (argc > 1) try { d.Thumbnail(winrt::Windows::Storage::Streams::RandomAccessStreamReference::CreateFromFile(winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(winrt::to_hstring(argv[1])).get())); } catch (...) { say("no-cover"); }
    d.Update(); tell(); say("ready");
    if (argc > 3) { static const TIMERPROC step = [](HWND w, UINT, UINT_PTR id, DWORD) { // like a browser: the next title comes before its length
        KillTimer(w, id);
        if (id == 1) {
            auto d = smtc.DisplayUpdater();
            d.MusicProperties().Title(L"Sahiba"); d.MusicProperties().Artist(L"Jasleen Royal, Stebin Ben, Vijay Deverakonda, Radhikka Madan, Priya Saraiya, & Aditya Sharma"); d.MusicProperties().AlbumTitle(L"");
            d.Update(); say("next-title"); SetTimer(w, 2, 3000, step);
        } else { length = 217; base = 9; since = Clock::now(); tell(); say("next-length"); }
    }; SetTimer(w, 1, 6000, step); }
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0)) { TranslateMessage(&m); DispatchMessageW(&m); }
}
