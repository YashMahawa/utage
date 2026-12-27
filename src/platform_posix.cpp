// Folders and the command socket, shared by Linux and macOS.
#include "platform.hpp"
#include "util.hpp"
#include <atomic>
#include <future>
#include <memory>
#include <poll.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <fcntl.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

static fs::path envDir(const char* var, const char* fallback) {
    if (const char* v = getenv(var); v && *v == '/') return v;
    const char* home = getenv("HOME");
    return fs::path(home ? home : "/tmp") / fallback;
}
#ifdef __APPLE__
fs::path configDir() { return envDir("UTAGE_NONE", "Library/Application Support") / "Utage"; }
fs::path cacheDir() { return envDir("UTAGE_NONE", "Library/Caches") / "Utage"; }
#else
fs::path configDir() { return envDir("XDG_CONFIG_HOME", ".config") / "utage"; }
fs::path cacheDir() { return envDir("XDG_CACHE_HOME", ".cache") / "utage"; }
#endif

fs::path assetPath(const std::string& name) {
    static const fs::path dir = [] {
        std::error_code ec;
#ifdef __APPLE__
        char b[4096]; uint32_t n = sizeof b;
        fs::path exe = _NSGetExecutablePath(b, &n) ? fs::path() : fs::canonical(b, ec);
#else
        fs::path exe = fs::read_symlink("/proc/self/exe", ec);
#endif
        for (fs::path p : {exe.parent_path() / "../Resources", exe.parent_path() / "../share/utage", exe.parent_path() / "assets", fs::path(UTAGE_SOURCE_ASSETS)})
            if (fs::exists(p / "GoogleSansFlex.ttf", ec)) return p;
        return fs::path("assets");
    }();
    return dir / name;
}

namespace plat {
static std::atomic<int> server{-1};
static std::thread worker;
static int wakePipe[2] = {-1, -1};

static fs::path socketPath() {
#ifdef __APPLE__
    return cacheDir() / "control.sock";
#else
    if (const char* r = getenv("XDG_RUNTIME_DIR"); r && *r) return fs::path(r) / "utage.sock";
    return fs::path("/tmp") / ("utage-" + std::to_string(getuid()) + ".sock");
#endif
}
static int makeSocket(sockaddr_un& a) {
    const std::string p = socketPath().string();
    a = {}; a.sun_family = AF_UNIX;
    if (p.size() >= sizeof a.sun_path) return -1;
    memcpy(a.sun_path, p.c_str(), p.size() + 1);
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd >= 0) fcntl(fd, F_SETFD, FD_CLOEXEC);
    return fd;
}
bool send(const std::string& command, std::string& reply) {
    sockaddr_un a;
    const int fd = makeSocket(a);
    if (fd < 0) return false;
    if (connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof a)) { close(fd); return false; }
    timeval tv{4, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    const std::string line = command + "\n";
    if (write(fd, line.data(), line.size()) < 0) { close(fd); return false; }
    char b[4096]; ssize_t n;
    while ((n = read(fd, b, sizeof b)) > 0) reply.append(b, size_t(n));
    close(fd);
    return true;
}
bool listen(std::function<std::string(const std::string&)> onCommand) {
    command = onCommand;
    signal(SIGPIPE, SIG_IGN);
    std::error_code ec;
    fs::create_directories(socketPath().parent_path(), ec);
    // One copy at a time. A copy that is still closing keeps the lock until it is gone,
    // so it can never remove the socket of the one replacing it.
    static int lock = -1;
    if (lock < 0) lock = open((socketPath().string() + ".lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    for (int i = 0; lock >= 0 && flock(lock, LOCK_EX | LOCK_NB); i++) {
        if (i == 40) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    sockaddr_un a;
    const int probe = makeSocket(a);
    if (probe < 0) return false;
    if (!connect(probe, reinterpret_cast<sockaddr*>(&a), sizeof a)) { close(probe); return false; } // already running
    close(probe);
    unlink(a.sun_path);
    const int fd = makeSocket(a);
    const mode_t old = umask(0177); // only this user may connect
    const bool ok = !bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) && !::listen(fd, 8);
    umask(old);
    if (!ok || pipe(wakePipe)) { close(fd); return false; }
    fcntl(wakePipe[0], F_SETFD, FD_CLOEXEC); fcntl(wakePipe[1], F_SETFD, FD_CLOEXEC);
    server = fd;
    worker = std::thread([fd, onCommand] {
        for (;;) {
            pollfd p[2] = {{fd, POLLIN, 0}, {wakePipe[0], POLLIN, 0}};
            if (poll(p, 2, -1) < 0) { if (errno == EINTR) continue; return; }
            if (p[1].revents) return;
            const int c = accept(fd, nullptr, nullptr);
            if (c < 0) continue;
            fcntl(c, F_SETFD, FD_CLOEXEC);
            timeval tv{1, 0};
            setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
            std::string line; char ch;
            while (line.size() < 256 && read(c, &ch, 1) == 1 && ch != '\n') line += ch;
            auto done = std::make_shared<std::promise<std::string>>();
            auto result = done->get_future();
            runOnMain([=] { done->set_value(onCommand(line)); });
            const std::string out = result.wait_for(std::chrono::seconds(3)) == std::future_status::ready ? result.get() : "busy";
            [[maybe_unused]] auto w = ::send(c, out.data(), out.size(), MSG_NOSIGNAL);
            close(c);
        }
    });
    return true;
}
void stopListening() {
    if (server < 0) return;
    [[maybe_unused]] auto w = write(wakePipe[1], "x", 1);
    worker.join();
    unlink(socketPath().c_str());
    close(server); server = -1;
    close(wakePipe[0]); close(wakePipe[1]);
}

// ---- updates ----
// Runs a program without a shell and waits for it.
static bool runTool(std::vector<std::string> args) {
    std::vector<char*> v;
    for (auto& a : args) v.push_back(a.data());
    v.push_back(nullptr);
    const pid_t child = fork();
    if (child < 0) return false;
    if (!child) { execvp(v[0], v.data()); _exit(127); }
    int status = 0;
    while (waitpid(child, &status, 0) < 0) if (errno != EINTR) return false;
    return WIFEXITED(status) && !WEXITSTATUS(status);
}
#ifndef UTAGE_RELEASE
fs::path updateTarget() { return {}; } // built from source: whoever built it updates it
#else
fs::path updateTarget() {
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(assetPath("GoogleSansFlex.ttf"), ec)
#ifdef __APPLE__
        .parent_path().parent_path().parent_path(); // Utage.app/Contents/Resources
    if (root.extension() != ".app" || root.string().find("/AppTranslocation/") != std::string::npos || access(root.c_str(), W_OK)) return {};
#else
        .parent_path().parent_path().parent_path(); // utage/share/utage
    if (!fs::exists(root / "bin/utage", ec) || !fs::exists(root / "installed", ec)) return {}; // the installer leaves this mark
#endif
    return access(root.parent_path().c_str(), W_OK) ? fs::path() : root;
}
#endif
const char* updateFile() {
#ifdef __APPLE__
    return "Utage-macos.zip";
#elif defined(__aarch64__)
    return "Utage-linux-arm64.tar.gz";
#else
    return "Utage-linux-x64.tar.gz";
#endif
}
// Unpacked beside the old copy, so that the swap is two renames on one disk.
bool applyUpdate(const fs::path& file, bool window) {
    std::error_code ec;
    const fs::path to = updateTarget();
    if (to.empty()) return false;
    const fs::path room = to.parent_path() / ".utage-update", old = room / "old";
    fs::remove_all(room, ec); fs::create_directories(room, ec);
#ifdef __APPLE__
    const fs::path fresh = room / "Utage.app";
    bool ok = runTool({"/usr/bin/ditto", "-x", "-k", file.string(), room.string()}) && runTool({"/usr/bin/codesign", "--verify", "--deep", "--strict", fresh.string()});
#else
    const fs::path fresh = room / "utage";
    bool ok = runTool({"tar", "-xzf", file.string(), "-C", room.string()}) && fs::exists(fresh / "bin/utage", ec) && runTool({(fresh / "bin/utage").string(), "--version"});
    if (ok) ok = writeFile(fresh / "installed", "");
#endif
    if (ok) { fs::rename(to, old, ec); ok = !ec; }
    if (ok) { fs::rename(fresh, to, ec); if (ec) { ok = false; fs::rename(old, to, ec); } }
    fs::remove_all(room, ec);
    if (!ok) return false;
    fs::remove(file, ec);
#ifdef __APPLE__
    const std::string exe = (to / "Contents/MacOS/Utage").string();
#else
    const std::string exe = (to / "bin/utage").string();
#endif
    for (int fd = 3, most = int(std::min<long>(sysconf(_SC_OPEN_MAX), 4096)); fd < most; fd++) fcntl(fd, F_SETFD, FD_CLOEXEC);
    if (window) execl(exe.c_str(), exe.c_str(), "--settings", "System", nullptr);
    else execl(exe.c_str(), exe.c_str(), "--background", nullptr);
    return false;
}
}
