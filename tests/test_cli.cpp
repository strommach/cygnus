#include "doctest.h"

#include "cli.hpp"

using namespace cygnus;

TEST_CASE("CLI parses symbol lookup and flags in any order") {
    SUBCASE("Simple lookup") {
        auto opts = parse_cli({"printf"});
        CHECK(opts.command == Command::Lookup);
        CHECK(opts.query == "printf");
        CHECK(!opts.source.has_value());
        CHECK(opts.format == OutputFormat::Man);
    }

    SUBCASE("Flag after symbol (README style)") {
        auto opts = parse_cli({"printf", "--json"});
        CHECK(opts.command == Command::Lookup);
        CHECK(opts.query == "printf");
        CHECK(opts.format == OutputFormat::Json);
    }

    SUBCASE("Source filter before or after symbol") {
        auto o1 = parse_cli({"vector", "--cpp", "--short"});
        CHECK(o1.command == Command::Lookup);
        CHECK(o1.query == "vector");
        CHECK(o1.source == Source::Cpp);
        CHECK(o1.format == OutputFormat::Short);

        auto o2 = parse_cli({"--posix", "pthread_create", "--plain"});
        CHECK(o2.command == Command::Lookup);
        CHECK(o2.query == "pthread_create");
        CHECK(o2.source == Source::Posix);
        CHECK(o2.plain);
    }

    SUBCASE("Search subcommand joins multi-word query") {
        auto opts = parse_cli({"search", "create", "thread", "--posix", "--limit", "10"});
        CHECK(opts.command == Command::Search);
        CHECK(opts.query == "create thread");
        CHECK(opts.source == Source::Posix);
        CHECK(opts.limit == 10);
    }

    SUBCASE("List, help, version, and db override") {
        auto l = parse_cli({"--list", "--c", "--db=/tmp/test.db"});
        CHECK(l.command == Command::List);
        CHECK(l.source == Source::C);
        CHECK(l.db_path == "/tmp/test.db");

        CHECK(parse_cli({}).command == Command::Help);
        CHECK(parse_cli({"--help"}).command == Command::Help);
        CHECK(parse_cli({"-v"}).command == Command::Version);
    }
}

TEST_CASE("CLI rejects invalid flags and conflicting options") {
    CHECK_THROWS_AS(parse_cli({"--unknown"}), CliError);
    CHECK_THROWS_AS(parse_cli({"printf", "--c", "--cpp"}), CliError);
    CHECK_THROWS_AS(parse_cli({"search"}), CliError);
    CHECK_THROWS_AS(parse_cli({"--db"}), CliError);
    CHECK_THROWS_AS(parse_cli({"--limit", "0"}), CliError);
    CHECK_THROWS_AS(parse_cli({"--limit", "abc"}), CliError);
    CHECK_THROWS_AS(parse_cli({"foo", "bar"}), CliError);
}
