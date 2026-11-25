#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <sqlite3.h>

TEST_CASE("sqlite3 with FTS5 is linked and operational") {
    sqlite3* db = nullptr;
    REQUIRE(sqlite3_open(":memory:", &db) == SQLITE_OK);

    char* err = nullptr;
    int rc = sqlite3_exec(
        db,
        "CREATE VIRTUAL TABLE t USING fts5(name, body);"
        "INSERT INTO t(name, body) VALUES ('printf', 'formatted output conversion');",
        nullptr,
        nullptr,
        &err
    );
    if (err) {
        INFO("sqlite3_exec error: ", err);
        sqlite3_free(err);
    }
    CHECK(rc == SQLITE_OK);

    sqlite3_close(db);
}
