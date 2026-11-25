#include "cli.hpp"
#include "db.hpp"
#include "fuzzy.hpp"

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

    try {
        Database db = Database::open_readonly(*db_path);

        if (opts.command == Command::Lookup) {
            auto matches = db.lookup(opts.query, opts.source);
            if (matches.empty()) {
                std::cerr << "cygnus: no documentation found for '" << opts.query << "'\n";
                auto suggestions = fuzzy_rank(opts.query, db.list_symbols(opts.source), 5, 48.0);
                if (!suggestions.empty()) {
                    std::cerr << "\nDid you mean:\n";
                    for (const auto& s : suggestions) {
                        std::cerr << "  " << s.name << " [" << source_to_string(s.source) << "]";
                        if (!s.header.empty()) std::cerr << " " << s.header;
                        if (!s.summary.empty()) std::cerr << " - " << s.summary;
                        std::cerr << "\n";
                    }
                }
                return 1;
            }

            const Symbol& sym = matches[0];
            std::cout << sym.name << " [" << source_to_string(sym.source) << "]\n\n";
            if (!sym.header.empty()) {
                std::cout << "Header:\n    " << sym.header << "\n\n";
            }
            if (!sym.synopsis.empty()) {
                std::cout << "Synopsis:\n" << sym.synopsis << "\n\n";
            }
            if (!sym.summary.empty()) {
                std::cout << sym.summary << "\n";
            }
            if (opts.format == OutputFormat::Man && !sym.description.empty()) {
                std::cout << "\nDescription:\n" << sym.description << "\n";
            }
            return 0;
        }

        if (opts.command == Command::Search) {
            auto fts_hits = db.search_fts(opts.query, opts.source, opts.limit);
            auto fuzzy_hits = fuzzy_rank(opts.query, db.list_symbols(opts.source), opts.limit, 55.0);
            auto hits = merge_search_results(fts_hits, fuzzy_hits, opts.limit);
            if (hits.empty()) {
                std::cerr << "cygnus: no matches for '" << opts.query << "'\n";
                return 1;
            }
            for (const auto& hit : hits) {
                std::cout << hit.name << " [" << source_to_string(hit.source) << "]";
                if (!hit.header.empty()) std::cout << " " << hit.header;
                if (!hit.summary.empty()) std::cout << " - " << hit.summary;
                std::cout << "\n";
            }
            return 0;
        }

        if (opts.command == Command::List) {
            auto entries = db.list_symbols(opts.source);
            int shown = 0;
            for (const auto& entry : entries) {
                if (shown >= opts.limit) break;
                std::cout << entry.name << " [" << source_to_string(entry.source) << "]";
                if (!entry.header.empty()) std::cout << " " << entry.header;
                std::cout << "\n";
                ++shown;
            }
            return 0;
        }
    } catch (const DatabaseError& err) {
        std::cerr << "cygnus: database error: " << err.what() << "\n";
        return 3;
    }

    return 0;
}
