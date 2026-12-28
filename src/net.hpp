// One background thread for HTTP and one for decoding and file work.
#pragma once
#include <functional>
#include <string>
#include <vector>

using MainFn = std::function<void()>;
// Runs off the main thread with the body (empty on failure). The closure it
// returns is then run on the main thread.
using BodyFn = std::function<MainFn(std::string body)>;

namespace net {
void get(const std::string& url, int timeoutMs, BodyFn onBody, std::vector<std::string> headers = {},
         std::function<void(int percent)> progress = {}); // on the main thread
void post(const std::string& url, const std::string& json, int timeoutMs, BodyFn onBody);
void work(std::function<MainFn()> job);
void stop();
bool stopping(); // long jobs should give up
std::string escape(const std::string& s);
}
