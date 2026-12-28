#include "updates.hpp"
#include "app.hpp"
#include "json.hpp"
#include "net.hpp"
#include "settings.hpp"
#include <algorithm>
#include <ctime>
extern "C" {
#include "../third_party/tweetnacl/tweetnacl.h"
void randombytes(unsigned char*, unsigned long long) { abort(); } // only for making keys, which happens elsewhere
}

namespace updates {
State state;
static const char* kKey = "8cfec967488c3caec3298dc4dbb7e6d5229777225a31ef56173bafeaf24c13b6";
static const std::string kRepo = "https://github.com/YashMahawa/utage/releases";
static bool asked = false, restartNow = false, hurry = false;
static double lastCheck = 0, triedAt = -1e9;   // clock time; and this run's last attempt
static std::string staged, stagedSum, broken;  // file, its SHA-256, a version that would not install

static fs::path folder() { return cacheDir() / "update"; }
static void save() {
    Json j = Json::object();
    j.set("checked", lastCheck); j.set("version", staged.empty() ? "" : state.version); j.set("file", staged); j.set("sum", stagedSum); j.set("broken", broken);
    writeFile(folder() / "state.json", j.dump());
}
static void clearStaged() { std::error_code ec; if (!staged.empty()) fs::remove(staged, ec); staged.clear(); stagedSum.clear(); }

// 1.10 is newer than 1.9, and nothing but numbers and dots is a version.
static bool newer(const std::string& a, const std::string& b) {
    if (a.empty() || a.find_first_not_of("0123456789.") != a.npos) return false;
    std::istringstream x(a), y(b);
    for (int i = 0; i < 4; i++) {
        std::string p, q; std::getline(x, p, '.'); std::getline(y, q, '.');
        const long m = atol(p.c_str()), n = atol(q.c_str());
        if (m != n) return m > n;
    }
    return false;
}
std::string sha256(const std::string& s) {
    static const uint32_t k[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::string end(1, char(0x80));
    while ((s.size() + end.size()) % 64 != 56) end += '\0';
    for (int i = 7; i >= 0; i--) end += char(uint64_t(s.size()) * 8 >> (i * 8));
    auto rot = [](uint32_t x, int n) { return x >> n | x << (32 - n); };
    auto block = [&](const unsigned char* p) {
        uint32_t w[64], v[8];
        for (int i = 0; i < 16; i++) w[i] = uint32_t(p[i * 4]) << 24 | uint32_t(p[i * 4 + 1]) << 16 | uint32_t(p[i * 4 + 2]) << 8 | p[i * 4 + 3];
        for (int i = 16; i < 64; i++) w[i] = w[i - 16] + (rot(w[i - 15], 7) ^ rot(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (rot(w[i - 2], 17) ^ rot(w[i - 2], 19) ^ w[i - 2] >> 10);
        std::copy(h, h + 8, v);
        for (int i = 0; i < 64; i++) {
            const uint32_t a = v[7] + (rot(v[4], 6) ^ rot(v[4], 11) ^ rot(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
            const uint32_t b = (rot(v[0], 2) ^ rot(v[0], 13) ^ rot(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            for (int j = 7; j; j--) v[j] = v[j - 1];
            v[4] += a; v[0] = a + b;
        }
        for (int i = 0; i < 8; i++) h[i] += v[i];
    };
    const size_t whole = s.size() / 64 * 64;
    for (size_t i = 0; i < whole; i += 64) block(reinterpret_cast<const unsigned char*>(s.data()) + i);
    const std::string rest = s.substr(whole) + end;
    for (size_t i = 0; i < rest.size(); i += 64) block(reinterpret_cast<const unsigned char*>(rest.data()) + i);
    char o[65];
    for (int i = 0; i < 8; i++) snprintf(o + i * 8, 9, "%08x", h[i]);
    return o;
}
static bool genuine(const std::string& text, const std::string& signature) {
    if (signature.size() != 64) return false;
    unsigned char key[32];
    for (int i = 0; i < 32; i++) key[i] = static_cast<unsigned char>(strtoul(std::string(kKey + i * 2, 2).c_str(), nullptr, 16));
    const std::string all = signature + text;
    std::string out(all.size(), 0);
    unsigned long long n = 0;
    return !crypto_sign_open(reinterpret_cast<unsigned char*>(out.data()), &n, reinterpret_cast<const unsigned char*>(all.data()), all.size(), key);
}
// The sum for one file, out of a list our key has signed. The list names its version,
// so an old signed list cannot be passed off as a new one.
static std::string sumOf(const std::string& list, const std::string& version, const std::string& file) {
    if (list.rfind("Utage " + version + "\n", 0)) return "";
    std::istringstream in(list);
    for (std::string l; std::getline(in, l);) if (l.size() > 66 && l.substr(66) == file) return l.substr(0, 64);
    return "";
}
static std::string where(const std::string& version, const std::string& file) {
    if (const char* t = getenv("UTAGE_UPDATE_FROM"); t && *t) return std::string(t) + "/" + file; // for tests; the signature is checked all the same
    return kRepo + "/download/v" + version + "/" + file;
}
static void fail(const char* why) { state.stage = asked ? Stage::Failed : Stage::Idle; state.problem = why; }

static void download(const std::string& version) {
    state.stage = Stage::Loading; state.version = version; state.percent = 0;
    net::get(where(version, "SHA256SUMS.txt"), 20000, [=](std::string list) -> MainFn {
        return [=] {
            net::get(where(version, "SHA256SUMS.txt.sig"), 20000, [=](std::string sig) -> MainFn {
                const std::string sum = genuine(list, sig) ? sumOf(list, version, plat::updateFile()) : "";
                return [=] {
                    if (sum.empty()) return fail(list.empty() || sig.empty() ? "The download did not finish. It will try again later" : "The new version is not signed as expected, so it was left alone");
                    net::get(where(version, plat::updateFile()), 900000, [=](std::string body) -> MainFn {
                        const bool sound = !body.empty() && sha256(body) == sum;
                        const fs::path to = folder() / plat::updateFile();
                        const bool kept = sound && writeFile(to, body);
                        return [=, got = !body.empty()] {
                            if (!kept) return fail(got ? "The download was damaged. It will try again later" : "The download did not finish. It will try again later");
                            staged = to.string(); stagedSum = sum;
                            state.stage = Stage::Ready; save();
                            if (hurry) restartNow = true;
                        };
                    }, {}, [](int percent) { state.percent = percent; });
                };
            });
        };
    });
}
static void check() {
    if (state.stage == Stage::Checking || state.stage == Stage::Loading) return;
    triedAt = ::now(); state.stage = Stage::Checking;
    const char* t = getenv("UTAGE_UPDATE_FROM");
    net::get(t && *t ? std::string(t) + "/latest.json" : "https://api.github.com/repos/YashMahawa/utage/releases/latest", 15000, [](std::string body) -> MainFn {
        const std::string tag = Json::parse(body)["tag_name"].str();
        return [tag] {
            if (tag.size() < 2 || tag[0] != 'v') return fail("Could not look for a new version. Is the internet connected?");
            lastCheck = double(time(nullptr));
            const std::string v = tag.substr(1);
            if (!newer(v, kVersion)) { state.stage = Stage::Current; save(); return; }
            if (!asked && v == broken) { state.stage = Stage::Idle; save(); return; }
            save();
            download(v);
        };
    });
}
bool possible() { static const bool p = !plat::updateTarget().empty(); return p; }
void start() {
    if (!possible()) return;
    const Json j = Json::parse(readFile(folder() / "state.json"));
    lastCheck = j["checked"].num(); broken = j["broken"].str(); staged = j["file"].str(); stagedSum = j["sum"].str();
    std::error_code ec;
    if (!staged.empty() && newer(j["version"].str(), kVersion) && j["version"].str() != broken && fs::exists(staged, ec)) { state.version = j["version"].str(); state.stage = Stage::Ready; }
    else clearStaged();
}
void tick() {
    if (!possible() || S.autoUpdate < 0.5f || state.stage == Stage::Ready) return;
    const double t = double(time(nullptr));
    if (t - lastCheck > 86400 || lastCheck > t + 86400) if (::now() - triedAt > 3600) { asked = false; check(); }
}
void act() {
    if (!possible()) return;
    if (state.stage == Stage::Ready) { restartNow = true; return; }
    asked = true; check();
}
void now() { hurry = true; if (state.stage == Stage::Ready) restartNow = true; else { asked = true; check(); } }
bool ready() { return state.stage == Stage::Ready; }
bool wanted() { return restartNow; }
std::string label() {
    if (!possible()) return kVersion;
    switch (state.stage) {
    case Stage::Checking: return "Looking";
    case Stage::Loading: return std::to_string(state.percent) + "%";
    case Stage::Ready: return "Restart";
    default: return "Check now";
    }
}
std::string help() {
    if (!possible()) return "This copy was built on this computer, so it does not update itself";
    const std::string have = std::string("This is version ") + kVersion;
    switch (state.stage) {
    case Stage::Current: return have + ", the newest one";
    case Stage::Loading: return "Downloading version " + state.version;
    case Stage::Ready: return "Version " + state.version + " is ready";
    case Stage::Failed: return state.problem;
    default: return have;
    }
}
bool install(bool window) {
    const std::string body = readFile(staged);
    bool ok = !body.empty() && sha256(body) == stagedSum; // it may have waited on disk for days
    const std::string version = state.version;
    if (!ok) { clearStaged(); state.stage = Stage::Idle; save(); return false; }
    broken = version; save(); // cleared again by the first check of a newer one
    return plat::applyUpdate(staged, window);
}
}
