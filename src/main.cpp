#include "cli.hpp"
#include "db.hpp"
#include "fuzzy.hpp"
#include "render.hpp"

#include <iostream>

int main(int argc, char** argv) {
    using namespace cygnus;

    CliOptions opts;
    try {
        opts = parse_cli(argc, argv);
    } catch (const CliError& err) {
        std::cerr << "cygnus: " << err.what() << "\n";
        return 2;
    }

    if (opts.command == Command::Help) {
        std::cout << help_text();
        return 0;
    }
    if (opts.command == Command::Version) {
        std::cout << "cygnus " << kVersion << "\n";
        return 0;
    }

    auto db_path = resolve_db_path(opts.db_path);
    if (!db_path.has_value()) {
        std::cerr << "cygnus: documentation database 'cygnus.db' not found.\n"
                  << "Run 'make db' to build it, or pass --db <path> / set CYGNUS_DB.\n";
        return 3;
    }

    RenderConfig render_cfg;
    render_cfg.format = opts.format;
    render_cfg.color = (opts.format != OutputFormat::Json) && should_use_color(opts.plain);

    try {
        Database db = Database::open_readonly(*db_path);

        if (opts.command == Command::Lookup) {
            auto matches = db.lookup(opts.query, opts.source);
            if (matches.empty()) {
                auto suggestions = fuzzy_rank(opts.query, db.list_symbols(opts.source), 5, 48.0);
                std::string msg = render_not_found(opts.query, suggestions, render_cfg);
                if (opts.format == OutputFormat::Json) {
                    std::cout << msg;
                } else {
                    std::cerr << msg;
                }
                return 1;
            }
            std::cout << render_lookup(matches, render_cfg);
            return 0;
        }

        if (opts.command == Command::Search) {
            auto fts_hits = db.search_fts(opts.query, opts.source, opts.limit);
            auto fuzzy_hits = fuzzy_rank(opts.query, db.list_symbols(opts.source), opts.limit, 55.0);
            auto hits = merge_search_results(fts_hits, fuzzy_hits, opts.limit);
            if (hits.empty()) {
                if (opts.format == OutputFormat::Json) {
                    std::cout << "[]\n";
                } else {
                    std::cerr << "cygnus: no matches for '" << opts.query << "'\n";
                }
                return 1;
            }
            std::cout << render_search(hits, render_cfg);
            return 0;
        }

        if (opts.command == Command::List) {
            auto entries = db.list_symbols(opts.source);
            std::cout << render_list(entries, opts.limit, render_cfg);
            return 0;
        }
    } catch (const DatabaseError& err) {
        std::cerr << "cygnus: database error: " << err.what() << "\n";
        return 3;
    }

    return 0;
}
