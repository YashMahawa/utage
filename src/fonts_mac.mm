#include "fontsys.hpp"
#import <CoreText/CoreText.h>
#import <Foundation/Foundation.h>
#include <set>
namespace fontsys {
static File fileOf(CTFontRef f) {
    File out;
    NSURL* url = CFBridgingRelease(CTFontCopyAttribute(f, kCTFontURLAttribute));
    NSString* ps = CFBridgingRelease(CTFontCopyPostScriptName(f));
    if (url.path) { out.path = url.path.UTF8String; out.name = ps.UTF8String ?: ""; }
    return out;
}
File match(const std::string& family, int) {
    @autoreleasepool {
        NSDictionary* a = @{(id)kCTFontFamilyNameAttribute: @(family.c_str())};
        CTFontDescriptorRef d = CTFontDescriptorCreateWithAttributes((CFDictionaryRef)a);
        CTFontRef f = CTFontCreateWithFontDescriptor(d, 16, nullptr);
        File out = fileOf(f);
        CFRelease(f); CFRelease(d);
        return out;
    }
}
File covering(char32_t c, int weight) {
    @autoreleasepool {
        // Newer PingFang files use an outline format only CoreText can read.
        const bool han = (c >= 0x2E80 && c < 0x3040) || (c >= 0x3400 && c < 0xA000) || (c >= 0xF900 && c < 0xFB00);
        CTFontRef base = han ? CTFontCreateWithName(weight >= 600 ? CFSTR("HiraginoSans-W6") : CFSTR("HiraginoSans-W4"), 16, nullptr) : CTFontCreateUIFontForLanguage(weight >= 600 ? kCTFontUIFontEmphasizedSystem : kCTFontUIFontSystem, 16, nullptr);
        NSString* s = [[NSString alloc] initWithBytes:&c length:4 encoding:NSUTF32LittleEndianStringEncoding];
        CTFontRef f = CTFontCreateForString(base, (CFStringRef)s, CFRangeMake(0, (CFIndex)s.length));
        File out;
        if (f && !(CTFontGetSymbolicTraits(f) & kCTFontTraitColorGlyphs)) out = fileOf(f);
        if (out.path.find("PingFang") != std::string::npos) out = match("Hiragino Sans GB", weight);
        if (f) CFRelease(f);
        CFRelease(base);
        return out;
    }
}
std::vector<std::string> families() {
    @autoreleasepool {
        std::set<std::string> names;
        for (NSString* n in (NSArray*)CFBridgingRelease(CTFontManagerCopyAvailableFontFamilyNames())) {
            if ([n hasPrefix:@"."]) continue;
            CTFontRef f = CTFontCreateWithName((CFStringRef)n, 16, nullptr);
            UniChar u[2] = {'a', 0xe9}; CGGlyph g[2];
            if (CTFontGetGlyphsForCharacters(f, u, g, 2) && !(CTFontGetSymbolicTraits(f) & kCTFontTraitColorGlyphs)) names.insert(n.UTF8String);
            CFRelease(f);
        }
        return {names.begin(), names.end()};
    }
}
}
