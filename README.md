# Cygnus
Fast offline documentation lookup for C, C++, and POSIX.

Cygnus is a small command-line utility that provides quick access to API documentation for C, C++, and POSIX symbols.
Instead of opening a browser and searching through documentation sites, Cygnus lets you retrieve information directly from your terminal.

$ cygnus pthread_create

pthread_create

Header:
    <pthread.h>

Synopsis:
    int pthread_create(
        pthread_t *thread,
        const pthread_attr_t *attr,
        void *(*start_routine)(void *),
        void *arg
    );

Creates a new thread of execution.

## Features
- Really Fast symbol lookup
- Offline documentation database (SQLite)
- C standard library support
- POSIX API support
- C++ standard library support
- Plain text output
- JSON output for scripting
- Fuzzy search

## Examples
Lookup a symbol:
$ cygnus printf

Search for related APIs:
$ cygnus search thread

Output documentation as JSON:
$ cygnus printf --json

$ Filter by source:
cygnus vector --cpp
cygnus pthread_create --posix
cygnus malloc --c

## Philosophy
Cygnus follows the Unix philosophy:
Do one thing and do it well.
The tool focuses on a single task: retrieving documentation quickly from the terminal.
No browser. No GUI. No unnecessary complexity.
Just documentation.

## Stack
Language:       C++20
Build:          Makefile
Database:       SQLite
CLI parsing:    argparse.hpp
JSON:           nlohmann/json.hpp
Fuzzy search:   DIY initially

## Roadmap
- Symbol lookup
- POSIX support
- C standard library support
- C++ standard library support
- JSON output
- Compatibility with Fuzzy search
- Man-page style rendering
