#!/usr/bin/env python3
"""Build the offline Cygnus SQLite+FTS5 documentation database."""

from __future__ import annotations

import argparse
import json
import sqlite3
import sys
import time
from pathlib import Path
from typing import Iterable

from ingest_cppref import ingest_cppreference
from ingest_cref import ingest_creference
from ingest_man import ingest_man_pages

SCHEMA_SQL = """
PRAGMA foreign_keys = ON;
PRAGMA journal_mode = OFF;
PRAGMA synchronous = OFF;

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
"""


def insert_records(conn: sqlite3.Connection, records: Iterable[dict], merge_only: bool = False) -> int:
    cur = conn.cursor()
    inserted = 0
    for rec in records:
        if merge_only:
            existing = cur.execute(
                "SELECT id, standard FROM symbols WHERE name = ? AND source = ?",
                (rec["name"], rec["source"]),
            ).fetchone()
            if existing is not None:
                sym_id, existing_std = existing
                # Backfill standard tag (e.g. C89/C99/C11) if missing on man-page entry
                if not existing_std and rec.get("standard"):
                    cur.execute(
                        "UPDATE symbols SET standard = ? WHERE id = ?",
                        (rec["standard"], sym_id),
                    )
                for alias in rec.get("aliases", []):
                    if alias and alias != rec["name"]:
                        cur.execute(
                            "INSERT OR IGNORE INTO aliases (alias, symbol_id) VALUES (?, ?)",
                            (alias, sym_id),
                        )
                continue

        cur.execute(
            """
            INSERT OR REPLACE INTO symbols (
                name, source, header, synopsis, summary, description,
                parameters, return_value, errors, see_also, standard, section
            ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            """,
            (
                rec["name"],
                rec["source"],
                rec.get("header", ""),
                rec.get("synopsis", ""),
                rec.get("summary", ""),
                rec.get("description", ""),
                rec.get("parameters", ""),
                rec.get("return_value", ""),
                rec.get("errors", ""),
                json.dumps(rec.get("see_also", []), ensure_ascii=False),
                rec.get("standard", ""),
                rec.get("section", ""),
            ),
        )
        sym_id = cur.lastrowid
        for alias in rec.get("aliases", []):
            if alias and alias != rec["name"]:
                cur.execute(
                    "INSERT OR IGNORE INTO aliases (alias, symbol_id) VALUES (?, ?)",
                    (alias, sym_id),
                )
        inserted += 1
    return inserted


def main() -> int:
    parser = argparse.ArgumentParser(description="Build Cygnus offline SQLite database.")
    parser.add_argument("--out", default="build/cygnus.db", help="Output SQLite DB path")
    parser.add_argument("--cppref", default="reference", help="Path to cppreference HTML root")
    parser.add_argument("--no-man", action="store_true", help="Skip local man-page ingestion")
    parser.add_argument("--no-cref", action="store_true", help="Skip C89/C99/C11 reference ingestion")
    parser.add_argument("--no-cppref", action="store_true", help="Skip C++ cppreference ingestion")
    parser.add_argument("--workers", type=int, default=8, help="Parallel parser worker count")
    args = parser.parse_args()

    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    if out_path.exists():
        out_path.unlink()

    t0 = time.perf_counter()
    conn = sqlite3.connect(str(out_path))
    conn.executescript(SCHEMA_SQL)

    if not args.no_man:
        t_man = time.perf_counter()
        man_records = ingest_man_pages(max_workers=args.workers)
        with conn:
            insert_records(conn, man_records)
        print(f"[man]     ingested {len(man_records)} pages in {time.perf_counter() - t_man:.2f}s")

    cppref_root = Path(args.cppref)
    if not args.no_cref and cppref_root.is_dir():
        t_c = time.perf_counter()
        c_records = ingest_creference(cppref_root, max_workers=args.workers)
        with conn:
            added_c = insert_records(conn, c_records, merge_only=True)
        print(
            f"[c-ref]   parsed {len(c_records)} C89/C99/C11 pages "
            f"(+{added_c} new symbols) in {time.perf_counter() - t_c:.2f}s"
        )

    if not args.no_cppref and cppref_root.is_dir():
        t_cpp = time.perf_counter()
        cpp_records = ingest_cppreference(cppref_root, max_workers=args.workers)
        with conn:
            insert_records(conn, cpp_records)
        print(f"[cppref]  ingested {len(cpp_records)} pages in {time.perf_counter() - t_cpp:.2f}s")
    elif not args.no_cppref:
        print(f"[cppref]  skipped (directory '{cppref_root}' not found)", file=sys.stderr)

    # Optimize FTS5 index & compact DB
    with conn:
        conn.execute("INSERT INTO symbols_fts(symbols_fts) VALUES('optimize');")
    conn.isolation_level = None
    conn.execute("VACUUM;")

    counts = dict(conn.execute("SELECT source, COUNT(*) FROM symbols GROUP BY source;").fetchall())
    alias_count = conn.execute("SELECT COUNT(*) FROM aliases;").fetchone()[0]
    total = sum(counts.values())
    conn.close()

    size_mb = out_path.stat().st_size / (1024 * 1024)
    print(
        f"[done]    {out_path} ({size_mb:.2f} MB) | "
        f"total={total} (c={counts.get('c', 0)}, posix={counts.get('posix', 0)}, "
        f"cpp={counts.get('cpp', 0)}) | aliases={alias_count} | {time.perf_counter() - t0:.2f}s"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
