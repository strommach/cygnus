#pragma once

#include "model.hpp"

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace cygnus {

constexpr const char* kVersion = "0.1.0";

enum class Command {
    Lookup,
    Search,
    List,
    Help,
    Version,
};

enum class OutputFormat {
    Man,
    Short,
    Json,
};

struct CliOptions {
    Command command = Command::Help;
    std::string query;
    std::optional<Source> source;
    OutputFormat format = OutputFormat::Man;
    bool plain = false;
    std::optional<std::string> db_path;
    int limit = 20;
};

class CliError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

CliOptions parse_cli(int argc, const char* const* argv);
CliOptions parse_cli(const std::vector<std::string>& args);

std::string help_text();

// Resolves the SQLite database path using explicit override, CYGNUS_DB,
// local build paths, XDG/user data dir, and system install dir.
std::optional<std::string> resolve_db_path(const std::optional<std::string>& explicit_path);

} // namespace cygnus
