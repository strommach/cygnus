#include "render.hpp"

#include <json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <unistd.h>

namespace cygnus {

namespace {

struct Palette {
    const char* reset   = "";
    const char* bold    = "";
    const char* dim     = "";
    const char* cyan    = "";
    const char* green   = "";
    const char* yellow  = "";
    const char* magenta = "";
};

Palette make_palette(bool color) noexcept {
    if (!color) return {};
    return Palette{
        "\033[0m",
        "\033[1m",
        "\033[2m",
        "\033[1;36m",
        "\033[32m",
        "\033[33m",
        "\033[35m",
    };
}

std::string to_upper(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
    return out;
}

std::string indent_lines(std::string_view text, const std::string& prefix = "    ") {
    std::ostringstream out;
    size_t start = 0;
    while (start <= text.size()) {
        size_t nl = text.find('\n', start);
        std::string_view line = (nl == std::string_view::npos)
            ? text.substr(start)
            : text.substr(start, nl - start);
        if (!line.empty()) {
            out << prefix << line;
        }
        if (nl == std::string_view::npos) break;
        out << '\n';
        start = nl + 1;
    }
    return out.str();
}

std::string truncate_one_line(std::string_view text, size_t max_len = 88) {
    std::string flat;
    flat.reserve(std::min(text.size(), max_len + 4));
    bool prev_space = false;
    for (unsigned char ch : text) {
        if (std::isspace(ch)) {
            if (!flat.empty() && !prev_space) {
                flat.push_back(' ');
                prev_space = true;
            }
        } else {
            flat.push_back(static_cast<char>(ch));
            prev_space = false;
        }
        if (flat.size() > max_len) break;
    }
    if (!flat.empty() && flat.back() == ' ') flat.pop_back();
    if (flat.size() > max_len) {
        flat.resize(max_len - 3);
        while (!flat.empty() && flat.back() == ' ') flat.pop_back();
        flat += "...";
    }
    return flat;
}

std::string source_label(Source s) {
    switch (s) {
        case Source::C:     return "C Standard Library";
        case Source::Posix: return "POSIX Programmer's Manual";
        case Source::Cpp:   return "C++ Standard Library";
    }
    return "";
}

std::string render_alternatives_hint(const std::vector<Symbol>& matches, const Palette& pal) {
    if (matches.size() <= 1) return {};
    std::ostringstream out;
    out << "\n" << pal.dim << "Also available in: ";
    for (size_t i = 1; i < matches.size(); ++i) {
        if (i > 1) out << ", ";
        out << "--" << source_to_string(matches[i].source) << " (" << matches[i].name << ")";
    }
    out << pal.reset << "\n";
    return out.str();
}

nlohmann::json symbol_to_json(const Symbol& sym) {
    nlohmann::json j = {
        {"name", sym.name},
        {"source", source_to_string(sym.source)},
        {"header", sym.header},
        {"synopsis", sym.synopsis},
        {"summary", sym.summary},
        {"description", sym.description},
        {"parameters", sym.parameters},
        {"return_value", sym.return_value},
        {"errors", sym.errors},
        {"see_also", sym.see_also},
        {"standard", sym.standard},
        {"section", sym.section},
    };
    return j;
}

std::string render_short(const std::vector<Symbol>& matches, const Palette& pal) {
    const Symbol& sym = matches[0];
    std::ostringstream out;

    out << pal.cyan << sym.name << pal.reset << " "
        << pal.green << "[" << source_to_string(sym.source) << "]" << pal.reset;
    if (!sym.standard.empty()) {
        out << " " << pal.dim << "(" << sym.standard << ")" << pal.reset;
    }
    out << "\n\n";

    if (!sym.header.empty()) {
        out << pal.bold << "Header:" << pal.reset << "\n"
            << "    " << pal.green << sym.header << pal.reset << "\n\n";
    }

    if (!sym.synopsis.empty()) {
        out << pal.bold << "Synopsis:" << pal.reset << "\n"
            << indent_lines(sym.synopsis) << "\n\n";
    }

    if (!sym.summary.empty()) {
        out << sym.summary << "\n";
    }

    out << render_alternatives_hint(matches, pal);
    return out.str();
}

std::string render_man(const std::vector<Symbol>& matches, const Palette& pal) {
    const Symbol& sym = matches[0];
    std::ostringstream out;

    std::string sec_tag = !sym.section.empty() ? sym.section : std::string(source_to_string(sym.source));
    std::string title = to_upper(sym.name) + "(" + sec_tag + ")";
    std::string center = source_label(sym.source);
    if (!sym.standard.empty()) {
        center += " (" + sym.standard + ")";
    }

    // Man-page style top header line
    constexpr size_t kWidth = 80;
    size_t content_len = title.size() * 2 + center.size();
    if (content_len + 4 <= kWidth) {
        size_t total_pad = kWidth - content_len;
        size_t left_pad = total_pad / 2;
        size_t right_pad = total_pad - left_pad;
        out << pal.cyan << title << pal.reset
            << std::string(left_pad, ' ')
            << pal.dim << center << pal.reset
            << std::string(right_pad, ' ')
            << pal.cyan << title << pal.reset << "\n\n";
    } else {
        out << pal.cyan << title << pal.reset << "  "
            << pal.dim << center << pal.reset << "\n\n";
    }

    // NAME
    out << pal.bold << "NAME" << pal.reset << "\n"
        << "    " << pal.cyan << sym.name << pal.reset;
    if (!sym.summary.empty()) {
        out << " - " << sym.summary;
    }
    out << "\n\n";

    // HEADER
    if (!sym.header.empty()) {
        out << pal.bold << "HEADER" << pal.reset << "\n"
            << "    " << pal.green << sym.header << pal.reset << "\n\n";
    }

    // SYNOPSIS
    if (!sym.synopsis.empty()) {
        out << pal.bold << "SYNOPSIS" << pal.reset << "\n"
            << indent_lines(sym.synopsis) << "\n\n";
    }

    // DESCRIPTION
    if (!sym.description.empty()) {
        out << pal.bold << "DESCRIPTION" << pal.reset << "\n"
            << indent_lines(sym.description) << "\n\n";
    }

    // PARAMETERS
    if (!sym.parameters.empty()) {
        out << pal.bold << "PARAMETERS" << pal.reset << "\n"
            << indent_lines(sym.parameters) << "\n\n";
    }

    // RETURN VALUE
    if (!sym.return_value.empty()) {
        out << pal.bold << "RETURN VALUE" << pal.reset << "\n"
            << indent_lines(sym.return_value) << "\n\n";
    }

    // ERRORS / EXCEPTIONS
    if (!sym.errors.empty()) {
        const char* heading = (sym.source == Source::Cpp) ? "EXCEPTIONS" : "ERRORS";
        out << pal.bold << heading << pal.reset << "\n"
            << indent_lines(sym.errors) << "\n\n";
    }

    // SEE ALSO
    if (!sym.see_also.empty()) {
        out << pal.bold << "SEE ALSO" << pal.reset << "\n    ";
        for (size_t i = 0; i < sym.see_also.size(); ++i) {
            if (i > 0) out << ", ";
            out << sym.see_also[i];
        }
        out << "\n";
    }

    out << render_alternatives_hint(matches, pal);
    return out.str();
}

} // namespace

bool should_use_color(bool force_plain) noexcept {
    if (force_plain) return false;
    if (const char* no_color = std::getenv("NO_COLOR"); no_color && no_color[0] != '\0') {
        return false;
    }
    if (const char* term = std::getenv("TERM"); term && std::string_view(term) == "dumb") {
        return false;
    }
    return isatty(STDOUT_FILENO) == 1;
}

std::string render_lookup(const std::vector<Symbol>& matches, const RenderConfig& cfg) {
    if (matches.empty()) return {};

    if (cfg.format == OutputFormat::Json) {
        nlohmann::json obj = symbol_to_json(matches[0]);
        if (matches.size() > 1) {
            nlohmann::json alts = nlohmann::json::array();
            for (size_t i = 1; i < matches.size(); ++i) {
                alts.push_back({
                    {"name", matches[i].name},
                    {"source", source_to_string(matches[i].source)},
                    {"header", matches[i].header},
                });
            }
            obj["alternatives"] = std::move(alts);
        }
        return obj.dump(2) + "\n";
    }

    Palette pal = make_palette(cfg.color);
    if (cfg.format == OutputFormat::Short) {
        return render_short(matches, pal);
    }
    return render_man(matches, pal);
}

std::string render_not_found(std::string_view query,
                             const std::vector<SearchHit>& suggestions,
                             const RenderConfig& cfg) {
    if (cfg.format == OutputFormat::Json) {
        nlohmann::json j = {
            {"error", "not_found"},
            {"query", std::string(query)},
            {"suggestions", nlohmann::json::array()},
        };
        for (const auto& s : suggestions) {
            j["suggestions"].push_back({
                {"name", s.name},
                {"source", source_to_string(s.source)},
                {"header", s.header},
                {"summary", s.summary},
            });
        }
        return j.dump(2) + "\n";
    }

    Palette pal = make_palette(cfg.color);
    std::ostringstream out;
    out << "cygnus: no documentation found for '" << query << "'\n";
    if (!suggestions.empty()) {
        out << "\n" << pal.yellow << "Did you mean:" << pal.reset << "\n";
        for (const auto& s : suggestions) {
            out << "  " << pal.cyan << s.name << pal.reset << " "
                << pal.green << "[" << source_to_string(s.source) << "]" << pal.reset;
            if (!s.header.empty()) {
                out << " " << pal.dim << s.header << pal.reset;
            }
            if (!s.summary.empty()) {
                out << " - " << truncate_one_line(s.summary, 72);
            }
            out << "\n";
        }
    }
    return out.str();
}

std::string render_search(const std::vector<SearchHit>& hits, const RenderConfig& cfg) {
    if (cfg.format == OutputFormat::Json) {
        nlohmann::json arr = nlohmann::json::array();
        for (const auto& h : hits) {
            arr.push_back({
                {"name", h.name},
                {"source", source_to_string(h.source)},
                {"header", h.header},
                {"summary", h.summary},
                {"score", h.score},
            });
        }
        return arr.dump(2) + "\n";
    }

    Palette pal = make_palette(cfg.color);
    std::ostringstream out;

    size_t max_name = 0;
    for (const auto& h : hits) {
        max_name = std::max(max_name, std::min<size_t>(h.name.size(), 30));
    }

    for (const auto& h : hits) {
        out << pal.cyan << h.name << pal.reset;
        if (h.name.size() < max_name) {
            out << std::string(max_name - h.name.size(), ' ');
        }
        out << "  " << pal.green << "[" << source_to_string(h.source) << "]" << pal.reset;
        if (!h.header.empty()) {
            out << " " << pal.dim << h.header << pal.reset;
        }
        if (!h.summary.empty()) {
            out << " - " << truncate_one_line(h.summary, 72);
        }
        out << "\n";
    }
    return out.str();
}

std::string render_list(const std::vector<SymbolEntry>& entries,
                        int limit,
                        const RenderConfig& cfg) {
    size_t count = std::min(entries.size(), static_cast<size_t>(std::max(0, limit)));

    if (cfg.format == OutputFormat::Json) {
        nlohmann::json arr = nlohmann::json::array();
        for (size_t i = 0; i < count; ++i) {
            arr.push_back({
                {"name", entries[i].name},
                {"source", source_to_string(entries[i].source)},
                {"header", entries[i].header},
                {"summary", entries[i].summary},
            });
        }
        return arr.dump(2) + "\n";
    }

    Palette pal = make_palette(cfg.color);
    std::ostringstream out;
    size_t max_name = 0;
    for (size_t i = 0; i < count; ++i) {
        max_name = std::max(max_name, std::min<size_t>(entries[i].name.size(), 30));
    }

    for (size_t i = 0; i < count; ++i) {
        const auto& e = entries[i];
        out << pal.cyan << e.name << pal.reset;
        if (e.name.size() < max_name) {
            out << std::string(max_name - e.name.size(), ' ');
        }
        out << "  " << pal.green << "[" << source_to_string(e.source) << "]" << pal.reset;
        if (!e.header.empty()) {
            out << " " << pal.dim << e.header << pal.reset;
        }
        if (!e.summary.empty()) {
            out << " - " << truncate_one_line(e.summary, 68);
        }
        out << "\n";
    }
    if (entries.size() > count) {
        out << pal.dim << "Showing " << count << " of " << entries.size()
            << " symbols (use --limit <N> to see more)." << pal.reset << "\n";
    }
    return out.str();
}

} // namespace cygnus
