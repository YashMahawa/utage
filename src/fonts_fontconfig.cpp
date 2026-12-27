#include "fontsys.hpp"
#include <fontconfig/fontconfig.h>
#include <set>
namespace fontsys {
static File fileOf(FcPattern* p) {
    File f; FcChar8* s; int i = 0;
    if (FcPatternGetString(p, FC_FILE, 0, &s) == FcResultMatch) f.path = reinterpret_cast<const char*>(s);
    if (FcPatternGetInteger(p, FC_INDEX, 0, &i) == FcResultMatch) f.index = i;
    return f;
}
File match(const std::string& family, int) {
    File f;
    FcPattern* p = FcPatternCreate();
    FcPatternAddString(p, FC_FAMILY, reinterpret_cast<const FcChar8*>(family.c_str()));
    FcConfigSubstitute(nullptr, p, FcMatchPattern);
    FcDefaultSubstitute(p);
    FcResult r;
    if (FcPattern* m = FcFontMatch(nullptr, p, &r)) { f = fileOf(m); FcPatternDestroy(m); }
    FcPatternDestroy(p);
    return f;
}
File covering(char32_t c, int weight) {
    File found;
    FcPattern* p = FcPatternCreate();
    FcCharSet* cs = FcCharSetCreate();
    FcCharSetAddChar(cs, c);
    FcPatternAddCharSet(p, FC_CHARSET, cs);
    FcPatternAddString(p, FC_FAMILY, reinterpret_cast<const FcChar8*>("sans-serif"));
    FcPatternAddInteger(p, FC_WEIGHT, FcWeightFromOpenType(weight));
    FcPatternAddBool(p, FC_SCALABLE, FcTrue);
    FcPatternAddBool(p, FC_COLOR, FcFalse);
    FcConfigSubstitute(nullptr, p, FcMatchPattern);
    FcDefaultSubstitute(p);
    FcResult r;
    if (FcFontSet* set = FcFontSort(nullptr, p, FcTrue, nullptr, &r)) {
        for (int i = 0; i < set->nfont && found.path.empty(); i++) {
            FcCharSet* have; FcBool colour = FcFalse;
            if (FcPatternGetCharSet(set->fonts[i], FC_CHARSET, 0, &have) != FcResultMatch || !FcCharSetHasChar(have, c)) continue;
            if (FcPatternGetBool(set->fonts[i], FC_COLOR, 0, &colour) == FcResultMatch && colour) continue;
            found = fileOf(set->fonts[i]);
        }
        FcFontSetDestroy(set);
    }
    FcCharSetDestroy(cs);
    FcPatternDestroy(p);
    return found;
}
std::vector<std::string> families() {
    std::set<std::string> names;
    FcPattern* p = FcPatternCreate();
    FcPatternAddBool(p, FC_SCALABLE, FcTrue);
    FcObjectSet* os = FcObjectSetBuild(FC_FAMILY, FC_CHARSET, FC_COLOR, nullptr);
    if (FcFontSet* set = FcFontList(nullptr, p, os)) {
        for (int i = 0; i < set->nfont; i++) {
            FcChar8* f; FcCharSet* cs; FcBool colour = FcFalse;
            FcPatternGetBool(set->fonts[i], FC_COLOR, 0, &colour);
            if (colour || FcPatternGetString(set->fonts[i], FC_FAMILY, 0, &f) != FcResultMatch) continue;
            if (FcPatternGetCharSet(set->fonts[i], FC_CHARSET, 0, &cs) != FcResultMatch || !FcCharSetHasChar(cs, 'a') || !FcCharSetHasChar(cs, 0xe9)) continue;
            names.insert(reinterpret_cast<const char*>(f));
        }
        FcFontSetDestroy(set);
    }
    FcObjectSetDestroy(os);
    FcPatternDestroy(p);
    return {names.begin(), names.end()};
}
}
