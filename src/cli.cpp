#include "cli.hpp"

#include <cstdlib>
#include <filesystem>
#include <sstream>

namespace cygnus {

namespace {

bool starts_with(const std::string& s, const char* prefix) {
    return s.rfind(prefix, 0) == 0;
}

void set_source(CliOptions& opts, Source src) {
    if (opts.source.has_value() && *opts.source != src) {
        throw CliError("Multiple source filters specified (--c, --posix, --cpp are mutually exclusive)");
    }
    opts.source = src;
}

int parse_positive_int(const std::string& val, const char* flag_name) {
    try {
        size_t idx = 0;
        int parsed = std::stoi(val, &idx);
        if (idx != val.size() || parsed <= 0) {
            throw CliError(std::string(flag_name) + " expects a positive integer, got '" + val + "'");
        }
        return parsed;
    } catch (const CliError&) {
        throw;
    } catch (...) {
        throw CliError(std::string(flag_name) + " expects a positive integer, got '" + val + "'");
    }
}

} // namespace

CliOptions parse_cli(int argc, const char* const* argv) {
    std::vector<std::string> args;
    args.reserve(argc > 1 ? static_cast<size_t>(argc - 1) : 0);
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }
    return parse_cli(args);
}

CliOptions parse_cli(const std::vector<std::string>& args) {
    CliOptions opts;
    if (args.empty()) {
        opts.command = Command::Help;
        return opts;
    }

    std::vector<std::string> positionals;
    bool list_requested = false;
    bool stop_flags = false;

    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];

        if (!stop_flags && arg == "--") {
            stop_flags = true;
            continue;
        }

        if (!stop_flags && !arg.empty() && arg[0] == '-') {
            if (arg == "-h" || arg == "--help") {
                opts.command = Command::Help;
                return opts;
            }
            if (arg == "-v" || arg == "--version") {
                opts.command = Command::Version;
                return opts;
            }
            if (arg == "-c" || arg == "--c") {
                set_source(opts, Source::C);
            } else if (arg == "-p" || arg == "--posix") {
                set_source(opts, Source::Posix);
            } else if (arg == "--cpp" || arg == "--c++") {
                set_source(opts, Source::Cpp);
            } else if (arg == "-s" || arg == "--short") {
                if (opts.format != OutputFormat::Json) {
                    opts.format = OutputFormat::Short;
                }
            } else if (arg == "-j" || arg == "--json") {
                opts.format = OutputFormat::Json;
            } else if (arg == "--plain" || arg == "--no-color") {
                opts.plain = true;
            } else if (arg == "--list") {
                list_requested = true;
            } else if (arg == "--db") {
                if (i + 1 >= args.size()) {
                    throw CliError("Option '--db' requires a file path");
                }
                opts.db_path = args[++i];
            } else if (starts_with(arg, "--db=")) {
                std::string val = arg.substr(5);
                if (val.empty()) {
                    throw CliError("Option '--db=' requires a non-empty file path");
                }
                opts.db_path = std::move(val);
            } else if (arg == "-n" || arg == "--limit") {
                if (i + 1 >= args.size()) {
                    throw CliError("Option '" + arg + "' requires a positive integer");
                }
                opts.limit = parse_positive_int(args[++i], arg.c_str());
            } else if (starts_with(arg, "--limit=")) {
                opts.limit = parse_positive_int(arg.substr(8), "--limit");
            } else {
                throw CliError("Unknown option: '" + arg + "' (try 'cygnus --help')");
            }
        } else {
            positionals.push_back(arg);
        }
    }

    if (list_requested) {
        if (!positionals.empty()) {
            throw CliError("Option '--list' does not accept positional arguments");
        }
        opts.command = Command::List;
        return opts;
    }

    if (positionals.empty()) {
        opts.command = Command::Help;
        return opts;
    }

    if (positionals[0] == "search") {
        if (positionals.size() < 2) {
            throw CliError("'cygnus search' requires a search query");
        }
        opts.command = Command::Search;
        std::ostringstream joined;
        for (size_t i = 1; i < positionals.size(); ++i) {
            if (i > 1) joined << ' ';
            joined << positionals[i];
        }
        opts.query = joined.str();
        return opts;
    }

    if (positionals.size() > 1) {
        throw CliError("Too many arguments for symbol lookup; use 'cygnus search <query>' for multi-word searches");
    }

    opts.command = Command::Lookup;
    opts.query = positionals[0];
    return opts;
}

std::string help_text() {
    return
        "Cygnus - Fast offline documentation lookup for C, C++, and POSIX\n"
        "\n"
        "Usage:\n"
        "  cygnus <symbol> [options]\n"
        "  cygnus search <query...> [options]\n"
        "  cygnus --list [options]\n"
        "\n"
        "Source Filters:\n"
        "  -c, --c             Filter to C standard library\n"
        "  -p, --posix         Filter to POSIX APIs\n"
        "      --cpp           Filter to C++ standard library\n"
        "\n"
        "Output Options:\n"
        "  -s, --short         Compact output (header, synopsis, summary)\n"
        "  -j, --json          Output documentation as JSON\n"
        "      --plain         Disable ANSI colors\n"
        "  -n, --limit <N>     Maximum results for search/list (default: 20)\n"
        "\n"
        "Other Options:\n"
        "      --db <path>     Path to cygnus.db (overrides CYGNUS_DB)\n"
        "      --list          List available symbols\n"
        "  -h, --help          Show this help message\n"
        "  -v, --version       Show version information\n"
        "\n"
        "Examples:\n"
        "  cygnus printf\n"
        "  cygnus pthread_create --short\n"
        "  cygnus vector --cpp\n"
        "  cygnus printf --json\n"
        "  cygnus search thread\n";
}

std::optional<std::string> resolve_db_path(const std::optional<std::string>& explicit_path) {
    namespace fs = std::filesystem;

    if (explicit_path.has_value()) {
        return *explicit_path;
    }

    if (const char* env_db = std::getenv("CYGNUS_DB"); env_db && env_db[0] != '\0') {
        return std::string(env_db);
    }

    std::vector<fs::path> candidates;
    candidates.emplace_back("cygnus.db");
    candidates.emplace_back("build/cygnus.db");

    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && xdg[0] != '\0') {
        candidates.push_back(fs::path(xdg) / "cygnus" / "cygnus.db");
    }
    if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        candidates.push_back(fs::path(home) / ".local" / "share" / "cygnus" / "cygnus.db");
    }
    candidates.emplace_back("/usr/local/share/cygnus/cygnus.db");

    for (const auto& candidate : candidates) {
        std::error_code ec;
        if (fs::is_regular_file(candidate, ec)) {
            return candidate.string();
        }
    }
    return std::nullopt;
}

} // namespace cygnus
