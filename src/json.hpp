// Minimal JSON reader and writer. Missing keys read as empty values.
#pragma once
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>
#include <vector>

class Json {
public:
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool flag = false;
    double number = 0;
    std::string text;
    std::vector<Json> items;
    std::map<std::string, Json> fields;

    Json() = default;
    Json(bool v) : type(Bool), flag(v) {}
    Json(double v) : type(Number), number(v) {}
    Json(int v) : type(Number), number(v) {}
    Json(const char* v) : type(String), text(v) {}
    Json(std::string v) : type(String), text(std::move(v)) {}
    static Json array() { Json j; j.type = Array; return j; }
    static Json object() { Json j; j.type = Object; return j; }

    const Json& operator[](std::string_view k) const {
        static const Json none;
        auto it = fields.find(std::string(k));
        return it == fields.end() ? none : it->second;
    }
    const Json& at(size_t i) const { static const Json none; return i < items.size() ? items[i] : none; }
    Json& set(const std::string& k, Json v) { type = Object; return fields[k] = std::move(v); }
    void push(Json v) { type = Array; items.push_back(std::move(v)); }
    bool has(std::string_view k) const { return fields.count(std::string(k)); }
    explicit operator bool() const { return type != Null; }
    // Providers mix numbers and numeric strings freely.
    double num(double d = 0) const {
        if (type == Number) return number;
        if (type == String && !text.empty()) { char* e; double v = strtod(text.c_str(), &e); return *e ? d : v; }
        return d;
    }
    std::string str(const std::string& d = {}) const {
        if (type == String) return text;
        if (type == Number) return dump();
        return d;
    }
    bool truth(bool d = false) const { return type == Bool ? flag : type == Null ? d : type == Number ? number != 0 : !text.empty(); }

    static Json parse(std::string_view s) { Parser p{s}; Json j = p.value(0); return p.bad ? Json() : j; }

    std::string dump() const { std::string o; write(o); return o; }

private:
    void write(std::string& o) const {
        switch (type) {
        case Null: o += "null"; break;
        case Bool: o += flag ? "true" : "false"; break;
        case Number: {
            char b[40];
            if (!std::isfinite(number)) { o += "0"; break; }
#ifdef __APPLE__ // the standard functions need a newer macOS
            for (int p = 15; p <= 17; p++) { snprintf(b, sizeof b, "%.*g", p, number); if (strtod(b, nullptr) == number) break; }
            o += b;
#else
            auto r = std::to_chars(b, b + sizeof b, number);
            o.append(b, r.ptr);
#endif
            break;
        }
        case String: quote(o, text); break;
        case Array: {
            o += '['; bool f = false;
            for (auto& i : items) { if (f) o += ','; f = true; i.write(o); }
            o += ']'; break;
        }
        case Object: {
            o += '{'; bool f = false;
            for (auto& [k, v] : fields) { if (f) o += ','; f = true; quote(o, k); o += ':'; v.write(o); }
            o += '}'; break;
        }
        }
    }
    static void quote(std::string& o, const std::string& s) {
        o += '"';
        for (unsigned char c : s) {
            if (c == '"' || c == '\\') { o += '\\'; o += char(c); }
            else if (c == '\n') o += "\\n";
            else if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
            else o += char(c);
        }
        o += '"';
    }
    struct Parser {
        std::string_view s;
        size_t i = 0;
        bool bad = false;
        void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\t' || s[i] == '\r')) i++; }
        bool eat(std::string_view w) { if (s.substr(i, w.size()) == w) { i += w.size(); return true; } return false; }
        Json fail() { bad = true; return {}; }
        unsigned hex4() {
            unsigned v = 0;
            for (int k = 0; k < 4 && i < s.size(); k++) {
                char c = s[i++];
                v = v * 16 + (c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0');
            }
            return v;
        }
        std::string string() {
            std::string o; i++;
            while (i < s.size() && s[i] != '"') {
                if (s[i] != '\\') { o += s[i++]; continue; }
                if (++i >= s.size()) break;
                char c = s[i++];
                if (c == 'n') o += '\n'; else if (c == 't') o += '\t'; else if (c == 'r') o += '\r';
                else if (c == 'b') o += '\b'; else if (c == 'f') o += '\f';
                else if (c == 'u') {
                    char32_t u = hex4() & 0xFFFF;
                    if (u >= 0xD800 && u < 0xDC00 && s.substr(i, 2) == "\\u") { i += 2; u = 0x10000 + ((u - 0xD800) << 10) + ((hex4() & 0xFFFF) - 0xDC00); }
                    if (u < 0x80) o += char(u);
                    else if (u < 0x800) { o += char(0xC0 | u >> 6); o += char(0x80 | (u & 63)); }
                    else if (u < 0x10000) { o += char(0xE0 | u >> 12); o += char(0x80 | (u >> 6 & 63)); o += char(0x80 | (u & 63)); }
                    else { o += char(0xF0 | u >> 18); o += char(0x80 | (u >> 12 & 63)); o += char(0x80 | (u >> 6 & 63)); o += char(0x80 | (u & 63)); }
                } else o += c;
            }
            if (i >= s.size()) bad = true; else i++;
            return o;
        }
        Json value(int depth) {
            ws();
            if (i >= s.size() || depth > 64 || bad) return fail();
            char c = s[i];
            if (c == '"') return Json(string());
            if (c == '{') {
                Json o = object(); i++; ws();
                if (i < s.size() && s[i] == '}') { i++; return o; }
                while (!bad) {
                    ws();
                    if (i >= s.size() || s[i] != '"') return fail();
                    auto k = string(); ws();
                    if (i >= s.size() || s[i++] != ':') return fail();
                    o.fields[k] = value(depth + 1); ws();
                    if (i >= s.size()) return fail();
                    if (s[i] == ',') { i++; continue; }
                    if (s[i] == '}') { i++; return o; }
                    return fail();
                }
                return o;
            }
            if (c == '[') {
                Json a = array(); i++; ws();
                if (i < s.size() && s[i] == ']') { i++; return a; }
                while (!bad) {
                    a.items.push_back(value(depth + 1)); ws();
                    if (i >= s.size()) return fail();
                    if (s[i] == ',') { i++; continue; }
                    if (s[i] == ']') { i++; return a; }
                    return fail();
                }
                return a;
            }
            if (eat("true")) return Json(true);
            if (eat("false")) return Json(false);
            if (eat("null")) return Json();
            double v = 0;
#ifdef __APPLE__
            const std::string t(s.substr(i, 40)); char* end = nullptr;
            v = strtod(t.c_str(), &end);
            if (end == t.c_str()) return fail();
            i += size_t(end - t.c_str());
#else
            auto r = std::from_chars(s.data() + i, s.data() + s.size(), v);
            if (r.ec != std::errc() || r.ptr == s.data() + i) return fail();
            i = size_t(r.ptr - s.data());
#endif
            return Json(v);
        }
    };
};
