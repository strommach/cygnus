#include "doctest.h"

#include "render.hpp"
#include <json.hpp>

using namespace cygnus;

namespace {

Symbol sample_pthread() {
    Symbol s;
    s.id           = 1;
    s.name         = "pthread_create";
    s.source       = Source::Posix;
    s.header       = "<pthread.h>";
    s.synopsis     = "int pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*start_routine)(void *), void *arg);";
    s.summary      = "create a new thread.";
    s.description  = "Starts a new thread in the calling process.";
    s.return_value = "Returns 0 on success; otherwise an error number.";
    s.errors       = "EAGAIN, EINVAL, EPERM";
    s.see_also     = {"pthread_join", "pthread_detach"};
    s.standard     = "POSIX";
    s.section      = "3";
    return s;
}

} // namespace

TEST_CASE("Man-page renderer includes structured sections without ANSI when color=false") {
    RenderConfig cfg{OutputFormat::Man, false};
    std::string out = render_lookup({sample_pthread()}, cfg);

    CHECK(out.find("PTHREAD_CREATE(3)") != std::string::npos);
    CHECK(out.find("NAME\n    pthread_create - create a new thread.") != std::string::npos);
    CHECK(out.find("HEADER\n    <pthread.h>") != std::string::npos);
    CHECK(out.find("SYNOPSIS\n") != std::string::npos);
    CHECK(out.find("DESCRIPTION\n") != std::string::npos);
    CHECK(out.find("RETURN VALUE\n") != std::string::npos);
    CHECK(out.find("ERRORS\n") != std::string::npos);
    CHECK(out.find("SEE ALSO\n    pthread_join, pthread_detach") != std::string::npos);
    CHECK(out.find("\033[") == std::string::npos);
}

TEST_CASE("Short renderer produces compact output and ambiguity hint") {
    Symbol alt = sample_pthread();
    alt.name = "std::thread";
    alt.source = Source::Cpp;

    RenderConfig cfg{OutputFormat::Short, false};
    std::string out = render_lookup({sample_pthread(), alt}, cfg);

    CHECK(out.find("Header:\n    <pthread.h>") != std::string::npos);
    CHECK(out.find("Synopsis:\n") != std::string::npos);
    CHECK(out.find("DESCRIPTION") == std::string::npos);
    CHECK(out.find("Also available in: --cpp (std::thread)") != std::string::npos);
}

TEST_CASE("JSON renderer outputs valid parseable JSON for lookup, search, and not_found") {
    RenderConfig cfg{OutputFormat::Json, false};

    SUBCASE("Lookup JSON") {
        std::string raw = render_lookup({sample_pthread()}, cfg);
        auto j = nlohmann::json::parse(raw);
        CHECK(j["name"] == "pthread_create");
        CHECK(j["source"] == "posix");
        CHECK(j["header"] == "<pthread.h>");
        CHECK(j["see_also"].size() == 2);
    }

    SUBCASE("Not-found JSON with suggestions") {
        std::vector<SearchHit> sugg = {{1, "printf", Source::C, "<stdio.h>", "formatted output", "3", 80.0}};
        std::string raw = render_not_found("pritnf", sugg, cfg);
        auto j = nlohmann::json::parse(raw);
        CHECK(j["error"] == "not_found");
        CHECK(j["query"] == "pritnf");
        REQUIRE(j["suggestions"].size() == 1);
        CHECK(j["suggestions"][0]["name"] == "printf");
    }

    SUBCASE("Search JSON") {
        std::vector<SearchHit> hits = {{1, "pthread_create", Source::Posix, "<pthread.h>", "create thread", "3", 95.0}};
        std::string raw = render_search(hits, cfg);
        auto j = nlohmann::json::parse(raw);
        REQUIRE(j.is_array());
        REQUIRE(j.size() == 1);
        CHECK(j[0]["name"] == "pthread_create");
    }
}
