"""Ingest C standard library (C89, C99, C11) types, structs, macros, headers, and functions
from an offline cppreference HTML tree (reference/en/c/)."""

from __future__ import annotations

import concurrent.futures
import html
import re
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

from ingest_cppref import (
    DCL_ROW_RE,
    DCL_TABLE_RE,
    H1_RE,
    HEADER_RE,
    P_RE,
    SEE_ALSO_LINK_RE,
    TD_RE,
    clean_html_text,
    clean_inline,
    extract_section_map,
)

C_SKIP_DIRS: Set[str] = {
    "compiler_support",
    "experimental",
    "keyword",
    "language",
    "links",
    "preprocessor",
    "symbol_index",
}

C_SINCE_RE = re.compile(r"\(since\s+(C\d+)\)")
STRUCT_DECL_RE = re.compile(r"\bstruct\s+([A-Za-z_][A-Za-z0-9_]*)\b")
HEADER_TABLE_ROW_RE = re.compile(
    r'<tr[^>]*class="[^"]*t-dsc[^"]*"[^>]*>.*?&lt;([a-z0-9_]+\.h)&gt;.*?</tr>',
    re.S,
)

# Well-known aliases for umbrella reference pages
UMBRELLA_ALIASES: Dict[str, Tuple[str, List[str]]] = {
    "types/integer.html": (
        "stdint",
        [
            "int8_t", "int16_t", "int32_t", "int64_t",
            "uint8_t", "uint16_t", "uint32_t", "uint64_t",
            "int_least8_t", "int_least16_t", "int_least32_t", "int_least64_t",
            "uint_least8_t", "uint_least16_t", "uint_least32_t", "uint_least64_t",
            "int_fast8_t", "int_fast16_t", "int_fast32_t", "int_fast64_t",
            "uint_fast8_t", "uint_fast16_t", "uint_fast32_t", "uint_fast64_t",
            "intptr_t", "uintptr_t", "intmax_t", "uintmax_t",
            "INT8_MAX", "INT16_MAX", "INT32_MAX", "INT64_MAX",
            "UINT8_MAX", "UINT16_MAX", "UINT32_MAX", "UINT64_MAX",
            "SIZE_MAX", "PTRDIFF_MAX",
        ],
    ),
    "types/limits.html": (
        "limits",
        [
            "CHAR_BIT", "SCHAR_MIN", "SCHAR_MAX", "UCHAR_MAX", "CHAR_MIN", "CHAR_MAX",
            "SHRT_MIN", "SHRT_MAX", "USHRT_MAX",
            "INT_MIN", "INT_MAX", "UINT_MAX",
            "LONG_MIN", "LONG_MAX", "ULONG_MAX",
            "LLONG_MIN", "LLONG_MAX", "ULLONG_MAX",
            "FLT_MIN", "FLT_MAX", "FLT_EPSILON",
            "DBL_MIN", "DBL_MAX", "DBL_EPSILON",
            "LDBL_MIN", "LDBL_MAX", "LDBL_EPSILON",
        ],
    ),
}

ALLOWED_C_STANDARDS: Set[str] = {"C89", "C95", "C99", "C11", "C17"}


def normalize_c_decl(raw: str) -> str:
    text = clean_inline(raw)
    text = re.sub(r"\s*,\s*", ", ", text)
    text = re.sub(r"\s*;\s*$", ";", text)
    text = re.sub(r"\s+\(", "(", text)
    text = re.sub(r"\(\s+", "(", text)
    text = re.sub(r"\s+\)", ")", text)
    text = re.sub(r"\s{2,}", " ", text)
    return text.strip()


def detect_c_standard(title: str, dcl_rows: List[str]) -> Optional[str]:
    """Determine the introducing C standard (C89/C95/C99/C11) or return None to skip C23-only pages."""
    m_title = C_SINCE_RE.search(title)
    if m_title:
        std = m_title.group(1)
        return std if std in ALLOWED_C_STANDARDS else None

    if not dcl_rows:
        return "C89"

    row_stds: List[str] = []
    for row in dcl_rows:
        m = C_SINCE_RE.search(clean_inline(row))
        if m:
            row_stds.append(m.group(1))
        else:
            # Declaration without a (since Cxx) marker dates back to C89
            row_stds.append("C89")

    # Skip pages where EVERY declaration is C23+
    valid = [s for s in row_stds if s in ALLOWED_C_STANDARDS]
    if not valid:
        return None

    # Return the earliest standard that introduced this symbol
    order = {"C89": 0, "C95": 1, "C99": 2, "C11": 3, "C17": 4}
    valid.sort(key=lambda s: order.get(s, 99))
    return valid[0]


def parse_c_title(title: str) -> Tuple[str, List[str]]:
    clean_title = re.sub(r"\s*\([^)]*\)\s*$", "", title).strip()
    parts = [p.strip() for p in clean_title.split(",") if p.strip()]
    if not parts:
        return "", []
    primary = parts[0]
    aliases = [p for p in parts[1:] if p and p != primary]
    return primary, aliases


def parse_cref_file(path: Path, c_root: Path) -> Optional[dict]:
    rel = path.relative_to(c_root)
    rel_posix = rel.as_posix()
    if not rel.parts or len(rel.parts) == 1:
        return None
    top_dir = rel.parts[0]
    if top_dir in C_SKIP_DIRS:
        return None

    try:
        raw_html = path.read_text(encoding="utf-8", errors="ignore")
    except OSError:
        return None

    m_h1 = H1_RE.search(raw_html)
    if not m_h1:
        return None
    raw_title = clean_inline(m_h1.group(1))
    if not raw_title or raw_title.startswith("C ") or "Standard library" in raw_title:
        return None

    m_dcl_table = DCL_TABLE_RE.search(raw_html)
    is_umbrella = rel_posix in UMBRELLA_ALIASES

    if not m_dcl_table and not is_umbrella:
        # Check if page still has a "Defined in header" block
        if not HEADER_RE.search(raw_html[m_h1.end():]):
            return None

    dcl_rows = DCL_ROW_RE.findall(m_dcl_table.group(1)) if m_dcl_table else []
    standard = detect_c_standard(raw_title, dcl_rows)
    if standard is None:
        return None

    if is_umbrella:
        primary, aliases = UMBRELLA_ALIASES[rel_posix]
        aliases = list(aliases)
    else:
        primary, aliases = parse_c_title(raw_title)
        if not primary:
            return None

    # Extract headers
    headers: List[str] = []
    header_src = m_dcl_table.group(1) if m_dcl_table else raw_html[m_h1.end():]
    for hm in HEADER_RE.finditer(header_src):
        h = html.unescape(hm.group(1)).strip()
        if h.startswith("<") and h.endswith(">") and h not in headers:
            headers.append(h)
    header_str = ", ".join(headers)

    # Extract declarations (skip C23-only rows so synopsis stays focused on C89/C99/C11)
    decls: List[str] = []
    for row_html in dcl_rows:
        row_text = clean_inline(row_html)
        m_since = C_SINCE_RE.search(row_text)
        if m_since and m_since.group(1) not in ALLOWED_C_STANDARDS:
            continue
        tds = TD_RE.findall(row_html)
        if tds:
            decl = normalize_c_decl(tds[0])
            decl = re.sub(r"^\(\d+\)\s*", "", decl)
            if decl and not re.match(r"^\(\d+\)$", decl) and decl not in decls:
                decls.append(decl)
        if len(decls) >= 6:
            break
    synopsis = "\n".join(decls)

    # Add "struct <name>" alias if synopsis declares a struct
    for sm in STRUCT_DECL_RE.finditer(synopsis):
        sname = sm.group(1)
        if sname == primary:
            struct_alias = f"struct {sname}"
            if struct_alias not in aliases:
                aliases.append(struct_alias)

    # Body content
    content_start = m_dcl_table.end() if m_dcl_table else m_h1.end()
    footer_idx = raw_html.find('<div class="printfooter"', content_start)
    body_html = raw_html[content_start:footer_idx] if footer_idx != -1 else raw_html[content_start:]
    sec_map = extract_section_map(body_html)

    intro_html = sec_map.get("_intro", "")
    intro_clean_html = re.sub(r"<table[^>]*>.*?</table>", "", intro_html, flags=re.S)
    paragraphs = [clean_inline(p) for p in P_RE.findall(intro_clean_html)]
    paragraphs = [p for p in paragraphs if len(p) > 10]

    summary = paragraphs[0] if paragraphs else ""
    if len(summary) > 200:
        cut = summary.find(". ", 60)
        if cut != -1 and cut < 200:
            summary = summary[: cut + 1]
    description = "\n\n".join(paragraphs[:6])

    # Include struct fields ("Member objects") cleanly in description
    if "member objects" in sec_map:
        members = clean_html_text(sec_map["member objects"])
        if members:
            if description:
                description += "\n\nMember objects:\n" + members[:1500]
            else:
                description = "Member objects:\n" + members[:1500]

    parameters = clean_html_text(sec_map.get("parameters", ""))
    return_value = clean_html_text(sec_map.get("return value", ""))

    see_also: List[str] = []
    if "see also" in sec_map:
        for cell in SEE_ALSO_LINK_RE.findall(sec_map["see also"]):
            sym = clean_inline(cell).split("\n")[0].strip()
            sym = re.sub(r"\s*\(.*$", "", sym).strip()
            if sym and sym != primary and sym not in see_also:
                see_also.append(sym)
            if len(see_also) >= 12:
                break

    if not synopsis and not summary and not is_umbrella:
        return None

    return {
        "name": primary,
        "source": "c",
        "header": header_str,
        "synopsis": synopsis,
        "summary": summary,
        "description": description,
        "parameters": parameters[:1500],
        "return_value": return_value[:1000],
        "errors": "",
        "see_also": see_also,
        "standard": standard,
        "section": top_dir,
        "aliases": aliases,
    }


def parse_c_headers_overview(c_root: Path) -> List[dict]:
    """Extract C89/C99/C11 standard library header summaries from reference/en/c/header.html."""
    header_page = c_root / "header.html"
    if not header_page.is_file():
        return []

    raw_html = header_page.read_text(encoding="utf-8", errors="ignore")
    records: List[dict] = []
    seen: Set[str] = set()

    for m in HEADER_TABLE_ROW_RE.finditer(raw_html):
        hdr_name = m.group(1)
        if hdr_name in seen:
            continue
        row_html = m.group(0)
        row_text = clean_inline(row_html)

        m_since = C_SINCE_RE.search(row_text)
        std = m_since.group(1) if m_since else "C89"
        if std not in ALLOWED_C_STANDARDS:
            continue

        tds = TD_RE.findall(row_html)
        desc = clean_inline(tds[-1]) if len(tds) >= 2 else ""
        if not desc:
            continue

        seen.add(hdr_name)
        tag = f"<{hdr_name}>"
        records.append({
            "name": tag,
            "source": "c",
            "header": tag,
            "synopsis": f"#include {tag}",
            "summary": desc,
            "description": f"C standard library header {tag} ({std}): {desc}",
            "parameters": "",
            "return_value": "",
            "errors": "",
            "see_also": [],
            "standard": std,
            "section": "header",
            "aliases": [hdr_name],
        })

    return records


def ingest_creference(reference_root: Path, max_workers: int = 8) -> List[dict]:
    c_root = reference_root / "en" / "c"
    if not c_root.is_dir():
        return []

    html_files = sorted(c_root.rglob("*.html"))
    results: List[dict] = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=max_workers) as pool:
        futures = [pool.submit(parse_cref_file, p, c_root) for p in html_files]
        for fut in concurrent.futures.as_completed(futures):
            rec = fut.result()
            if rec is not None:
                results.append(rec)

    results.extend(parse_c_headers_overview(c_root))
    return results
