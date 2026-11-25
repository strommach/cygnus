"""Ingest C++ standard library documentation from an offline cppreference HTML tree."""

from __future__ import annotations

import concurrent.futures
import html
import re
from pathlib import Path
from typing import List, Optional, Set, Tuple

# Directories under reference/en/cpp/ that are not standard library symbols
SKIP_DIRS: Set[str] = {
    "compiler_support",
    "experimental",
    "header",
    "keyword",
    "language",
    "links",
    "preprocessor",
    "symbol_index",
}

TAG_RE = re.compile(r"<[^>]+>")
SCRIPT_STYLE_RE = re.compile(r"<(?:script|style)[^>]*>.*?</(?:script|style)>", re.S | re.I)
H1_RE = re.compile(r'<h1[^>]*id="firstHeading"[^>]*>(.*?)</h1>', re.S)
HEADER_RE = re.compile(r"Defined in header\s*(?:<[^>]+>\s*)*(&lt;[^&<>]+&gt;)", re.S)
DCL_TABLE_RE = re.compile(r'<table[^>]*class="[^"]*t-dcl-begin[^"]*"[^>]*>(.*?)</table>', re.S)
DCL_ROW_RE = re.compile(r'<tr\s+class="t-dcl(?:\s+[^"]*)?"[^>]*>(.*?)</tr>', re.S)
TD_RE = re.compile(r"<td[^>]*>(.*?)</td>", re.S)
P_RE = re.compile(r"<p>(.*?)</p>", re.S)
H3_SPLIT_RE = re.compile(r"<h3[^>]*>(.*?)</h3>", re.S)
SINCE_RE = re.compile(r"\(since\s+(C\+\+\d+)\)")
SEE_ALSO_LINK_RE = re.compile(r"<td[^>]*class=\"t-dsc-member\"[^>]*>(.*?)</td>", re.S)


def clean_html_text(fragment: str) -> str:
    text = SCRIPT_STYLE_RE.sub("", fragment)
    text = re.sub(r"<br\s*/?>", "\n", text, flags=re.I)
    text = re.sub(r"</(?:p|div|li|tr)>", "\n", text, flags=re.I)
    text = TAG_RE.sub("", text)
    text = html.unescape(text)
    # Normalize spaces per line while preserving line breaks
    lines = [re.sub(r"[ \t]+", " ", l).strip() for l in text.splitlines()]
    out: List[str] = []
    blank_run = 0
    for l in lines:
        if not l:
            blank_run += 1
            if blank_run <= 1:
                out.append("")
        else:
            blank_run = 0
            out.append(l)
    return "\n".join(out).strip()


def clean_inline(fragment: str) -> str:
    return re.sub(r"\s+", " ", clean_html_text(fragment)).strip()


def normalize_cpp_decl(raw: str) -> str:
    text = clean_inline(raw)
    # Tidy common spacing artifacts from cppreference HTML spans
    text = re.sub(r"\s*<\s*", "<", text)
    text = re.sub(r"\s*>\s*", "> ", text)
    text = re.sub(r"\s*::\s*", "::", text)
    text = re.sub(r"\s*,\s*", ", ", text)
    text = re.sub(r"\s*;\s*$", ";", text)
    text = re.sub(r"\s+\(", "(", text)
    text = re.sub(r"\(\s+", "(", text)
    text = re.sub(r"\s+\)", ")", text)
    text = re.sub(r"\s{2,}", " ", text)
    return text.strip()


def parse_title_names(title: str) -> Tuple[str, List[str]]:
    """Split cppreference page title into (primary_name, aliases)."""
    # Remove trailing category hints if any
    title = re.sub(r"\s*\([^)]*\)\s*$", "", title).strip()
    # Strip template parameter lists before '::' BEFORE splitting on commas
    # (e.g. "std::basic_string<CharT,Traits,Allocator>::push_back" -> "std::basic_string::push_back")
    if "operator" not in title:
        title = re.sub(r"<[^>]+>::", "::", title)

    parts = [p.strip() for p in title.split(",") if p.strip()]
    if not parts:
        return "", []

    cleaned: List[str] = []
    for p in parts:
        p = re.sub(r"\s+", " ", p).strip()
        if p and p not in cleaned:
            cleaned.append(p)

    if not cleaned:
        return "", []

    primary = cleaned[0]
    aliases: List[str] = list(cleaned[1:])

    # Add unqualified alias for top-level std:: symbols (e.g. std::vector -> vector)
    if primary.startswith("std::") and primary.count("::") == 1:
        short = primary[len("std::"):]
        if short and short not in aliases:
            aliases.append(short)
        # Add standard char-typedef aliases for std::basic_* (e.g. std::basic_string -> std::string, string)
        if short.startswith("basic_") and len(short) > len("basic_"):
            base = short[len("basic_"):]
            for alias in (f"std::{base}", base):
                if alias not in aliases:
                    aliases.append(alias)

    # For std::ranges::foo, also allow ranges::foo
    if primary.startswith("std::ranges::"):
        short = primary[len("std::"):]
        if short and short not in aliases:
            aliases.append(short)

    return primary, aliases


def extract_section_map(body_html: str) -> dict:
    """Split HTML body by <h3> headings into {heading_lower: html_content}."""
    parts = H3_SPLIT_RE.split(body_html)
    sections = {}
    # parts = [intro, h3_1, content_1, h3_2, content_2, ...]
    sections["_intro"] = parts[0]
    for i in range(1, len(parts) - 1, 2):
        heading = clean_inline(parts[i]).lower()
        # Strip edit links or trailing punctuation
        heading = re.sub(r"\[edit\]", "", heading).strip()
        sections[heading] = parts[i + 1]
    return sections


def parse_cppref_file(path: Path, cpp_root: Path) -> Optional[dict]:
    rel = path.relative_to(cpp_root)
    if not rel.parts:
        return None
    top_dir = rel.parts[0]
    if top_dir in SKIP_DIRS or len(rel.parts) == 1:
        return None

    try:
        raw_html = path.read_text(encoding="utf-8", errors="ignore")
    except OSError:
        return None

    m_h1 = H1_RE.search(raw_html)
    if not m_h1:
        return None
    title = clean_inline(m_h1.group(1))
    if not title or title.startswith("C++ ") or "Standard library" in title:
        return None

    # Require either a header declaration or a t-dcl declaration table
    m_hdr = HEADER_RE.search(raw_html)
    m_dcl_table = DCL_TABLE_RE.search(raw_html)
    if not m_hdr and not m_dcl_table:
        return None

    primary, aliases = parse_title_names(title)
    if not primary:
        return None

    # Extract headers (typically inside t-dcl-begin, otherwise anywhere after h1)
    headers: List[str] = []
    header_src = m_dcl_table.group(1) if m_dcl_table else raw_html[m_h1.end():]
    for hm in HEADER_RE.finditer(header_src):
        h = html.unescape(hm.group(1)).strip()
        if h.startswith("<") and h.endswith(">") and h not in headers:
            headers.append(h)
    header_str = ", ".join(headers)

    # Extract declarations (synopsis) and C++ standard version
    decls: List[str] = []
    standard = ""
    if m_dcl_table:
        table_html = m_dcl_table.group(1)
        m_since = SINCE_RE.search(clean_inline(table_html))
        if m_since:
            standard = m_since.group(1)
        for row_html in DCL_ROW_RE.findall(table_html):
            tds = TD_RE.findall(row_html)
            if tds:
                decl = normalize_cpp_decl(tds[0])
                decl = re.sub(r"^\(\d+\)\s*", "", decl)
                if decl and not re.match(r"^\(\d+\)$", decl) and decl not in decls:
                    decls.append(decl)
            if len(decls) >= 6:
                break
    synopsis = "\n".join(decls)

    # Slice content starting after declaration table (or after h1)
    content_start = m_dcl_table.end() if m_dcl_table else m_h1.end()
    # Stop before footer / printfooter
    footer_idx = raw_html.find('<div class="printfooter"', content_start)
    body_html = raw_html[content_start:footer_idx] if footer_idx != -1 else raw_html[content_start:]

    sec_map = extract_section_map(body_html)

    # Intro paragraphs -> summary & description
    intro_html = sec_map.get("_intro", "")
    # Remove navboxes / tables from intro
    intro_clean_html = re.sub(r"<table[^>]*>.*?</table>", "", intro_html, flags=re.S)
    paragraphs = [clean_inline(p) for p in P_RE.findall(intro_clean_html)]
    paragraphs = [p for p in paragraphs if len(p) > 10]

    summary = paragraphs[0] if paragraphs else ""
    if len(summary) > 200:
        cut = summary.find(". ", 60)
        if cut != -1 and cut < 200:
            summary = summary[: cut + 1]
    description = "\n\n".join(paragraphs[:6])

    parameters = clean_html_text(sec_map.get("parameters", ""))
    return_value = clean_html_text(sec_map.get("return value", ""))
    errors = clean_html_text(sec_map.get("exceptions", ""))

    # See also
    see_also: List[str] = []
    if "see also" in sec_map:
        for cell in SEE_ALSO_LINK_RE.findall(sec_map["see also"]):
            sym = clean_inline(cell).split("\n")[0].strip()
            # Keep compact identifier-like names
            sym = re.sub(r"\s*\(.*$", "", sym).strip()
            if sym and sym != primary and sym not in see_also:
                see_also.append(sym)
            if len(see_also) >= 12:
                break

    if not synopsis and not summary:
        return None

    return {
        "name": primary,
        "source": "cpp",
        "header": header_str,
        "synopsis": synopsis,
        "summary": summary,
        "description": description,
        "parameters": parameters[:1500],
        "return_value": return_value[:1000],
        "errors": errors[:1000],
        "see_also": see_also,
        "standard": standard,
        "section": top_dir,
        "aliases": aliases,
    }


def ingest_cppreference(reference_root: Path, max_workers: int = 8) -> List[dict]:
    cpp_root = reference_root / "en" / "cpp"
    if not cpp_root.is_dir():
        return []

    html_files = sorted(cpp_root.rglob("*.html"))
    results: List[dict] = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=max_workers) as pool:
        futures = [pool.submit(parse_cppref_file, p, cpp_root) for p in html_files]
        for fut in concurrent.futures.as_completed(futures):
            rec = fut.result()
            if rec is not None:
                results.append(rec)

    return results
