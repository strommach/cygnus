#include "doctest.h"

#include "db.hpp"

using namespace cygnus;

namespace {

Database make_seeded_db() {
    Database db = Database::open_readwrite(":memory:");
    db.init_schema();

    Symbol printf_sym;
    printf_sym.name         = "printf";
    printf_sym.source       = Source::C;
    printf_sym.header       = "<stdio.h>";
    printf_sym.synopsis     = "int printf(const char *restrict format, ...);";
    printf_sym.summary      = "Formatted output conversion to stdout.";
    printf_sym.description  = "Writes output to stdout under control of a format string.";
    printf_sym.return_value = "Number of characters printed, or negative on error.";
    printf_sym.see_also     = {"fprintf", "snprintf", "vprintf"};
    printf_sym.standard     = "C99";
    printf_sym.section      = "3";
    db.insert_symbol(printf_sym, {"fprintf", "sprintf", "snprintf"});

    Symbol pthread_sym;
    pthread_sym.name        = "pthread_create";
    pthread_sym.source      = Source::Posix;
    pthread_sym.header      = "<pthread.h>";
    pthread_sym.synopsis    = "int pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*start_routine)(void *), void *arg);";
    pthread_sym.summary     = "Creates a new thread of execution.";
    pthread_sym.description = "Starts a new thread in the calling process.";
    pthread_sym.errors      = "EAGAIN, EINVAL, EPERM";
    pthread_sym.standard    = "POSIX.1-2008";
    pthread_sym.section     = "3";
    db.insert_symbol(pthread_sym);

    Symbol vector_sym;
    vector_sym.name        = "std::vector";
    vector_sym.source      = Source::Cpp;
    vector_sym.header      = "<vector>";
    vector_sym.synopsis    = "template<class T, class Allocator = std::allocator<T>> class vector;";
    vector_sym.summary     = "Sequence container encapsulating dynamic size arrays.";
    vector_sym.description = "Elements are stored contiguously in memory.";
    vector_sym.standard    = "C++98";
    vector_sym.section     = "container";
    db.insert_symbol(vector_sym, {"vector"});

    return db;
}

} // namespace

TEST_CASE("Database exact, alias, and std:: prefix lookup") {
    Database db = make_seeded_db();

    CHECK(db.count() == 3);
    CHECK(db.count(Source::C) == 1);
    CHECK(db.count(Source::Posix) == 1);
    CHECK(db.count(Source::Cpp) == 1);

    SUBCASE("Exact lookup returns full symbol metadata") {
        auto res = db.lookup("pthread_create");
        REQUIRE(res.size() == 1);
        CHECK(res[0].name == "pthread_create");
        CHECK(res[0].source == Source::Posix);
        CHECK(res[0].header == "<pthread.h>");
        CHECK(res[0].errors == "EAGAIN, EINVAL, EPERM");
    }

    SUBCASE("Case-insensitive lookup and alias lookup") {
        auto res = db.lookup("SNPRINTF");
        REQUIRE(res.size() == 1);
        CHECK(res[0].name == "printf");
        CHECK(res[0].see_also.size() == 3);
    }

    SUBCASE("Unqualified C++ symbol resolves std:: prefix") {
        auto res = db.lookup("vector");
        REQUIRE(res.size() == 1);
        CHECK(res[0].name == "std::vector");
        CHECK(res[0].source == Source::Cpp);
    }

    SUBCASE("Source filtering narrows results") {
        CHECK(db.lookup("pthread_create", Source::Posix).size() == 1);
        CHECK(db.lookup("pthread_create", Source::C).empty());
    }
}

TEST_CASE("Database FTS5 apropos search") {
    Database db = make_seeded_db();

    SUBCASE("Matches description and summary terms") {
        auto hits = db.search_fts("thread");
        REQUIRE(hits.size() == 1);
        CHECK(hits[0].name == "pthread_create");
        CHECK(hits[0].score > 0.0);
    }

    SUBCASE("Handles C++ punctuation safely without FTS5 syntax errors") {
        auto hits = db.search_fts("std::vector");
        REQUIRE(hits.size() == 1);
        CHECK(hits[0].name == "std::vector");
    }

    SUBCASE("Filters search by source") {
        auto hits = db.search_fts("contiguously", Source::Cpp);
        REQUIRE(hits.size() == 1);
        CHECK(hits[0].name == "std::vector");

        auto empty_hits = db.search_fts("contiguously", Source::C);
        CHECK(empty_hits.empty());
    }
}

TEST_CASE("Database list_symbols returns sorted entries") {
    Database db = make_seeded_db();
    auto all = db.list_symbols();
    REQUIRE(all.size() == 3);
    CHECK(all[0].name == "printf");
    CHECK(all[1].name == "pthread_create");
    CHECK(all[2].name == "std::vector");
}
