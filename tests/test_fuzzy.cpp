#include "doctest.h"

#include "fuzzy.hpp"

using namespace cygnus;

TEST_CASE("Fuzzy scorer handles exact, prefix, typo, subsequence, and std:: names") {
    CHECK(fuzzy_score("printf", "printf") == doctest::Approx(100.0));
    CHECK(fuzzy_score("PRINTF", "printf") == doctest::Approx(100.0));

    SUBCASE("Prefix outranks mid-word substring") {
        double prefix = fuzzy_score("pthread_c", "pthread_create");
        double mid = fuzzy_score("create", "pthread_create");
        CHECK(prefix > mid);
        CHECK(prefix > 90.0);
    }

    SUBCASE("Damerau-Levenshtein catches common typos and transpositions") {
        CHECK(fuzzy_score("pritnf", "printf") > 65.0);
        CHECK(fuzzy_score("maloc", "malloc") > 65.0);
        CHECK(fuzzy_score("vectr", "std::vector") > 65.0);
        CHECK(fuzzy_score("zzzzzz", "printf") == doctest::Approx(0.0));
    }

    SUBCASE("Subsequence matches abbreviated symbol names") {
        double s = fuzzy_score("ptcr", "pthread_create");
        CHECK(s >= 45.0);
    }
}

TEST_CASE("fuzzy_rank orders best matches first and respects limit") {
    std::vector<SymbolEntry> entries = {
        {1, "printf", Source::C, "<stdio.h>", "formatted output"},
        {2, "pthread_create", Source::Posix, "<pthread.h>", "create thread"},
        {3, "pthread_cancel", Source::Posix, "<pthread.h>", "cancel thread"},
        {4, "std::vector", Source::Cpp, "<vector>", "dynamic array"},
        {5, "malloc", Source::C, "<stdlib.h>", "allocate memory"},
    };

    auto typo_hits = fuzzy_rank("pritnf", entries, 3, 45.0);
    REQUIRE(!typo_hits.empty());
    CHECK(typo_hits[0].name == "printf");

    auto cpp_hits = fuzzy_rank("vec", entries, 3, 45.0);
    REQUIRE(!cpp_hits.empty());
    CHECK(cpp_hits[0].name == "std::vector");
}

TEST_CASE("merge_search_results deduplicates and boosts dual FTS+fuzzy hits") {
    std::vector<SearchHit> fts = {
        {1, "pthread_create", Source::Posix, "<pthread.h>", "create thread", "3", 10.0},
        {2, "fork", Source::Posix, "<unistd.h>", "create process", "2", 8.0},
    };
    std::vector<SearchHit> fuzzy = {
        {1, "pthread_create", Source::Posix, "<pthread.h>", "create thread", "", 92.0},
        {3, "pthread_cancel", Source::Posix, "<pthread.h>", "cancel thread", "", 85.0},
    };

    auto merged = merge_search_results(fts, fuzzy, 5);
    REQUIRE(merged.size() == 3);
    CHECK(merged[0].id == 1); // boosted because it appeared in both FTS and fuzzy
}
