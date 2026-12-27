#include "romanise.hpp"
#include <cassert>
#include <iostream>

int main() {
    using utage::romanize;
    assert(romanize("hello 😌 café") == "hello 😌 café");
    assert(romanize("सत्य मंत्र") == "Satya mantra");
    assert(romanize("नमस्ते दुनिया") == "Namaste duniyaa");
    assert(romanize("मेरा दिल") == "Meraa dil");
    auto parts = utage::romanize_segments({"म", "ेरा ", "दिल"});
    assert(parts.size() == 3);
    assert(parts[0] + parts[1] + parts[2] == romanize("मेरा दिल"));
    const char* expected[][3] = {
        {"ko", "사랑해요 너를 좋아해", "saranghaeyo neoreul joahae"}, {"ko", "같이 있고 싶어 없어", "gachi itgo sipeo eopseo"}, {"ko", "한국말 설날 독립", "hangungmal seollal dongnip"},
        {"ja", "ちょっとまって", "chottomatte"}, {"ja", "パーティー", "paatii"}, {"ja", "ファイト ウィンク", "faito winku"},
        {"ru", "Я тебя люблю, что же ещё", "Ya tebya lyublyu, chto zhe yeshcho"}, {"uk", "Я тебе кохаю", "Ya tebe kokhayu"}, {"bg", "къща", "kashta"}, {"sr", "љубави", "ljubavi"},
        {"el", "ευχαριστώ και μπορώ", "efharisto ke boro"}, {"el", "παιδί Μάιος", "pedi Maios"},
        {"te", "నిన్ను నేను", "Ninnu nenu"}, {"kn", "ನಾನು ನಿನ್ನನ್ನು", "Naanu ninnannu"}, {"ml", "ഞാൻ എന്റെ", "Njaan ente"}, {"ta", "நெஞ்சம் காற்று என்று", "Nenjam kaatru endru"},
        {"si", "මම ඔයාට", "Mama oyaata"}, {"zh", "我爱你", "wǒ ài nǐ"}, {"km", "ខ្ញុំ", "ខ្ញុំ"}, {"ka", "მიყვარხარ", "miqvarkhar"}};
    for (auto& e : expected) if (auto got = romanize(e[1], e[0]); got != e[2]) { std::cerr << e[1] << ": " << got << ", expected " << e[2] << '\n'; return 1; }
    auto han = utage::romanize_segments({"我", "爱", "你"}, "zh"); assert(han[0] == "wǒ " && han[2] == "nǐ");
    auto ko = utage::romanize_segments({"좋", "아"}, "ko"); assert(ko[0] == "jo" && ko[1] == "a");
    for (auto sample : {"こんにちは", "你好", "안녕하세요", "مرحبا", "Привет", "ภาษาไทย",
                        "שלום", "Καλημέρα", "తెలుగు", "ಕನ್ನಡ", "മലയാളം"}) {
        auto text = romanize(sample);
        assert(text != sample && !text.empty());
        std::cout << sample << " → " << text << '\n';
    }
}
