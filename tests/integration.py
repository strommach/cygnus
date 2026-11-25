#!/usr/bin/env python3
"""End-to-end CLI integration tests for Cygnus."""

from __future__ import annotations

import json
import subprocess
import sys
import time
from pathlib import Path

BIN = Path("build/cygnus")
DB = Path("build/cygnus.db")


def run_cli(*args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [str(BIN), *args],
        capture_output=True,
        text=True,
        timeout=5,
    )


def assert_eq(actual, expected, msg: str) -> None:
    if actual != expected:
        raise AssertionError(f"{msg}: expected {expected!r}, got {actual!r}")


def assert_in(needle: str, haystack: str, msg: str) -> None:
    if needle not in haystack:
        raise AssertionError(f"{msg}: expected {needle!r} in output:\n{haystack[:400]}")


def main() -> int:
    if not BIN.is_file():
        print(f"Missing binary: {BIN} (run 'make' first)", file=sys.stderr)
        return 1
    if not DB.is_file():
        print(f"Missing database: {DB} (run 'make db' first)", file=sys.stderr)
        return 1

    tests = []

    # 1. Help & Version
    r = run_cli("--help")
    assert_eq(r.returncode, 0, "--help exit code")
    assert_in("Usage:", r.stdout, "--help usage")
    tests.append("help")

    r = run_cli("--version")
    assert_eq(r.returncode, 0, "--version exit code")
    assert_in("cygnus ", r.stdout, "--version text")
    tests.append("version")

    # 2. Man-page default lookup (POSIX)
    r = run_cli("pthread_create")
    assert_eq(r.returncode, 0, "pthread_create exit code")
    assert_in("PTHREAD_CREATE(3)", r.stdout, "man banner")
    assert_in("SYNOPSIS", r.stdout, "man synopsis")
    assert_in("DESCRIPTION", r.stdout, "man description")
    assert "\033[" not in r.stdout, "non-TTY stdout must not contain ANSI escapes"
    tests.append("man_lookup_posix")

    # 3. Compact --short view + multi-source hint + alias lookup
    r = run_cli("printf", "--short")
    assert_eq(r.returncode, 0, "printf --short exit code")
    assert_in("<stdio.h>", r.stdout, "printf header")
    assert_in("Also available in: --cpp (std::printf)", r.stdout, "multi-source hint")
    tests.append("short_lookup_c")

    r = run_cli("snprintf", "--c", "--short")
    assert_eq(r.returncode, 0, "snprintf alias exit code")
    assert_in("printf", r.stdout, "snprintf resolves to printf page")
    tests.append("alias_lookup")

    # 3b. C89/C99/C11 reference types, structs, macros, headers, and C11 threads
    for sym, expected_substr in (
        ("size_t", "<stddef.h>"),
        ("tm", "Member objects:"),
        ("struct tm", "<time.h>"),
        ("offsetof", "<stddef.h>"),
        ("uint32_t", "<stdint.h>"),
        ("thrd_create", "<threads.h>"),
        ("stdint.h", "#include <stdint.h>"),
    ):
        r = run_cli(sym, "--c")
        assert_eq(r.returncode, 0, f"c-ref lookup {sym}")
        assert_in(expected_substr, r.stdout, f"c-ref content {sym}")
    tests.append("c_ref_c89_c99_c11")

    # 4. C++ unqualified lookup & JSON output
    r = run_cli("vector", "--cpp", "--json")
    assert_eq(r.returncode, 0, "vector --cpp --json exit code")
    data = json.loads(r.stdout)
    assert_eq(data["name"], "std::vector", "json symbol name")
    assert_eq(data["source"], "cpp", "json symbol source")
    assert_eq(data["header"], "<vector>", "json symbol header")
    tests.append("cpp_json_lookup")

    # 5. Typo fallback (plain & JSON)
    r = run_cli("pritnf")
    assert_eq(r.returncode, 1, "typo exit code")
    assert_in("Did you mean:", r.stderr, "typo suggestion header")
    assert_in("printf", r.stderr, "typo suggestion includes printf")
    tests.append("typo_suggestions")

    r = run_cli("pritnf", "--json")
    assert_eq(r.returncode, 1, "typo --json exit code")
    err_data = json.loads(r.stdout)
    assert_eq(err_data["error"], "not_found", "json not_found error")
    assert any(s["name"] == "printf" for s in err_data["suggestions"]), "json suggests printf"
    tests.append("typo_suggestions_json")

    # 6. Apropos + fuzzy search (text & JSON)
    r = run_cli("search", "create", "thread", "--posix", "--limit", "5", "--json")
    assert_eq(r.returncode, 0, "search exit code")
    hits = json.loads(r.stdout)
    assert len(hits) >= 1 and len(hits) <= 5, "search hit count respects limit"
    assert any(h["name"] == "pthread_create" for h in hits), "search finds pthread_create"
    tests.append("search_apropos_json")

    # 7. --list with limit and source filter
    r = run_cli("--list", "--c", "--limit", "5", "--json")
    assert_eq(r.returncode, 0, "--list exit code")
    listed = json.loads(r.stdout)
    assert_eq(len(listed), 5, "--list limit count")
    assert all(item["source"] == "c" for item in listed), "--list respects --c filter"
    tests.append("list_filtered")

    # 8. Error exit codes (CLI error = 2, missing DB = 3)
    r = run_cli("--definitely-invalid-flag")
    assert_eq(r.returncode, 2, "invalid flag exit code")
    tests.append("exit_code_cli_error")

    r = run_cli("printf", "--db", "/nonexistent/cygnus.db")
    assert_eq(r.returncode, 3, "missing db exit code")
    tests.append("exit_code_db_error")

    # 9. Latency check (10 sequential lookups including process startup)
    t0 = time.perf_counter()
    for sym in ("printf", "pthread_create", "open", "vector", "sort",
                "malloc", "memcpy", "fork", "mmap", "std::string"):
        res = run_cli(sym, "--short")
        assert_eq(res.returncode, 0, f"latency lookup {sym}")
    avg_ms = (time.perf_counter() - t0) * 1000.0 / 10.0
    tests.append(f"latency({avg_ms:.1f}ms/lookup)")

    print(f"[e2e] PASS ({len(tests)} checks): " + ", ".join(tests))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
