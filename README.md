# Cygnus
Fast offline documentation lookup for C, C++, and POSIX.

Cygnus is a small command-line utility that provides quick access to API documentation for C, C++, and POSIX symbols.
Instead of opening a browser and searching through documentation sites, Cygnus lets you retrieve information directly from your terminal.

```text
$ cygnus pthread_create --short

pthread_create [posix] (POSIX)

Header:
    <pthread.h>

Synopsis:
    #include <pthread.h>

    int
    pthread_create(pthread_t *thread, const pthread_attr_t *attr,
        void *(*start_routine)(void *), void *arg);

create a new thread.
```

## Features
- Fast offline symbol lookup backed by SQLite + FTS5 (zero runtime dependencies)
- C standard library & POSIX API support (ingested from local `man2`/`man3` pages)
- C++ standard library support (ingested from offline `cppreference` HTML)
- Man-page style output by default, plus compact `--short` view
- TTY-aware ANSI colors (automatically disabled when piped or when `NO_COLOR` is set)
- Structured `--json` output for scripting and editor integration
- Apropos-like full-text search blended with DIY fuzzy matching & typo suggestions

## Build & Setup

### 1. Build Cygnus
```sh
make
```

### 2. Build the Offline Database (`build/cygnus.db`)
Ingests local C/POSIX man pages (`man2`/`man3`) and, if present, an offline cppreference archive in `reference/`:
```sh
make db
```

### 3. Install (Optional)
Installs `cygnus` to `/usr/local/bin/cygnus` and `cygnus.db` to `/usr/local/share/cygnus/cygnus.db` (override with `PREFIX=...`):
```sh
make install
```

### 4. Run Tests
```sh
make check   # runs C++ unit tests (doctest) and end-to-end CLI integration tests
```

## Usage & Examples

Lookup a symbol (man-page style by default):
```sh
cygnus printf
cygnus pthread_create
```

Compact view (`--short` / `-s`):
```sh
cygnus pthread_create --short
```

Filter by source (`--c`, `--posix`, `--cpp`):
```sh
cygnus vector --cpp
cygnus pthread_create --posix
cygnus malloc --c
```

Apropos & fuzzy search:
```sh
cygnus search thread
cygnus search "create thread" --posix --limit 10
```

JSON output for scripting (`--json` / `-j`):
```sh
cygnus printf --json
cygnus search thread --json
```

Browse available symbols:
```sh
cygnus --list --c --limit 25
```

Database path resolution order:
1. `--db <path>`
2. `CYGNUS_DB` environment variable
3. `./cygnus.db` or `./build/cygnus.db`
4. `$XDG_DATA_HOME/cygnus/cygnus.db` or `~/.local/share/cygnus/cygnus.db`
5. `/usr/local/share/cygnus/cygnus.db`

Exit codes: `0` found, `1` not found (with fuzzy suggestions), `2` invalid CLI usage, `3` database error.

## Philosophy
Cygnus follows the Unix philosophy:
Do one thing and do it well.
The tool focuses on a single task: retrieving documentation quickly from the terminal.
No browser. No GUI. No unnecessary complexity.
Just documentation.

## Stack
- **Language**: C++20
- **Build**: Makefile
- **Database**: Embedded SQLite3 amalgamation with FTS5
- **JSON**: `nlohmann/json` (`vendor/json.hpp`)
- **Fuzzy search**: DIY scorer (prefix/substring, word-boundary subsequence, Damerau-Levenshtein)
- **Testing**: `doctest` + Python end-to-end CLI suite

## Roadmap
- [x] Symbol lookup & alias resolution
- [x] POSIX support (local `man2`/`man3` ingestion)
- [x] C standard library support (local `man3` ingestion)
- [x] C++ standard library support (offline `cppreference` ingestion)
- [x] JSON output
- [x] DIY fuzzy search & typo suggestions + FTS5 apropos search
- [x] Man-page style rendering & `--short` compact view
