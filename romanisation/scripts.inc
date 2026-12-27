// Singable spellings for scripts whose standard transliteration is academic.
// Each function takes one unbroken run and keeps every sound in the timed piece it came from.
using Run = std::vector<Character>;
bool oneOf(UChar32 c, const char32_t* set) { for (; *set; set++) if (UChar32(*set) == c) return true; return false; }
bool vowelLetter(char c) { return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u'; }

// Korean: Revised Romanisation with the sound changes singers actually make.
bool hangul(UChar32 c) { return c >= 0xAC00 && c <= 0xD7A3; }
void korean(const Run& r, std::vector<Token>& out) {
    static const char* onset[] = {"g","kk","n","d","tt","r","m","b","pp","s","ss","","j","jj","ch","k","t","p","h"};
    static const char* vowel[] = {"a","ae","ya","yae","eo","e","yeo","ye","o","wa","wae","oe","yo","u","wo","we","wi","yu","eu","ui","i"};
    static const char* coda[] = {"","k","k","k","n","n","n","t","l","k","m","l","l","l","p","l","m","p","p","t","t","ng","t","t","k","t","p","t"};
    // Before a vowel the last consonant moves over: what stays, and what moves.
    static const char* stay[] = {"","","","k","","n","","","","l","l","l","l","l","l","","","","p","","","ng","","","","","",""};
    static const char* move[] = {"","g","kk","s","n","j","n","d","r","g","m","b","s","t","p","r","m","b","s","s","ss","","j","ch","k","t","p",""};
    std::string carried; bool have = false;
    for (size_t i = 0; i < r.size(); i++) {
        const int s = r[i].ch - 0xAC00, l = s / 588, v = s % 588 / 28, t = s % 28;
        std::string text = (have ? carried : onset[l]) + std::string(vowel[v]);
        have = false;
        if (t && i + 1 < r.size()) {
            const int n = r[i + 1].ch - 0xAC00, nl = n / 588, nv = n % 588 / 28;
            const std::string c = coda[t];
            const bool stop = c == "k" || c == "t" || c == "p", breath = t == 27 || t == 6 || t == 15;
            std::string keep = c; carried = onset[nl];
            if (nl == 11) { keep = stay[t]; carried = move[t]; if (nv == 20) { if (t == 7) carried = "j"; else if (t == 25 || t == 13) carried = "ch"; } }
            else if (breath && (nl == 0 || nl == 3 || nl == 12)) { keep = t == 6 ? "n" : t == 15 ? "l" : ""; carried = nl == 0 ? "k" : nl == 3 ? "t" : "ch"; }
            else if (breath && nl == 9) { keep = t == 6 ? "n" : t == 15 ? "l" : ""; carried = "ss"; }
            else if (nl == 18 && (stop || t == 5)) { keep = t == 5 ? "n" : t == 9 || t == 11 ? "l" : ""; carried = t == 22 || t == 5 ? "ch" : c == "t" && t != 27 ? "t" : c; }
            else if (nl == 2 || nl == 6 || nl == 5) {
                if (stop) keep = c == "k" ? "ng" : c == "t" ? "n" : "m";
                if (nl == 5) { if (c == "n" || c == "l") { keep = "l"; carried = "l"; } else carried = "n"; }
                if (nl == 2 && c == "l") carried = "l";
            }
            text += keep; have = true;
        } else text += coda[t];
        out.push_back({text, r[i].segment});
    }
}

// Japanese kana, Hepburn spelling. Katakana folds onto hiragana.
bool kanaChar(UChar32 c) { return (c >= 0x3041 && c <= 0x3096) || (c >= 0x30A1 && c <= 0x30FC); }
void japanese(const Run& r, std::vector<Token>& out) {
    static const char* k[] = {"a","a","i","i","u","u","e","e","o","o","ka","ga","ki","gi","ku","gu","ke","ge","ko","go","sa","za","shi","ji","su","zu","se","ze","so","zo",
        "ta","da","chi","ji","","tsu","zu","te","de","to","do","na","ni","nu","ne","no","ha","ba","pa","hi","bi","pi","fu","bu","pu","he","be","pe","ho","bo","po",
        "ma","mi","mu","me","mo","ya","ya","yu","yu","yo","yo","ra","ri","ru","re","ro","wa","wa","i","e","o","n","vu","ka","ke"};
    bool twice = false; char last = 0;
    auto say = [&](std::string t, size_t seg) {
        if (twice && !t.empty() && !vowelLetter(t[0])) t.insert(0, 1, t.compare(0, 2, "ch") ? t[0] : 't');
        twice = false; if (!t.empty()) last = t.back();
        out.push_back({std::move(t), seg});
    };
    for (size_t i = 0; i < r.size(); i++) {
        UChar32 c = r[i].ch;
        if (c == 0x30FB) { out.push_back({" ", r[i].segment}); last = 0; continue; }
        if (c == 0x30FC) { out.push_back({vowelLetter(last) ? std::string(1, last) : "", r[i].segment}); continue; }
        if (c >= 0x30A1) c -= 0x60;
        if (c > 0x3096) { out.push_back({utf8(r[i].ch), r[i].segment}); continue; }
        if (c == 0x3063) { twice = true; continue; }
        std::string t = k[c - 0x3041];
        UChar32 n = i + 1 < r.size() ? r[i + 1].ch : 0; if (n >= 0x30A1 && n < 0x30F7) n -= 0x60;
        if (oneOf(n, U"ゃゅょ") && t.size() > 1 && t.back() == 'i') { // the vowel belongs to the small letter
            t.pop_back(); const std::string y = k[n - 0x3041];
            const bool soft = t == "sh" || t == "ch" || t == "j";
            say(t, r[i].segment); say(soft ? y.substr(1) : y, r[i + 1].segment); i++; continue;
        }
        if (oneOf(n, U"ぁぃぅぇぉ") && (t == "fu" || t == "vu" || t == "u" || t == "te" || t == "de" || t == "to" || t == "do" || t == "shi" || t == "chi" || t == "ji" || t == "tsu" || t == "ku")) {
            const std::string y = k[n - 0x3041];
            if (!(t == "u" && y == "u")) { t = t == "u" ? "w" : t == "ku" ? "kw" : t.substr(0, t.size() - 1); say(t, r[i].segment); say(y, r[i + 1].segment); i++; continue; }
        }
        say(t, r[i].segment);
    }
}

bool cyrillic(UChar32 c) { return c >= 0x400 && c <= 0x4FF; }
void cyrillicWord(const Run& r, std::string_view lang, std::vector<Token>& out) {
    static const std::map<UChar32, const char*> m{{U'а',"a"},{U'б',"b"},{U'в',"v"},{U'г',"g"},{U'д',"d"},{U'е',"e"},{U'ё',"yo"},{U'ж',"zh"},{U'з',"z"},{U'и',"i"},{U'й',"y"},{U'к',"k"},{U'л',"l"},{U'м',"m"},
        {U'н',"n"},{U'о',"o"},{U'п',"p"},{U'р',"r"},{U'с',"s"},{U'т',"t"},{U'у',"u"},{U'ф',"f"},{U'х',"kh"},{U'ц',"ts"},{U'ч',"ch"},{U'ш',"sh"},{U'щ',"shch"},{U'ъ',""},{U'ы',"y"},{U'ь',""},{U'э',"e"},{U'ю',"yu"},{U'я',"ya"},
        {U'і',"i"},{U'ї',"yi"},{U'є',"ye"},{U'ґ',"g"},{U'ў',"w"},{U'ј',"j"},{U'љ',"lj"},{U'њ',"nj"},{U'ћ',"c"},{U'ђ',"dj"},{U'џ',"dz"},{U'ѓ',"gj"},{U'ќ',"kj"},{U'ѕ',"dz"},
        {U'ә',"a"},{U'ғ',"gh"},{U'қ',"q"},{U'ң',"ng"},{U'ө',"o"},{U'ұ',"u"},{U'ү',"u"},{U'һ',"h"}};
    const bool uk = lang == "uk", bg = lang == "bg", sr = lang == "sr";
    auto low = [](UChar32 c) { return c >= 0x410 && c < 0x430 ? c + 0x20 : c >= 0x400 && c < 0x410 ? c + 0x50 : c >= 0x48A && c < 0x4C0 ? c | 1 : c >= 0x4D0 ? c | 1 : c; };
    for (size_t i = 0; i < r.size(); i++) {
        const UChar32 c = low(r[i].ch), prev = i ? low(r[i - 1].ch) : 0;
        auto it = m.find(c);
        std::string t = it != m.end() ? it->second : toLatin(utf8(c));
        if (uk) { if (c == U'г') t = "h"; if (c == U'и') t = "y"; }
        if (bg) { if (c == U'ъ') t = "a"; if (c == U'щ') t = "sht"; if (c == U'х') t = "h"; }
        if (sr) { if (c == U'х') t = "h"; if (c == U'ц') t = "c"; }
        if (c == U'е' && !uk && !bg && !sr && (!prev || oneOf(prev, U"аеёиоуыэюяьъ"))) t = "ye";
        if (c == U'ё' && oneOf(prev, U"жшчщ")) t = "o";
        if (c == U'й' && prev == U'ы') t = "";
        if (r[i].ch != c && !t.empty()) t[0] = char(toupper(t[0]));
        out.push_back({t, r[i].segment});
    }
}

bool greek(UChar32 c) { return (c >= 0x386 && c <= 0x3CE) || (c >= 0x1F00 && c <= 0x1FFF); }
void greekWord(const Run& r, std::vector<Token>& out) {
    static const std::map<UChar32, const char*> m{{U'α',"a"},{U'β',"v"},{U'γ',"g"},{U'δ',"d"},{U'ε',"e"},{U'ζ',"z"},{U'η',"i"},{U'θ',"th"},{U'ι',"i"},{U'κ',"k"},{U'λ',"l"},{U'μ',"m"},{U'ν',"n"},{U'ξ',"x"},{U'ο',"o"},{U'π',"p"},{U'ρ',"r"},{U'σ',"s"},{U'ς',"s"},{U'τ',"t"},{U'υ',"i"},{U'φ',"f"},{U'χ',"h"},{U'ψ',"ps"},{U'ω',"o"}};
    struct L { UChar32 c; bool accent, split, upper; };
    auto read = [](UChar32 c) {
        L l{c, false, false, false};
        for (auto [from, to] : {std::pair{U'Ά',U'ά'},{U'Έ',U'έ'},{U'Ή',U'ή'},{U'Ί',U'ί'},{U'Ό',U'ό'},{U'Ύ',U'ύ'},{U'Ώ',U'ώ'}}) if (UChar32(from) == c) { l.c = to; l.upper = true; }
        if (c >= 0x391 && c <= 0x3AB) { l.c = c + 0x20; l.upper = true; }
        for (auto [from, to] : {std::pair{U'ά',U'α'},{U'έ',U'ε'},{U'ή',U'η'},{U'ί',U'ι'},{U'ό',U'ο'},{U'ύ',U'υ'},{U'ώ',U'ω'}}) if (UChar32(from) == l.c) { l.c = to; l.accent = true; }
        if (l.c == U'ϊ' || l.c == U'ΐ') { l.c = U'ι'; l.split = true; }
        if (l.c == U'ϋ' || l.c == U'ΰ') { l.c = U'υ'; l.split = true; }
        return l;
    };
    for (size_t i = 0; i < r.size(); i++) {
        const L a = read(r[i].ch), b = i + 1 < r.size() ? read(r[i + 1].ch) : L{};
        std::string t; bool two = true;
        const bool joins = !a.accent && !b.split;
        if (joins && a.c == U'ο' && b.c == U'υ') t = "ou";
        else if (joins && b.c == U'ι' && (a.c == U'ε' || a.c == U'ο' || a.c == U'υ')) t = "i";
        else if (joins && b.c == U'ι' && a.c == U'α') t = "e";
        else if (joins && b.c == U'υ' && (a.c == U'α' || a.c == U'ε')) {
            const UChar32 n = i + 2 < r.size() ? read(r[i + 2].ch).c : 0;
            t = std::string(a.c == U'α' ? "a" : "e") + (!n || oneOf(n, U"θκξπσςτφχψ") ? "f" : "v");
        } else if (a.c == U'μ' && b.c == U'π') t = i ? "mb" : "b";
        else if (a.c == U'ν' && b.c == U'τ') t = i ? "nt" : "d";
        else if (a.c == U'γ' && (b.c == U'κ' || b.c == U'γ')) t = i ? "ng" : "g";
        else { two = false; auto it = m.find(a.c); t = it != m.end() ? it->second : toLatin(utf8(a.c)); }
        if (a.upper && !t.empty()) t[0] = char(toupper(t[0]));
        out.push_back({t, r[i].segment});
        if (two) i++;
    }
}

// Thai is written without spaces and with vowels around their consonant. Words come from the
// system's dictionary, then each is read syllable by syllable in the official (RTGS) spelling.
bool thai(UChar32 c) { return c >= 0xE01 && c <= 0xE4E; }
void thaiWord(const Run& in, std::vector<Token>& out) {
    static const char* first[] = {"k","kh","kh","kh","kh","kh","ng","ch","ch","ch","s","ch","y","d","t","th","th","th","n","d","t","th","th","th","n","b","p","ph","f","ph","f","ph","m","y","r","rue","l","lue","w","s","s","s","h","l","","h"};
    static const char* last[] = {"k","k","k","k","k","k","ng","t","t","t","t","t","n","t","t","t","t","t","n","t","t","t","t","t","n","p","p","p","p","p","p","p","m","i","n","","n","","o","t","t","t","","n","",""};
    Run r; // tone marks do not change the letters; a silenced consonant is not spoken
    for (auto& c : in) {
        if (c.ch == 0xE4C) { if (!r.empty() && r.back().ch >= 0xE34 && r.back().ch <= 0xE39) r.pop_back(); if (!r.empty()) r.pop_back(); }
        else if (c.ch < 0xE47 || c.ch == 0xE47) r.push_back(c);
    }
    auto at = [&](size_t i) { return i < r.size() ? r[i].ch : 0; };
    auto cons = [](UChar32 c) { return c >= 0xE01 && c <= 0xE2E && c != 0xE24 && c != 0xE26; };
    auto mark = [](UChar32 c) { return (c >= 0xE30 && c <= 0xE39) || c == 0xE45 || c == 0xE47; };
    size_t i = 0;
    while (i < r.size()) {
        const size_t seg = r[i].segment;
        UChar32 lead = 0;
        if (at(i) >= 0xE40 && at(i) <= 0xE44) lead = at(i++);
        if (!cons(at(i))) { if (at(i) == 0xE24) out.push_back({"rue", seg}); else if (at(i) && at(i) != 0xE46) out.push_back({"", seg}); if (at(i)) i++; continue; }
        const UChar32 c = at(i++);
        std::string t = first[c - 0xE01];
        const UChar32 n = at(i);
        if (c == 0xE2B && oneOf(n, U"งญนมยรลว") && (mark(at(i + 1)) || cons(at(i + 1)) || lead)) { t = first[n - 0xE01]; i++; } // leading silent h
        else if (c == 0xE2D && n == 0xE22 && (mark(at(i + 1)) || lead)) { t = "y"; i++; }
        else if (c == 0xE17 && n == 0xE23 && mark(at(i + 1))) { t = "s"; i++; }
        else if (c == 0xE08 && n == 0xE23 && mark(at(i + 1))) i++;
        else if (oneOf(c, U"กขคตปผพ") && oneOf(n, U"รลว") && ((mark(at(i + 1)) && !(n == 0xE27 && at(i + 1) == 0xE30)) || (lead && (cons(at(i + 1)) || lead >= 0xE43)) || (n != 0xE27 && cons(at(i + 1)) && !mark(at(i + 2))))) { t += first[n - 0xE01]; i++; }
        std::string v; bool closed = false;
        const UChar32 a = at(i), b = at(i + 1);
        if (lead == 0xE40) {
            if (a == 0xE35 && b == 0xE22) { v = "ia"; i += 2; }
            else if (a == 0xE37 && b == 0xE2D) { v = "uea"; i += 2; }
            else if (a == 0xE34) { v = "oe"; i++; }
            else if (a == 0xE2D) { v = "oe"; i++; if (at(i) == 0xE30) i++; }
            else if (a == 0xE32) { v = "ao"; i++; closed = true; if (at(i) == 0xE30) { v = "o"; i++; } }
            else if (a == 0xE22 && !mark(b)) { v = "oei"; i++; closed = true; }
            else { v = "e"; if (a == 0xE47 || a == 0xE30) i++; }
        } else if (lead == 0xE41) { v = "ae"; if (a == 0xE47 || a == 0xE30) i++; }
        else if (lead == 0xE42) { v = "o"; if (a == 0xE30) i++; }
        else if (lead) { v = "ai"; closed = true; if (lead == 0xE44 && a == 0xE22) i++; }
        else if (a == 0xE31 && b == 0xE27) { v = "ua"; i += 2; if (at(i) == 0xE30) i++; }
        else if (a == 0xE31) { v = "a"; i++; }
        else if (a == 0xE30) { v = "a"; i++; closed = true; }
        else if (a == 0xE32 || a == 0xE45) { v = "a"; i++; }
        else if (a == 0xE33) { v = "am"; i++; closed = true; }
        else if (a == 0xE34 || a == 0xE35) { v = "i"; i++; }
        else if (a == 0xE36 || a == 0xE37) { v = "ue"; i++; if (a == 0xE37 && at(i) == 0xE2D) i++; }
        else if (a == 0xE38 || a == 0xE39) { v = "u"; i++; }
        else if (a == 0xE47) { v = "o"; i++; if (at(i) == 0xE2D) i++; else closed = true; }
        else if (a == 0xE2D && !mark(b)) { v = "o"; i++; }
        else if (a == 0xE27 && cons(b) && !mark(at(i + 2))) { v = "ua"; i++; }
        else if (a == 0xE23 && b == 0xE23) { v = "a"; i++; if (!cons(at(i + 1))) { t += "an"; v.clear(); i++; closed = true; } else i++; }
        else if (cons(a) && !mark(b)) v = "o";
        else { v = "a"; closed = true; }
        if (!closed && cons(at(i)) && at(i) != 0xE2D && at(i) != 0xE2B && !mark(at(i + 1))) {
            std::string f = last[at(i) - 0xE01];
            if (at(i) == 0xE27 && v == "i") f = "o";
            v += f; i++;
        }
        out.push_back({t + v, seg});
    }
}
void thaiRun(const Run& r, std::vector<Token>& out) {
    std::vector<size_t> cuts{0};
#ifndef __APPLE__
    std::u16string t; for (auto& c : r) t += char16_t(c.ch);
    UErrorCode ec = U_ZERO_ERROR;
    if (UBreakIterator* w = ubrk_open(UBRK_WORD, "th", reinterpret_cast<const UChar*>(t.data()), int32_t(t.size()), &ec); w && U_SUCCESS(ec)) {
        for (int32_t p = ubrk_next(w); p != UBRK_DONE; p = ubrk_next(w)) if (size_t(p) < r.size()) cuts.push_back(size_t(p));
        ubrk_close(w);
    }
#endif
    cuts.push_back(r.size());
    for (size_t i = 0; i + 1 < cuts.size(); i++) {
        if (i) out.push_back({" ", r[cuts[i]].segment});
        thaiWord({r.begin() + long(cuts[i]), r.begin() + long(cuts[i + 1])}, out);
    }
}
