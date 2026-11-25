#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cygnus {

enum class Source {
    C,
    Posix,
    Cpp,
};

inline std::string_view source_to_string(Source source) noexcept {
    switch (source) {
        case Source::C:     return "c";
        case Source::Posix: return "posix";
        case Source::Cpp:   return "cpp";
    }
    return "c";
}

inline std::optional<Source> parse_source(std::string_view text) {
    std::string lower(text);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (lower == "c") return Source::C;
    if (lower == "posix") return Source::Posix;
    if (lower == "cpp" || lower == "c++") return Source::Cpp;
    return std::nullopt;
}

struct Symbol {
    int64_t id = 0;
    std::string name;
    Source source = Source::C;
    std::string header;
    std::string synopsis;
    std::string summary;
    std::string description;
    std::string parameters;
    std::string return_value;
    std::string errors;
    std::vector<std::string> see_also;
    std::string standard;
    std::string section;
};

struct SearchHit {
    int64_t id = 0;
    std::string name;
    Source source = Source::C;
    std::string header;
    std::string summary;
    std::string section;
    double score = 0.0;
};

struct SymbolEntry {
    int64_t id = 0;
    std::string name;
    Source source = Source::C;
    std::string header;
    std::string summary;
};

} // namespace cygnus
