"""Ingest C standard library and POSIX documentation from local man pages (sections 2 & 3)."""

from __future__ import annotations

import concurrent.futures
import os
import re
import shutil
import subprocess
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Set, Tuple

C_STD_HEADERS: Set[str] = {
    "assert.h", "complex.h", "ctype.h", "errno.h", "fenv.h", "float.h",
    "inttypes.h", "iso646.h", "limits.h", "locale.h", "math.h", "setjmp.h",
    "signal.h", "stdalign.h", "stdarg.h", "stdatomic.h", "stdbool.h",
    "stddef.h", "stdint.h", "stdio.h", "stdlib.h", "stdnoreturn.h",
    "string.h", "tgmath.h", "threads.h", "time.h", "uchar.h", "wchar.h",
    "wctype.h",
}

POSIX_HEADERS: Set[str] = {
    "aio.h", "arpa/inet.h", "cpio.h", "dirent.h", "dlfcn.h", "fcntl.h",
    "fmtmsg.h", "fnmatch.h", "ftw.h", "glob.h", "grp.h", "iconv.h",
    "langinfo.h", "libgen.h", "monetary.h", "mqueue.h", "ndbm.h",
    "net/if.h", "netdb.h", "netinet/in.h", "netinet/tcp.h", "nl_types.h",
    "poll.h", "pthread.h", "pwd.h", "regex.h", "sched.h", "search.h",
    "semaphore.h", "spawn.h", "strings.h", "stropts.h", "sys/ipc.h",
    "sys/mman.h", "sys/msg.h", "sys/resource.h", "sys/select.h",
    "sys/sem.h", "sys/shm.h", "sys/socket.h", "sys/stat.h",
    "sys/statvfs.h", "sys/time.h", "sys/times.h", "sys/types.h",
    "sys/uio.h", "sys/un.h", "sys/utsname.h", "sys/wait.h", "syslog.h",
    "tar.h", "termios.h", "trace.h", "ulimit.h", "unistd.h", "utime.h",
    "utmpx.h", "wordexp.h",
}

BACKSPACE_RE = re.compile(r".\x08")
INCLUDE_RE = re.compile(r"#\s*include\s*<([^>]+)>")
SECTION_HEADER_RE = re.compile(r"^([A-Z][A-Z0-9 /_-]{1,40})$")
SEE_ALSO_RE = re.compile(r"\b([A-Za-z_][A-Za-z0-9_]*)\s*\(\d[A-Za-z]*\)")


def find_man_roots() -> List[Path]:
    """Locate system manpage roots on macOS or Linux."""
    candidates: List[Path] = []
    # macOS CommandLineTools / Xcode SDK man pages
    sdk_man = Path("/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/share/man")
    if sdk_man.is_dir():
        candidates.append(sdk_man)
    for p in ("/usr/share/man", "/usr/local/share/man"):
        path = Path(p)
        if path.is_dir() and path not in candidates:
            candidates.append(path)
    return candidates


def collect_man_files(roots: Iterable[Path]) -> List[Tuple[Path, str]]:
    """Return deduplicated list of (filepath, section) for man2 and man3."""
    seen_real: Set[str] = set()
    files: List[Tuple[Path, str]] = []
    for root in roots:
        for sec in ("2", "3"):
            sec_dir = root / f"man{sec}"
            if not sec_dir.is_dir():
                continue
            for entry in sorted(sec_dir.iterdir()):
                name = entry.name
                # Match *.2, *.2.gz, *.3, *.3.gz only (skip .3pm, .3tcl, .3ssl, .3x, etc.)
                if not (name.endswith(f".{sec}") or name.endswith(f".{sec}.gz")):
                    continue
                real = os.path.realpath(entry)
                if real in seen_real:
                    continue
                seen_real.add(real)
                files.append((entry, sec))
    return files


def strip_overstrikes(text: str) -> str:
    """Remove roff/mandoc backspace overstriking without spawning `col`."""
    prev = None
    while prev != text:
        prev = text
        text = BACKSPACE_RE.sub("", text)
    return text


def render_man_file(path: Path, mandoc_bin: Optional[str]) -> Optional[str]:
    try:
        if mandoc_bin:
            proc = subprocess.run(
                [mandoc_bin, "-T", "ascii", "-O", "width=88", str(path)],
                capture_output=True,
                text=True,
                errors="replace",
                timeout=5,
            )
            if proc.returncode == 0 and proc.stdout.strip():
                return strip_overstrikes(proc.stdout)
        else:
            env = dict(os.environ, MANWIDTH="88", PAGER="cat")
            proc = subprocess.run(
                ["man", str(path)],
                capture_output=True,
                text=True,
                errors="replace",
                env=env,
                timeout=5,
            )
            if proc.returncode == 0 and proc.stdout.strip():
                return strip_overstrikes(proc.stdout)
    except Exception:
        return None
    return None


def dedent_block(lines: List[str]) -> str:
    # Trim leading/trailing blank lines
    while lines and not lines[0].strip():
        lines.pop(0)
    while lines and not lines[-1].strip():
        lines.pop()
    if not lines:
        return ""
    indents = [len(l) - len(l.lstrip(" \t")) for l in lines if l.strip()]
    min_indent = min(indents) if indents else 0
    cleaned = [l[min_indent:].rstrip() if len(l) >= min_indent else "" for l in lines]
    # Collapse runs of >2 blank lines
    out: List[str] = []
    blank_run = 0
    for l in cleaned:
        if not l:
            blank_run += 1
            if blank_run <= 1:
                out.append("")
        else:
            blank_run = 0
            out.append(l)
    return "\n".join(out).strip()


def split_sections(rendered: str) -> Dict[str, str]:
    lines = rendered.splitlines()
    # Drop first header line and last footer line (mandoc page chrome)
    if lines and "(" in lines[0] and ")" in lines[0]:
        lines = lines[1:]
    if lines and (re.search(r"\b\d{4}\b", lines[-1]) or "(" in lines[-1]):
        lines = lines[:-1]

    sections: Dict[str, List[str]] = {}
    current: Optional[str] = None
    for line in lines:
        if not line.startswith(" ") and not line.startswith("\t"):
            m = SECTION_HEADER_RE.match(line.strip())
            if m:
                current = m.group(1).strip()
                sections.setdefault(current, [])
                continue
        if current is not None:
            sections[current].append(line)

    return {k: dedent_block(v) for k, v in sections.items()}


def parse_name_section(name_text: str, fallback_stem: str) -> Tuple[str, List[str], str]:
    """Extract (primary_name, aliases, one-line summary) from NAME section."""
    joined = " ".join(line.strip() for line in name_text.splitlines() if line.strip())
    # Split on " - " or " -- " or unicode dash
    parts = re.split(r"\s+(?:--?|\u2013|\u2014)\s+", joined, maxsplit=1)
    left = parts[0] if parts else fallback_stem
    summary = parts[1].strip() if len(parts) > 1 else ""
    if summary and not summary.endswith("."):
        summary += "."

    raw_names = [n.strip() for n in left.split(",") if n.strip()]
    valid_names = [n for n in raw_names if re.match(r"^[A-Za-z_][A-Za-z0-9_]*$", n)]
    if not valid_names:
        valid_names = [fallback_stem]

    # Prefer the first name listed in the man page's NAME section (canonical page name)
    primary = valid_names[0]
    aliases = [n for n in valid_names if n != primary]
    if fallback_stem and fallback_stem != primary and fallback_stem not in aliases:
        if re.match(r"^[A-Za-z_][A-Za-z0-9_]*$", fallback_stem):
            aliases.append(fallback_stem)
    return primary, aliases, summary


def classify_source(section: str, headers: List[str], standards_text: str) -> Optional[str]:
    """Return 'c', 'posix', or None (skip non-C/POSIX pages like ncurses/ldap/etc.)."""
    has_c = any(h in C_STD_HEADERS for h in headers)
    has_posix = any(h in POSIX_HEADERS for h in headers)

    if section == "2":
        # System calls are POSIX/Unix
        if has_posix or has_c or not headers:
            return "posix"
        return None

    if has_posix and not has_c:
        return "posix"
    if has_c and not has_posix:
        # Check if it's a POSIX extension living in a C header (e.g. fdopen, sigaction, strtok_r)
        if re.search(r"IEEE Std 1003|POSIX", standards_text) and not re.search(
            r"ISO/IEC 9899|ANSI|C89|C90|C99|C11|C17", standards_text
        ):
            return "posix"
        return "c"
    if has_c and has_posix:
        return "posix"
    return None


def parse_single_man_page(path: Path, section: str, mandoc_bin: Optional[str]) -> Optional[dict]:
    rendered = render_man_file(path, mandoc_bin)
    if not rendered:
        return None

    sections = split_sections(rendered)
    synopsis = sections.get("SYNOPSIS", "")
    name_sec = sections.get("NAME", "")
    if not name_sec or not synopsis:
        return None

    headers = INCLUDE_RE.findall(synopsis)
    standards = sections.get("STANDARDS", "") or sections.get("CONFORMING TO", "")
    source = classify_source(section, headers, standards)
    if source is None:
        return None

    stem = path.name
    if stem.endswith(".gz"):
        stem = stem[:-3]
    if "." in stem:
        stem = stem.rsplit(".", 1)[0]

    primary, aliases, summary = parse_name_section(name_sec, stem)
    if not primary:
        return None

    # Deduplicate headers preserving order
    unique_headers: List[str] = []
    for h in headers:
        tag = f"<{h}>"
        if tag not in unique_headers:
            unique_headers.append(tag)
    header_str = ", ".join(unique_headers)

    description = sections.get("DESCRIPTION", "")
    if not summary and description:
        first_sentence = description.split("\n\n", 1)[0].replace("\n", " ").strip()
        summary = first_sentence[:140]

    return_value = sections.get("RETURN VALUES", "") or sections.get("RETURN VALUE", "")
    errors = sections.get("ERRORS", "")

    see_also_raw = sections.get("SEE ALSO", "")
    see_also: List[str] = []
    for m in SEE_ALSO_RE.finditer(see_also_raw):
        sym = m.group(1)
        if sym != primary and sym not in see_also:
            see_also.append(sym)

    # Extract concise standard tag if present
    standard_line = ""
    if standards:
        first_line = " ".join(standards.splitlines()[:2]).strip()
        if re.search(r"C11|9899:2011", first_line):
            standard_line = "C11"
        elif re.search(r"C99|9899:1999", first_line):
            standard_line = "C99"
        elif re.search(r"C89|C90|9899:1990|ANSI", first_line):
            standard_line = "C89"
        elif re.search(r"1003\.1-2008|POSIX\.1-2008", first_line):
            standard_line = "POSIX.1-2008"
        elif re.search(r"1003\.1-2001|POSIX\.1-2001", first_line):
            standard_line = "POSIX.1-2001"
        elif re.search(r"POSIX|1003\.1", first_line):
            standard_line = "POSIX"

    return {
        "name": primary,
        "source": source,
        "header": header_str,
        "synopsis": synopsis,
        "summary": summary,
        "description": description,
        "parameters": "",
        "return_value": return_value,
        "errors": errors,
        "see_also": see_also[:12],
        "standard": standard_line,
        "section": section,
        "aliases": aliases,
    }


def ingest_man_pages(max_workers: int = 8) -> List[dict]:
    roots = find_man_roots()
    if not roots:
        return []
    files = collect_man_files(roots)
    mandoc_bin = shutil.which("mandoc")

    results: List[dict] = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=max_workers) as pool:
        futures = [pool.submit(parse_single_man_page, p, sec, mandoc_bin) for p, sec in files]
        for fut in concurrent.futures.as_completed(futures):
            rec = fut.result()
            if rec is not None:
                results.append(rec)

    return results
