#include "net.hpp"
#include "util.hpp"
#include <atomic>
#include <condition_variable>
#include <curl/curl.h>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

namespace net {
namespace {
struct Job { std::string url, body; int timeout; BodyFn fn; std::vector<std::string> headers; curl_slist* list = nullptr; std::function<void(int)> progress; int percent = 0; std::string send; };
constexpr size_t kMaxBody = 48u << 20;

struct Http {
    std::mutex m;
    std::deque<Job*> queue;
    std::atomic<CURLM*> multi{nullptr};
    std::thread thread;
    std::atomic<bool> quit{false};

    void loop() {
        curl_global_init(CURL_GLOBAL_DEFAULT);
        CURLM* mh = curl_multi_init();
        curl_multi_setopt(mh, CURLMOPT_MAX_TOTAL_CONNECTIONS, 16L);
        multi = mh;
        int running = 0;
        while (!quit) {
            std::deque<Job*> fresh;
            { std::lock_guard l(m); fresh.swap(queue); }
            for (Job* j : fresh) {
                CURL* e = curl_easy_init();
                curl_easy_setopt(e, CURLOPT_URL, j->url.c_str());
                curl_easy_setopt(e, CURLOPT_PRIVATE, j);
                curl_easy_setopt(e, CURLOPT_TIMEOUT_MS, long(j->timeout));
                curl_easy_setopt(e, CURLOPT_CONNECTTIMEOUT_MS, long(std::min(j->timeout, 5000)));
                curl_easy_setopt(e, CURLOPT_FOLLOWLOCATION, 1L);
                curl_easy_setopt(e, CURLOPT_MAXREDIRS, 5L);
                curl_easy_setopt(e, CURLOPT_PROTOCOLS_STR, "https,http");
                curl_easy_setopt(e, CURLOPT_REDIR_PROTOCOLS_STR, "https");
                curl_easy_setopt(e, CURLOPT_FAILONERROR, 1L);
                curl_easy_setopt(e, CURLOPT_NOSIGNAL, 1L);
                curl_easy_setopt(e, CURLOPT_ACCEPT_ENCODING, "");
                curl_easy_setopt(e, CURLOPT_USERAGENT, "Utage/1.0");
#ifdef UTAGE_PORTABLE // one build for every distribution, and each keeps its certificates elsewhere
                static const char* roots = [] {
                    std::error_code ec;
                    for (const char* p : {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt", "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem", "/etc/ssl/ca-bundle.pem", "/etc/ssl/cert.pem"})
                        if (fs::exists(p, ec)) return p;
                    return static_cast<const char*>(nullptr);
                }();
                if (roots) curl_easy_setopt(e, CURLOPT_CAINFO, roots);
#endif
                for (auto& h : j->headers) j->list = curl_slist_append(j->list, h.c_str());
                if (!j->send.empty()) { curl_easy_setopt(e, CURLOPT_POSTFIELDSIZE, long(j->send.size())); curl_easy_setopt(e, CURLOPT_POSTFIELDS, j->send.c_str()); }
                if (j->list) curl_easy_setopt(e, CURLOPT_HTTPHEADER, j->list);
                curl_easy_setopt(e, CURLOPT_WRITEDATA, j);
                curl_easy_setopt(e, CURLOPT_WRITEFUNCTION, +[](char* p, size_t s, size_t n, void* u) -> size_t {
                    auto* j = static_cast<Job*>(u);
                    if (j->body.size() + s * n > kMaxBody) return 0;
                    j->body.append(p, s * n);
                    return s * n;
                });
                if (j->progress) {
                    curl_easy_setopt(e, CURLOPT_NOPROGRESS, 0L);
                    curl_easy_setopt(e, CURLOPT_XFERINFODATA, j);
                    curl_easy_setopt(e, CURLOPT_XFERINFOFUNCTION, +[](void* u, curl_off_t all, curl_off_t got, curl_off_t, curl_off_t) -> int {
                        auto* j = static_cast<Job*>(u);
                        const int p = all > 4096 ? int(got * 100 / all) : 0;
                        if (p != j->percent) { j->percent = p; runOnMain([f = j->progress, p] { f(p); }); }
                        return 0;
                    });
                }
                curl_multi_add_handle(mh, e);
            }
            curl_multi_perform(mh, &running);
            int left;
            while (CURLMsg* msg = curl_multi_info_read(mh, &left)) {
                if (msg->msg != CURLMSG_DONE) continue;
                CURL* e = msg->easy_handle;
                const bool ok = msg->data.result == CURLE_OK;
                Job* j = nullptr;
                curl_easy_getinfo(e, CURLINFO_PRIVATE, &j);
                curl_multi_remove_handle(mh, e);
                curl_easy_cleanup(e);
                curl_slist_free_all(j->list);
                MainFn done;
                try { done = j->fn(ok ? std::move(j->body) : std::string()); } catch (...) {}
                if (done) runOnMain(std::move(done));
                delete j;
            }
            // Sleeps until a socket is ready or get() wakes it.
            curl_multi_poll(mh, nullptr, 0, running ? 1000 : 60000, nullptr);
        }
    }
};
struct Worker {
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::function<MainFn()>> queue;
    std::vector<std::thread> threads; // a slow lyric job must not hold up a cover
    int idle = 0;
    bool quit = false;
    void loop() {
        for (;;) {
            std::function<MainFn()> job;
            {
                std::unique_lock l(m);
                idle++;
                cv.wait(l, [&] { return quit || !queue.empty(); });
                idle--;
                if (quit) return;
                job = std::move(queue.front());
                queue.pop_front();
            }
            MainFn done;
            try { done = job(); } catch (...) {}
            if (done) runOnMain(std::move(done));
        }
    }
};
Http http;
Worker worker;
}

static void add(Job* j) {
    { std::lock_guard l(http.m); http.queue.push_back(j); }
    if (!http.thread.joinable()) http.thread = std::thread([] { http.loop(); });
    if (CURLM* m = http.multi) curl_multi_wakeup(m);
}
void get(const std::string& url, int timeoutMs, BodyFn fn, std::vector<std::string> headers, std::function<void(int)> progress) { add(new Job{url, {}, timeoutMs, std::move(fn), std::move(headers), nullptr, std::move(progress), 0, {}}); }
void post(const std::string& url, const std::string& json, int timeoutMs, BodyFn fn) { add(new Job{url, {}, timeoutMs, std::move(fn), {"Content-Type: application/json"}, nullptr, {}, 0, json}); }
bool stopping() { return http.quit; }
void work(std::function<MainFn()> job) {
    std::lock_guard l(worker.m);
    worker.queue.push_back(std::move(job));
    if (int(worker.queue.size()) > worker.idle && worker.threads.size() < 3) worker.threads.emplace_back([] { worker.loop(); });
    worker.cv.notify_one();
}
void stop() {
    http.quit = true;
    if (CURLM* m = http.multi) curl_multi_wakeup(m);
    { std::lock_guard l(worker.m); worker.quit = true; }
    worker.cv.notify_all();
    if (http.thread.joinable()) http.thread.join();
    for (auto& t : worker.threads) t.join();
    worker.threads.clear();
}
std::string escape(const std::string& s) {
    static const char* d = "0123456789ABCDEF";
    std::string o;
    for (unsigned char c : s)
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += char(c);
        else { o += '%'; o += d[c >> 4]; o += d[c & 15]; }
    return o;
}
}
