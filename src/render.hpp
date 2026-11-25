#pragma once

#include "cli.hpp"
#include "model.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace cygnus {

struct RenderConfig {
    OutputFormat format = OutputFormat::Man;
    bool color = false;
};

// Returns true when stdout is an interactive terminal and color is not disabled by --plain / NO_COLOR.
bool should_use_color(bool force_plain) noexcept;

std::string render_lookup(const std::vector<Symbol>& matches, const RenderConfig& cfg);

std::string render_not_found(std::string_view query,
                             const std::vector<SearchHit>& suggestions,
                             const RenderConfig& cfg);

std::string render_search(const std::vector<SearchHit>& hits, const RenderConfig& cfg);

std::string render_list(const std::vector<SymbolEntry>& entries,
                        int limit,
                        const RenderConfig& cfg);

} // namespace cygnus
