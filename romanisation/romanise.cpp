#include "romanise.hpp"
#if defined(_WIN32)
#include <icu.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
using UChar32 = int32_t;
#else
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <unicode/uscript.h>
#include <unicode/utrans.h>
#endif
#include <map>
#include <set>
#include <memory>
#include <algorithm>

namespace utage {
namespace {
using Table = std::map<UChar32, std::string>;
struct Script {
    UChar32 start, virama, nukta;
    Table nuktaConsonants, consonants, vowels, matras, modifiers;
    std::set<UChar32> codas, retain;
    bool drop;
};
const Script scripts[] = {
#include "indic_tables.inc"
};
struct Character { UChar32 ch; size_t segment; };
struct Token { std::string text; size_t segment; };
struct Unit {
    Token base, matra;
    std::vector<Token> modifiers;
    UChar32 raw = 0;
    bool vowel = false, virama = false, explicitMatra = false, inherent = false;
    bool keep = false, modified = false, coda = false;
    bool hasVowel() const { return vowel || explicitMatra || keep; }
};
std::string utf8(UChar32 ch) {
    std::string s;
    if (ch < 0x80) s += char(ch);
    else if (ch < 0x800) { s += char(0xC0 | ch >> 6); s += char(0x80 | (ch & 63)); }
    else if (ch < 0x10000) { s += char(0xE0 | ch >> 12); s += char(0x80 | (ch >> 6 & 63)); s += char(0x80 | (ch & 63)); }
    else { s += char(0xF0 | ch >> 18); s += char(0x80 | (ch >> 12 & 63)); s += char(0x80 | (ch >> 6 & 63)); s += char(0x80 | (ch & 63)); }
    return s;
}
std::vector<UChar32> decode(std::string_view s) {
    std::vector<UChar32> out;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i++]);
        int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        UChar32 r = c < 0x80 ? c : n ? c & (0x3F >> n) : 0xFFFD;
        while (n-- && i < s.size() && (s[i] & 0xC0) == 0x80) r = r << 6 | (s[i++] & 0x3F);
        out.push_back(r);
    }
    return out;
}
const Script* scriptFor(UChar32 ch) {
    for (auto& s : scripts)
        if (ch >= s.start && ch <= s.start + 127) return &s;
    return nullptr;
}
bool wordChar(UChar32 ch, const Script& s) {
    return s.consonants.contains(ch) || s.vowels.contains(ch) || s.matras.contains(ch)
        || s.modifiers.contains(ch) || ch == s.virama || ch == s.nukta;
}
bool joiner(UChar32 ch) { return ch == 0x200c || ch == 0x200d; }

bool oneOf(UChar32 c, const char32_t* set);
void indicWord(const std::vector<Character>& chars, const Script& s, bool hindi,
               std::vector<Token>& out) {
    std::vector<Unit> units;
    size_t i = 0;
    while (i < chars.size()) {
        auto [ch, segment] = chars[i++];
        if (joiner(ch) || ch == s.nukta || ch == s.virama) continue;
        Unit u;
        u.base.segment = segment;
        if (auto v = s.vowels.find(ch); v != s.vowels.end()) {
            u.vowel = true;
            u.base.text = v->second;
        } else if (auto c = s.consonants.find(ch); c != s.consonants.end()) {
            u.raw = ch;
            u.base.text = c->second;
            if (i < chars.size() && chars[i].ch == s.nukta) {
                if (auto n = s.nuktaConsonants.find(ch); n != s.nuktaConsonants.end())
                    u.base.text = n->second;
                ++i;
            }
            if (i < chars.size() && chars[i].ch == s.virama) {
                u.virama = true;
                ++i;
                while (i < chars.size() && joiner(chars[i].ch)) ++i;
            } else if (i < chars.size() && s.matras.contains(chars[i].ch)) {
                u.explicitMatra = true;
                u.matra = {s.matras.at(chars[i].ch), chars[i].segment};
                ++i;
            } else {
                u.inherent = u.keep = true;
            }
        } else {
            if (s.matras.contains(ch)) out.push_back({s.matras.at(ch), segment});
            else if (s.modifiers.contains(ch)) out.push_back({s.modifiers.at(ch), segment});
            else out.push_back({utf8(ch), segment});
            continue;
        }
        while (i < chars.size() && s.modifiers.contains(chars[i].ch)) {
            const auto mod = chars[i++];
            const auto& rom = s.modifiers.at(mod.ch);
            u.modifiers.push_back({rom, mod.segment});
            u.modified |= u.vowel || !rom.empty();
            u.coda |= s.codas.contains(mod.ch);
        }
        units.push_back(std::move(u));
    }
    if (units.size() > 1 && s.drop) {
        auto& last = units.back();
        const auto& prev = units[units.size()-2];
        bool retain = hindi && s.start == 0x900 && prev.virama && s.retain.contains(last.raw);
        if (last.inherent && !last.modified && !retain) last.keep = false;
    }
    if (((hindi && s.start == 0x900) || s.start == 0xA00 || s.start == 0xA80) && units.size() > 2) {
        for (size_t j = units.size()-2; j > 0; --j) {
            auto& cur = units[j];
            if (cur.inherent && cur.keep && !cur.modified && units[j-1].hasVowel()
                && !units[j-1].coda && !units[j+1].vowel && units[j+1].hasVowel()) cur.keep = false;
        }
    }
    for (size_t j = 0; j < units.size(); j++) {
        Unit& u = units[j];
        Unit* next = j + 1 < units.size() ? &units[j + 1] : nullptr;
        // A nasal dot takes the place of the sound after it.
        if (s.start >= 0xB00 && next && !next->vowel) for (auto& m : u.modifiers) if (m.text == "m" && !oneOf(next->base.text[0], U"pbm")) m.text = "n";
        // Punjabi addak doubles the next consonant.
        if (s.start == 0xA00 && next && !next->vowel) if (next->hasVowel() && next->base.text.size() == 1) for (auto& m : u.modifiers) if (m.text.empty()) next->base.text.insert(0, 1, next->base.text.front());
        if (s.start == 0xD00 && !next && u.virama) u.base.text += 'u';
    }
    // Songs are spelled the way people type them: dil mera, zindagi, chaahiye, akhiyaan.
    if (s.start >= 0x900 && s.start <= 0xB00) for (size_t j = 0; j < units.size(); j++) {
        Unit& u = units[j]; Unit* next = j + 1 < units.size() ? &units[j + 1] : nullptr;
        std::string& v = u.explicitMatra ? u.matra.text : u.base.text;
        const bool sounds = u.explicitMatra || u.vowel;
        if (sounds && next && next->vowel && (v == "ee" || v == "i") && std::string_view("aeo").find(next->base.text[0]) != std::string_view::npos) { v = "i"; next->base.text.insert(0, 1, 'y'); }
        const bool nasal = !u.modifiers.empty();
        if (!next && sounds && (u.explicitMatra || j) && !(nasal && (j == 0 || v.size() < 2))) { if (v == "ee") v = "i"; else if (v == "oo") v = "u"; else if (v == "aa") v = "a"; }
        if (s.start == 0xA00 && !next && !j && u.raw == 0xA24 && v == "oo" && nasal) { v = "u"; for (auto& m : u.modifiers) m.text.clear(); }
    }
    // Malayalam doubles its hard r into tt, and after n it sounds as t.
    if (s.start == 0xD00) for (size_t j = 1; j < units.size(); j++) if (Unit &u = units[j], &p = units[j - 1]; u.raw == 0xD31 && p.virama) {
        if (p.raw == 0xD31) p.base.text = u.base.text = "t"; else if (p.raw == 0xD28) u.base.text = "t";
    }
    // Tamil writes voiced and unvoiced sounds with one letter; the neighbours decide.
    if (s.start == 0xB80) for (size_t j = 1; j < units.size(); j++) {
        Unit& u = units[j]; Unit& p = units[j - 1];
        if (u.vowel || u.virama) continue;
        const bool open = !p.virama && p.hasVowel(), nasal = p.virama && oneOf(p.raw, U"ஙஞணநமன");
        if (u.raw == 0xBB1 && p.virama && p.raw == 0xBB1) { p.base.text = "t"; u.base.text = "r"; }
        else if (u.raw == 0xBB1 && p.virama && p.raw == 0xBA9) u.base.text = "dr";
        else if (!open && !nasal) continue;
        else if (u.raw == 0xB95) { u.base.text = "g"; if (p.raw == 0xB99 && nasal) p.base.text = "n"; }
        else if (u.raw == 0xB9A) { u.base.text = nasal ? "j" : "s"; if (nasal) p.base.text = "n"; }
        else if (u.raw == 0xB9F) u.base.text = "d";
        else if (u.raw == 0xBA4) u.base.text = "dh";
        else if (u.raw == 0xBAA) u.base.text = "b";
    }
    for (auto& u : units) {
        if (u.keep) u.base.text += 'a';
        out.push_back(std::move(u.base));
        if (u.explicitMatra) out.push_back(std::move(u.matra));
        for (auto& m : u.modifiers) out.push_back(std::move(m));
    }
}
#ifdef __APPLE__
bool member(CFCharacterSetPredefinedSet set, UChar32 ch) { return CFCharacterSetIsLongCharacterMember(CFCharacterSetGetPredefined(set), UTF32Char(ch)); }
bool mark(UChar32 ch) { return member(kCFCharacterSetNonBase, ch); }
bool native(UChar32 ch) {
    return ch >= 0x370 && member(kCFCharacterSetLetter, ch) && !(ch >= 0x1D00 && ch < 0x1F00) && !(ch >= 0x2C60 && ch < 0x2C80)
        && !(ch >= 0xA720 && ch < 0xA800) && !(ch >= 0xAB30 && ch < 0xAB70) && !(ch >= 0xFF21 && ch < 0xFF5B);
}
std::string toLatin(const std::string& source, bool plain = true) {
    CFStringRef in = CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8*>(source.data()), CFIndex(source.size()), kCFStringEncodingUTF8, false);
    if (!in) return source;
    CFMutableStringRef text = CFStringCreateMutableCopy(nullptr, 0, in);
    CFRelease(in);
    CFStringTransform(text, nullptr, kCFStringTransformToLatin, false);
    if (plain) CFStringTransform(text, nullptr, kCFStringTransformStripCombiningMarks, false);
    std::string out(size_t(CFStringGetMaximumSizeForEncoding(CFStringGetLength(text), kCFStringEncodingUTF8)) + 1, 0);
    CFStringGetCString(text, out.data(), CFIndex(out.size()), kCFStringEncodingUTF8);
    CFRelease(text);
    out.resize(std::char_traits<char>::length(out.c_str()));
    return out;
}
#else
bool mark(UChar32 ch) { return u_charType(ch) == U_NON_SPACING_MARK; }
bool native(UChar32 ch) {
    UErrorCode ec = U_ZERO_ERROR;
    auto script = uscript_getScript(ch, &ec);
    return U_SUCCESS(ec) && script != USCRIPT_LATIN && script != USCRIPT_COMMON
         && script != USCRIPT_INHERITED && script != USCRIPT_UNKNOWN;
}
std::string toLatin(const std::string& source, bool plain = true) {
    // One engine per worker thread, never touched by the renderer.
    struct Close { void operator()(void** t) const { utrans_close(t); } };
    auto open = [](const char16_t* id) {
        UErrorCode ec = U_ZERO_ERROR;
        return std::unique_ptr<void*, Close>(reinterpret_cast<void**>(utrans_openU(id, -1, UTRANS_FORWARD, nullptr, 0, nullptr, &ec)));
    };
    thread_local const auto accented = open(u"Any-Latin"), bare = open(u"Any-Latin; NFD; [:Mn:] Remove; NFC; Latin-ASCII; [\\u0027\\u0060] Remove");
    auto& engine = plain ? bare : accented;
    if (!engine) return source;
    std::u16string t;
    for (UChar32 c : decode(source)) if (c < 0x10000) t += char16_t(c); else { t += char16_t(0xD7C0 + (c >> 10)); t += char16_t(0xDC00 | (c & 0x3FF)); }
    int32_t length = int32_t(t.size()), limit = length;
    const int32_t room = length * 8 + 64;
    t.resize(size_t(room));
    UErrorCode ec = U_ZERO_ERROR;
    utrans_transUChars(reinterpret_cast<UTransliterator*>(engine.get()), reinterpret_cast<UChar*>(t.data()), &length, room, 0, &limit, &ec);
    if (U_FAILURE(ec)) return source;
    std::string out;
    for (int32_t i = 0; i < length; i++) {
        UChar32 c = t[size_t(i)];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < length) c = ((c - 0xD7C0) << 10) + (t[size_t(++i)] - 0xDC00);
        out += utf8(c);
    }
    return out;
}
#endif
#include "scripts.inc"
bool han(UChar32 c) { return (c >= 0x3400 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0x20000 && c < 0x32000); }
}
std::vector<std::string> romanize_segments(const std::vector<std::string>& segments,
                                           std::string_view language) {
    std::vector<Character> chars;
    bool indic = false;
    for (size_t i = 0; i < segments.size(); ++i) {
        for (auto ch : decode(segments[i])) {
            chars.push_back({ch, i});
            indic |= (ch >= 0x900 && ch <= 0xdff);
        }
    }
    std::vector<Token> out;
    bool hindi = language.empty() || language == "hi" || language.starts_with("hi-");
    for (size_t i = 0; i < chars.size();) {
        auto ch = chars[i].ch;
        const Script* s = scriptFor(ch);
        if (s && wordChar(ch, *s)) {
            size_t start = i++;
            while (i < chars.size() &&
                   (wordChar(chars[i].ch, *s) || (joiner(chars[i].ch)
                     && i+1 < chars.size() && wordChar(chars[i+1].ch, *s)))) ++i;
            indicWord({chars.begin()+long(start), chars.begin()+long(i)}, *s, hindi, out);
        } else if (hangul(ch) || kanaChar(ch) || cyrillic(ch) || greek(ch) || thai(ch)) {
            bool (*same)(UChar32) = hangul(ch) ? hangul : kanaChar(ch) ? kanaChar : cyrillic(ch) ? cyrillic : greek(ch) ? greek : thai;
            Run run;
            while (i < chars.size() && same(chars[i].ch)) run.push_back(chars[i++]);
            if (same == hangul) korean(run, out); else if (same == kanaChar) japanese(run, out); else if (same == cyrillic) cyrillicWord(run, language, out); else if (same == greek) greekWord(run, out); else thaiRun(run, out);
        } else if (!s && native(ch)) {
            // Transliterate contiguous text within a timed fragment. This preserves timestamps.
            size_t seg = chars[i].segment;
            std::string run;
            do { run += utf8(chars[i++].ch); }
            while (i < chars.size() && chars[i].segment == seg &&
                   !scriptFor(chars[i].ch) && han(chars[i].ch) == han(ch) && !kanaChar(chars[i].ch) && (native(chars[i].ch) ||
                   mark(chars[i].ch)));
            std::string latin = toLatin(run, !han(ch)); // tone marks are part of pinyin
            if (!han(ch)) {
                std::string clean;
                bool readable = true;
                for (UChar32 c : decode(latin)) {
                    if (c == 0x1DD) clean += 'e';
                    else if (c == 0x25CC || (c >= 0x2B0 && c < 0x300)) continue;
                    else { readable &= !native(c); clean += utf8(c); }
                }
                latin = readable ? clean : run; // the original beats half a word
            } else if (i < chars.size() && han(chars[i].ch)) latin += ' ';
            out.push_back({latin, seg});
        } else {
            out.push_back({utf8(ch), chars[i].segment});
            ++i;
        }
    }
    std::vector<std::string> result(segments.size());
    enum { Start, Bracket, Done } state = Start;
    for (auto& token : out) {
        if (indic) for (char& c : token.text) {
            if (c == '\n') { state = Start; continue; }
            if (state == Done) continue;
            if (state == Bracket) { if (c == ']') state = Start; continue; }
            if (c == '[') state = Bracket;
            else if (c != ' ' && c != '\t' && c != '\r') {
                if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
                state = Done;
            }
        }
        result[token.segment] += token.text;
    }
    return result;
}
std::string romanize(std::string_view text, std::string_view language) {
    return romanize_segments({std::string(text)}, language).front();
}
}
