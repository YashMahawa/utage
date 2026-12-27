// Finding typefaces the way each system does it.
#pragma once
#include <string>
#include <vector>
namespace fontsys {
struct File { std::string path; int index = 0; std::string name; }; // name: PostScript name when the index is unknown
File match(const std::string& family, int weight);
File covering(char32_t c, int weight);     // a face that can draw c, never a colour one
std::vector<std::string> families();       // faces able to spell Latin lyrics
}
