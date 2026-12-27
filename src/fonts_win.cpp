#include "fontsys.hpp"
#include "win.hpp"
#include <dwrite_2.h>
#include <set>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
namespace fontsys {
static IDWriteFactory2* factory() {
    static ComPtr<IDWriteFactory2> f = [] { ComPtr<IDWriteFactory2> p; DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory2), reinterpret_cast<IUnknown**>(p.GetAddressOf())); return p; }();
    return f.Get();
}
static File fileOf(IDWriteFont* font) {
    File out;
    ComPtr<IDWriteFontFace> face;
    if (!font || FAILED(font->CreateFontFace(&face))) return out;
    ComPtr<IDWriteFontFace2> two;
    if (SUCCEEDED(face.As(&two)) && two->IsColorFont()) return out;
    UINT32 n = 1;
    ComPtr<IDWriteFontFile> file;
    if (FAILED(face->GetFiles(&n, &file))) return out;
    const void* key; UINT32 size;
    ComPtr<IDWriteFontFileLoader> loader; ComPtr<IDWriteLocalFontFileLoader> local;
    if (FAILED(file->GetReferenceKey(&key, &size)) || FAILED(file->GetLoader(&loader)) || FAILED(loader.As(&local))) return out;
    UINT32 len = 0;
    local->GetFilePathLengthFromKey(key, size, &len);
    std::wstring path(len + 1, 0);
    if (FAILED(local->GetFilePathFromKey(key, size, path.data(), len + 1))) return out;
    path.resize(len);
    out.path = narrow(path); out.index = int(face->GetIndex());
    return out;
}
File match(const std::string& family, int weight) {
    ComPtr<IDWriteFontCollection> all; UINT32 i = 0; BOOL has = FALSE;
    ComPtr<IDWriteFontFamily> fam; ComPtr<IDWriteFont> font;
    if (!factory() || FAILED(factory()->GetSystemFontCollection(&all)) || FAILED(all->FindFamilyName(wide(family).c_str(), &i, &has)) || !has) return {};
    all->GetFontFamily(i, &fam);
    fam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT(weight), DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font);
    return fileOf(font.Get());
}
// The smallest text source the fallback API accepts.
struct Source final : IDWriteTextAnalysisSource {
    std::wstring s;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** o) override { if (id == __uuidof(IUnknown) || id == __uuidof(IDWriteTextAnalysisSource)) { *o = this; return S_OK; } *o = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE GetTextAtPosition(UINT32 p, const WCHAR** t, UINT32* n) override { const bool in = p < s.size(); *t = in ? s.data() + p : nullptr; *n = in ? UINT32(s.size() - p) : 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetTextBeforePosition(UINT32 p, const WCHAR** t, UINT32* n) override { *t = p ? s.data() : nullptr; *n = p; return S_OK; }
    DWRITE_READING_DIRECTION STDMETHODCALLTYPE GetParagraphReadingDirection() override { return DWRITE_READING_DIRECTION_LEFT_TO_RIGHT; }
    HRESULT STDMETHODCALLTYPE GetLocaleName(UINT32, UINT32* n, const WCHAR** l) override { *n = UINT32(s.size()); *l = L""; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetNumberSubstitution(UINT32, UINT32* n, IDWriteNumberSubstitution** o) override { *n = UINT32(s.size()); *o = nullptr; return S_OK; }
};
File covering(char32_t c, int weight) {
    ComPtr<IDWriteFontFallback> fb;
    if (!factory() || FAILED(factory()->GetSystemFontFallback(&fb))) return {};
    Source src;
    if (c < 0x10000) src.s = wchar_t(c); else { src.s += wchar_t(0xD7C0 + (c >> 10)); src.s += wchar_t(0xDC00 | (c & 0x3FF)); }
    UINT32 n = 0; float scale = 1; ComPtr<IDWriteFont> font;
    if (FAILED(fb->MapCharacters(&src, 0, UINT32(src.s.size()), nullptr, L"Segoe UI", DWRITE_FONT_WEIGHT(weight), DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, &n, &font, &scale))) return {};
    return fileOf(font.Get());
}
std::vector<std::string> families() {
    std::set<std::string> names;
    ComPtr<IDWriteFontCollection> all;
    if (!factory() || FAILED(factory()->GetSystemFontCollection(&all))) return {};
    for (UINT32 i = 0; i < all->GetFontFamilyCount(); i++) {
        ComPtr<IDWriteFontFamily> fam; ComPtr<IDWriteFont> font; ComPtr<IDWriteLocalizedStrings> str;
        BOOL a = FALSE, e = FALSE;
        if (FAILED(all->GetFontFamily(i, &fam)) || FAILED(fam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font))) continue;
        font->HasCharacter('a', &a); font->HasCharacter(0xe9, &e);
        if (!a || !e || font->IsSymbolFont() || FAILED(fam->GetFamilyNames(&str))) continue;
        UINT32 at = 0, len = 0; BOOL has = FALSE;
        str->FindLocaleName(L"en-us", &at, &has);
        if (!has) at = 0;
        str->GetStringLength(at, &len);
        std::wstring w(len + 1, 0);
        str->GetString(at, w.data(), len + 1);
        w.resize(len);
        names.insert(narrow(w));
    }
    return {names.begin(), names.end()};
}
}
