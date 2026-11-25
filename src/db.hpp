#pragma once

#include "model.hpp"

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

struct sqlite3;

namespace cygnus {

class DatabaseError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class Database {
public:
    Database() = default;
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    Database(Database&& other) noexcept;
    Database& operator=(Database&& other) noexcept;

    static Database open_readonly(const std::string& path);
    static Database open_readwrite(const std::string& path);

    bool is_open() const noexcept { return db_ != nullptr; }

    void init_schema();

    int64_t insert_symbol(const Symbol& sym, const std::vector<std::string>& aliases = {});

    std::vector<Symbol> lookup(std::string_view name,
                               std::optional<Source> source = std::nullopt) const;

    std::vector<SearchHit> search_fts(std::string_view query,
                                      std::optional<Source> source = std::nullopt,
                                      int limit = 25) const;

    std::vector<SymbolEntry> list_symbols(std::optional<Source> source = std::nullopt) const;

    size_t count(std::optional<Source> source = std::nullopt) const;

private:
    explicit Database(sqlite3* db) noexcept : db_(db) {}

    void exec(const char* sql) const;

    sqlite3* db_ = nullptr;
};

} // namespace cygnus
