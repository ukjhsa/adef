#!/usr/bin/env python3
"""Unified cross-platform local verification entry point for ADEF.

Runs the full local verification pipeline in an isolated temporary directory
without modifying git state, tracked files, or existing local build trees:
  1. CMake configure (standard or --preset, always redirected to an isolated -B)
  2. CMake build (all targets)
  3. CTest suite (--output-on-failure --no-tests=error)
  4. Python verification script unit tests (unittest discovery under test/)
  5. JSON configuration & PrototypeManager registry consistency check
  6. Numerical & RNG parity verification against merge-base (--working-tree)
     [skipped in --quick / --mode quick]
"""

from __future__ import annotations

import argparse
import json
import os
import platform
import re
import shlex
import shutil
import stat
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Callable, Dict, List, Mapping, Optional, Sequence, Set, TextIO, Tuple


MODE_FULL = "full"
MODE_QUICK = "quick"

STATUS_PASS = "PASS"
STATUS_FAIL = "FAIL"
STATUS_SKIPPED = "SKIPPED"

STAGE_CONFIGURE = "configure"
STAGE_BUILD = "build"
STAGE_CTEST = "ctest"
STAGE_PYTHON_TESTS = "python-tests"
STAGE_CONFIG_CHECK = "config-check"
STAGE_PARITY = "parity"

ALL_STAGE_IDS: Tuple[str, ...] = (
    STAGE_CONFIGURE,
    STAGE_BUILD,
    STAGE_CTEST,
    STAGE_PYTHON_TESTS,
    STAGE_CONFIG_CHECK,
    STAGE_PARITY,
)

STAGE_LABELS: Dict[str, str] = {
    STAGE_CONFIGURE: "Configure",
    STAGE_BUILD: "Build",
    STAGE_CTEST: "CTest",
    STAGE_PYTHON_TESTS: "Python tests",
    STAGE_CONFIG_CHECK: "Config check",
    STAGE_PARITY: "Parity",
}

_CTEST_SUMMARY_RE = re.compile(
    r"(\d+)%\s+tests\s+passed(?:,\s+(\d+)\s+tests?\s+failed)?\s+out\s+of\s+(\d+)"
)
_ANSI_ESCAPE_RE = re.compile(r"\x1b\[[0-9;?]*[ -/]*[@-~]")
_UNITTEST_RAN_RE = re.compile(r"^Ran\s+(\d+)\s+tests?\s+in\s+([0-9.]+)s", re.MULTILINE)
_UNITTEST_STATUS_RE = re.compile(r"^(OK(?:\s*\([^)]*\))?|FAILED\s*\([^)]*\))\s*$", re.MULTILINE)
_COMPILER_ID_RE = re.compile(r"The CXX compiler identification is\s+(.+)")
_PENV_MACRO_RE = re.compile(r"\$penv\{([A-Za-z_][A-Za-z0-9_]*)\}")
_ENV_MACRO_RE = re.compile(r"\$env\{([A-Za-z_][A-Za-z0-9_]*)\}")
_CMAKE_TRUE_VALUES: frozenset[str] = frozenset({"1", "ON", "YES", "TRUE", "Y"})
_CMAKE_FALSE_VALUES: frozenset[str] = frozenset({"0", "OFF", "NO", "FALSE", "N", "IGNORE", "NOTFOUND", ""})


@dataclass(frozen=True)
class ResolvedPreset:
    name: str
    generator: Optional[str] = None
    build_type: Optional[str] = None
    compiler: Optional[str] = None
    cache_variables: Dict[str, str] = field(default_factory=dict)
    configure_env: Dict[str, Optional[str]] = field(default_factory=dict)
    build_env: Dict[str, Optional[str]] = field(default_factory=dict)
    test_env: Dict[str, Optional[str]] = field(default_factory=dict)


@dataclass(frozen=True)
class CommandOutcome:
    return_code: int
    output: str
    duration_seconds: float


@dataclass
class StageResult:
    stage_id: str
    label: str
    status: str
    duration_seconds: float = 0.0
    command: List[str] = field(default_factory=list)
    return_code: Optional[int] = None
    summary: str = ""
    output: str = ""


@dataclass
class ParitySummary:
    verdict: str
    base_commit: Optional[str] = None
    head_commit: Optional[str] = None
    counts_summary: str = ""
    allow_all: bool = False
    allow_changed: List[str] = field(default_factory=list)
    unrecognized_allow_changed: List[str] = field(default_factory=list)
    unexpected_configs: List[str] = field(default_factory=list)
    error_configs: List[str] = field(default_factory=list)
    build_error: Optional[str] = None


@dataclass
class VerificationReport:
    repo_root: str
    mode: str
    preset: Optional[str]
    build_type: str
    parity_build_type: str
    generator: Optional[str]
    compiler: Optional[str]
    compiler_info: str
    warnings_as_errors: bool
    shared_libs: bool
    allow_changed: List[str]
    platform_info: str
    work_dir: str
    stages: List[StageResult]
    parity_summary: ParitySummary
    passed: bool
    failed_stages: List[str]
    total_duration_seconds: float


CommandRunner = Callable[
    [Sequence[str], Optional[Path], Optional[Mapping[str, str]]], CommandOutcome
]


def _positive_int(raw: str) -> int:
    value = int(raw)
    if value <= 0:
        raise argparse.ArgumentTypeError("must be a positive integer")
    return value


def _normalize_argv(argv: Sequence[str]) -> List[str]:
    """Allow '--cmake-arg -DFOO=BAR' and '--parity-cmake-arg -DFOO=BAR' cleanly."""
    normalized: List[str] = []
    idx = 0
    while idx < len(argv):
        token = argv[idx]
        if token == "--":
            normalized.extend(argv[idx:])
            break
        if (
            token in ("--cmake-arg", "--parity-cmake-arg")
            and idx + 1 < len(argv)
            and argv[idx + 1] not in ("-h", "--help")
        ):
            normalized.append(f"{token}={argv[idx + 1]}")
            idx += 2
            continue
        normalized.append(token)
        idx += 1
    return normalized


def format_command(cmd: Sequence[str]) -> str:
    """Format a command list into a readable single-line shell representation."""
    if not cmd:
        return ""
    return shlex.join(cmd)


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


def _short_rev(rev: Optional[str]) -> str:
    if not rev:
        return ""
    if len(rev) == 40 and all(ch in "0123456789abcdefABCDEF" for ch in rev):
        return rev[:12]
    return rev


def _rmtree_robust(path: Path, *, strict: bool = False) -> None:
    """Remove a directory tree reliably on both POSIX and Windows."""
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


def detect_repo_root(explicit_repo: Optional[str]) -> Path:
    """Resolve the ADEF repository root without mutating repository state."""
    if explicit_repo:
        candidate = Path(explicit_repo).resolve()
        git_root = _try_git_toplevel(candidate)
        if git_root is not None and (git_root / "CMakeLists.txt").is_file():
            return git_root
        if (candidate / "CMakeLists.txt").is_file():
            return candidate
        raise RuntimeError(
            f"'{candidate}' does not look like an ADEF repository (CMakeLists.txt not found)."
        )

    script_parent = Path(__file__).resolve().parent.parent
    if (script_parent / "CMakeLists.txt").is_file():
        return script_parent

    cwd = Path.cwd().resolve()
    git_root = _try_git_toplevel(cwd)
    if git_root is not None and (git_root / "CMakeLists.txt").is_file():
        return git_root
    if (cwd / "CMakeLists.txt").is_file():
        return cwd

    raise RuntimeError(
        "Unable to locate the ADEF repository root (CMakeLists.txt not found). "
        "Specify --repo <path>."
    )


def _try_git_toplevel(directory: Path) -> Optional[Path]:
    if not directory.is_dir():
        return None
    try:
        proc = subprocess.run(
            ["git", "-C", str(directory), "rev-parse", "--show-toplevel"],
            check=False,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
    except OSError:
        return None
    if proc.returncode != 0 or not proc.stdout.strip():
        return None
    return Path(proc.stdout.strip()).resolve()


def _load_preset_file_recursive(
    file_path: Path,
    visited: Set[Path],
    loaded_docs: List[Dict[str, Any]],
) -> None:
    resolved = file_path.resolve()
    if resolved in visited:
        return
    visited.add(resolved)

    try:
        raw_text = resolved.read_text(encoding="utf-8")
        data = json.loads(raw_text)
    except (OSError, json.JSONDecodeError) as exc:
        raise RuntimeError(f"Failed to parse CMake presets file '{resolved}': {exc}") from exc

    if not isinstance(data, dict):
        raise RuntimeError(f"Invalid CMake presets file '{resolved}': root must be a JSON object.")

    includes = data.get("include")
    if isinstance(includes, list):
        for rel_inc in includes:
            if not isinstance(rel_inc, str) or not rel_inc:
                continue
            inc_path = Path(rel_inc)
            if not inc_path.is_absolute():
                inc_path = resolved.parent / inc_path
            if inc_path.is_file():
                _load_preset_file_recursive(inc_path, visited, loaded_docs)

    loaded_docs.append(data)


def load_preset_index(
    repo_root: Path,
) -> Tuple[Dict[str, Dict[str, Any]], Dict[str, Dict[str, Any]], Dict[str, Dict[str, Any]]]:
    """Load configure, build, and test preset maps from CMakePresets.json (+ user presets)."""
    preset_files: List[Path] = []
    for filename in ("CMakePresets.json", "CMakeUserPresets.json"):
        candidate = repo_root / filename
        if candidate.is_file():
            preset_files.append(candidate)

    if not preset_files:
        raise RuntimeError(
            f"No CMakePresets.json found in '{repo_root}'."
        )

    docs: List[Dict[str, Any]] = []
    visited: Set[Path] = set()
    for pfile in preset_files:
        _load_preset_file_recursive(pfile, visited, docs)

    configure_map: Dict[str, Dict[str, Any]] = {}
    build_map: Dict[str, Dict[str, Any]] = {}
    test_map: Dict[str, Dict[str, Any]] = {}

    for doc in docs:
        for section, target in (
            ("configurePresets", configure_map),
            ("buildPresets", build_map),
            ("testPresets", test_map),
        ):
            entries = doc.get(section)
            if not isinstance(entries, list):
                continue
            for entry in entries:
                if isinstance(entry, dict) and isinstance(entry.get("name"), str):
                    target[entry["name"]] = entry

    return configure_map, build_map, test_map


def _normalize_inherits(raw_inherits: Any) -> List[str]:
    if isinstance(raw_inherits, str) and raw_inherits:
        return [raw_inherits]
    if isinstance(raw_inherits, list):
        return [item for item in raw_inherits if isinstance(item, str) and item]
    return []


def _resolve_preset_dict(
    name: str,
    preset_map: Mapping[str, Dict[str, Any]],
    *,
    kind: str,
    stack: Optional[List[str]] = None,
) -> Dict[str, Any]:
    """Merge a preset with its inherits chain (earlier parents and child win)."""
    active_stack = list(stack or [])
    if name in active_stack:
        cycle = " -> ".join(active_stack + [name])
        raise RuntimeError(f"Circular inheritance detected in {kind} presets: {cycle}")
    if name not in preset_map:
        raise RuntimeError(f"Unknown inherited {kind} preset '{name}'.")

    entry = preset_map[name]
    merged: Dict[str, Any] = {}
    merged_cache: Dict[str, Any] = {}
    merged_env: Dict[str, Any] = {}

    # CMake rule: earlier entries in `inherits` take precedence over later ones,
    # and the child overrides all parents. Apply in reverse order so earlier wins.
    parents = _normalize_inherits(entry.get("inherits"))
    for parent_name in reversed(parents):
        parent_resolved = _resolve_preset_dict(
            parent_name, preset_map, kind=kind, stack=active_stack + [name]
        )
        for key, value in parent_resolved.items():
            if key in ("name", "hidden", "inherits", "description", "displayName"):
                continue
            if key == "cacheVariables" and isinstance(value, dict):
                merged_cache.update(value)
            elif key == "environment" and isinstance(value, dict):
                merged_env.update(value)
            else:
                merged[key] = value

    for key, value in entry.items():
        if key == "cacheVariables" and isinstance(value, dict):
            merged_cache.update(value)
        elif key == "environment" and isinstance(value, dict):
            merged_env.update(value)
        else:
            merged[key] = value

    if merged_cache:
        merged["cacheVariables"] = merged_cache
    if merged_env:
        merged["environment"] = merged_env
    return merged


def _extract_cache_variables(raw_cache: Any) -> Dict[str, str]:
    result: Dict[str, str] = {}
    if not isinstance(raw_cache, dict):
        return result
    for key, val in raw_cache.items():
        if val is None:
            continue
        if isinstance(val, bool):
            result[key] = "ON" if val else "OFF"
        elif isinstance(val, str):
            result[key] = val
        elif isinstance(val, dict):
            inner = val.get("value")
            if isinstance(inner, bool):
                result[key] = "ON" if inner else "OFF"
            elif isinstance(inner, str):
                result[key] = inner
    return result


def _lookup_env_key(
    env: Mapping[str, Any], key: str, *, case_insensitive: Optional[bool] = None
) -> Optional[str]:
    ci = (os.name == "nt") if case_insensitive is None else case_insensitive
    if key in env:
        return key
    if not ci:
        return None
    target = key.upper()
    for existing in env:
        if existing.upper() == target:
            return existing
    return None


def _lookup_env_value(
    env: Mapping[str, str], key: str, *, case_insensitive: Optional[bool] = None
) -> Optional[str]:
    matched = _lookup_env_key(env, key, case_insensitive=case_insensitive)
    return env[matched] if matched is not None else None


def _collect_env_layers(
    name: str,
    preset_map: Mapping[str, Dict[str, Any]],
    *,
    kind: str,
    stack: Optional[List[str]] = None,
) -> Tuple[List[Dict[str, Any]], Dict[str, Any]]:
    """Return (inherited_env_layers, own_env_layer) in CMake precedence order."""
    active_stack = list(stack or [])
    if name in active_stack:
        cycle = " -> ".join(active_stack + [name])
        raise RuntimeError(f"Circular inheritance detected in {kind} presets: {cycle}")
    if name not in preset_map:
        raise RuntimeError(f"Unknown inherited {kind} preset '{name}'.")

    entry = preset_map[name]
    inherited_layers: List[Dict[str, Any]] = []
    parents = _normalize_inherits(entry.get("inherits"))
    for parent_name in reversed(parents):
        parent_inherited, parent_own = _collect_env_layers(
            parent_name, preset_map, kind=kind, stack=active_stack + [name]
        )
        inherited_layers.extend(parent_inherited)
        if parent_own:
            inherited_layers.append(parent_own)

    raw_own = entry.get("environment")
    own_layer = dict(raw_own) if isinstance(raw_own, dict) else {}
    return inherited_layers, own_layer


def _merge_override_into_map(
    target: Dict[str, Optional[str]],
    key: str,
    val: Optional[str],
    *,
    case_insensitive: bool,
) -> None:
    if case_insensitive:
        upper = key.upper()
        for existing in [k for k in target if k.upper() == upper and k != key]:
            target.pop(existing, None)
    target[key] = val


def _apply_env_overrides(
    overrides: Mapping[str, Optional[str]],
    *,
    base_env: Optional[Mapping[str, str]] = None,
    case_insensitive: Optional[bool] = None,
) -> Dict[str, str]:
    ci = (os.name == "nt") if case_insensitive is None else case_insensitive
    env: Dict[str, str] = dict(os.environ if base_env is None else base_env)
    for key, val in overrides.items():
        if ci:
            upper = key.upper()
            matching = [k for k in env if k.upper() == upper]
            canonical = matching[0] if matching else key
            for existing in matching:
                env.pop(existing, None)
            if val is not None:
                env[canonical] = val
        else:
            if val is None:
                env.pop(key, None)
            else:
                env[key] = val
    return env


def _resolve_env_layers(
    layers: Sequence[Mapping[str, Any]],
    base_env: Mapping[str, str],
    *,
    case_insensitive: Optional[bool] = None,
) -> Dict[str, Optional[str]]:
    """Resolve layered preset environment maps with $penv{} and $env{} expansion."""
    ci = (os.name == "nt") if case_insensitive is None else case_insensitive
    accumulated: Dict[str, Optional[str]] = {}
    current_effective = dict(base_env)

    for raw_layer in layers:
        if not raw_layer:
            continue
        resolved_layer: Dict[str, Optional[str]] = {}
        resolving: Set[str] = set()

        def _resolve_key(k: str) -> Optional[str]:
            cached_k = _lookup_env_key(resolved_layer, k, case_insensitive=ci)
            if cached_k is not None:
                return resolved_layer[cached_k]
            raw_k = _lookup_env_key(raw_layer, k, case_insensitive=ci)
            if raw_k is None:
                return _lookup_env_value(current_effective, k, case_insensitive=ci)
            raw_val = raw_layer[raw_k]
            if raw_val is None:
                resolved_layer[raw_k] = None
                return None
            if not isinstance(raw_val, str):
                return None

            norm_k = raw_k.upper() if ci else raw_k
            resolving.add(norm_k)
            try:
                expanded = _PENV_MACRO_RE.sub(
                    lambda m: _lookup_env_value(
                        base_env, m.group(1), case_insensitive=ci
                    )
                    or "",
                    raw_val,
                )

                def _replace_env_macro(match: re.Match[str]) -> str:
                    ref_name = match.group(1)
                    ref_norm = ref_name.upper() if ci else ref_name
                    ref_raw_k = _lookup_env_key(raw_layer, ref_name, case_insensitive=ci)
                    if ref_raw_k is not None and ref_norm not in resolving:
                        val = _resolve_key(ref_raw_k)
                        return "" if val is None else val
                    return (
                        _lookup_env_value(
                            current_effective, ref_name, case_insensitive=ci
                        )
                        or ""
                    )

                expanded = _ENV_MACRO_RE.sub(_replace_env_macro, expanded)
            finally:
                resolving.discard(norm_k)

            resolved_layer[raw_k] = expanded
            return expanded

        for key, val in raw_layer.items():
            if not isinstance(key, str):
                continue
            if val is None:
                resolved_layer[key] = None
            elif isinstance(val, str):
                _resolve_key(key)

        for key, val in resolved_layer.items():
            _merge_override_into_map(accumulated, key, val, case_insensitive=ci)
        current_effective = _apply_env_overrides(
            resolved_layer, base_env=current_effective, case_insensitive=ci
        )

    return accumulated


def _find_matching_preset_name(
    preset_name: str,
    preset_map: Mapping[str, Dict[str, Any]],
    *,
    kind: str,
) -> Optional[str]:
    if preset_name in preset_map and not preset_map[preset_name].get("hidden", False):
        candidate = _resolve_preset_dict(preset_name, preset_map, kind=kind)
        if candidate.get("configurePreset") == preset_name:
            return preset_name
    for candidate_name, raw in preset_map.items():
        if raw.get("hidden", False):
            continue
        resolved = _resolve_preset_dict(candidate_name, preset_map, kind=kind)
        if resolved.get("configurePreset") == preset_name:
            return candidate_name
    return None


def resolve_configure_preset(
    repo_root: Path,
    preset_name: str,
    *,
    base_env: Optional[Mapping[str, str]] = None,
    case_insensitive_env: Optional[bool] = None,
) -> ResolvedPreset:
    """Resolve a visible configure preset and its matching build/test metadata."""
    configure_map, build_map, test_map = load_preset_index(repo_root)
    visible_configure = sorted(
        name
        for name, cfg in configure_map.items()
        if not cfg.get("hidden", False)
    )

    if preset_name not in configure_map or configure_map[preset_name].get("hidden", False):
        avail = ", ".join(visible_configure) if visible_configure else "<none>"
        raise RuntimeError(
            f"Unknown or hidden configure preset '{preset_name}'. "
            f"Available configure presets: {avail}"
        )

    env_source: Mapping[str, str] = os.environ if base_env is None else base_env
    cfg = _resolve_preset_dict(preset_name, configure_map, kind="configure")
    generator = cfg.get("generator") if isinstance(cfg.get("generator"), str) else None
    cache_vars = _extract_cache_variables(cfg.get("cacheVariables"))
    compiler = cache_vars.get("CMAKE_CXX_COMPILER")

    cfg_inherited_env, cfg_own_env = _collect_env_layers(
        preset_name, configure_map, kind="configure"
    )
    configure_env_layers = cfg_inherited_env + ([cfg_own_env] if cfg_own_env else [])
    configure_env = _resolve_env_layers(
        configure_env_layers, env_source, case_insensitive=case_insensitive_env
    )

    matched_build_name = _find_matching_preset_name(preset_name, build_map, kind="build")
    matched_build = (
        _resolve_preset_dict(matched_build_name, build_map, kind="build")
        if matched_build_name is not None
        else None
    )

    matched_test_name = _find_matching_preset_name(preset_name, test_map, kind="test")
    matched_test = (
        _resolve_preset_dict(matched_test_name, test_map, kind="test")
        if matched_test_name is not None
        else None
    )

    build_type: Optional[str] = None
    if matched_build and isinstance(matched_build.get("configuration"), str):
        build_type = matched_build["configuration"]
    elif matched_test and isinstance(matched_test.get("configuration"), str):
        build_type = matched_test["configuration"]
    elif "CMAKE_BUILD_TYPE" in cache_vars:
        build_type = cache_vars["CMAKE_BUILD_TYPE"]

    def _resolve_downstream_env(
        matched_name: Optional[str],
        matched_dict: Optional[Dict[str, Any]],
        preset_map: Mapping[str, Dict[str, Any]],
        *,
        kind: str,
    ) -> Dict[str, Optional[str]]:
        if matched_name is None or matched_dict is None:
            return dict(configure_env)
        inherited_layers, own_layer = _collect_env_layers(
            matched_name, preset_map, kind=kind
        )
        # CMakePresets spec: inherited build/test env < configurePreset env
        # (when inheritConfigureEnvironment is true) < own explicit env.
        layers: List[Mapping[str, Any]] = list(inherited_layers)
        if matched_dict.get("inheritConfigureEnvironment", True):
            layers.extend(configure_env_layers)
        if own_layer:
            layers.append(own_layer)
        return _resolve_env_layers(
            layers, env_source, case_insensitive=case_insensitive_env
        )

    build_env = _resolve_downstream_env(
        matched_build_name, matched_build, build_map, kind="build"
    )
    test_env = _resolve_downstream_env(
        matched_test_name, matched_test, test_map, kind="test"
    )

    return ResolvedPreset(
        name=preset_name,
        generator=generator,
        build_type=build_type,
        compiler=compiler,
        cache_variables=cache_vars,
        configure_env=configure_env,
        build_env=build_env,
        test_env=test_env,
    )


def build_configure_command(
    repo_root: Path,
    build_dir: Path,
    *,
    preset: Optional[str],
    build_type: str,
    explicit_build_type: Optional[str],
    explicit_generator: Optional[str],
    compiler: Optional[str],
    warnings_as_errors: bool,
    shared_libs: bool,
    cmake_args: Sequence[str],
) -> List[str]:
    """Construct the out-of-source CMake configure command."""
    if preset:
        cmd: List[str] = [
            "cmake",
            "--preset",
            preset,
            "-S",
            str(repo_root),
            "-B",
            str(build_dir),
        ]
        if explicit_generator:
            cmd.extend(["-G", explicit_generator])
        if explicit_build_type:
            cmd.append(f"-DCMAKE_BUILD_TYPE={explicit_build_type}")
    else:
        cmd = [
            "cmake",
            "-S",
            str(repo_root),
            "-B",
            str(build_dir),
            f"-DCMAKE_BUILD_TYPE={build_type}",
            "-DBUILD_TESTING=ON",
            "-DGENERATE_EXECUTABLE=ON",
        ]
        if explicit_generator:
            cmd.extend(["-G", explicit_generator])

    if compiler:
        cmd.append(f"-DCMAKE_CXX_COMPILER={compiler}")
    if warnings_as_errors:
        cmd.append("-DADEF_WARNINGS_AS_ERRORS=ON")
    if shared_libs:
        cmd.append("-DBUILD_SHARED_LIBS=ON")
    cmd.extend(cmake_args)
    return cmd


def build_build_command(
    build_dir: Path,
    *,
    build_type: str,
    build_jobs: Optional[int],
) -> List[str]:
    """Construct the CMake build command for all targets."""
    cmd: List[str] = [
        "cmake",
        "--build",
        str(build_dir),
        "--config",
        build_type,
        "--parallel",
    ]
    if build_jobs is not None and build_jobs > 0:
        cmd.append(str(build_jobs))
    return cmd


def build_ctest_command(
    build_dir: Path,
    *,
    build_type: str,
) -> List[str]:
    """Construct the CTest command (serial execution to avoid shared-dir races)."""
    return [
        "ctest",
        "--test-dir",
        str(build_dir),
        "--build-config",
        build_type,
        "--output-on-failure",
        "--no-tests=error",
    ]


def build_python_tests_command(python_executable: str) -> List[str]:
    """Construct the unittest discovery command covering test/test_*.py."""
    return [
        python_executable,
        "-B",
        "-m",
        "unittest",
        "discover",
        "-s",
        "test",
        "-p",
        "test_*.py",
        "-v",
    ]


def build_config_check_command(
    python_executable: str,
    repo_root: Path,
    *,
    config_json_out: Path,
) -> List[str]:
    """Construct the scripts/verify_configs.py consistency check command."""
    return [
        python_executable,
        "-B",
        str(repo_root / "scripts" / "verify_configs.py"),
        "--repo",
        str(repo_root),
        "--json-out",
        str(config_json_out),
    ]


def build_parity_command(
    python_executable: str,
    repo_root: Path,
    *,
    parity_work_dir: Path,
    parity_json_out: Path,
    parity_build_type: str,
    generator: Optional[str],
    compiler: Optional[str],
    build_jobs: Optional[int],
    allow_changed: Sequence[str],
    base_ref: Optional[str],
    base_commit: Optional[str],
    parity_cmake_args: Sequence[str],
    parity_configs: Optional[Sequence[str]],
    parity_problems: Optional[Sequence[str]],
    parity_runs: Optional[int],
    parity_max_generations: Optional[int],
    parity_jobs: Optional[int],
    parity_timeout: Optional[int],
    advisory_parity: bool,
    verbose: bool,
) -> List[str]:
    """Construct the scripts/verify_parity.py --working-tree command."""
    cmd: List[str] = [
        python_executable,
        "-B",
        str(repo_root / "scripts" / "verify_parity.py"),
        "--repo",
        str(repo_root),
        "--working-tree",
        "--build-type",
        parity_build_type,
        "--work-dir",
        str(parity_work_dir),
        "--json-out",
        str(parity_json_out),
    ]
    if generator:
        cmd.extend(["--generator", generator])
    if compiler:
        cmd.extend(["--compiler", compiler])
    if build_jobs is not None and build_jobs > 0:
        cmd.extend(["--build-jobs", str(build_jobs)])
    if base_ref:
        cmd.append(f"--base-ref={base_ref}")
    if base_commit:
        cmd.append(f"--base-commit={base_commit}")
    for allow_token in allow_changed:
        cmd.append(f"--allow-changed={allow_token}")
    for arg in parity_cmake_args:
        cmd.append(f"--cmake-arg={arg}")
    if parity_configs:
        cmd.append("--configs")
        cmd.extend(parity_configs)
    if parity_problems:
        cmd.append("--problems")
        cmd.extend(parity_problems)
    if parity_runs is not None:
        cmd.extend(["--runs", str(parity_runs)])
    if parity_max_generations is not None:
        cmd.extend(["--max-generations", str(parity_max_generations)])
    if parity_jobs is not None:
        cmd.extend(["--jobs", str(parity_jobs)])
    if parity_timeout is not None:
        cmd.extend(["--timeout", str(parity_timeout)])
    if advisory_parity:
        cmd.append("--advisory")
    if verbose:
        cmd.append("--verbose")
    return cmd


def _resolve_command_executable(
    cmd: Sequence[str], env: Optional[Mapping[str, str]]
) -> List[str]:
    """Resolve bare executables on Windows so .cmd/.bat shims on PATH work cleanly."""
    resolved = list(cmd)
    if os.name != "nt" or not resolved:
        return resolved
    exe = resolved[0]
    if os.sep not in exe and "/" not in exe and not Path(exe).suffix:
        env_map = env if env is not None else os.environ
        path_env = _lookup_env_value(env_map, "PATH", case_insensitive=True)
        found = shutil.which(exe, path=path_env)
        if found:
            resolved[0] = found
    return resolved


def run_command(
    cmd: Sequence[str],
    cwd: Optional[Path] = None,
    env: Optional[Mapping[str, str]] = None,
) -> CommandOutcome:
    """Execute a subprocess command, capturing merged stdout/stderr and timing."""
    t0 = time.perf_counter()
    resolved_cmd = _resolve_command_executable(cmd, env)
    try:
        proc = subprocess.run(
            resolved_cmd,
            cwd=str(cwd) if cwd is not None else None,
            env=dict(env) if env is not None else None,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            check=False,
        )
    except OSError as exc:
        return CommandOutcome(
            return_code=127,
            output=f"Failed to launch '{cmd[0]}': {exc}",
            duration_seconds=time.perf_counter() - t0,
        )

    return CommandOutcome(
        return_code=proc.returncode,
        output=proc.stdout or "",
        duration_seconds=time.perf_counter() - t0,
    )


def _strip_ansi(text: str) -> str:
    return _ANSI_ESCAPE_RE.sub("", text)


def extract_compiler_info(configure_output: str, fallback: Optional[str]) -> str:
    match = _COMPILER_ID_RE.search(_strip_ansi(configure_output))
    if match:
        return match.group(1).strip()
    return fallback or "default C++ compiler"


def summarize_ctest_output(output: str, return_code: int) -> str:
    cleaned = _strip_ansi(output)
    matches = list(_CTEST_SUMMARY_RE.finditer(cleaned))
    if matches:
        match = matches[-1]
        failed = int(match.group(2)) if match.group(2) is not None else 0
        total = int(match.group(3))
        passed = total - failed
        if return_code == 0 and failed == 0:
            return f"{passed}/{total} tests passed"
        return f"{passed}/{total} tests passed ({failed} failed, exit {return_code})"
    if "No tests were found" in cleaned:
        return f"No tests found (exit {return_code})"
    if return_code == 0:
        return "CTest passed"
    return f"CTest failed (exit {return_code})"


def summarize_unittest_output(output: str, return_code: int) -> Tuple[bool, str]:
    cleaned = _strip_ansi(output)
    ran_matches = list(_UNITTEST_RAN_RE.finditer(cleaned))
    status_matches = list(_UNITTEST_STATUS_RE.finditer(cleaned))
    count = int(ran_matches[-1].group(1)) if ran_matches else None
    status_text = status_matches[-1].group(1) if status_matches else None

    if count == 0:
        return False, "No Python unit tests discovered under test/"
    if return_code == 0:
        if count is not None:
            noun = "test" if count == 1 else "tests"
            suffix = f" ({status_text})" if status_text and status_text != "OK" else ""
            return True, f"{count} {noun} passed{suffix}"
        return True, "Python unit tests passed"

    if count is not None and status_text:
        noun = "test" if count == 1 else "tests"
        return False, f"Ran {count} {noun}: {status_text} (exit {return_code})"
    return False, f"Python unit tests failed (exit {return_code})"


def summarize_config_check_output(
    json_path: Path, return_code: int
) -> Tuple[bool, str]:
    """Parse structured JSON output generated by scripts/verify_configs.py."""
    data: Optional[Dict[str, Any]] = None
    if json_path.is_file():
        try:
            loaded = json.loads(json_path.read_text(encoding="utf-8"))
            if isinstance(loaded, dict):
                data = loaded
        except (OSError, json.JSONDecodeError):
            data = None

    if data is None:
        if return_code == 0:
            return False, "Config check exited 0 without producing a valid JSON report"
        return False, f"Config check failed (exit {return_code})"

    passed = bool(data.get("passed", False))
    findings = data.get("findings")
    findings_count = len(findings) if isinstance(findings, list) else 0
    files_checked = data.get("files_checked")
    files_count = len(files_checked) if isinstance(files_checked, list) else 0
    classnames_checked = data.get("classnames_checked")
    experiments_checked = data.get("experiments_checked")

    if return_code == 0 and passed and findings_count == 0:
        if isinstance(classnames_checked, int) and isinstance(experiments_checked, int):
            return (
                True,
                f"{files_count} configs, {experiments_checked} experiments, "
                f"{classnames_checked} classnames verified",
            )
        return True, f"{files_count} configs verified"

    if findings_count > 0:
        return False, f"{findings_count} inconsistency finding(s) (exit {return_code})"
    return False, f"Config check failed (exit {return_code})"


def parse_parity_json(json_path: Path) -> Optional[ParitySummary]:
    """Parse structured parity JSON output generated by scripts/verify_parity.py."""
    if not json_path.is_file():
        return None
    try:
        data = json.loads(json_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return None
    if not isinstance(data, dict):
        return None

    results = data.get("results")
    if not isinstance(results, list):
        results = []

    n_exact = 0
    n_chg_exp = 0
    n_chg_unexp = 0
    n_added = 0
    n_removed_exp = 0
    n_removed_unexp = 0
    n_error = 0
    unexpected_configs: List[str] = []
    error_configs: List[str] = []

    for item in results:
        if not isinstance(item, dict):
            continue
        status = item.get("status")
        allowed = bool(item.get("allowed", False))
        cid = str(item.get("config_id", "<unknown>"))
        if status == "BIT-EXACT":
            n_exact += 1
        elif status == "CHANGED":
            if allowed:
                n_chg_exp += 1
            else:
                n_chg_unexp += 1
                unexpected_configs.append(cid)
        elif status == "ADDED":
            n_added += 1
        elif status == "REMOVED":
            if allowed:
                n_removed_exp += 1
            else:
                n_removed_unexp += 1
                unexpected_configs.append(cid)
        elif status == "ERROR":
            n_error += 1
            error_configs.append(cid)

    parts = [f"{n_exact} BIT-EXACT"]
    if n_chg_exp:
        parts.append(f"{n_chg_exp} CHANGED (expected)")
    parts.append(f"{n_chg_unexp} CHANGED (unexpected)")
    if n_added:
        parts.append(f"{n_added} ADDED")
    if n_removed_exp:
        parts.append(f"{n_removed_exp} REMOVED (expected)")
    if n_removed_unexp:
        parts.append(f"{n_removed_unexp} REMOVED (unexpected)")
    if n_error:
        parts.append(f"{n_error} ERROR")

    build_error = data.get("build_error")
    passed = bool(data.get("passed", False))
    advisory = bool(data.get("advisory", False))

    if not passed or build_error or error_configs:
        verdict = STATUS_FAIL
    elif advisory and unexpected_configs:
        verdict = "PASS (advisory)"
    else:
        verdict = STATUS_PASS

    counts_summary = "build error" if build_error else ", ".join(parts)

    allow_changed_raw = data.get("allow_changed")
    allow_changed = (
        [str(x) for x in allow_changed_raw]
        if isinstance(allow_changed_raw, list)
        else []
    )
    unrecognized_raw = data.get("unrecognized_allow_changed")
    unrecognized_allow_changed = (
        [str(x) for x in unrecognized_raw]
        if isinstance(unrecognized_raw, list)
        else []
    )

    return ParitySummary(
        verdict=verdict,
        base_commit=data.get("base_commit") if isinstance(data.get("base_commit"), str) else None,
        head_commit=data.get("head_commit") if isinstance(data.get("head_commit"), str) else None,
        counts_summary=counts_summary,
        allow_all=bool(data.get("allow_all", False)),
        allow_changed=allow_changed,
        unrecognized_allow_changed=unrecognized_allow_changed,
        unexpected_configs=unexpected_configs,
        error_configs=error_configs,
        build_error=str(build_error) if build_error else None,
    )


def _is_same_or_subpath(child: Path, parent: Path) -> bool:
    child_norm = os.path.normcase(os.path.abspath(os.fspath(child)))
    parent_norm = os.path.normcase(os.path.abspath(os.fspath(parent)))
    try:
        return os.path.commonpath([child_norm, parent_norm]) == parent_norm
    except ValueError:
        return False


def _remove_path_strict(path: Path) -> None:
    if not path.exists() and not path.is_symlink():
        return
    try:
        if path.is_symlink() or path.is_file():
            path.unlink()
        else:
            _rmtree_robust(path, strict=True)
    except OSError as exc:
        raise RuntimeError(f"Failed to clean path '{path}': {exc}") from exc


def _prepare_work_root(
    explicit_work_dir: Optional[str], repo_root: Path
) -> Tuple[Path, bool]:
    if explicit_work_dir:
        work_root = Path(explicit_work_dir).resolve()
        if _is_same_or_subpath(work_root, repo_root):
            raise RuntimeError(
                f"--work-dir '{work_root}' must be outside the repository root "
                f"'{repo_root}' to keep the working tree and existing build/ untouched."
            )
        for sub in ("build", "parity-work"):
            if _is_same_or_subpath(repo_root, work_root / sub):
                raise RuntimeError(
                    f"--work-dir '{work_root}' overlaps the repository root '{repo_root}'."
                )
        if (work_root.exists() or work_root.is_symlink()) and not work_root.is_dir():
            raise RuntimeError(
                f"Invalid --work-dir '{work_root}': path exists and is not a directory."
            )
        try:
            work_root.mkdir(parents=True, exist_ok=True)
        except OSError as exc:
            raise RuntimeError(
                f"Failed to create --work-dir '{work_root}': {exc}"
            ) from exc
        for sub in ("build", "parity-work", "config-check-report.json", "parity-report.json"):
            _remove_path_strict(work_root / sub)
        return work_root, False

    return Path(tempfile.mkdtemp(prefix="adef-verify-")).resolve(), True


def _python_clean_env(
    extra_overrides: Optional[Mapping[str, Optional[str]]] = None,
) -> Dict[str, str]:
    overrides: Dict[str, Optional[str]] = {}
    if extra_overrides:
        overrides.update(extra_overrides)
    overrides["PYTHONDONTWRITEBYTECODE"] = "1"
    return _apply_env_overrides(overrides)


def _parse_cmake_bool(raw: str) -> Optional[bool]:
    upper = raw.strip().upper()
    if upper in _CMAKE_TRUE_VALUES:
        return True
    if upper in _CMAKE_FALSE_VALUES or upper.endswith("-NOTFOUND"):
        return False
    return None


def _resolve_effective_cmake_bool(
    cli_flag: bool,
    var_name: str,
    preset_cache: Mapping[str, str],
    cmake_args: Sequence[str],
) -> bool:
    value = False
    if var_name in preset_cache:
        parsed = _parse_cmake_bool(preset_cache[var_name])
        if parsed is not None:
            value = parsed
    if cli_flag:
        value = True
    prefix = f"-D{var_name}"
    for arg in cmake_args:
        if not arg.startswith(prefix):
            continue
        rest = arg[len(prefix) :]
        if rest.startswith("="):
            raw_val = rest[1:]
        elif rest.startswith(":") and "=" in rest:
            raw_val = rest.split("=", 1)[1]
        else:
            continue
        parsed = _parse_cmake_bool(raw_val)
        if parsed is not None:
            value = parsed
    return value


def _emit_stage_progress(
    stream: Optional[TextIO],
    index: int,
    total: int,
    stage: StageResult,
    *,
    verbose: bool,
) -> None:
    if stream is None:
        return
    if stage.status == STATUS_SKIPPED:
        stream.write(f"[{index}/{total}] {stage.label}: SKIPPED - {stage.summary}\n")
        stream.flush()
        return

    stream.write(
        f"[{index}/{total}] {stage.label}: {stage.status} "
        f"({stage.duration_seconds:.2f}s) - {stage.summary}\n"
    )
    if (verbose or stage.status == STATUS_FAIL) and stage.output.strip():
        header = f"--- {stage.label} output"
        if stage.return_code is not None:
            header += f" (exit {stage.return_code})"
        header += " ---"
        stream.write(f"{header}\n{stage.output.rstrip()}\n{'-' * len(header)}\n")
    stream.flush()


def _resolve_mode(args: argparse.Namespace) -> str:
    if getattr(args, "quick", False):
        return MODE_QUICK
    return getattr(args, "mode", None) or MODE_FULL


def execute_verification(
    args: argparse.Namespace,
    *,
    command_runner: CommandRunner = run_command,
    stream: Optional[TextIO] = sys.stdout,
) -> VerificationReport:
    """Orchestrate the unified local verification pipeline."""
    t_start = time.perf_counter()
    mode = _resolve_mode(args)
    repo_root = detect_repo_root(args.repo)

    resolved_preset: Optional[ResolvedPreset] = None
    if args.preset:
        resolved_preset = resolve_configure_preset(repo_root, args.preset)

    effective_build_type = (
        args.build_type
        if args.build_type is not None
        else (resolved_preset.build_type if resolved_preset and resolved_preset.build_type else "Release")
    )
    effective_generator = (
        args.generator
        if args.generator is not None
        else (resolved_preset.generator if resolved_preset else None)
    )
    effective_compiler = (
        args.compiler
        if args.compiler is not None
        else (resolved_preset.compiler if resolved_preset else None)
    )
    preset_cache = resolved_preset.cache_variables if resolved_preset else {}
    effective_warnings_as_errors = _resolve_effective_cmake_bool(
        args.warnings_as_errors,
        "ADEF_WARNINGS_AS_ERRORS",
        preset_cache,
        args.cmake_arg or [],
    )
    effective_shared_libs = _resolve_effective_cmake_bool(
        args.shared,
        "BUILD_SHARED_LIBS",
        preset_cache,
        args.cmake_arg or [],
    )
    parity_build_type = args.parity_build_type or "Release"
    platform_info = f"{platform.system()} {platform.machine()}"

    work_root, created_temp = _prepare_work_root(args.work_dir, repo_root)
    build_dir = work_root / "build"
    parity_work_dir = work_root / "parity-work"
    config_json_out = work_root / "config-check-report.json"
    parity_json_out = work_root / "parity-report.json"

    stages: List[StageResult] = []
    compiler_info = effective_compiler or "default C++ compiler"
    parity_summary = ParitySummary(
        verdict=STATUS_SKIPPED,
        counts_summary="quick mode" if mode == MODE_QUICK else "not run",
    )

    total_planned = 5 if mode == MODE_QUICK else 6
    stage_idx = 0
    any_failed = False

    try:
        # Stage 1: Configure
        stage_idx += 1
        if stream is not None:
            stream.write(f"[{stage_idx}/{total_planned}] {STAGE_LABELS[STAGE_CONFIGURE]} ...\n")
            stream.flush()
        cfg_cmd = build_configure_command(
            repo_root=repo_root,
            build_dir=build_dir,
            preset=args.preset,
            build_type=effective_build_type,
            explicit_build_type=args.build_type,
            explicit_generator=args.generator,
            compiler=args.compiler,
            warnings_as_errors=args.warnings_as_errors,
            shared_libs=args.shared,
            cmake_args=args.cmake_arg or [],
        )
        cfg_out = command_runner(cfg_cmd, repo_root, None)
        compiler_info = extract_compiler_info(cfg_out.output, effective_compiler)
        if cfg_out.return_code == 0:
            cfg_summary = f"Configured ({compiler_info}, {effective_build_type})"
            cfg_stage = StageResult(
                stage_id=STAGE_CONFIGURE,
                label=STAGE_LABELS[STAGE_CONFIGURE],
                status=STATUS_PASS,
                duration_seconds=cfg_out.duration_seconds,
                command=cfg_cmd,
                return_code=0,
                summary=cfg_summary,
                output=cfg_out.output,
            )
        else:
            any_failed = True
            cfg_stage = StageResult(
                stage_id=STAGE_CONFIGURE,
                label=STAGE_LABELS[STAGE_CONFIGURE],
                status=STATUS_FAIL,
                duration_seconds=cfg_out.duration_seconds,
                command=cfg_cmd,
                return_code=cfg_out.return_code,
                summary=f"CMake configure failed (exit {cfg_out.return_code})",
                output=cfg_out.output,
            )
        stages.append(cfg_stage)
        _emit_stage_progress(stream, stage_idx, total_planned, cfg_stage, verbose=args.verbose)

        # Stage 2: Build
        stage_idx += 1
        bld_cmd = build_build_command(
            build_dir=build_dir,
            build_type=effective_build_type,
            build_jobs=args.build_jobs,
        )
        if cfg_stage.status != STATUS_PASS:
            bld_stage = StageResult(
                stage_id=STAGE_BUILD,
                label=STAGE_LABELS[STAGE_BUILD],
                status=STATUS_SKIPPED,
                command=bld_cmd,
                summary="Skipped because configure failed",
            )
        else:
            if stream is not None:
                stream.write(f"[{stage_idx}/{total_planned}] {STAGE_LABELS[STAGE_BUILD]} ...\n")
                stream.flush()
            bld_env = (
                _apply_env_overrides(resolved_preset.build_env)
                if resolved_preset and resolved_preset.build_env
                else None
            )
            bld_out = command_runner(bld_cmd, repo_root, bld_env)
            if bld_out.return_code == 0:
                bld_stage = StageResult(
                    stage_id=STAGE_BUILD,
                    label=STAGE_LABELS[STAGE_BUILD],
                    status=STATUS_PASS,
                    duration_seconds=bld_out.duration_seconds,
                    command=bld_cmd,
                    return_code=0,
                    summary=f"Built all targets ({effective_build_type})",
                    output=bld_out.output,
                )
            else:
                any_failed = True
                bld_stage = StageResult(
                    stage_id=STAGE_BUILD,
                    label=STAGE_LABELS[STAGE_BUILD],
                    status=STATUS_FAIL,
                    duration_seconds=bld_out.duration_seconds,
                    command=bld_cmd,
                    return_code=bld_out.return_code,
                    summary=f"CMake build failed (exit {bld_out.return_code})",
                    output=bld_out.output,
                )
        stages.append(bld_stage)
        _emit_stage_progress(stream, stage_idx, total_planned, bld_stage, verbose=args.verbose)

        # Stage 3: CTest
        stage_idx += 1
        ctest_cmd = build_ctest_command(build_dir=build_dir, build_type=effective_build_type)
        if bld_stage.status != STATUS_PASS:
            reason = (
                "Skipped because configure failed"
                if cfg_stage.status != STATUS_PASS
                else "Skipped because build failed"
            )
            ctest_stage = StageResult(
                stage_id=STAGE_CTEST,
                label=STAGE_LABELS[STAGE_CTEST],
                status=STATUS_SKIPPED,
                command=ctest_cmd,
                summary=reason,
            )
        else:
            if stream is not None:
                stream.write(f"[{stage_idx}/{total_planned}] {STAGE_LABELS[STAGE_CTEST]} ...\n")
                stream.flush()
            ctest_env = (
                _apply_env_overrides(resolved_preset.test_env)
                if resolved_preset and resolved_preset.test_env
                else None
            )
            ctest_out = command_runner(ctest_cmd, repo_root, ctest_env)
            ctest_summary = summarize_ctest_output(ctest_out.output, ctest_out.return_code)
            if ctest_out.return_code == 0:
                ctest_stage = StageResult(
                    stage_id=STAGE_CTEST,
                    label=STAGE_LABELS[STAGE_CTEST],
                    status=STATUS_PASS,
                    duration_seconds=ctest_out.duration_seconds,
                    command=ctest_cmd,
                    return_code=0,
                    summary=ctest_summary,
                    output=ctest_out.output,
                )
            else:
                any_failed = True
                ctest_stage = StageResult(
                    stage_id=STAGE_CTEST,
                    label=STAGE_LABELS[STAGE_CTEST],
                    status=STATUS_FAIL,
                    duration_seconds=ctest_out.duration_seconds,
                    command=ctest_cmd,
                    return_code=ctest_out.return_code,
                    summary=ctest_summary,
                    output=ctest_out.output,
                )
        stages.append(ctest_stage)
        _emit_stage_progress(stream, stage_idx, total_planned, ctest_stage, verbose=args.verbose)

        # Stage 4: Python unit tests
        stage_idx += 1
        py_cmd = build_python_tests_command(sys.executable)
        if any_failed and not args.keep_going:
            py_stage = StageResult(
                stage_id=STAGE_PYTHON_TESTS,
                label=STAGE_LABELS[STAGE_PYTHON_TESTS],
                status=STATUS_SKIPPED,
                command=py_cmd,
                summary="Skipped due to earlier stage failure",
            )
        else:
            if stream is not None:
                stream.write(
                    f"[{stage_idx}/{total_planned}] {STAGE_LABELS[STAGE_PYTHON_TESTS]} ...\n"
                )
                stream.flush()
            py_out = command_runner(py_cmd, repo_root, _python_clean_env())
            py_ok, py_summary = summarize_unittest_output(py_out.output, py_out.return_code)
            if py_ok:
                py_stage = StageResult(
                    stage_id=STAGE_PYTHON_TESTS,
                    label=STAGE_LABELS[STAGE_PYTHON_TESTS],
                    status=STATUS_PASS,
                    duration_seconds=py_out.duration_seconds,
                    command=py_cmd,
                    return_code=py_out.return_code,
                    summary=py_summary,
                    output=py_out.output,
                )
            else:
                any_failed = True
                py_stage = StageResult(
                    stage_id=STAGE_PYTHON_TESTS,
                    label=STAGE_LABELS[STAGE_PYTHON_TESTS],
                    status=STATUS_FAIL,
                    duration_seconds=py_out.duration_seconds,
                    command=py_cmd,
                    return_code=py_out.return_code,
                    summary=py_summary,
                    output=py_out.output,
                )
        stages.append(py_stage)
        _emit_stage_progress(stream, stage_idx, total_planned, py_stage, verbose=args.verbose)

        # Stage 5: Configuration & registry consistency verification
        stage_idx += 1
        cfg_check_cmd = build_config_check_command(
            sys.executable, repo_root, config_json_out=config_json_out
        )
        if any_failed and not args.keep_going:
            cfg_check_stage = StageResult(
                stage_id=STAGE_CONFIG_CHECK,
                label=STAGE_LABELS[STAGE_CONFIG_CHECK],
                status=STATUS_SKIPPED,
                command=cfg_check_cmd,
                summary="Skipped due to earlier stage failure",
            )
        else:
            if stream is not None:
                stream.write(
                    f"[{stage_idx}/{total_planned}] {STAGE_LABELS[STAGE_CONFIG_CHECK]} ...\n"
                )
                stream.flush()
            cfg_check_out = command_runner(cfg_check_cmd, repo_root, _python_clean_env())
            cfg_ok, cfg_summary = summarize_config_check_output(
                config_json_out, cfg_check_out.return_code
            )
            if cfg_ok:
                cfg_check_stage = StageResult(
                    stage_id=STAGE_CONFIG_CHECK,
                    label=STAGE_LABELS[STAGE_CONFIG_CHECK],
                    status=STATUS_PASS,
                    duration_seconds=cfg_check_out.duration_seconds,
                    command=cfg_check_cmd,
                    return_code=cfg_check_out.return_code,
                    summary=cfg_summary,
                    output=cfg_check_out.output,
                )
            else:
                any_failed = True
                cfg_check_stage = StageResult(
                    stage_id=STAGE_CONFIG_CHECK,
                    label=STAGE_LABELS[STAGE_CONFIG_CHECK],
                    status=STATUS_FAIL,
                    duration_seconds=cfg_check_out.duration_seconds,
                    command=cfg_check_cmd,
                    return_code=cfg_check_out.return_code,
                    summary=cfg_summary,
                    output=cfg_check_out.output,
                )
        stages.append(cfg_check_stage)
        _emit_stage_progress(
            stream, stage_idx, total_planned, cfg_check_stage, verbose=args.verbose
        )

        # Stage 6: Working-tree parity verification
        parity_cmd = build_parity_command(
            python_executable=sys.executable,
            repo_root=repo_root,
            parity_work_dir=parity_work_dir,
            parity_json_out=parity_json_out,
            parity_build_type=parity_build_type,
            generator=effective_generator,
            compiler=effective_compiler,
            build_jobs=args.build_jobs,
            allow_changed=args.allow_changed or [],
            base_ref=args.base_ref,
            base_commit=args.base_commit,
            parity_cmake_args=args.parity_cmake_arg or [],
            parity_configs=args.parity_configs,
            parity_problems=args.parity_problems,
            parity_runs=args.parity_runs,
            parity_max_generations=args.parity_max_generations,
            parity_jobs=args.parity_jobs,
            parity_timeout=args.parity_timeout,
            advisory_parity=args.advisory_parity,
            verbose=args.verbose,
        )
        if mode == MODE_QUICK:
            parity_stage = StageResult(
                stage_id=STAGE_PARITY,
                label=STAGE_LABELS[STAGE_PARITY],
                status=STATUS_SKIPPED,
                command=[],
                summary="Skipped (quick mode)",
            )
            parity_summary = ParitySummary(
                verdict=STATUS_SKIPPED,
                counts_summary="quick mode",
            )
            stages.append(parity_stage)
        else:
            stage_idx += 1
            if any_failed and not args.keep_going:
                parity_stage = StageResult(
                    stage_id=STAGE_PARITY,
                    label=STAGE_LABELS[STAGE_PARITY],
                    status=STATUS_SKIPPED,
                    command=parity_cmd,
                    summary="Skipped due to earlier stage failure",
                )
                parity_summary = ParitySummary(
                    verdict=STATUS_SKIPPED,
                    counts_summary="earlier stage failed",
                )
            else:
                if stream is not None:
                    stream.write(
                        f"[{stage_idx}/{total_planned}] {STAGE_LABELS[STAGE_PARITY]} ...\n"
                    )
                    stream.flush()
                parity_env = _python_clean_env(
                    resolved_preset.configure_env if resolved_preset else None
                )
                parity_out = command_runner(parity_cmd, repo_root, parity_env)
                parsed_parity = parse_parity_json(parity_json_out)

                if parity_out.return_code == 0 and parsed_parity is not None and parsed_parity.verdict != STATUS_FAIL:
                    parity_summary = parsed_parity
                    pass_detail = (
                        f"{parsed_parity.verdict} ({parsed_parity.counts_summary})"
                    )
                    if parsed_parity.unrecognized_allow_changed:
                        pass_detail += (
                            "; warning: unrecognized allow-changed: "
                            + ", ".join(parsed_parity.unrecognized_allow_changed)
                        )
                    parity_stage = StageResult(
                        stage_id=STAGE_PARITY,
                        label=STAGE_LABELS[STAGE_PARITY],
                        status=STATUS_PASS,
                        duration_seconds=parity_out.duration_seconds,
                        command=parity_cmd,
                        return_code=0,
                        summary=pass_detail,
                        output=parity_out.output,
                    )
                else:
                    any_failed = True
                    if parsed_parity is not None:
                        parity_summary = ParitySummary(
                            verdict=STATUS_FAIL,
                            base_commit=parsed_parity.base_commit,
                            head_commit=parsed_parity.head_commit,
                            counts_summary=parsed_parity.counts_summary,
                            allow_all=parsed_parity.allow_all,
                            allow_changed=parsed_parity.allow_changed,
                            unrecognized_allow_changed=parsed_parity.unrecognized_allow_changed,
                            unexpected_configs=parsed_parity.unexpected_configs,
                            error_configs=parsed_parity.error_configs,
                            build_error=parsed_parity.build_error,
                        )
                        detail = f"FAIL ({parsed_parity.counts_summary})"
                        if parsed_parity.unexpected_configs:
                            detail += (
                                "; unexpected: "
                                + ", ".join(parsed_parity.unexpected_configs)
                            )
                        if parsed_parity.error_configs:
                            detail += (
                                "; errors: "
                                + ", ".join(parsed_parity.error_configs)
                            )
                        if parsed_parity.unrecognized_allow_changed:
                            detail += (
                                "; warning: unrecognized allow-changed: "
                                + ", ".join(parsed_parity.unrecognized_allow_changed)
                            )
                    elif parity_out.return_code == 0:
                        parity_summary = ParitySummary(
                            verdict=STATUS_FAIL,
                            counts_summary="missing or invalid parity JSON report",
                        )
                        detail = "Parity exited 0 without producing a valid JSON report"
                    else:
                        parity_summary = ParitySummary(
                            verdict=STATUS_FAIL,
                            counts_summary=f"failed before report generation (exit {parity_out.return_code})",
                        )
                        detail = f"Parity verification failed (exit {parity_out.return_code})"

                    parity_stage = StageResult(
                        stage_id=STAGE_PARITY,
                        label=STAGE_LABELS[STAGE_PARITY],
                        status=STATUS_FAIL,
                        duration_seconds=parity_out.duration_seconds,
                        command=parity_cmd,
                        return_code=parity_out.return_code,
                        summary=detail,
                        output=parity_out.output,
                    )
            stages.append(parity_stage)
            _emit_stage_progress(
                stream, stage_idx, total_planned, parity_stage, verbose=args.verbose
            )

        failed_stages = [s.stage_id for s in stages if s.status == STATUS_FAIL]
        passed = len(failed_stages) == 0

        return VerificationReport(
            repo_root=str(repo_root),
            mode=mode,
            preset=args.preset,
            build_type=effective_build_type,
            parity_build_type=parity_build_type,
            generator=effective_generator,
            compiler=effective_compiler,
            compiler_info=compiler_info,
            warnings_as_errors=effective_warnings_as_errors,
            shared_libs=effective_shared_libs,
            allow_changed=list(args.allow_changed or []),
            platform_info=platform_info,
            work_dir=str(work_root),
            stages=stages,
            parity_summary=parity_summary,
            passed=passed,
            failed_stages=failed_stages,
            total_duration_seconds=time.perf_counter() - t_start,
        )
    finally:
        if created_temp and not args.keep_work_dir:
            _rmtree_robust(work_root)


def _overall_verdict_label(report: VerificationReport) -> str:
    if not report.passed:
        return STATUS_FAIL
    if report.parity_summary.verdict == "PASS (advisory)":
        return "PASS (advisory parity)"
    return STATUS_PASS


def _format_parity_verdict_line(summary: ParitySummary) -> str:
    if summary.verdict == STATUS_SKIPPED:
        return f"SKIPPED ({summary.counts_summary})"
    rev_note = ""
    if summary.base_commit and summary.head_commit:
        rev_note = f" [{_short_rev(summary.base_commit)} vs {_short_rev(summary.head_commit)}]"
    extra = ""
    if summary.unexpected_configs:
        extra += f"; unexpected: {', '.join(summary.unexpected_configs)}"
    if summary.error_configs:
        extra += f"; errors: {', '.join(summary.error_configs)}"
    if summary.counts_summary:
        return f"{summary.verdict} ({summary.counts_summary}){rev_note}{extra}"
    return f"{summary.verdict}{rev_note}{extra}"


def _format_effective_allow_changed(report: VerificationReport) -> str:
    if report.parity_summary.allow_all:
        return "all"
    if report.parity_summary.allow_changed:
        return ", ".join(report.parity_summary.allow_changed)
    if report.allow_changed:
        return ", ".join(report.allow_changed)
    return "none"


def render_text_report(report: VerificationReport) -> str:
    """Render a concise plain-text verification summary for terminal display."""
    lines: List[str] = []
    lines.append("=== ADEF Local Verification Summary ===")
    lines.append(f"Mode:        {report.mode}")
    cfg_parts = [f"build_type={report.build_type}"]
    if report.preset:
        cfg_parts.insert(0, f"preset={report.preset}")
    if report.generator:
        cfg_parts.append(f"generator={report.generator}")
    cfg_parts.append(f"compiler={report.compiler_info}")
    if report.warnings_as_errors:
        cfg_parts.append("warnings_as_errors=ON")
    if report.shared_libs:
        cfg_parts.append("shared_libs=ON")
    lines.append(f"Build:       {', '.join(cfg_parts)}")
    if report.mode == MODE_FULL:
        allow_text = _format_effective_allow_changed(report)
        lines.append(
            f"Parity cfg:  build_type={report.parity_build_type}, allow_changed={allow_text}"
        )
    lines.append(f"Platform:    {report.platform_info}")
    if report.parity_summary.unrecognized_allow_changed:
        lines.append(
            "WARNING:     Unrecognized --allow-changed entries ignored: "
            + ", ".join(report.parity_summary.unrecognized_allow_changed)
        )
    lines.append("")

    label_w = max((len(s.label) for s in report.stages), default=10)
    label_w = max(label_w, len("Stage"))
    header = f"{'Stage':<{label_w}}  {'Status':<7}  {'Time':>7}  Details"
    lines.append(header)
    lines.append("-" * len(header))
    for s in report.stages:
        time_str = f"{s.duration_seconds:.2f}s" if s.status != STATUS_SKIPPED else "-"
        lines.append(
            f"{s.label:<{label_w}}  {s.status:<7}  {time_str:>7}  "
            f"{_collapse_single_line(s.summary)}"
        )

    executed = [s for s in report.stages if s.status != STATUS_SKIPPED and s.command]
    if executed:
        lines.append("")
        lines.append("Commands executed:")
        for s in executed:
            lines.append(f"  [{s.stage_id}] {format_command(s.command)}")

    lines.append("")
    lines.append(f"Parity:      {_format_parity_verdict_line(report.parity_summary)}")
    verdict = _overall_verdict_label(report)
    if report.failed_stages:
        lines.append(
            f"Verdict:     {verdict} (failed: {', '.join(report.failed_stages)}) "
            f"in {report.total_duration_seconds:.2f}s"
        )
    else:
        lines.append(f"Verdict:     {verdict} in {report.total_duration_seconds:.2f}s")
    return "\n".join(lines)


def render_markdown_report(report: VerificationReport) -> str:
    """Render a GitHub-Flavored Markdown summary suitable for PR verification notes."""
    lines: List[str] = ["## Local Verification Summary", ""]
    verdict = _overall_verdict_label(report)

    lines.append("| Setting | Value |")
    lines.append("| --- | --- |")
    lines.append(f"| Mode | `{report.mode}` |")
    if report.preset:
        lines.append(f"| Preset | {_md_code_span(report.preset)} |")
    lines.append(
        f"| Platform / Compiler | {_md_code_span(report.platform_info)} / "
        f"{_md_code_span(report.compiler_info)} |"
    )
    gen_display = _md_code_span(report.generator) if report.generator else "_default_"
    lines.append(
        f"| Build configuration | `{report.build_type}` (generator: {gen_display}, "
        f"shared: `{'ON' if report.shared_libs else 'OFF'}`, "
        f"warnings-as-errors: `{'ON' if report.warnings_as_errors else 'OFF'}`) |"
    )
    if report.mode == MODE_FULL:
        if report.parity_summary.allow_all:
            allow_md = "`all`"
        elif report.parity_summary.allow_changed:
            allow_md = ", ".join(
                _md_code_span(item) for item in report.parity_summary.allow_changed
            )
        elif report.allow_changed:
            allow_md = ", ".join(_md_code_span(item) for item in report.allow_changed)
        else:
            allow_md = "_none_"
        lines.append(
            f"| Parity configuration | `{report.parity_build_type}` "
            f"(allow-changed: {allow_md}) |"
        )
    lines.append(
        f"| Parity verdict | {_md_table_cell(_format_parity_verdict_line(report.parity_summary))} |"
    )
    lines.append(f"| Elapsed time | `{report.total_duration_seconds:.2f}s` |")
    if report.failed_stages:
        failed_md = ", ".join(_md_code_span(s) for s in report.failed_stages)
        lines.append(f"| Overall verdict | **{verdict}** (failed: {failed_md}) |")
    else:
        lines.append(f"| Overall verdict | **{verdict}** |")
    lines.append("")

    if report.parity_summary.unrecognized_allow_changed:
        unknown_md = ", ".join(
            _md_code_span(u) for u in report.parity_summary.unrecognized_allow_changed
        )
        lines.append(
            f"> **Warning:** Unrecognized `--allow-changed` entries ignored: {unknown_md}"
        )
        lines.append("")

    lines.append("### Stages")
    lines.append("")
    lines.append("| Stage | Status | Time | Details |")
    lines.append("| --- | --- | --- | --- |")
    for s in report.stages:
        time_str = f"`{s.duration_seconds:.2f}s`" if s.status != STATUS_SKIPPED else "-"
        lines.append(
            f"| {_md_table_cell(s.label)} | `{s.status}` | {time_str} | "
            f"{_md_table_cell(s.summary)} |"
        )
    lines.append("")

    executed = [s for s in report.stages if s.status != STATUS_SKIPPED and s.command]
    if executed:
        lines.append("### Commands Executed")
        lines.append("")
        cmd_lines = [f"# {s.stage_id}\n{format_command(s.command)}" for s in executed]
        lines.extend(_md_fenced_block("\n\n".join(cmd_lines), "sh"))
        lines.append("")

    failed_with_output = [
        s for s in report.stages if s.status == STATUS_FAIL and s.output.strip()
    ]
    if failed_with_output:
        lines.append("<details>")
        lines.append("<summary>Failed stage diagnostics</summary>")
        lines.append("")
        for s in failed_with_output:
            rc_note = f"exit {s.return_code}" if s.return_code is not None else "failed"
            lines.append(f"#### {_md_code_span(s.stage_id)} (`{rc_note}`)")
            lines.append("")
            lines.extend(_md_fenced_block(s.output.strip(), "text"))
            lines.append("")
        lines.append("</details>")
        lines.append("")

    return "\n".join(lines)


def report_to_dict(report: VerificationReport) -> Dict[str, Any]:
    """Serialize a VerificationReport into a JSON-compatible dictionary."""
    return {
        "repo_root": report.repo_root,
        "mode": report.mode,
        "preset": report.preset,
        "build_type": report.build_type,
        "parity_build_type": report.parity_build_type,
        "generator": report.generator,
        "compiler": report.compiler,
        "compiler_info": report.compiler_info,
        "warnings_as_errors": report.warnings_as_errors,
        "shared_libs": report.shared_libs,
        "allow_changed": list(report.allow_changed),
        "platform_info": report.platform_info,
        "work_dir": report.work_dir,
        "passed": report.passed,
        "failed_stages": list(report.failed_stages),
        "total_duration_seconds": round(report.total_duration_seconds, 3),
        "parity_summary": {
            "verdict": report.parity_summary.verdict,
            "base_commit": report.parity_summary.base_commit,
            "head_commit": report.parity_summary.head_commit,
            "counts_summary": report.parity_summary.counts_summary,
            "allow_all": report.parity_summary.allow_all,
            "allow_changed": list(report.parity_summary.allow_changed),
            "unrecognized_allow_changed": list(
                report.parity_summary.unrecognized_allow_changed
            ),
            "unexpected_configs": list(report.parity_summary.unexpected_configs),
            "error_configs": list(report.parity_summary.error_configs),
            "build_error": report.parity_summary.build_error,
        },
        "stages": [
            {
                "stage_id": s.stage_id,
                "label": s.label,
                "status": s.status,
                "duration_seconds": round(s.duration_seconds, 3),
                "command": list(s.command),
                "return_code": s.return_code,
                "summary": s.summary,
            }
            for s in report.stages
        ],
    }


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=(
            "Run ADEF's unified local verification pipeline (out-of-source build, "
            "CTest, Python unit tests, JSON config/registry consistency check, "
            "and working-tree parity verification) in an isolated temporary directory."
        )
    )

    scope_grp = parser.add_argument_group("Execution scope")
    mode_mutex = scope_grp.add_mutually_exclusive_group()
    mode_mutex.add_argument(
        "--mode",
        choices=(MODE_FULL, MODE_QUICK),
        default=None,
        help=(
            "Verification scope: 'full' (default: build + CTest + Python tests + "
            "config check + working-tree parity) or 'quick' (build + CTest + "
            "Python tests + config check)."
        ),
    )
    mode_mutex.add_argument(
        "--quick",
        action="store_true",
        help="Shorthand for --mode quick (skips working-tree parity verification).",
    )
    scope_grp.add_argument(
        "--keep-going",
        action="store_true",
        help=(
            "Continue running independent downstream stages after a CTest or "
            "Python test failure (configure/build failures still skip dependent stages)."
        ),
    )

    build_grp = parser.add_argument_group("Build & CTest options")
    build_grp.add_argument(
        "--repo",
        help="Path to the ADEF repository (default: auto-detected).",
    )
    build_grp.add_argument(
        "--preset",
        help=(
            "Configure preset name from CMakePresets.json / CMakeUserPresets.json "
            "(binaryDir is still redirected to an isolated temporary build directory)."
        ),
    )
    build_grp.add_argument(
        "--build-type",
        default=None,
        help=(
            "CMake build type for configure/build/CTest "
            "(default: preset configuration or Release)."
        ),
    )
    build_grp.add_argument(
        "--generator",
        help='CMake generator (e.g. Ninja, "Unix Makefiles"). Forwarded to parity.',
    )
    build_grp.add_argument(
        "--compiler",
        help="C++ compiler passed via -DCMAKE_CXX_COMPILER=... and forwarded to parity.",
    )
    build_grp.add_argument(
        "--warnings-as-errors",
        action="store_true",
        help="Enable -DADEF_WARNINGS_AS_ERRORS=ON for the local build.",
    )
    build_grp.add_argument(
        "--shared",
        action="store_true",
        help="Enable -DBUILD_SHARED_LIBS=ON for the local build.",
    )
    build_grp.add_argument(
        "--cmake-arg",
        action="append",
        default=[],
        help="Additional CMake configure argument for the local build (repeatable).",
    )
    build_grp.add_argument(
        "--build-jobs",
        type=_positive_int,
        help="Parallel compiler jobs passed to cmake --build and parity builds.",
    )

    parity_grp = parser.add_argument_group("Parity forwarding options (full mode)")
    parity_grp.add_argument(
        "--allow-changed",
        action="append",
        default=[],
        help=(
            "Forward intentional allow-changed overrides to verify_parity.py "
            "(e.g. --allow-changed SaNSDE,SDE or --allow-changed all)."
        ),
    )
    base_mutex = parity_grp.add_mutually_exclusive_group()
    base_mutex.add_argument(
        "--base-ref",
        help="Base git ref forwarded to verify_parity.py --base-ref.",
    )
    base_mutex.add_argument(
        "--base-commit",
        help="Explicit base commit forwarded to verify_parity.py --base-commit.",
    )
    parity_grp.add_argument(
        "--parity-build-type",
        default="Release",
        help="CMake build type for verify_parity.py (default: Release).",
    )
    parity_grp.add_argument(
        "--parity-cmake-arg",
        action="append",
        default=[],
        help="Additional CMake configure argument forwarded to verify_parity.py (repeatable).",
    )
    parity_grp.add_argument(
        "--parity-configs",
        nargs="+",
        help="Subset of algorithm configs forwarded to verify_parity.py --configs.",
    )
    parity_grp.add_argument(
        "--parity-problems",
        nargs="+",
        help="Benchmark problems forwarded to verify_parity.py --problems.",
    )
    parity_grp.add_argument(
        "--parity-runs",
        type=_positive_int,
        help="Number of runs forwarded to verify_parity.py --runs.",
    )
    parity_grp.add_argument(
        "--parity-max-generations",
        type=_positive_int,
        help="Max generations forwarded to verify_parity.py --max-generations.",
    )
    parity_grp.add_argument(
        "--parity-jobs",
        type=_positive_int,
        help="Max concurrent parity executions forwarded to verify_parity.py --jobs.",
    )
    parity_grp.add_argument(
        "--parity-timeout",
        type=_positive_int,
        help="Per-config timeout in seconds forwarded to verify_parity.py --timeout.",
    )
    parity_grp.add_argument(
        "--advisory-parity",
        action="store_true",
        help="Forward --advisory to verify_parity.py.",
    )

    out_grp = parser.add_argument_group("Output & scratch workspace options")
    out_grp.add_argument(
        "--work-dir",
        help="Use a specific scratch directory instead of an auto-cleaned temporary directory.",
    )
    out_grp.add_argument(
        "--keep-work-dir",
        action="store_true",
        help="Keep the auto-created temporary directory on exit for inspection.",
    )
    out_grp.add_argument(
        "--markdown-out",
        help="Write a Markdown verification summary to this file path.",
    )
    out_grp.add_argument(
        "--json-out",
        help="Write a structured JSON verification summary to this file path.",
    )
    out_grp.add_argument(
        "--verbose",
        action="store_true",
        help="Print full subprocess output for passing stages as well as failures.",
    )
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    raw_argv = list(sys.argv[1:]) if argv is None else list(argv)
    args = parser.parse_args(_normalize_argv(raw_argv))

    try:
        report = execute_verification(args)
    except RuntimeError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2

    print("")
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

    return 0 if report.passed else 1


if __name__ == "__main__":
    sys.exit(main())
