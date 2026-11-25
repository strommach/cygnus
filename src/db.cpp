#include "db.hpp"

#include <json.hpp>
#include <sqlite3.h>

#include <cctype>
#include <sstream>
#include <utility>

namespace cygnus {

namespace {

class Statement {
public:
    Statement(sqlite3* db, const char* sql) {
        if (sqlite3_prepare_v2(db, sql, -1, &stmt_, nullptr) != SQLITE_OK) {
            throw DatabaseError(std::string("SQLite prepare failed: ") + sqlite3_errmsg(db));
        }
    }

    ~Statement() {
        if (stmt_) {
            sqlite3_finalize(stmt_);
        }
    }

    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    sqlite3_stmt* get() const noexcept { return stmt_; }

    void bind_text(int idx, std::string_view value) {
        int rc = sqlite3_bind_text(stmt_, idx, value.data(),
                                   static_cast<int>(value.size()), SQLITE_TRANSIENT);
        if (rc != SQLITE_OK) {
            throw DatabaseError("SQLite bind_text failed");
        }
    }

    void bind_int64(int idx, int64_t value) {
        if (sqlite3_bind_int64(stmt_, idx, value) != SQLITE_OK) {
            throw DatabaseError("SQLite bind_int64 failed");
        }
    }

    void bind_int(int idx, int value) {
        if (sqlite3_bind_int(stmt_, idx, value) != SQLITE_OK) {
            throw DatabaseError("SQLite bind_int failed");
        }
    }

    bool step_row() {
        int rc = sqlite3_step(stmt_);
        if (rc == SQLITE_ROW) return true;
        if (rc == SQLITE_DONE) return false;
        throw DatabaseError(std::string("SQLite step failed: ") +
                            sqlite3_errmsg(sqlite3_db_handle(stmt_)));
    }

    void step_done() {
        int rc = sqlite3_step(stmt_);
        if (rc != SQLITE_DONE) {
            throw DatabaseError(std::string("SQLite step_done failed: ") +
                                sqlite3_errmsg(sqlite3_db_handle(stmt_)));
        }
    }

    void reset() {
        sqlite3_reset(stmt_);
        sqlite3_clear_bindings(stmt_);
    }

    std::string col_text(int col) const {
        const unsigned char* text = sqlite3_column_text(stmt_, col);
        if (!text) return {};
        int bytes = sqlite3_column_bytes(stmt_, col);
        return std::string(reinterpret_cast<const char*>(text), static_cast<size_t>(bytes));
    }

    int64_t col_int64(int col) const {
        return sqlite3_column_int64(stmt_, col);
    }

    double col_double(int col) const {
        return sqlite3_column_double(stmt_, col);
    }

private:
    sqlite3_stmt* stmt_ = nullptr;
};

std::string serialize_string_list(const std::vector<std::string>& items) {
    nlohmann::json arr = items;
    return arr.dump();
}

std::vector<std::string> deserialize_string_list(const std::string& raw) {
    if (raw.empty()) return {};
    try {
        auto parsed = nlohmann::json::parse(raw);
        if (parsed.is_array()) {
            return parsed.get<std::vector<std::string>>();
        }
    } catch (...) {
        // Fallback: treat comma-separated values if non-JSON
        std::vector<std::string> result;
        std::stringstream ss(raw);
        std::string item;
        while (std::getline(ss, item, ',')) {
            auto start = item.find_first_not_of(" \t");
            auto end = item.find_last_not_of(" \t");
            if (start != std::string::npos) {
                result.push_back(item.substr(start, end - start + 1));
            }
        }
        return result;
    }
    return {};
}

Symbol read_symbol_row(const Statement& stmt) {
    Symbol sym;
    sym.id           = stmt.col_int64(0);
    sym.name         = stmt.col_text(1);
    sym.source       = parse_source(stmt.col_text(2)).value_or(Source::C);
    sym.header       = stmt.col_text(3);
    sym.synopsis     = stmt.col_text(4);
    sym.summary      = stmt.col_text(5);
    sym.description  = stmt.col_text(6);
    sym.parameters   = stmt.col_text(7);
    sym.return_value = stmt.col_text(8);
    sym.errors       = stmt.col_text(9);
    sym.see_also     = deserialize_string_list(stmt.col_text(10));
    sym.standard     = stmt.col_text(11);
    sym.section      = stmt.col_text(12);
    return sym;
}

// Converts free-form user search text into a safe FTS5 prefix query.
// e.g. "pthread create" -> `"pthread"* "create"*`
std::string build_fts5_query(std::string_view raw) {
    std::string result;
    std::string token;

    auto flush_token = [&]() {
        if (token.empty()) return;
        if (!result.empty()) result += ' ';
        result += '"';
        for (char c : token) {
            if (c == '"') result += "\"\"";
            else result += c;
        }
        result += "\"*";
        token.clear();
    };

    for (unsigned char ch : raw) {
        if (std::isalnum(ch) || ch == '_') {
            token.push_back(static_cast<char>(ch));
        } else {
            flush_token();
        }
    }
    flush_token();
    return result;
}

constexpr const char* kSchemaSql = R"SQL(
PRAGMA foreign_keys = ON;

CREATE TABLE IF NOT EXISTS symbols (
    id           INTEGER PRIMARY KEY AUTOINCREMENT,
    name         TEXT NOT NULL,
    source       TEXT NOT NULL CHECK (source IN ('c', 'posix', 'cpp')),
    header       TEXT NOT NULL DEFAULT '',
    synopsis     TEXT NOT NULL DEFAULT '',
    summary      TEXT NOT NULL DEFAULT '',
    description  TEXT NOT NULL DEFAULT '',
    parameters   TEXT NOT NULL DEFAULT '',
    return_value TEXT NOT NULL DEFAULT '',
    errors       TEXT NOT NULL DEFAULT '',
    see_also     TEXT NOT NULL DEFAULT '[]',
    standard     TEXT NOT NULL DEFAULT '',
    section      TEXT NOT NULL DEFAULT '',
    UNIQUE(name, source)
);

CREATE INDEX IF NOT EXISTS idx_symbols_name_nocase
    ON symbols(name COLLATE NOCASE);

CREATE INDEX IF NOT EXISTS idx_symbols_source_name
    ON symbols(source, name COLLATE NOCASE);

CREATE TABLE IF NOT EXISTS aliases (
    alias     TEXT NOT NULL,
    symbol_id INTEGER NOT NULL REFERENCES symbols(id) ON DELETE CASCADE,
    UNIQUE(alias, symbol_id)
);

CREATE INDEX IF NOT EXISTS idx_aliases_alias_nocase
    ON aliases(alias COLLATE NOCASE);

CREATE VIRTUAL TABLE IF NOT EXISTS symbols_fts USING fts5(
    name,
    header,
    summary,
    description,
    content='symbols',
    content_rowid='id',
    tokenize='porter unicode61'
);

CREATE TRIGGER IF NOT EXISTS symbols_ai AFTER INSERT ON symbols BEGIN
    INSERT INTO symbols_fts(rowid, name, header, summary, description)
    VALUES (new.id, new.name, new.header, new.summary, new.description);
END;

CREATE TRIGGER IF NOT EXISTS symbols_ad AFTER DELETE ON symbols BEGIN
    INSERT INTO symbols_fts(symbols_fts, rowid, name, header, summary, description)
    VALUES ('delete', old.id, old.name, old.header, old.summary, old.description);
END;

CREATE TRIGGER IF NOT EXISTS symbols_au AFTER UPDATE ON symbols BEGIN
    INSERT INTO symbols_fts(symbols_fts, rowid, name, header, summary, description)
    VALUES ('delete', old.id, old.name, old.header, old.summary, old.description);
    INSERT INTO symbols_fts(rowid, name, header, summary, description)
    VALUES (new.id, new.name, new.header, new.summary, new.description);
END;
)SQL";

} // namespace

Database::~Database() {
    if (db_) {
        sqlite3_close(db_);
    }
}

Database::Database(Database&& other) noexcept : db_(other.db_) {
    other.db_ = nullptr;
}

Database& Database::operator=(Database&& other) noexcept {
    if (this != &other) {
        if (db_) sqlite3_close(db_);
        db_ = other.db_;
        other.db_ = nullptr;
    }
    return *this;
}

Database Database::open_readonly(const std::string& path) {
    sqlite3* raw = nullptr;
    int rc = sqlite3_open_v2(path.c_str(), &raw, SQLITE_OPEN_READONLY, nullptr);
    if (rc != SQLITE_OK) {
        std::string msg = raw ? sqlite3_errmsg(raw) : "unknown error";
        if (raw) sqlite3_close(raw);
        throw DatabaseError("Failed to open database '" + path + "': " + msg);
    }
    return Database(raw);
}

Database Database::open_readwrite(const std::string& path) {
    sqlite3* raw = nullptr;
    int rc = sqlite3_open_v2(path.c_str(), &raw,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    if (rc != SQLITE_OK) {
        std::string msg = raw ? sqlite3_errmsg(raw) : "unknown error";
        if (raw) sqlite3_close(raw);
        throw DatabaseError("Failed to open database '" + path + "': " + msg);
    }
    Database db(raw);
    db.exec("PRAGMA foreign_keys = ON;");
    return db;
}

void Database::exec(const char* sql) const {
    if (!db_) throw DatabaseError("Database is not open");
    char* err = nullptr;
    int rc = sqlite3_exec(db_, sql, nullptr, nullptr, &err);
    if (rc != SQLITE_OK) {
        std::string msg = err ? err : "unknown SQLite error";
        if (err) sqlite3_free(err);
        throw DatabaseError("SQLite exec failed: " + msg);
    }
}

void Database::init_schema() {
    exec(kSchemaSql);
}

int64_t Database::insert_symbol(const Symbol& sym, const std::vector<std::string>& aliases) {
    if (!db_) throw DatabaseError("Database is not open");

    Statement stmt(db_,
        "INSERT OR REPLACE INTO symbols ("
        "  name, source, header, synopsis, summary, description,"
        "  parameters, return_value, errors, see_also, standard, section"
        ") VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12);");

    stmt.bind_text(1, sym.name);
    stmt.bind_text(2, source_to_string(sym.source));
    stmt.bind_text(3, sym.header);
    stmt.bind_text(4, sym.synopsis);
    stmt.bind_text(5, sym.summary);
    stmt.bind_text(6, sym.description);
    stmt.bind_text(7, sym.parameters);
    stmt.bind_text(8, sym.return_value);
    stmt.bind_text(9, sym.errors);
    stmt.bind_text(10, serialize_string_list(sym.see_also));
    stmt.bind_text(11, sym.standard);
    stmt.bind_text(12, sym.section);
    stmt.step_done();

    int64_t row_id = sqlite3_last_insert_rowid(db_);

    if (!aliases.empty()) {
        Statement alias_stmt(db_,
            "INSERT OR IGNORE INTO aliases (alias, symbol_id) VALUES (?1, ?2);");
        for (const auto& alias : aliases) {
            if (alias.empty() || alias == sym.name) continue;
            alias_stmt.bind_text(1, alias);
            alias_stmt.bind_int64(2, row_id);
            alias_stmt.step_done();
            alias_stmt.reset();
        }
    }

    return row_id;
}

std::vector<Symbol> Database::lookup(std::string_view name,
                                     std::optional<Source> source) const {
    if (!db_) throw DatabaseError("Database is not open");
    if (name.empty()) return {};

    std::string std_prefixed;
    if (name.rfind("std::", 0) != 0) {
        std_prefixed = "std::" + std::string(name);
    } else {
        std_prefixed = std::string(name);
    }

    std::string source_clause = source.has_value() ? " AND s.source = ?3" : "";

    std::string sql =
        "WITH matched AS ("
        "  SELECT s.id, CASE WHEN s.name = ?1 COLLATE NOCASE THEN 0 ELSE 1 END AS match_rank "
        "  FROM symbols s "
        "  WHERE (s.name = ?1 COLLATE NOCASE OR s.name = ?2 COLLATE NOCASE)" + source_clause +
        "  UNION ALL "
        "  SELECT s.id, 2 AS match_rank "
        "  FROM aliases a "
        "  JOIN symbols s ON s.id = a.symbol_id "
        "  WHERE (a.alias = ?1 COLLATE NOCASE OR a.alias = ?2 COLLATE NOCASE)" + source_clause +
        "), dedup AS ("
        "  SELECT id, MIN(match_rank) AS match_rank FROM matched GROUP BY id"
        ") "
        "SELECT s.id, s.name, s.source, s.header, s.synopsis, s.summary, s.description,"
        "       s.parameters, s.return_value, s.errors, s.see_also, s.standard, s.section "
        "FROM dedup d "
        "JOIN symbols s ON s.id = d.id "
        "ORDER BY d.match_rank ASC, "
        "CASE s.source WHEN 'c' THEN 0 WHEN 'posix' THEN 1 WHEN 'cpp' THEN 2 ELSE 3 END ASC, "
        "s.name ASC;";

    Statement stmt(db_, sql.c_str());
    stmt.bind_text(1, name);
    stmt.bind_text(2, std_prefixed);
    if (source.has_value()) {
        stmt.bind_text(3, source_to_string(*source));
    }

    std::vector<Symbol> results;
    while (stmt.step_row()) {
        results.push_back(read_symbol_row(stmt));
    }
    return results;
}

std::vector<SearchHit> Database::search_fts(std::string_view query,
                                            std::optional<Source> source,
                                            int limit) const {
    if (!db_) throw DatabaseError("Database is not open");
    std::string fts_query = build_fts5_query(query);
    if (fts_query.empty() || limit <= 0) return {};

    std::string sql =
        "SELECT s.id, s.name, s.source, s.header, s.summary, s.section,"
        "       bm25(symbols_fts, 10.0, 4.0, 3.0, 1.0) AS rank "
        "FROM symbols_fts "
        "JOIN symbols s ON s.id = symbols_fts.rowid "
        "WHERE symbols_fts MATCH ?1 ";

    if (source.has_value()) {
        sql += "AND s.source = ?2 ";
    }

    sql += "ORDER BY rank ASC, s.name ASC LIMIT " +
           std::string(source.has_value() ? "?3;" : "?2;");

    Statement stmt(db_, sql.c_str());
    stmt.bind_text(1, fts_query);
    if (source.has_value()) {
        stmt.bind_text(2, source_to_string(*source));
        stmt.bind_int(3, limit);
    } else {
        stmt.bind_int(2, limit);
    }

    std::vector<SearchHit> hits;
    while (stmt.step_row()) {
        SearchHit hit;
        hit.id      = stmt.col_int64(0);
        hit.name    = stmt.col_text(1);
        hit.source  = parse_source(stmt.col_text(2)).value_or(Source::C);
        hit.header  = stmt.col_text(3);
        hit.summary = stmt.col_text(4);
        hit.section = stmt.col_text(5);
        // SQLite bm25 returns more-negative numbers for better matches; negate for intuitive higher=better score.
        hit.score   = -stmt.col_double(6);
        hits.push_back(std::move(hit));
    }
    return hits;
}

std::vector<SymbolEntry> Database::list_symbols(std::optional<Source> source) const {
    if (!db_) throw DatabaseError("Database is not open");

    std::string sql =
        "SELECT id, name, source, header, summary FROM symbols ";
    if (source.has_value()) {
        sql += "WHERE source = ?1 ";
    }
    sql += "ORDER BY name COLLATE NOCASE ASC, source ASC;";

    Statement stmt(db_, sql.c_str());
    if (source.has_value()) {
        stmt.bind_text(1, source_to_string(*source));
    }

    std::vector<SymbolEntry> entries;
    while (stmt.step_row()) {
        SymbolEntry entry;
        entry.id      = stmt.col_int64(0);
        entry.name    = stmt.col_text(1);
        entry.source  = parse_source(stmt.col_text(2)).value_or(Source::C);
        entry.header  = stmt.col_text(3);
        entry.summary = stmt.col_text(4);
        entries.push_back(std::move(entry));
    }
    return entries;
}

size_t Database::count(std::optional<Source> source) const {
    if (!db_) throw DatabaseError("Database is not open");

    std::string sql = "SELECT COUNT(*) FROM symbols";
    if (source.has_value()) {
        sql += " WHERE source = ?1";
    }
    sql += ";";

    Statement stmt(db_, sql.c_str());
    if (source.has_value()) {
        stmt.bind_text(1, source_to_string(*source));
    }
    if (stmt.step_row()) {
        return static_cast<size_t>(stmt.col_int64(0));
    }
    return 0;
}

} // namespace cygnus
