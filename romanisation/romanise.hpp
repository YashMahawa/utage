#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace utage {
// Use when preparing a lyric line, off the render thread. language is optional BCP-47.
std::string romanize(std::string_view text, std::string_view language = {});
// One output per input fragment. Preserves tuned Indic timing attribution.
std::vector<std::string> romanize_segments(const std::vector<std::string>& segments,
                                           std::string_view language = {});
}
