#!/usr/bin/env python3
"""Automate bit-for-bit numerical and RNG parity verification for ADEF.

Builds and executes both a base commit (typically git merge-base) and a head
revision (typically HEAD or the current working tree) under the exact same OS,
compiler, and C++ standard library, then compares all per-run and summary CSV
outputs byte-for-byte across all built-in algorithm configurations.
"""

from __future__ import annotations

import argparse
import concurrent.futures
import copy
import hashlib
import json
import os
import platform
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, Iterable, List, Mapping, Optional, Sequence, Set, Tuple


DEFAULT_PROBLEMS: Tuple[str, ...] = ("Sphere", "Rastrigin")
DEFAULT_RUNS: int = 3
DEFAULT_MAX_GENERATIONS: int = 1000
DEFAULT_SEED: int = 42
DEFAULT_TIMEOUT_SECONDS: int = 300
REQUIRED_STATISTICS_ITEMS: Tuple[str, ...] = ("parents", "offspring", "f", "cr")
EXCLUDED_EXAMPLE_FILES: frozenset[str] = frozenset({"fully_exp.json"})
MAX_UINT32: int = 0xFFFFFFFF

# Fallback Problem::name() display names for built-in problems whose CSV prefix
# differs from their PrototypeManager JSON classname.
BUILTIN_PROBLEM_DISPLAY_NAMES: Dict[str, str] = {
    "BentCigar": "Bent Cigar",
    "GeneralizedPenalizedNo1": "Generalized Penalized No.1",
    "GeneralizedPenalizedNo2": "Generalized Penalized No.2",
    "GeneralizedSchwefel2pt26": "Generalized Schwefel 2.26",
    "GoldsteinPrice": "Goldstein-Price",
    "HartmanNo1": "Hartman No.1",
    "HartmanNo2": "Hartman No.2",
    "QuarticFunctionWithNoise": "Quartic Function with Noise",
    "Schwefel1pt2": "Schwefel 1.2",
    "Schwefel2pt21": "Schwefel 2.21",
    "Schwefel2pt22": "Schwefel 2.22",
    "ShekelFoxholes": "Shekel Foxholes",
    "ShekelNo1": "Shekel No.1",
    "ShekelNo2": "Shekel No.2",
    "ShekelNo3": "Shekel No.3",
    "SixHumpCamelBack": "Six-Hump Camel-Back",
}

STATUS_BIT_EXACT = "BIT-EXACT"
STATUS_CHANGED = "CHANGED"
STATUS_ADDED = "ADDED"
STATUS_REMOVED = "REMOVED"
STATUS_ERROR = "ERROR"

SUMMARY_CATEGORY = "summary"
OTHER_CATEGORY = "other"

_PR_DIRECTIVE_RE = re.compile(
    r"^\s*(?:<!--\s*)?(?:[-*]\s+)?"
    r"(?:"
    r"(?P<d1>\*\*|__|`)parity-allow-changed\s*:\s*(?P=d1)"
    r"|"
    r"(?P<d2>\*\*|__|`)parity-allow-changed(?P=d2)\s*:"
    r"|"
    r"parity-allow-changed\s*:"
    r")"
    r"\s*(?P<value>.+?)\s*(?:-->)?\s*$",
    re.IGNORECASE,
)
_FENCE_RE = re.compile(r"^\s*(`{3,}|~{3,})")
_CPP_COMMENT_OR_LITERAL_RE = re.compile(
    r'R"(?P<rdelim>[^\s()\\]{0,16})\([\s\S]*?\)(?P=rdelim)"'
    r'|"(?:\\.|[^"\\])*"'
    r"|(?:(?:u8|[uUL])|(?<![0-9A-Za-z_]))'(?:\\.|[^'\\\n]){1,4}'"
    r"|//[^\n]*"
    r"|/\*[\s\S]*?\*/"
)
_CPP_RAW_STRING_AT_RE = re.compile(
    r'R"(?P<rdelim>[^\s()\\]{0,16})\([\s\S]*?\)(?P=rdelim)"'
)
_CPP_CHAR_LITERAL_AT_RE = re.compile(r"'(?:\\.|[^'\\\n]){1,4}'")
_C_STRING_LITERAL_RE = re.compile(r'(?:u8|[uUL])?"((?:\\.|[^"\\])*)"')
_CPP_STRING_SEQ_RE = re.compile(r'^\s*(?:(?:u8|[uUL])?"(?:\\.|[^"\\])*"\s*)+$')
_CTOR_HEADER_RE = re.compile(
    r"\b(?:(?P<qual>[A-Za-z_]\w*)\s*::\s*)?"
    r"(?P<cls>[A-Za-z_]\w*)\s*\(\s*(?:void\s*)?\)"
    r"(?:\s*noexcept(?:\s*\([^)]*\))?)?\s*:\s*",
)
_INIT_NAME_AT_RE = re.compile(
    r"\s*(?P<name>(?:::\s*)?[A-Za-z_]\w*(?:\s*::\s*[A-Za-z_]\w*)*)\s*"
)
_REGISTER_TYPE_RE = re.compile(
    r'\bregister_type\s*\(\s*(?P<reg>(?:(?:u8|[uUL])?"(?:\\.|[^"\\])*"\s*)+),\s*'
    r"std::make_shared\s*<\s*(?:(?:::)?[A-Za-z_]\w*\s*::\s*)*"
    r"(?P<cls>[A-Za-z_]\w*)\s*>\s*\(\s*\)\s*\)",
    re.DOTALL,
)


@dataclass(frozen=True)
class ConfigSpec:
    config_id: str
    rel_path: str


@dataclass(frozen=True)
class PreparedRunTask:
    config_path: Path
    out_dir: Path
    expected_files: Dict[str, str]
    seeds_used: List[int]


@dataclass(frozen=True)
class FileDiff:
    filename: str
    category: str
    reason: str
    first_diff_line: Optional[int] = None
    base_preview: Optional[str] = None
    head_preview: Optional[str] = None


@dataclass
class RunOutcome:
    success: bool
    return_code: int
    duration_seconds: float
    error_message: str = ""
    expected_files: Dict[str, str] = field(default_factory=dict)
    produced_files: Set[str] = field(default_factory=set)
    seeds_used: List[int] = field(default_factory=list)


@dataclass
class ConfigResult:
    config_id: str
    rel_path: str
    status: str
    allowed: bool
    assessment: str
    total_files_compared: int = 0
    differing_files: int = 0
    category_counts: Dict[str, Tuple[int, int]] = field(default_factory=dict)
    diffs: List[FileDiff] = field(default_factory=list)
    base_duration_seconds: float = 0.0
    head_duration_seconds: float = 0.0
    seeds_used: List[int] = field(default_factory=list)
    details: str = ""


@dataclass
class ParityReport:
    base_commit: str
    head_commit: str
    base_description: str
    head_description: str
    platform_info: str
    compiler_info: str
    build_type: str
    problems: List[str]
    runs: int
    max_generations: int
    forced_seed: Optional[int]
    default_seed: int
    allow_all: bool
    allow_changed: List[str]
    unrecognized_allow_changed: List[str]
    advisory: bool
    results: List[ConfigResult]
    passed: bool
    total_duration_seconds: float
    build_error: Optional[str] = None


def discover_configs(src_dir: Path) -> Dict[str, ConfigSpec]:
    """Discover built-in single-algorithm configs in a repository source tree."""
    discovered: Dict[str, ConfigSpec] = {}
    root_cfg = src_dir / "config.json"
    if root_cfg.is_file():
        discovered["config.json"] = ConfigSpec(
            config_id="config.json", rel_path="config.json"
        )

    example_dir = src_dir / "example"
    if example_dir.is_dir():
        for path in sorted(example_dir.glob("*.json"), key=lambda p: p.name.lower()):
            if path.name in EXCLUDED_EXAMPLE_FILES or not path.is_file():
                continue
            cfg_id = path.stem
            discovered[cfg_id] = ConfigSpec(
                config_id=cfg_id, rel_path=f"example/{path.name}"
            )
    return discovered


def canonical_config_order(config_ids: Iterable[str]) -> List[str]:
    """Return a deterministic, human-friendly ordering of config IDs."""

    def sort_key(cid: str) -> Tuple[int, str]:
        if cid == "config.json":
            return (0, cid.lower())
        if cid == "rand1bin_F0.5CR0.5":
            return (1, cid.lower())
        return (2, cid.lower())

    return sorted(set(config_ids), key=sort_key)


def build_config_alias_map(specs: Dict[str, ConfigSpec]) -> Dict[str, str]:
    """Map normalized aliases (ID, filename, relative path) to canonical config_id."""
    aliases: Dict[str, str] = {}
    for cid, spec in specs.items():
        rel_norm = spec.rel_path.replace("\\", "/").lower()
        name_norm = Path(spec.rel_path).name.lower()
        stem_norm = Path(spec.rel_path).stem.lower()
        aliases[cid.lower()] = cid
        aliases[rel_norm] = cid
        aliases[name_norm] = cid
        if cid == "config.json":
            aliases["config"] = cid
        else:
            aliases[stem_norm] = cid
    return aliases


def strip_fenced_code_blocks(text: str) -> str:
    """Remove Markdown fenced code blocks (``` or ~~~) so examples are not parsed."""
    kept: List[str] = []
    active_fence_char: Optional[str] = None
    active_fence_len: int = 0

    for line in text.splitlines():
        match = _FENCE_RE.match(line)
        if match:
            fence = match.group(1)
            if active_fence_char is None:
                # CommonMark: a backtick code fence info string cannot contain
                # backticks (otherwise the line starts with an inline code span).
                if fence[0] == "`" and "`" in line[match.end():]:
                    kept.append(line)
                    continue
                active_fence_char = fence[0]
                active_fence_len = len(fence)
                continue
            if fence[0] == active_fence_char and len(fence) >= active_fence_len:
                if line[match.end():].strip() == "":
                    active_fence_char = None
                    active_fence_len = 0
                    continue
        if active_fence_char is None:
            kept.append(line)
    return "\n".join(kept)


def _normalize_config_token(token: str) -> str:
    norm = token.replace("\\", "/")
    while norm.startswith("./"):
        norm = norm[2:]
    return norm.lower()


def _tokenize_list_value(
    value: str, *, skip_none: bool, strip_comments: bool = False
) -> List[str]:
    """Split a comma/semicolon/whitespace-separated list into raw tokens."""
    if strip_comments:
        hash_pos = value.find("#")
        if hash_pos != -1:
            value = value[:hash_pos]

    tokens: List[str] = []
    for raw in re.split(r"[\s,;]+", value.strip()):
        cleaned = raw.strip("`\"'").strip()
        if not cleaned:
            continue
        if skip_none and cleaned.lower() == "none":
            continue
        tokens.append(cleaned)
    return tokens


def _tokenize_allow_value(value: str) -> List[str]:
    """Split a comma/whitespace-separated allowlist directive into raw tokens."""
    return _tokenize_list_value(value, skip_none=True, strip_comments=True)


def parse_problems(raw_problems: Sequence[str]) -> List[str]:
    """Parse and deduplicate comma/whitespace-separated problem classnames."""
    deduped: List[str] = []
    for raw_item in raw_problems:
        for token in _tokenize_list_value(raw_item, skip_none=False):
            if token not in deduped:
                deduped.append(token)
    if not deduped:
        raise RuntimeError(
            "At least one benchmark problem must be specified via --problems."
        )
    return deduped


def _strip_cpp_comments(source: str) -> str:
    """Strip C/C++ comments while preserving string and character literals."""
    return _CPP_COMMENT_OR_LITERAL_RE.sub(
        lambda match: " " if match.group(0).startswith(("//", "/*")) else match.group(0),
        source,
    )


def _unescape_cpp_string(raw: str) -> str:
    """Decode common C++ string literal escape sequences."""
    escapes = {
        "\\": "\\",
        '"': '"',
        "'": "'",
        "n": "\n",
        "r": "\r",
        "t": "\t",
    }
    return re.sub(r"\\(.)", lambda match: escapes.get(match.group(1), match.group(1)), raw)


def _decode_cpp_string_literals(expr: str) -> Optional[str]:
    """Decode adjacent C++ string literals, returning None if non-literal tokens exist."""
    if not _CPP_STRING_SEQ_RE.match(expr):
        return None
    return "".join(
        _unescape_cpp_string(lit.group(1))
        for lit in _C_STRING_LITERAL_RE.finditer(expr)
    )


def _is_char_literal_start(source: str, pos: int) -> bool:
    """Distinguish a C++ character literal from a numeric digit separator."""
    if pos == 0:
        return True
    prev = source[pos - 1]
    if not (prev.isalnum() or prev == "_"):
        return True
    if prev in ("u", "U", "L"):
        return pos == 1 or not (source[pos - 2].isalnum() or source[pos - 2] == "_")
    if prev == "8" and pos >= 2 and source[pos - 2] == "u":
        return pos == 2 or not (source[pos - 3].isalnum() or source[pos - 3] == "_")
    return False


def _find_matching_delimiter(source: str, open_pos: int) -> Optional[int]:
    """Find the matching closing delimiter for '(', '{', or '<' at open_pos."""
    open_ch = source[open_pos]
    close_ch = {"(": ")", "{": "}", "<": ">"}[open_ch]
    depth = 0
    pos = open_pos
    length = len(source)

    while pos < length:
        ch = source[pos]
        if ch == "R" and pos + 1 < length and source[pos + 1] == '"':
            raw_match = _CPP_RAW_STRING_AT_RE.match(source, pos)
            if raw_match:
                pos = raw_match.end()
                continue
        if ch == '"':
            pos += 1
            while pos < length:
                if source[pos] == "\\":
                    pos += 2
                elif source[pos] == '"':
                    pos += 1
                    break
                else:
                    pos += 1
            continue
        if ch == "'" and _is_char_literal_start(source, pos):
            char_match = _CPP_CHAR_LITERAL_AT_RE.match(source, pos)
            if char_match:
                pos = char_match.end()
                continue
        if ch == open_ch:
            depth += 1
        elif ch == close_ch:
            depth -= 1
            if depth == 0:
                return pos
        pos += 1

    return None


def _extract_problem_ctor_display_name(cleaned: str, init_start: int) -> Optional[str]:
    """Scan a C++ constructor member-initializer list for a Problem(\"...\") call."""
    pos = init_start
    length = len(cleaned)

    while pos < length:
        name_match = _INIT_NAME_AT_RE.match(cleaned, pos)
        if not name_match:
            return None
        base_name = re.sub(r"\s+", "", name_match.group("name"))
        pos = name_match.end()

        if pos < length and cleaned[pos] == "<":
            template_end = _find_matching_delimiter(cleaned, pos)
            if template_end is None:
                return None
            pos = template_end + 1
            while pos < length and cleaned[pos].isspace():
                pos += 1

        if pos >= length or cleaned[pos] not in ("(", "{"):
            return None
        close_pos = _find_matching_delimiter(cleaned, pos)
        if close_pos is None:
            return None

        if base_name == "Problem" or base_name.endswith("::Problem"):
            display_name = _decode_cpp_string_literals(cleaned[pos + 1 : close_pos])
            if display_name:
                return display_name

        pos = close_pos + 1
        while pos < length and cleaned[pos].isspace():
            pos += 1
        if pos < length and cleaned[pos] == ",":
            pos += 1
            continue
        return None

    return None


def discover_problem_display_names(src_dir: Path) -> Dict[str, str]:
    """Discover Problem JSON classname -> Problem::name() mappings from C++ sources."""
    class_to_display: Dict[str, str] = {}
    search_roots: Tuple[Tuple[Path, Tuple[str, ...]], ...] = (
        (src_dir / "include" / "problem", (".h", ".hpp")),
        (src_dir / "src" / "problem", (".cpp", ".cc", ".cxx", ".h", ".hpp")),
    )
    for root, suffixes in search_roots:
        if not root.is_dir():
            continue
        for path in sorted(root.rglob("*"), key=lambda p: p.as_posix().lower()):
            if not path.is_file() or path.suffix.lower() not in suffixes:
                continue
            try:
                text = path.read_text(encoding="utf-8", errors="replace")
            except OSError:
                continue
            cleaned = _strip_cpp_comments(text)
            for match in _CTOR_HEADER_RE.finditer(cleaned):
                qual = match.group("qual")
                cls = match.group("cls")
                if qual is not None and qual != cls:
                    continue
                display_name = _extract_problem_ctor_display_name(cleaned, match.end())
                if display_name:
                    class_to_display[cls] = display_name

    resolved: Dict[str, str] = dict(class_to_display)
    adef_cpp = src_dir / "src" / "adef.cpp"
    if adef_cpp.is_file():
        try:
            cleaned = _strip_cpp_comments(
                adef_cpp.read_text(encoding="utf-8", errors="replace")
            )
        except OSError:
            cleaned = ""
        for match in _REGISTER_TYPE_RE.finditer(cleaned):
            reg_name = _decode_cpp_string_literals(match.group("reg"))
            cls_name = match.group("cls")
            if reg_name and cls_name in class_to_display:
                resolved[reg_name] = class_to_display[cls_name]

    return resolved


def resolve_problem_display_names(src_dir: Path) -> Dict[str, str]:
    """Return problem classname -> display name map for src_dir with built-in fallbacks."""
    resolved = dict(BUILTIN_PROBLEM_DISPLAY_NAMES)
    resolved.update(discover_problem_display_names(src_dir))
    return resolved


def parse_allow_changed_from_pr_body(body: str) -> List[str]:
    """Extract allow-changed tokens from Parity-Allow-Changed directives in PR text."""
    if not body:
        return []
    stripped = strip_fenced_code_blocks(body)
    tokens: List[str] = []
    for line in stripped.splitlines():
        match = _PR_DIRECTIVE_RE.match(line)
        if not match:
            continue
        tokens.extend(_tokenize_allow_value(match.group("value")))
    return tokens


def resolve_allow_changed(
    raw_tokens: Iterable[str], alias_map: Mapping[str, str]
) -> Tuple[bool, Set[str], List[str]]:
    """Resolve raw allowlist tokens against known config aliases."""
    allow_all = False
    allowed_ids: Set[str] = set()
    unrecognized: List[str] = []

    for token in raw_tokens:
        for part in _tokenize_allow_value(token):
            norm = _normalize_config_token(part)
            if norm in ("all", "*"):
                allow_all = True
            elif norm in alias_map:
                allowed_ids.add(alias_map[norm])
            else:
                if part not in unrecognized:
                    unrecognized.append(part)

    return allow_all, allowed_ids, unrecognized


def _resolve_template_seed(
    template: Mapping[str, Any], forced_seed: Optional[int], default_seed: int
) -> Tuple[str, int]:
    """Determine the Random classname and deterministic uint32 seed for a template."""
    random_cfg = template.get("Random")
    random_classname = "Random"
    existing_seed: Optional[int] = None
    if isinstance(random_cfg, dict):
        if isinstance(random_cfg.get("classname"), str) and random_cfg["classname"]:
            random_classname = random_cfg["classname"]
        raw_seed = random_cfg.get("seed")
        if (
            isinstance(raw_seed, int)
            and not isinstance(raw_seed, bool)
            and 0 <= raw_seed <= MAX_UINT32
        ):
            existing_seed = raw_seed

    if forced_seed is not None:
        return random_classname, forced_seed
    if existing_seed is not None:
        return random_classname, existing_seed
    return random_classname, default_seed


def prepare_parity_config(
    raw_config: Dict[str, Any],
    problems: Sequence[str],
    runs: int,
    max_generations: int,
    forced_seed: Optional[int],
    default_seed: int,
    problem_display_names: Optional[Mapping[str, str]] = None,
) -> Tuple[Dict[str, Any], Dict[str, str], List[int]]:
    """Build a deterministic multi-problem parity config and expected file manifest."""
    if not isinstance(raw_config, dict) or not isinstance(raw_config.get("System"), dict):
        raise ValueError("Configuration missing top-level 'System' object.")

    prepared = copy.deepcopy(raw_config)
    system_cfg = prepared["System"]
    raw_experiments = system_cfg.get("Experiment")
    if not isinstance(raw_experiments, list) or not raw_experiments:
        raise ValueError("Configuration 'System.Experiment' must be a non-empty list.")

    sys_name = system_cfg.get("name", "system")
    if not isinstance(sys_name, str) or not sys_name:
        raise ValueError("Configuration 'System.name' must be a non-empty string.")

    # Deduplicate template experiments by algorithm_name to avoid output collisions.
    template_experiments: List[Dict[str, Any]] = []
    seen_algos: Set[str] = set()
    for exp in raw_experiments:
        if not isinstance(exp, dict):
            raise ValueError("Each Experiment entry must be an object.")
        repos = exp.get("Repository")
        if not isinstance(repos, dict):
            raise ValueError("Experiment missing 'Repository' object.")
        algo_name = repos.get("algorithm_name")
        if not isinstance(algo_name, str) or not algo_name:
            raise ValueError("Repository missing non-empty 'algorithm_name'.")
        if algo_name not in seen_algos:
            seen_algos.add(algo_name)
            template_experiments.append(exp)

    display_map: Mapping[str, str] = (
        BUILTIN_PROBLEM_DISPLAY_NAMES
        if problem_display_names is None
        else problem_display_names
    )

    expanded_experiments: List[Dict[str, Any]] = []
    expected_files: Dict[str, str] = {}
    seen_prefixes: Dict[str, str] = {}
    seeds_used: List[int] = []

    for template in template_experiments:
        random_classname, effective_seed = _resolve_template_seed(
            template, forced_seed, default_seed
        )
        if effective_seed not in seeds_used:
            seeds_used.append(effective_seed)

        for problem in problems:
            exp = copy.deepcopy(template)
            exp["Random"] = {"classname": random_classname, "seed": effective_seed}
            exp["number_of_runs"] = runs

            repos = exp["Repository"]
            evolution = repos.get("Evolution")
            if not isinstance(evolution, dict):
                raise ValueError("Repository missing 'Evolution' object.")
            evolution["max_generation"] = max_generations

            repos["Problem"] = {"classname": problem}

            stats = repos.get("Statistics")
            if not isinstance(stats, dict):
                raise ValueError("Repository missing 'Statistics' object.")
            items = stats.get("item")
            if not isinstance(items, list):
                items = []
                stats["item"] = items
            for required_item in REQUIRED_STATISTICS_ITEMS:
                if required_item not in items:
                    items.append(required_item)

            algo_name = repos["algorithm_name"]
            display_name = display_map.get(problem, problem)
            prefix = f"{algo_name}_{display_name}"
            if prefix in seen_prefixes:
                raise ValueError(
                    f"Duplicate CSV output prefix '{prefix}' for problems "
                    f"'{seen_prefixes[prefix]}' and '{problem}'."
                )
            seen_prefixes[prefix] = problem
            expected_files[f"{prefix}.csv"] = problem
            for run_idx in range(1, runs + 1):
                expected_files[f"{prefix}_run{run_idx}_best_fitness.csv"] = problem
                for stat_item in REQUIRED_STATISTICS_ITEMS:
                    expected_files[f"{prefix}_run{run_idx}_{stat_item}.csv"] = problem

            expanded_experiments.append(exp)

    system_cfg["Experiment"] = expanded_experiments

    for suffix in ("FEs", "Error", "Fitness_so_far", "success_performance"):
        expected_files[f"{sys_name}_{suffix}.csv"] = SUMMARY_CATEGORY

    return prepared, expected_files, seeds_used


def _truncate(text: str, limit: int) -> str:
    if len(text) <= limit:
        return text
    return text[: limit - 3] + "..."


def _diff_snippet(a: str, b: str, limit: int) -> Tuple[str, str]:
    """Return truncated previews focused around the first differing character."""
    if len(a) <= limit and len(b) <= limit:
        return a, b
    common = 0
    min_len = min(len(a), len(b))
    while common < min_len and a[common] == b[common]:
        common += 1
    if common < max(limit - 24, 16):
        return _truncate(a, limit), _truncate(b, limit)
    start = max(0, common - 24)
    window = max(limit - 6, 20)

    def _slice(s: str) -> str:
        prefix = "..." if start > 0 else ""
        end = start + window
        suffix = "..." if end < len(s) else ""
        return f"{prefix}{s[start:end]}{suffix}"

    return _slice(a), _slice(b)


def compute_first_line_diff(
    base_bytes: bytes, head_bytes: bytes, max_preview: int = 120
) -> Tuple[int, str, str]:
    """Return 1-based line number and truncated previews of the first byte difference."""
    base_lines = base_bytes.splitlines(keepends=True)
    head_lines = head_bytes.splitlines(keepends=True)
    max_lines = max(len(base_lines), len(head_lines))

    for idx in range(max_lines):
        b_line = base_lines[idx] if idx < len(base_lines) else b"<EOF>"
        h_line = head_lines[idx] if idx < len(head_lines) else b"<EOF>"
        if b_line != h_line:
            b_text = b_line.decode("utf-8", errors="replace")
            h_text = h_line.decode("utf-8", errors="replace")
            if b_text.rstrip("\r\n") == h_text.rstrip("\r\n"):
                b_preview, h_preview = _diff_snippet(repr(b_text), repr(h_text), max_preview)
            else:
                b_preview, h_preview = _diff_snippet(
                    b_text.rstrip("\r\n"), h_text.rstrip("\r\n"), max_preview
                )
            return idx + 1, b_preview, h_preview

    return 1, "<identical lines, byte mismatch>", "<identical lines, byte mismatch>"


def _list_relative_files(directory: Path) -> Set[str]:
    """Return relative POSIX paths for all regular files inside directory."""
    if not directory.is_dir():
        return set()
    return {
        p.relative_to(directory).as_posix()
        for p in directory.rglob("*")
        if p.is_file()
    }


def compare_output_directories(
    base_dir: Path,
    head_dir: Path,
    base_expected: Dict[str, str],
    head_expected: Dict[str, str],
) -> Tuple[List[FileDiff], Dict[str, Tuple[int, int]], int]:
    """Compare all files produced in base_dir and head_dir byte-for-byte."""
    base_files = _list_relative_files(base_dir)
    head_files = _list_relative_files(head_dir)
    all_files = sorted(base_files | head_files)

    category_lookup: Dict[str, str] = {}
    category_lookup.update(base_expected)
    category_lookup.update(head_expected)

    diffs: List[FileDiff] = []
    exact_counts: Dict[str, int] = {}
    total_counts: Dict[str, int] = {}

    for filename in all_files:
        category = category_lookup.get(filename, OTHER_CATEGORY)
        total_counts[category] = total_counts.get(category, 0) + 1
        exact_counts.setdefault(category, 0)

        in_base = filename in base_files
        in_head = filename in head_files
        if not in_base:
            diffs.append(
                FileDiff(
                    filename=filename,
                    category=category,
                    reason="only present in HEAD output",
                )
            )
            continue
        if not in_head:
            diffs.append(
                FileDiff(
                    filename=filename,
                    category=category,
                    reason="missing from HEAD output (present in base)",
                )
            )
            continue

        base_bytes = (base_dir / filename).read_bytes()
        head_bytes = (head_dir / filename).read_bytes()
        if base_bytes == head_bytes:
            exact_counts[category] += 1
        else:
            line_no, base_prev, head_prev = compute_first_line_diff(
                base_bytes, head_bytes
            )
            b_hash = hashlib.sha256(base_bytes).hexdigest()[:12]
            h_hash = hashlib.sha256(head_bytes).hexdigest()[:12]
            diffs.append(
                FileDiff(
                    filename=filename,
                    category=category,
                    reason=f"byte mismatch (sha256 {b_hash} vs {h_hash})",
                    first_diff_line=line_no,
                    base_preview=base_prev,
                    head_preview=head_prev,
                )
            )

    category_counts = {
        cat: (exact_counts.get(cat, 0), total_counts[cat])
        for cat in total_counts
    }
    return diffs, category_counts, len(all_files)


def evaluate_verdict(
    results: Sequence[ConfigResult], advisory: bool
) -> Tuple[bool, int]:
    """Determine overall pass/fail and exit code from per-config results."""
    has_error = any(r.status == STATUS_ERROR for r in results)
    has_unexpected = any(
        r.status in (STATUS_CHANGED, STATUS_REMOVED) and not r.allowed
        for r in results
    )
    if has_error:
        return False, 1
    if has_unexpected and not advisory:
        return False, 1
    return True, 0


def _fmt_category_cell(
    result: ConfigResult, category: str
) -> str:
    if result.status == STATUS_ADDED:
        counts = result.category_counts.get(category)
        return f"{counts[1]} files (HEAD)" if counts else "-"
    if result.status in (STATUS_REMOVED, STATUS_ERROR):
        return "-"
    counts = result.category_counts.get(category)
    if not counts:
        return "-"
    exact, total = counts
    return f"{exact}/{total} exact"


def _summarize_counts(results: Sequence[ConfigResult]) -> str:
    n_exact = sum(1 for r in results if r.status == STATUS_BIT_EXACT)
    n_chg_exp = sum(1 for r in results if r.status == STATUS_CHANGED and r.allowed)
    n_chg_unexp = sum(
        1 for r in results if r.status == STATUS_CHANGED and not r.allowed
    )
    n_added = sum(1 for r in results if r.status == STATUS_ADDED)
    n_removed = sum(1 for r in results if r.status == STATUS_REMOVED)
    n_error = sum(1 for r in results if r.status == STATUS_ERROR)

    parts = [f"{n_exact} `{STATUS_BIT_EXACT}`"]
    if n_chg_exp:
        parts.append(f"{n_chg_exp} `{STATUS_CHANGED}` (expected)")
    parts.append(f"{n_chg_unexp} `{STATUS_CHANGED}` (unexpected)")
    if n_added:
        parts.append(f"{n_added} `{STATUS_ADDED}`")
    if n_removed:
        parts.append(f"{n_removed} `{STATUS_REMOVED}`")
    if n_error:
        parts.append(f"{n_error} `{STATUS_ERROR}`")
    return ", ".join(parts)


def _short_rev(rev: str) -> str:
    """Abbreviate full 40-char git SHAs while preserving labels like '<sha>-worktree'."""
    if len(rev) == 40 and all(ch in "0123456789abcdefABCDEF" for ch in rev):
        return rev[:12]
    return rev


def _collapse_single_line(text: str) -> str:
    return re.sub(r"\s*\r?\n\s*", " ", text).strip()


def _md_table_cell(text: str) -> str:
    return _collapse_single_line(text).replace("|", "\\|")


def _md_code_span(text: str) -> str:
    single = _collapse_single_line(text)
    max_run = max((len(m.group(0)) for m in re.finditer(r"`+", single)), default=0)
    delim = "`" * (max_run + 1)
    needs_pad = (
        single.startswith("`")
        or single.endswith("`")
        or (single.startswith(" ") and single.endswith(" "))
    )
    if needs_pad:
        return f"{delim} {single} {delim}"
    return f"{delim}{single}{delim}"


def _md_fenced_block(content: str, lang: str = "text") -> List[str]:
    max_run = max((len(m.group(0)) for m in re.finditer(r"`+", content)), default=0)
    fence = "`" * max(3, max_run + 1)
    return [f"{fence}{lang}", content, fence]


def _verdict_label(report: ParityReport) -> str:
    if not report.passed:
        return "FAIL"
    if report.advisory and any(
        r.status in (STATUS_CHANGED, STATUS_REMOVED) and not r.allowed
        for r in report.results
    ):
        return "PASS (advisory)"
    return "PASS"


def _render_markdown_diff_details(results: Sequence[ConfigResult]) -> List[str]:
    changed_or_error = [
        r for r in results if r.diffs or r.status == STATUS_ERROR
    ]
    if not changed_or_error:
        return []

    lines: List[str] = ["<details>", "<summary>Diagnostic diff details</summary>", ""]
    for r in changed_or_error:
        lines.append(
            f"#### {_md_code_span(r.config_id)} (`{r.status}` - {r.assessment})"
        )
        lines.append("")
        if r.status == STATUS_ERROR:
            lines.extend(_md_fenced_block(r.details, "text"))
            lines.append("")
            continue
        shown = r.diffs[:10]
        for d in shown:
            if d.first_diff_line is not None:
                lines.append(
                    f"- {_md_code_span(d.filename)} "
                    f"(line {d.first_diff_line}, {d.reason}):"
                )
                lines.append(f"  - base: {_md_code_span(d.base_preview or '')}")
                lines.append(f"  - head: {_md_code_span(d.head_preview or '')}")
            else:
                lines.append(f"- {_md_code_span(d.filename)}: {d.reason}")
        remaining = len(r.diffs) - len(shown)
        if remaining > 0:
            lines.append(f"- _... and {remaining} more differing file(s)_")
        lines.append("")
    lines.append("</details>")
    lines.append("")
    return lines


def render_markdown_report(report: ParityReport) -> str:
    """Render a clear GitHub-Flavored Markdown summary report."""
    lines: List[str] = ["## Numerical & RNG Parity Report", ""]
    verdict_label = _verdict_label(report)

    seed_desc = (
        f"`{report.forced_seed}` (forced for all configs)"
        if report.forced_seed is not None
        else f"`{report.default_seed}` (explicit integer seeds preserved)"
    )
    if report.allow_all:
        allow_desc = "`all`"
    elif report.allow_changed:
        allow_desc = ", ".join(_md_code_span(c) for c in report.allow_changed)
    else:
        allow_desc = "_none_"

    problems_md = ", ".join(_md_code_span(p) for p in report.problems)
    lines.append("| Setting | Value |")
    lines.append("| --- | --- |")
    lines.append(
        f"| Base commit | {_md_code_span(_short_rev(report.base_commit))} "
        f"({_md_table_cell(report.base_description)}) |"
    )
    lines.append(
        f"| Head revision | {_md_code_span(_short_rev(report.head_commit))} "
        f"({_md_table_cell(report.head_description)}) |"
    )
    lines.append(
        f"| Platform / Compiler | {_md_code_span(report.platform_info)} / "
        f"{_md_code_span(report.compiler_info)} ({_md_code_span(report.build_type)}) |"
    )
    lines.append(f"| Benchmark problems | {problems_md} |")
    lines.append(
        f"| Runs x Max generations | `{report.runs}` runs x "
        f"`{report.max_generations}` generations |"
    )
    lines.append(f"| Deterministic seed | {seed_desc} |")
    lines.append(f"| Allow-changed | {allow_desc} |")
    lines.append(f"| Elapsed time | `{report.total_duration_seconds:.2f}s` |")
    if report.build_error:
        lines.append(f"| Overall verdict | **{verdict_label}** (build error) |")
    else:
        lines.append(
            f"| Overall verdict | **{verdict_label}** "
            f"({_summarize_counts(report.results)}) |"
        )
    lines.append("")

    if report.unrecognized_allow_changed:
        unknown_list = ", ".join(
            _md_code_span(u) for u in report.unrecognized_allow_changed
        )
        lines.append(
            f"> **Warning:** Unrecognized `Parity-Allow-Changed` entries ignored: "
            f"{unknown_list}"
        )
        lines.append("")

    if report.build_error:
        lines.append("### Build Error")
        lines.append("")
        lines.extend(_md_fenced_block(report.build_error.strip(), "text"))
        lines.append("")
        return "\n".join(lines)

    lines.append("### Per-Algorithm Status")
    lines.append("")

    header_cols = (
        ["Config", "Status", "Assessment"]
        + list(report.problems)
        + ["Summary CSVs", "Details"]
    )
    lines.append("| " + " | ".join(_md_table_cell(col) for col in header_cols) + " |")
    lines.append("| " + " | ".join("---" for _ in header_cols) + " |")

    for r in report.results:
        row = [
            _md_code_span(r.config_id),
            f"`{r.status}`",
            _md_table_cell(r.assessment),
        ]
        for prob in report.problems:
            row.append(_fmt_category_cell(r, prob))
        row.append(_fmt_category_cell(r, SUMMARY_CATEGORY))
        row.append(_md_table_cell(r.details))
        lines.append("| " + " | ".join(row) + " |")
    lines.append("")

    unexpected_ids = [
        r.config_id
        for r in report.results
        if r.status in (STATUS_CHANGED, STATUS_REMOVED) and not r.allowed
    ]
    if unexpected_ids:
        id_csv = ", ".join(unexpected_ids)
        lines.append(
            f"> **Action required:** Unexpected parity drift detected in: "
            f"{', '.join(_md_code_span(cid) for cid in unexpected_ids)}."
        )
        lines.append("> - If unintentional, investigate the differing outputs below.")
        lines.append(
            "> - If intentional, add the following line to the pull request "
            "description and re-run:"
        )
        lines.append(">   ```text")
        lines.append(f">   Parity-Allow-Changed: {id_csv}")
        lines.append(">   ```")
        lines.append("")

    lines.extend(_render_markdown_diff_details(report.results))
    return "\n".join(lines)


def render_text_report(report: ParityReport) -> str:
    """Render a compact plain-text table for terminal output."""
    lines: List[str] = []
    lines.append("=== ADEF Numerical & RNG Parity Verification ===")
    lines.append(f"Base:       {_short_rev(report.base_commit)} ({report.base_description})")
    lines.append(f"Head:       {_short_rev(report.head_commit)} ({report.head_description})")
    lines.append(
        f"Toolchain:  {report.platform_info} | "
        f"{report.compiler_info} ({report.build_type})"
    )
    lines.append(
        f"Benchmark:  problems={','.join(report.problems)} runs={report.runs} "
        f"max_generations={report.max_generations}"
    )
    if report.allow_all:
        lines.append("Allowlist:  all")
    elif report.allow_changed:
        lines.append(f"Allowlist:  {', '.join(report.allow_changed)}")
    else:
        lines.append("Allowlist:  none")
    if report.unrecognized_allow_changed:
        lines.append(
            f"WARNING:    Unrecognized allow-changed entries: "
            f"{', '.join(report.unrecognized_allow_changed)}"
        )

    if report.build_error:
        lines.append("")
        lines.append("BUILD ERROR:")
        lines.append(report.build_error.strip())
        lines.append("")
        lines.append(f"Verdict: FAIL ({report.total_duration_seconds:.2f}s)")
        return "\n".join(lines)

    lines.append("")
    col_w = max((len(r.config_id) for r in report.results), default=10)
    col_w = max(col_w, len("Config"))
    assess_w = max((len(r.assessment) for r in report.results), default=10)
    assess_w = max(assess_w, len("Assessment"))
    header = f"{'Config':<{col_w}}  {'Status':<9}  {'Assessment':<{assess_w}}  Details"
    lines.append(header)
    lines.append("-" * len(header))
    for r in report.results:
        lines.append(
            f"{r.config_id:<{col_w}}  {r.status:<9}  {r.assessment:<{assess_w}}  "
            f"{_collapse_single_line(r.details)}"
        )

    lines.append("")
    verdict = _verdict_label(report)
    lines.append(
        f"Verdict: {verdict} ({_summarize_counts(report.results).replace('`', '')}) "
        f"in {report.total_duration_seconds:.2f}s"
    )
    return "\n".join(lines)


def report_to_dict(report: ParityReport) -> Dict[str, Any]:
    """Serialize a ParityReport into a JSON-compatible dictionary."""
    return {
        "base_commit": report.base_commit,
        "head_commit": report.head_commit,
        "base_description": report.base_description,
        "head_description": report.head_description,
        "platform_info": report.platform_info,
        "compiler_info": report.compiler_info,
        "build_type": report.build_type,
        "problems": list(report.problems),
        "runs": report.runs,
        "max_generations": report.max_generations,
        "forced_seed": report.forced_seed,
        "default_seed": report.default_seed,
        "allow_all": report.allow_all,
        "allow_changed": list(report.allow_changed),
        "unrecognized_allow_changed": list(report.unrecognized_allow_changed),
        "advisory": report.advisory,
        "passed": report.passed,
        "total_duration_seconds": round(report.total_duration_seconds, 3),
        "build_error": report.build_error,
        "results": [
            {
                "config_id": r.config_id,
                "rel_path": r.rel_path,
                "status": r.status,
                "allowed": r.allowed,
                "assessment": r.assessment,
                "total_files_compared": r.total_files_compared,
                "differing_files": r.differing_files,
                "category_counts": {
                    cat: {"exact": exact, "total": total}
                    for cat, (exact, total) in r.category_counts.items()
                },
                "base_duration_seconds": round(r.base_duration_seconds, 3),
                "head_duration_seconds": round(r.head_duration_seconds, 3),
                "seeds_used": list(r.seeds_used),
                "details": r.details,
                "diffs": [
                    {
                        "filename": d.filename,
                        "category": d.category,
                        "reason": d.reason,
                        "first_diff_line": d.first_diff_line,
                        "base_preview": d.base_preview,
                        "head_preview": d.head_preview,
                    }
                    for d in r.diffs
                ],
            }
            for r in report.results
        ],
    }


def run_git(
    repo: Path, args: Sequence[str], *, check: bool = True
) -> subprocess.CompletedProcess[str]:
    """Execute a read-only git command inside repo."""
    cmd = ["git", "-C", str(repo), *args]
    return subprocess.run(
        cmd,
        check=check,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        encoding="utf-8",
        errors="replace",
    )


def _git_ref_exists(repo: Path, ref: str) -> bool:
    proc = run_git(repo, ["rev-parse", "--verify", "--quiet", f"{ref}^{{commit}}"], check=False)
    return proc.returncode == 0


def _git_is_ancestor(repo: Path, ancestor: str, descendant: str) -> bool:
    proc = run_git(repo, ["merge-base", "--is-ancestor", ancestor, descendant], check=False)
    return proc.returncode == 0


def _detect_default_base_ref(repo: Path, head_commit: str) -> Tuple[str, str]:
    """Auto-detect the best default base ref and compute its merge-base with head_commit."""
    candidate_groups: Tuple[Tuple[str, ...], ...] = (
        ("develop", "origin/develop"),
        ("main", "origin/main"),
        ("master", "origin/master"),
    )
    found: List[Tuple[str, str]] = []
    for group in candidate_groups:
        for ref in group:
            if not _git_ref_exists(repo, ref):
                continue
            mb = run_git(repo, ["merge-base", ref, head_commit], check=False)
            if mb.returncode == 0:
                found.append((ref, mb.stdout.strip()))
        # Prefer develop / origin/develop pair over main/master if available
        if found:
            break

    if not found:
        raise RuntimeError(
            "Unable to auto-detect a base branch (checked develop, origin/develop, "
            "main, origin/main, master, origin/master). Specify --base-ref or --base-commit."
        )

    best_ref, best_mb = found[0]
    for ref, mb in found[1:]:
        if mb != best_mb and _git_is_ancestor(repo, best_mb, mb):
            best_ref, best_mb = ref, mb
    return best_ref, best_mb


def _resolve_commit_ref(repo: Path, ref: str, label: str) -> str:
    """Resolve a non-flag git ref to a full commit SHA."""
    if not ref or ref.startswith("-"):
        raise RuntimeError(
            f"Invalid {label} '{ref}': git ref must be non-empty and not start with '-'."
        )
    proc = run_git(repo, ["rev-parse", "--verify", f"{ref}^{{commit}}"], check=False)
    if proc.returncode != 0:
        raise RuntimeError(f"Failed to resolve {label} '{ref}': {proc.stderr.strip()}")
    return proc.stdout.strip()


def resolve_base_and_head(
    repo: Path,
    base_ref: Optional[str],
    base_commit: Optional[str],
    head_ref: str,
    working_tree: bool,
) -> Tuple[str, str, str, str]:
    """Resolve base commit SHA, head SHA/label, and human descriptions."""
    head_rev_for_mb = "HEAD" if working_tree else head_ref
    head_sha = _resolve_commit_ref(repo, head_rev_for_mb, "head ref")

    if working_tree:
        head_label = f"{head_sha[:12]}-worktree"
        head_desc = f"working tree based on {head_sha[:12]}"
    else:
        head_label = head_sha
        head_desc = head_ref

    if base_commit is not None:
        resolved_base = _resolve_commit_ref(repo, base_commit, "--base-commit")
        base_desc = f"explicit base {base_commit}"
    elif base_ref is not None:
        base_ref_sha = _resolve_commit_ref(repo, base_ref, "--base-ref")
        mb_proc = run_git(repo, ["merge-base", base_ref_sha, head_sha], check=False)
        if mb_proc.returncode != 0:
            raise RuntimeError(
                f"Failed to compute git merge-base of '{base_ref}' and '{head_rev_for_mb}': "
                f"{mb_proc.stderr.strip()}"
            )
        resolved_base = mb_proc.stdout.strip()
        base_desc = f"merge-base of {base_ref} and {head_rev_for_mb}"
    else:
        detected_ref, resolved_base = _detect_default_base_ref(repo, head_sha)
        base_desc = f"merge-base of {detected_ref} and {head_rev_for_mb}"

    return resolved_base, head_label, base_desc, head_desc


def extract_git_tree(repo: Path, rev: str, dest: Path) -> None:
    """Extract a git commit tree into dest using read-only git archive."""
    dest.mkdir(parents=True, exist_ok=True)
    tar_path = dest.parent / f"{dest.name}.tar"
    proc = run_git(repo, ["archive", "--format=tar", "-o", str(tar_path), rev], check=False)
    if proc.returncode != 0:
        raise RuntimeError(
            f"git archive failed for '{rev}': {proc.stderr.strip()}"
        )
    try:
        with tarfile.open(tar_path, "r") as tf:
            if hasattr(tarfile, "data_filter"):
                tf.extractall(dest, filter="data")
            else:
                tf.extractall(dest)
    finally:
        if tar_path.exists():
            tar_path.unlink()


def find_adef_executable(build_dir: Path, build_type: str) -> Path:
    """Locate the built adef executable for single- or multi-config generators."""
    exe_names = ("adef.exe", "adef") if os.name == "nt" else ("adef", "adef.exe")
    candidates: List[Path] = []
    for name in exe_names:
        candidates.append(build_dir / name)
        candidates.append(build_dir / build_type / name)

    for candidate in candidates:
        if candidate.is_file():
            return candidate

    checked = ", ".join(str(c) for c in candidates)
    raise RuntimeError(f"Could not locate built adef executable. Checked: {checked}")


def _extract_compiler_info(cmake_stdout: str, fallback: Optional[str]) -> str:
    match = re.search(r"The CXX compiler identification is\s+(.+)", cmake_stdout)
    if match:
        return match.group(1).strip()
    return fallback or "default C++ compiler"


def build_adef(
    src_dir: Path,
    build_dir: Path,
    build_type: str,
    generator: Optional[str],
    compiler: Optional[str],
    cmake_args: Sequence[str],
    build_jobs: Optional[int],
    verbose: bool,
) -> Tuple[Path, str]:
    """Configure and build only the adef executable target out-of-source."""
    cfg_cmd: List[str] = [
        "cmake",
        "-S",
        str(src_dir),
        "-B",
        str(build_dir),
        f"-DCMAKE_BUILD_TYPE={build_type}",
        "-DBUILD_TESTING=OFF",
        "-DGENERATE_EXECUTABLE=ON",
    ]
    if generator:
        cfg_cmd.extend(["-G", generator])
    if compiler:
        cfg_cmd.append(f"-DCMAKE_CXX_COMPILER={compiler}")
    cfg_cmd.extend(cmake_args)

    cfg_proc = subprocess.run(
        cfg_cmd,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    if verbose and cfg_proc.stdout:
        sys.stdout.write(cfg_proc.stdout)
    if cfg_proc.returncode != 0:
        raise RuntimeError(
            f"CMake configure failed (exit {cfg_proc.returncode}) for {src_dir}:\n"
            f"{cfg_proc.stdout}"
        )

    compiler_info = _extract_compiler_info(cfg_proc.stdout, compiler)

    bld_cmd: List[str] = [
        "cmake",
        "--build",
        str(build_dir),
        "--target",
        "adef",
        "--config",
        build_type,
        "--parallel",
    ]
    if build_jobs is not None and build_jobs > 0:
        bld_cmd.append(str(build_jobs))

    bld_proc = subprocess.run(
        bld_cmd,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    if verbose and bld_proc.stdout:
        sys.stdout.write(bld_proc.stdout)
    if bld_proc.returncode != 0:
        raise RuntimeError(
            f"CMake build failed (exit {bld_proc.returncode}) for {src_dir}:\n"
            f"{bld_proc.stdout}"
        )

    exe_path = find_adef_executable(build_dir, build_type)
    return exe_path, compiler_info


def _validate_expected_outputs(
    out_dir: Path, expected_files: Mapping[str, str]
) -> Tuple[Set[str], Optional[str]]:
    """Verify all expected CSV files exist and contain non-header data rows."""
    produced = _list_relative_files(out_dir)
    missing: List[str] = []
    empty: List[str] = []
    truncated: List[str] = []

    for filename in sorted(expected_files):
        if filename not in produced:
            missing.append(filename)
            continue
        fpath = out_dir / filename
        if fpath.stat().st_size == 0:
            empty.append(filename)
            continue
        non_empty_lines = [
            ln for ln in fpath.read_bytes().splitlines() if ln.strip()
        ]
        # SystemStatistics::output_success_performance emits a 2-line header
        # before problem rows; all other ADEF CSV files emit a 1-line header.
        is_sp_summary = (
            expected_files[filename] == SUMMARY_CATEGORY
            and filename.endswith("_success_performance.csv")
        )
        min_lines = 3 if is_sp_summary else 2
        if len(non_empty_lines) < min_lines:
            truncated.append(filename)

    parts: List[str] = []
    if missing:
        parts.append(
            f"missing {len(missing)} expected file(s): {', '.join(missing[:5])}"
        )
    if empty:
        parts.append(
            f"empty {len(empty)} expected file(s): {', '.join(empty[:5])}"
        )
    if truncated:
        parts.append(
            f"header-only/truncated {len(truncated)} expected file(s): "
            f"{', '.join(truncated[:5])}"
        )
    return produced, "; ".join(parts) if parts else None


def run_adef_for_config(
    exe_path: Path,
    config_json_path: Path,
    out_dir: Path,
    expected_files: Dict[str, str],
    seeds_used: List[int],
    timeout_seconds: int,
) -> RunOutcome:
    """Execute adef on a prepared config inside an isolated output directory."""
    t0 = time.perf_counter()
    try:
        out_dir.mkdir(parents=True, exist_ok=True)
        proc = subprocess.run(
            [str(exe_path), "-file", str(config_json_path)],
            cwd=str(out_dir),
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=timeout_seconds,
            check=False,
        )
    except subprocess.TimeoutExpired:
        return RunOutcome(
            success=False,
            return_code=-1,
            duration_seconds=time.perf_counter() - t0,
            error_message=f"Timed out after {timeout_seconds}s",
            expected_files=expected_files,
            seeds_used=seeds_used,
        )
    except OSError as exc:
        return RunOutcome(
            success=False,
            return_code=-1,
            duration_seconds=time.perf_counter() - t0,
            error_message=f"Failed to launch executable: {exc}",
            expected_files=expected_files,
            seeds_used=seeds_used,
        )

    elapsed = time.perf_counter() - t0
    if proc.returncode != 0:
        raw_out = (proc.stdout or "").strip()
        output_tail = raw_out if len(raw_out) <= 400 else "..." + raw_out[-397:]
        msg = f"Executable exited with code {proc.returncode}"
        if output_tail:
            msg += f": {output_tail}"
        return RunOutcome(
            success=False,
            return_code=proc.returncode,
            duration_seconds=elapsed,
            error_message=msg,
            expected_files=expected_files,
            seeds_used=seeds_used,
        )

    try:
        produced, validation_error = _validate_expected_outputs(out_dir, expected_files)
    except OSError as exc:
        return RunOutcome(
            success=False,
            return_code=proc.returncode,
            duration_seconds=elapsed,
            error_message=f"Failed to inspect output files: {exc}",
            expected_files=expected_files,
            seeds_used=seeds_used,
        )

    if validation_error:
        return RunOutcome(
            success=False,
            return_code=proc.returncode,
            duration_seconds=elapsed,
            error_message=validation_error,
            expected_files=expected_files,
            produced_files=produced,
            seeds_used=seeds_used,
        )

    return RunOutcome(
        success=True,
        return_code=0,
        duration_seconds=elapsed,
        expected_files=expected_files,
        produced_files=produced,
        seeds_used=seeds_used,
    )


def _safe_dir_name(config_id: str) -> str:
    return re.sub(r"[^A-Za-z0-9_.-]+", "_", config_id)


def _rmtree_robust(path: Path, *, strict: bool = False) -> None:
    """Remove a temporary directory reliably on both POSIX and Windows."""
    if not path.exists() and not path.is_symlink():
        return

    root_abs = os.path.normcase(os.path.abspath(os.fspath(path)))

    def _make_writable(target: Path, *, dir_only: bool = False) -> None:
        try:
            st = os.lstat(target)
        except OSError:
            return
        if stat.S_ISLNK(st.st_mode):
            return
        if stat.S_ISDIR(st.st_mode):
            new_mode = st.st_mode | stat.S_IRWXU
        elif dir_only:
            return
        else:
            new_mode = st.st_mode | stat.S_IWRITE | stat.S_IREAD
        if new_mode != st.st_mode:
            try:
                os.chmod(target, new_mode)
            except OSError:
                pass

    def _on_exc(func: Any, p: str, exc_or_info: Any) -> None:
        _make_writable(Path(p))
        parent_str = os.path.dirname(p)
        if parent_str:
            parent_abs = os.path.normcase(os.path.abspath(parent_str))
            try:
                if os.path.commonpath([root_abs, parent_abs]) == root_abs:
                    _make_writable(Path(parent_str), dir_only=True)
            except ValueError:
                pass

        if func in (os.unlink, os.remove, os.rmdir):
            try:
                func(p)
            except FileNotFoundError:
                return
            return

        if isinstance(exc_or_info, BaseException):
            raise exc_or_info
        if (
            isinstance(exc_or_info, tuple)
            and len(exc_or_info) >= 2
            and isinstance(exc_or_info[1], BaseException)
        ):
            raise exc_or_info[1]
        raise OSError(f"Failed to remove '{p}' via {func}")

    last_exc: Optional[OSError] = None
    for attempt in range(3):
        if not path.exists() and not path.is_symlink():
            return
        try:
            if sys.version_info >= (3, 12):
                shutil.rmtree(path, onexc=_on_exc)
            else:
                shutil.rmtree(path, onerror=_on_exc)
            return
        except OSError as exc:
            if not path.exists() and not path.is_symlink():
                return
            last_exc = exc
            if attempt < 2:
                time.sleep(0.1)

    if strict and (path.exists() or path.is_symlink()):
        raise RuntimeError(
            f"Failed to remove directory '{path}': {last_exc}"
        ) from last_exc


def _detect_repo_root(explicit_repo: Optional[str]) -> Path:
    if explicit_repo:
        candidate = Path(explicit_repo).resolve()
    else:
        script_parent = Path(__file__).resolve().parent.parent
        if (script_parent / ".git").exists():
            candidate = script_parent
        else:
            candidate = Path.cwd().resolve()

    proc = run_git(candidate, ["rev-parse", "--show-toplevel"], check=False)
    if proc.returncode != 0:
        raise RuntimeError(
            f"'{candidate}' is not inside a git repository: {proc.stderr.strip()}"
        )
    return Path(proc.stdout.strip()).resolve()


def _format_seeds(seeds: Sequence[int]) -> str:
    if not seeds:
        return ""
    if len(seeds) == 1:
        return f"seed={seeds[0]}"
    return "seeds=" + ",".join(str(s) for s in seeds)


def _prepare_work_root(explicit_work_dir: Optional[str]) -> Tuple[Path, bool]:
    """Create or clean the scratch workspace root directory."""
    if explicit_work_dir:
        work_root = Path(explicit_work_dir).resolve()
        work_root.mkdir(parents=True, exist_ok=True)
        # Ensure clean subdirectories when an explicit --work-dir is reused.
        for sub in ("b_src", "h_src", "b_bld", "h_bld", "cfg", "runs"):
            _rmtree_robust(work_root / sub, strict=True)
        return work_root, False

    return Path(tempfile.mkdtemp(prefix="adef-parity-")).resolve(), True


def _select_config_ids(
    raw_configs: Optional[Sequence[str]],
    all_specs: Mapping[str, ConfigSpec],
    alias_map: Mapping[str, str],
) -> List[str]:
    """Resolve the optional --configs filter into canonical config IDs."""
    if not raw_configs:
        return canonical_config_order(all_specs)

    selected_ids: List[str] = []
    unknown_selected: List[str] = []
    for raw_item in raw_configs:
        for token in _tokenize_list_value(raw_item, skip_none=False):
            norm = _normalize_config_token(token)
            if norm in alias_map:
                cid = alias_map[norm]
                if cid not in selected_ids:
                    selected_ids.append(cid)
            else:
                unknown_selected.append(token)

    available = ", ".join(canonical_config_order(all_specs))
    if unknown_selected:
        raise RuntimeError(
            f"Unknown --configs value(s): {', '.join(unknown_selected)}. "
            f"Available: {available}"
        )
    if not selected_ids:
        raise RuntimeError(
            f"No valid configs selected via --configs. Available: {available}"
        )
    return canonical_config_order(selected_ids)


def _collect_allow_changed(
    cli_allow_changed: Optional[Sequence[str]],
    pr_body_env: Optional[str],
    alias_map: Mapping[str, str],
) -> Tuple[bool, Set[str], List[str]]:
    """Combine CLI --allow-changed and optional PR body directives."""
    raw_allow_tokens: List[str] = list(cli_allow_changed or [])
    if pr_body_env:
        pr_body = os.environ.get(pr_body_env, "")
        raw_allow_tokens.extend(parse_allow_changed_from_pr_body(pr_body))
    return resolve_allow_changed(raw_allow_tokens, alias_map)


def _build_revisions(
    base_src: Path,
    head_src: Path,
    work_root: Path,
    args: argparse.Namespace,
) -> Tuple[Path, Path, str]:
    """Build base and head ADEF executables under identical toolchain settings."""
    common_kwargs = {
        "build_type": args.build_type,
        "generator": args.generator,
        "compiler": args.compiler,
        "cmake_args": args.cmake_arg or [],
        "build_jobs": args.build_jobs,
        "verbose": args.verbose,
    }
    base_exe, base_compiler = build_adef(
        src_dir=base_src, build_dir=work_root / "b_bld", **common_kwargs
    )
    head_exe, head_compiler = build_adef(
        src_dir=head_src, build_dir=work_root / "h_bld", **common_kwargs
    )
    compiler_info = (
        head_compiler
        if head_compiler == base_compiler
        else f"{base_compiler} / {head_compiler}"
    )
    return base_exe, head_exe, compiler_info


def _prepare_run_tasks(
    config_ids: Sequence[str],
    base_src: Path,
    head_src: Path,
    base_configs: Mapping[str, ConfigSpec],
    head_configs: Mapping[str, ConfigSpec],
    work_root: Path,
    problems: Sequence[str],
    args: argparse.Namespace,
) -> Tuple[Dict[Tuple[str, str], PreparedRunTask], Dict[Tuple[str, str], str]]:
    """Write deterministic per-side configs and create isolated run directories."""
    prep_dir = work_root / "cfg"
    runs_dir = work_root / "runs"
    prep_dir.mkdir(parents=True, exist_ok=True)
    (runs_dir / "base").mkdir(parents=True, exist_ok=True)
    (runs_dir / "head").mkdir(parents=True, exist_ok=True)

    problem_display_by_side: Dict[str, Dict[str, str]] = {
        "base": resolve_problem_display_names(base_src),
        "head": resolve_problem_display_names(head_src),
    }

    run_tasks: Dict[Tuple[str, str], PreparedRunTask] = {}
    prep_errors: Dict[Tuple[str, str], str] = {}

    for idx, cid in enumerate(config_ids):
        task_slug = f"{idx:03d}_{_safe_dir_name(cid)}"
        if cid in base_configs and cid in head_configs:
            sides: Sequence[Tuple[str, Path, ConfigSpec]] = (
                ("base", base_src, base_configs[cid]),
                ("head", head_src, head_configs[cid]),
            )
        elif cid in head_configs:
            sides = (("head", head_src, head_configs[cid]),)
        else:
            sides = ()

        pending_tasks: Dict[Tuple[str, str], PreparedRunTask] = {}
        side_failed = False
        for side, src_root, spec in sides:
            try:
                raw_text = (src_root / spec.rel_path).read_text(encoding="utf-8")
                raw_data = json.loads(raw_text)
                prepared, expected_files, seeds_used = prepare_parity_config(
                    raw_config=raw_data,
                    problems=problems,
                    runs=args.runs,
                    max_generations=args.max_generations,
                    forced_seed=args.seed,
                    default_seed=args.default_seed,
                    problem_display_names=problem_display_by_side[side],
                )
                cfg_out = prep_dir / f"{side}_{task_slug}.json"
                cfg_out.write_text(json.dumps(prepared, indent=2), encoding="utf-8")
                out_dir = runs_dir / side / task_slug
                # Pre-create output directories sequentially to avoid
                # concurrent parent-directory mkdir races on Windows.
                out_dir.mkdir(parents=True, exist_ok=True)
                pending_tasks[(side, cid)] = PreparedRunTask(
                    config_path=cfg_out,
                    out_dir=out_dir,
                    expected_files=expected_files,
                    seeds_used=seeds_used,
                )
            except (OSError, ValueError, json.JSONDecodeError) as exc:
                side_failed = True
                prep_errors[(side, cid)] = (
                    f"Invalid {side} config '{spec.rel_path}': {exc}"
                )

        if not side_failed:
            run_tasks.update(pending_tasks)

    return run_tasks, prep_errors


def _execute_run_tasks(
    run_tasks: Mapping[Tuple[str, str], PreparedRunTask],
    base_exe: Path,
    head_exe: Path,
    jobs: Optional[int],
    timeout_seconds: int,
) -> Dict[Tuple[str, str], RunOutcome]:
    """Run all prepared base/head tasks concurrently and collect outcomes."""
    max_workers = (
        jobs
        if jobs and jobs > 0
        else min(max(len(run_tasks), 1), os.cpu_count() or 2)
    )
    outcomes: Dict[Tuple[str, str], RunOutcome] = {}

    with concurrent.futures.ThreadPoolExecutor(max_workers=max_workers) as pool:
        future_map: Dict[concurrent.futures.Future[RunOutcome], Tuple[str, str]] = {}
        for key, task in run_tasks.items():
            side, _cid = key
            exe = base_exe if side == "base" else head_exe
            fut = pool.submit(
                run_adef_for_config,
                exe,
                task.config_path,
                task.out_dir,
                task.expected_files,
                task.seeds_used,
                timeout_seconds,
            )
            future_map[fut] = key

        for fut in concurrent.futures.as_completed(future_map):
            outcomes[future_map[fut]] = fut.result()

    return outcomes


def _build_added_config_result(
    cid: str,
    spec: ConfigSpec,
    prep_errors: Mapping[Tuple[str, str], str],
    outcomes: Mapping[Tuple[str, str], RunOutcome],
) -> ConfigResult:
    """Build a ConfigResult for a configuration present only in HEAD."""
    if ("head", cid) in prep_errors:
        return ConfigResult(
            config_id=cid,
            rel_path=spec.rel_path,
            status=STATUS_ERROR,
            allowed=False,
            assessment="Execution error",
            details=prep_errors[("head", cid)],
        )

    head_out = outcomes[("head", cid)]
    if not head_out.success:
        return ConfigResult(
            config_id=cid,
            rel_path=spec.rel_path,
            status=STATUS_ERROR,
            allowed=False,
            assessment="Execution error",
            head_duration_seconds=head_out.duration_seconds,
            seeds_used=head_out.seeds_used,
            details=f"HEAD failed: {head_out.error_message}",
        )

    cat_counts: Dict[str, Tuple[int, int]] = {}
    for cat in head_out.expected_files.values():
        exact, total = cat_counts.get(cat, (0, 0))
        cat_counts[cat] = (exact + 1, total + 1)
    seed_note = _format_seeds(head_out.seeds_used)
    n_files = len(head_out.produced_files)
    return ConfigResult(
        config_id=cid,
        rel_path=spec.rel_path,
        status=STATUS_ADDED,
        allowed=True,
        assessment="New config (HEAD verified)",
        total_files_compared=n_files,
        category_counts=cat_counts,
        head_duration_seconds=head_out.duration_seconds,
        seeds_used=head_out.seeds_used,
        details=f"{n_files} files verified on HEAD ({seed_note})",
    )


def _build_removed_config_result(
    cid: str, spec: ConfigSpec, is_allowed: bool
) -> ConfigResult:
    """Build a ConfigResult for a configuration removed in HEAD."""
    return ConfigResult(
        config_id=cid,
        rel_path=spec.rel_path,
        status=STATUS_REMOVED,
        allowed=is_allowed,
        assessment="Expected removal" if is_allowed else "Unexpected removal",
        details=f"Removed in HEAD (existed in base at {spec.rel_path})",
    )


def _format_first_diff_location(diff: FileDiff) -> str:
    if diff.first_diff_line is not None:
        return f"{diff.filename}:L{diff.first_diff_line}"
    return f"{diff.filename} ({diff.reason})"


def _build_compared_config_result(
    cid: str,
    spec: ConfigSpec,
    is_allowed: bool,
    explicitly_allowed: bool,
    prep_errors: Mapping[Tuple[str, str], str],
    run_tasks: Mapping[Tuple[str, str], PreparedRunTask],
    outcomes: Mapping[Tuple[str, str], RunOutcome],
) -> ConfigResult:
    """Build a ConfigResult for a configuration present in both base and HEAD."""
    if ("base", cid) in prep_errors or ("head", cid) in prep_errors:
        errs = [
            prep_errors[k]
            for k in (("base", cid), ("head", cid))
            if k in prep_errors
        ]
        return ConfigResult(
            config_id=cid,
            rel_path=spec.rel_path,
            status=STATUS_ERROR,
            allowed=False,
            assessment="Execution error",
            details="; ".join(errs),
        )

    base_out = outcomes[("base", cid)]
    head_out = outcomes[("head", cid)]
    if not base_out.success or not head_out.success:
        errs = []
        if not base_out.success:
            errs.append(f"base failed: {base_out.error_message}")
        if not head_out.success:
            errs.append(f"HEAD failed: {head_out.error_message}")
        return ConfigResult(
            config_id=cid,
            rel_path=spec.rel_path,
            status=STATUS_ERROR,
            allowed=False,
            assessment="Execution error",
            base_duration_seconds=base_out.duration_seconds,
            head_duration_seconds=head_out.duration_seconds,
            seeds_used=head_out.seeds_used or base_out.seeds_used,
            details="; ".join(errs),
        )

    diffs, cat_counts, total_compared = compare_output_directories(
        base_dir=run_tasks[("base", cid)].out_dir,
        head_dir=run_tasks[("head", cid)].out_dir,
        base_expected=base_out.expected_files,
        head_expected=head_out.expected_files,
    )

    seeds = head_out.seeds_used or base_out.seeds_used
    seed_note = _format_seeds(seeds)
    seed_mismatch_note = ""
    if (
        base_out.seeds_used
        and head_out.seeds_used
        and base_out.seeds_used != head_out.seeds_used
    ):
        seed_mismatch_note = (
            f"; base {_format_seeds(base_out.seeds_used)} vs "
            f"HEAD {_format_seeds(head_out.seeds_used)}"
        )

    if not diffs:
        assessment = (
            "Pass (allowlisted, unchanged)" if explicitly_allowed else "Pass"
        )
        return ConfigResult(
            config_id=cid,
            rel_path=spec.rel_path,
            status=STATUS_BIT_EXACT,
            allowed=True,
            assessment=assessment,
            total_files_compared=total_compared,
            differing_files=0,
            category_counts=cat_counts,
            base_duration_seconds=base_out.duration_seconds,
            head_duration_seconds=head_out.duration_seconds,
            seeds_used=seeds,
            details=f"All {total_compared} files identical ({seed_note})",
        )

    loc = _format_first_diff_location(diffs[0])
    return ConfigResult(
        config_id=cid,
        rel_path=spec.rel_path,
        status=STATUS_CHANGED,
        allowed=is_allowed,
        assessment="Expected (allowlisted)" if is_allowed else "Unexpected drift",
        total_files_compared=total_compared,
        differing_files=len(diffs),
        category_counts=cat_counts,
        diffs=diffs,
        base_duration_seconds=base_out.duration_seconds,
        head_duration_seconds=head_out.duration_seconds,
        seeds_used=seeds,
        details=(
            f"{len(diffs)}/{total_compared} files differ; "
            f"first diff: {loc}{seed_mismatch_note}"
        ),
    )


def _collate_config_results(
    config_ids: Sequence[str],
    all_specs: Mapping[str, ConfigSpec],
    base_configs: Mapping[str, ConfigSpec],
    head_configs: Mapping[str, ConfigSpec],
    allow_all: bool,
    allowed_ids: Set[str],
    prep_errors: Mapping[Tuple[str, str], str],
    run_tasks: Mapping[Tuple[str, str], PreparedRunTask],
    outcomes: Mapping[Tuple[str, str], RunOutcome],
) -> List[ConfigResult]:
    """Assemble per-config results in canonical order."""
    results: List[ConfigResult] = []
    for cid in config_ids:
        spec = all_specs[cid]
        is_allowed = allow_all or (cid in allowed_ids)
        in_base = cid in base_configs
        in_head = cid in head_configs

        if not in_base and in_head:
            results.append(
                _build_added_config_result(cid, spec, prep_errors, outcomes)
            )
        elif in_base and not in_head:
            results.append(_build_removed_config_result(cid, spec, is_allowed))
        else:
            results.append(
                _build_compared_config_result(
                    cid=cid,
                    spec=spec,
                    is_allowed=is_allowed,
                    explicitly_allowed=cid in allowed_ids,
                    prep_errors=prep_errors,
                    run_tasks=run_tasks,
                    outcomes=outcomes,
                )
            )
    return results


def execute_parity_check(args: argparse.Namespace) -> ParityReport:
    """Orchestrate git extraction, builds, executions, and byte-level comparisons."""
    t_start = time.perf_counter()
    if args.working_tree and args.head_ref is not None:
        raise RuntimeError("--working-tree cannot be combined with --head-ref.")

    head_ref = args.head_ref if args.head_ref is not None else "HEAD"
    deduped_problems = parse_problems(args.problems)
    repo = _detect_repo_root(args.repo)

    base_sha, head_label, base_desc, head_desc = resolve_base_and_head(
        repo=repo,
        base_ref=args.base_ref,
        base_commit=args.base_commit,
        head_ref=head_ref,
        working_tree=args.working_tree,
    )

    platform_info = f"{platform.system()} {platform.machine()}"
    work_root, created_temp = _prepare_work_root(args.work_dir)

    try:
        base_src = work_root / "b_src"
        extract_git_tree(repo, base_sha, base_src)

        if args.working_tree:
            head_src = repo
        else:
            head_src = work_root / "h_src"
            extract_git_tree(repo, head_label, head_src)

        base_configs = discover_configs(base_src)
        head_configs = discover_configs(head_src)
        all_specs: Dict[str, ConfigSpec] = {**base_configs, **head_configs}
        if not all_specs:
            raise RuntimeError(
                "No built-in algorithm configs discovered "
                "(expected config.json or example/*.json)."
            )

        alias_map = build_config_alias_map(all_specs)
        config_ids = _select_config_ids(args.configs, all_specs, alias_map)
        allow_all, allowed_ids, unrecognized_allow = _collect_allow_changed(
            args.allow_changed, args.pr_body_env, alias_map
        )

        report_common: Dict[str, Any] = {
            "base_commit": base_sha,
            "head_commit": head_label,
            "base_description": base_desc,
            "head_description": head_desc,
            "platform_info": platform_info,
            "build_type": args.build_type,
            "problems": deduped_problems,
            "runs": args.runs,
            "max_generations": args.max_generations,
            "forced_seed": args.seed,
            "default_seed": args.default_seed,
            "allow_all": allow_all,
            "allow_changed": canonical_config_order(allowed_ids),
            "unrecognized_allow_changed": unrecognized_allow,
            "advisory": args.advisory,
        }

        try:
            base_exe, head_exe, compiler_info = _build_revisions(
                base_src, head_src, work_root, args
            )
        except RuntimeError as exc:
            return ParityReport(
                **report_common,
                compiler_info=args.compiler or "default C++ compiler",
                results=[],
                passed=False,
                total_duration_seconds=time.perf_counter() - t_start,
                build_error=str(exc),
            )

        run_tasks, prep_errors = _prepare_run_tasks(
            config_ids=config_ids,
            base_src=base_src,
            head_src=head_src,
            base_configs=base_configs,
            head_configs=head_configs,
            work_root=work_root,
            problems=deduped_problems,
            args=args,
        )
        outcomes = _execute_run_tasks(
            run_tasks=run_tasks,
            base_exe=base_exe,
            head_exe=head_exe,
            jobs=args.jobs,
            timeout_seconds=args.timeout,
        )
        results = _collate_config_results(
            config_ids=config_ids,
            all_specs=all_specs,
            base_configs=base_configs,
            head_configs=head_configs,
            allow_all=allow_all,
            allowed_ids=allowed_ids,
            prep_errors=prep_errors,
            run_tasks=run_tasks,
            outcomes=outcomes,
        )

        passed, _ = evaluate_verdict(results, advisory=args.advisory)
        return ParityReport(
            **report_common,
            compiler_info=compiler_info,
            results=results,
            passed=passed,
            total_duration_seconds=time.perf_counter() - t_start,
        )
    finally:
        if created_temp and not args.keep_work_dir:
            _rmtree_robust(work_root)


def _positive_int(raw: str) -> int:
    value = int(raw)
    if value <= 0:
        raise argparse.ArgumentTypeError("must be a positive integer")
    return value


def _uint32_seed(raw: str) -> int:
    value = int(raw)
    if value < 0 or value > MAX_UINT32:
        raise argparse.ArgumentTypeError(f"must be an integer in [0, {MAX_UINT32}]")
    return value


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=(
            "Verify bit-for-bit numerical and RNG parity of ADEF between merge-base "
            "and HEAD under a matched compiler and standard library."
        )
    )

    git_grp = parser.add_argument_group("Git revision options")
    git_grp.add_argument(
        "--repo",
        help="Path to the ADEF git repository (default: auto-detected).",
    )
    base_mutex = git_grp.add_mutually_exclusive_group()
    base_mutex.add_argument(
        "--base-ref",
        help=(
            "Base git ref used to compute merge-base with HEAD "
            "(default: auto-detect develop / origin/develop)."
        ),
    )
    base_mutex.add_argument(
        "--base-commit",
        help="Explicit base commit/ref to compare directly (skips merge-base lookup).",
    )
    git_grp.add_argument(
        "--head-ref",
        default=None,
        help="Head git ref to compare against base (default: HEAD).",
    )
    git_grp.add_argument(
        "--working-tree",
        action="store_true",
        help=(
            "Compare base against the current repository working tree instead of git HEAD "
            "(builds out-of-source in a temporary directory without modifying repo files)."
        ),
    )

    build_grp = parser.add_argument_group("Build options")
    build_grp.add_argument(
        "--generator",
        help='CMake generator (e.g. Ninja, "Unix Makefiles").',
    )
    build_grp.add_argument(
        "--compiler",
        help="C++ compiler passed via -DCMAKE_CXX_COMPILER=...",
    )
    build_grp.add_argument(
        "--build-type",
        default="Release",
        help="CMake build type (default: Release).",
    )
    build_grp.add_argument(
        "--cmake-arg",
        action="append",
        default=[],
        help="Additional CMake configure argument (repeatable).",
    )
    build_grp.add_argument(
        "--build-jobs",
        type=_positive_int,
        help="Parallel compiler jobs passed to cmake --build --parallel.",
    )

    bench_grp = parser.add_argument_group("Benchmark options")
    bench_grp.add_argument(
        "--configs",
        nargs="+",
        help=(
            "Subset of config IDs to verify (comma- or space-separated; default: "
            "config.json and all example/*.json excluding fully_exp.json)."
        ),
    )
    bench_grp.add_argument(
        "--problems",
        nargs="+",
        default=list(DEFAULT_PROBLEMS),
        help=(
            "Benchmark problem classnames to run per config (comma- or "
            f"space-separated; default: {' '.join(DEFAULT_PROBLEMS)})."
        ),
    )
    bench_grp.add_argument(
        "--runs",
        type=_positive_int,
        default=DEFAULT_RUNS,
        help=f"Number of runs per experiment (default: {DEFAULT_RUNS}).",
    )
    bench_grp.add_argument(
        "--max-generations",
        type=_positive_int,
        default=DEFAULT_MAX_GENERATIONS,
        help=f"Maximum generations per run (default: {DEFAULT_MAX_GENERATIONS}).",
    )
    bench_grp.add_argument(
        "--seed",
        type=_uint32_seed,
        default=None,
        help=(
            "Force this deterministic uint32 seed across ALL configs (if omitted, "
            "preserves explicit integer seeds such as config.json's seed=0 and falls "
            f"back to --default-seed={DEFAULT_SEED})."
        ),
    )
    bench_grp.add_argument(
        "--default-seed",
        type=_uint32_seed,
        default=DEFAULT_SEED,
        help=(
            "Fallback deterministic seed when a config omits an integer seed "
            f"(default: {DEFAULT_SEED})."
        ),
    )
    bench_grp.add_argument(
        "--jobs",
        type=_positive_int,
        help="Max concurrent adef executions (default: CPU count).",
    )
    bench_grp.add_argument(
        "--timeout",
        type=_positive_int,
        default=DEFAULT_TIMEOUT_SECONDS,
        help=f"Per-config execution timeout in seconds (default: {DEFAULT_TIMEOUT_SECONDS}).",
    )

    report_grp = parser.add_argument_group("Intentional-change & reporting options")
    report_grp.add_argument(
        "--allow-changed",
        action="append",
        default=[],
        help=(
            "Comma-separated or repeatable config IDs allowed to report CHANGED/REMOVED "
            '(e.g. --allow-changed SaNSDE,SDE or --allow-changed all).'
        ),
    )
    report_grp.add_argument(
        "--pr-body-env",
        help=(
            "Environment variable containing a pull request body to scan for "
            '"Parity-Allow-Changed: ..." directives.'
        ),
    )
    report_grp.add_argument(
        "--advisory",
        action="store_true",
        help=(
            "Exit 0 even if unexpected CHANGED/REMOVED algorithms are detected "
            "(still exits non-zero on build or execution errors)."
        ),
    )
    report_grp.add_argument(
        "--markdown-out",
        help="Write a Markdown parity report to this file path (e.g. $GITHUB_STEP_SUMMARY).",
    )
    report_grp.add_argument(
        "--json-out",
        help="Write a structured JSON parity report to this file path.",
    )
    report_grp.add_argument(
        "--work-dir",
        help="Use a specific scratch directory instead of an auto-cleaned temporary directory.",
    )
    report_grp.add_argument(
        "--keep-work-dir",
        action="store_true",
        help="Keep the auto-created temporary directory on exit for debugging.",
    )
    report_grp.add_argument(
        "--verbose",
        action="store_true",
        help="Print full CMake configure and build output.",
    )
    return parser


def _normalize_argv(argv: Sequence[str]) -> List[str]:
    """Allow '--cmake-arg -DFOO=BAR' without argparse mistaking '-D...' for a flag."""
    normalized: List[str] = []
    idx = 0
    while idx < len(argv):
        token = argv[idx]
        if token == "--":
            normalized.extend(argv[idx:])
            break
        if (
            token == "--cmake-arg"
            and idx + 1 < len(argv)
            and argv[idx + 1] not in ("-h", "--help")
        ):
            normalized.append(f"--cmake-arg={argv[idx + 1]}")
            idx += 2
            continue
        normalized.append(token)
        idx += 1
    return normalized


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    raw_argv = list(sys.argv[1:]) if argv is None else list(argv)
    args = parser.parse_args(_normalize_argv(raw_argv))

    try:
        report = execute_parity_check(args)
    except RuntimeError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2

    print(render_text_report(report))

    if args.markdown_out:
        md_path = Path(args.markdown_out)
        md_path.parent.mkdir(parents=True, exist_ok=True)
        md_path.write_text(render_markdown_report(report), encoding="utf-8")

    if args.json_out:
        json_path = Path(args.json_out)
        json_path.parent.mkdir(parents=True, exist_ok=True)
        json_path.write_text(
            json.dumps(report_to_dict(report), indent=2) + "\n", encoding="utf-8"
        )

    if report.build_error:
        return 1
    _, exit_code = evaluate_verdict(report.results, advisory=args.advisory)
    return exit_code


if __name__ == "__main__":
    sys.exit(main())
