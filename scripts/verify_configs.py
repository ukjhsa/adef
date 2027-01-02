#!/usr/bin/env python3
"""Verify JSON configuration and PrototypeManager registry consistency for ADEF.

Validates all built-in JSON configurations (config.json and example/*.json,
including example/fully_exp.json) against src/adef.cpp and internal invariants:
  1. Valid JSON syntax and expected System -> Experiment -> Repository layout.
  2. Every referenced "classname" is actively registered in src/adef.cpp
     (ignoring commented-out code).
  3. Fixed capacity fields align with population_size and learning_period:
     - MultipleControlParameter.number_of_objects == population_size
     - MultipleControlFunction.number_of_functions == population_size
     - storage_size / score_size / object_size under LearningPeriodFunction
       == population_size * learning_period
  4. Cross-file configuration alignment:
     - example/fully_exp.json covers every standalone adaptive DE algorithm
       with an identical problem matrix and zero drift from standalone configs.
     - example/SaDE.json stays aligned with example/SaDE_2005.json (allowing
       omitted default "mode": "fixed_period").
     - config.json Repository stays aligned with example/rand1bin_F0.5CR0.5.json.
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List, Mapping, Optional, Sequence, Set, Tuple


BASELINE_STANDALONE_FILES: frozenset[str] = frozenset({"rand1bin_F0.5CR0.5.json"})
ALIAS_TO_CANONICAL_FILE: Dict[str, str] = {"SaDE.json": "SaDE_2005.json"}
MATRIX_CONFIG_FILENAME: str = "fully_exp.json"
DEFAULT_CONFIG_FILENAME: str = "config.json"
DEFAULT_CONFIG_REFERENCE_EXAMPLE: str = "rand1bin_F0.5CR0.5.json"

CAPACITY_FIELDS_UNDER_LP: Tuple[str, ...] = ("storage_size", "score_size", "object_size")
POPULATION_COUNT_FIELDS: Tuple[str, ...] = ("number_of_objects", "number_of_functions")
VALID_LP_MODES: frozenset[str] = frozenset({"fixed_period", "sliding_window"})
VALID_MEMORY_RETENTIONS: frozenset[str] = frozenset({"reset", "rolling"})

_CPP_COMMENT_OR_LITERAL_RE = re.compile(
    r'R"(?P<rdelim>[^\s()\\]{0,16})\([\s\S]*?\)(?P=rdelim)"'
    r'|"(?:\\.|[^"\\])*"'
    r"|(?:(?:u8|[uUL])|(?<![0-9A-Za-z_]))'(?:\\.|[^'\\\n]){1,4}'"
    r"|//[^\n]*"
    r"|/\*[\s\S]*?\*/"
)
_C_STRING_LITERAL_RE = re.compile(r'(?:u8|[uUL])?"((?:\\.|[^"\\])*)"')
_CPP_STRING_SEQ_RE = re.compile(r'^\s*(?:(?:u8|[uUL])?"(?:\\.|[^"\\])*"\s*)+$')
_REGISTER_TYPE_CALL_RE = re.compile(
    r'(?:\.|->)\s*register_type\s*\(\s*(?P<reg>(?:(?:u8|[uUL])?"(?:\\.|[^"\\])*"\s*)+),',
    re.DOTALL,
)


@dataclass(frozen=True)
class Finding:
    rule: str
    file: str
    json_path: str
    message: str
    remediation: str


@dataclass
class ConfigCheckReport:
    repo_root: str
    files_checked: List[str] = field(default_factory=list)
    registered_types_count: int = 0
    classnames_checked: int = 0
    experiments_checked: int = 0
    capacity_checks: int = 0
    alignment_checks: int = 0
    findings: List[Finding] = field(default_factory=list)

    @property
    def passed(self) -> bool:
        return len(self.findings) == 0


def _is_strict_int(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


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


def detect_repo_root(explicit_repo: Optional[str]) -> Path:
    """Resolve the ADEF repository root containing src/adef.cpp."""
    if explicit_repo:
        candidate = Path(explicit_repo).resolve()
        if (candidate / "src" / "adef.cpp").is_file():
            return candidate
        git_root = _try_git_toplevel(candidate)
        if git_root is not None and (git_root / "src" / "adef.cpp").is_file():
            return git_root
        raise RuntimeError(
            f"'{candidate}' does not look like an ADEF repository (src/adef.cpp not found)."
        )

    script_parent = Path(__file__).resolve().parent.parent
    if (script_parent / "src" / "adef.cpp").is_file():
        return script_parent

    cwd = Path.cwd().resolve()
    if (cwd / "src" / "adef.cpp").is_file():
        return cwd
    git_root = _try_git_toplevel(cwd)
    if git_root is not None and (git_root / "src" / "adef.cpp").is_file():
        return git_root

    raise RuntimeError(
        "Unable to locate the ADEF repository root (src/adef.cpp not found). "
        "Specify --repo <path>."
    )


def strip_cpp_comments(source: str) -> str:
    """Strip C/C++ comments while preserving string and character literals."""
    return _CPP_COMMENT_OR_LITERAL_RE.sub(
        lambda match: " " if match.group(0).startswith(("//", "/*")) else match.group(0),
        source,
    )


def _unescape_cpp_string(raw: str) -> str:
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
    if not _CPP_STRING_SEQ_RE.match(expr):
        return None
    return "".join(
        _unescape_cpp_string(lit.group(1))
        for lit in _C_STRING_LITERAL_RE.finditer(expr)
    )


def extract_registered_types(adef_cpp_path: Path) -> Tuple[Set[str], List[str]]:
    """Return (registered_type_names, duplicate_type_names) from src/adef.cpp."""
    if not adef_cpp_path.is_file():
        raise RuntimeError(f"Missing PrototypeManager registry file: '{adef_cpp_path}'.")

    try:
        source = adef_cpp_path.read_text(encoding="utf-8")
    except (OSError, UnicodeDecodeError) as exc:
        raise RuntimeError(
            f"Failed to read PrototypeManager registry file '{adef_cpp_path}': {exc}"
        ) from exc
    cleaned = strip_cpp_comments(source)

    registered: Set[str] = set()
    duplicates: List[str] = []
    for match in _REGISTER_TYPE_CALL_RE.finditer(cleaned):
        decoded = _decode_cpp_string_literals(match.group("reg"))
        if not decoded:
            continue
        if decoded in registered:
            duplicates.append(decoded)
        registered.add(decoded)

    return registered, sorted(set(duplicates))


def discover_config_files(repo_root: Path) -> Tuple[List[Path], List[Finding]]:
    """Locate config.json and all example/*.json files."""
    files: List[Path] = []
    findings: List[Finding] = []

    default_cfg = repo_root / DEFAULT_CONFIG_FILENAME
    if default_cfg.is_file():
        files.append(default_cfg)
    else:
        findings.append(
            Finding(
                rule="missing-config",
                file=DEFAULT_CONFIG_FILENAME,
                json_path="$",
                message=f"Required default configuration '{DEFAULT_CONFIG_FILENAME}' is missing.",
                remediation=f"Restore '{DEFAULT_CONFIG_FILENAME}' at the repository root.",
            )
        )

    example_dir = repo_root / "example"
    if not example_dir.is_dir():
        findings.append(
            Finding(
                rule="missing-config",
                file="example/",
                json_path="$",
                message="Required 'example/' configuration directory is missing.",
                remediation="Restore the 'example/' directory containing built-in algorithm configs.",
            )
        )
    else:
        example_files = sorted(
            (p for p in example_dir.glob("*.json") if p.is_file()),
            key=lambda p: p.name.lower(),
        )
        if not example_files:
            findings.append(
                Finding(
                    rule="missing-config",
                    file="example/",
                    json_path="$",
                    message="No JSON configuration files found under 'example/'.",
                    remediation="Ensure built-in algorithm configs exist under 'example/*.json'.",
                )
            )
        else:
            for required_example in (
                DEFAULT_CONFIG_REFERENCE_EXAMPLE,
                MATRIX_CONFIG_FILENAME,
            ):
                if not (example_dir / required_example).is_file():
                    findings.append(
                        Finding(
                            rule="missing-config",
                            file=f"example/{required_example}",
                            json_path="$",
                            message=(
                                f"Required built-in example configuration "
                                f"'example/{required_example}' is missing."
                            ),
                            remediation=(
                                f"Restore 'example/{required_example}' under 'example/'."
                            ),
                        )
                    )
        files.extend(example_files)

    return files, findings


def _rel_posix(path: Path, repo_root: Path) -> str:
    try:
        return path.relative_to(repo_root).as_posix()
    except ValueError:
        return path.as_posix()


def _format_value(val: Any) -> str:
    rendered = json.dumps(val, sort_keys=True)
    if len(rendered) > 120:
        return rendered[:117] + "..."
    return rendered


def collect_json_diffs(
    actual: Any,
    expected: Any,
    path: str = "$",
    *,
    max_diffs: int = 20,
) -> List[Tuple[str, Any, Any]]:
    """Collect structural leaf diffs as (json_path, actual_value, expected_value)."""
    diffs: List[Tuple[str, Any, Any]] = []

    def _walk(cur_actual: Any, cur_expected: Any, cur_path: str) -> None:
        if len(diffs) >= max_diffs:
            return
        if type(cur_actual) is not type(cur_expected):
            diffs.append((cur_path, cur_actual, cur_expected))
            return
        if isinstance(cur_actual, dict):
            all_keys = sorted(set(cur_actual.keys()) | set(cur_expected.keys()))
            for key in all_keys:
                if len(diffs) >= max_diffs:
                    return
                child_path = f"{cur_path}.{key}"
                if key not in cur_actual:
                    diffs.append((child_path, "<missing>", cur_expected[key]))
                elif key not in cur_expected:
                    diffs.append((child_path, cur_actual[key], "<missing>"))
                else:
                    _walk(cur_actual[key], cur_expected[key], child_path)
            return
        if isinstance(cur_actual, list):
            if len(cur_actual) != len(cur_expected):
                diffs.append(
                    (
                        f"{cur_path}.length",
                        len(cur_actual),
                        len(cur_expected),
                    )
                )
            for idx in range(min(len(cur_actual), len(cur_expected))):
                if len(diffs) >= max_diffs:
                    return
                _walk(cur_actual[idx], cur_expected[idx], f"{cur_path}[{idx}]")
            return
        if cur_actual != cur_expected:
            diffs.append((cur_path, cur_actual, cur_expected))

    _walk(actual, expected, path)
    return diffs


def _normalize_learning_period_default_mode(node: Any) -> Any:
    """Fill omitted default LearningPeriodFunction mode='fixed_period' for alias comparison."""
    if isinstance(node, dict):
        result = {k: _normalize_learning_period_default_mode(v) for k, v in node.items()}
        cn = result.get("classname")
        if isinstance(cn, str) and cn.endswith("LearningPeriodFunction"):
            result.setdefault("mode", "fixed_period")
        return result
    if isinstance(node, list):
        return [_normalize_learning_period_default_mode(item) for item in node]
    return node


def _check_classnames_recursive(
    node: Any,
    rel_file: str,
    registered_types: Set[str],
    findings: List[Finding],
    path: str = "$",
) -> int:
    """Validate every 'classname' value in a JSON tree; return count checked."""
    checked = 0
    if isinstance(node, dict):
        if "classname" in node:
            checked += 1
            cn = node["classname"]
            cn_path = f"{path}.classname"
            if not isinstance(cn, str) or not cn.strip():
                findings.append(
                    Finding(
                        rule="invalid-classname",
                        file=rel_file,
                        json_path=cn_path,
                        message=f"Expected non-empty string for 'classname', got {_format_value(cn)}.",
                        remediation=(
                            f"Set a registered PrototypeManager class name string at {cn_path} "
                            f"in {rel_file}."
                        ),
                    )
                )
            elif cn not in registered_types:
                findings.append(
                    Finding(
                        rule="unregistered-classname",
                        file=rel_file,
                        json_path=cn_path,
                        message=f"Class '{cn}' is not registered in src/adef.cpp.",
                        remediation=(
                            f"Register '{cn}' via pm.register_type(\"{cn}\", ...) in src/adef.cpp "
                            f"or fix the classname in {rel_file} at {cn_path}."
                        ),
                    )
                )
        for key, value in node.items():
            if key == "classname":
                continue
            checked += _check_classnames_recursive(
                value, rel_file, registered_types, findings, f"{path}.{key}"
            )
    elif isinstance(node, list):
        for idx, item in enumerate(node):
            checked += _check_classnames_recursive(
                item, rel_file, registered_types, findings, f"{path}[{idx}]"
            )
    return checked


def _check_repository_capacities(
    repo_obj: Mapping[str, Any],
    rel_file: str,
    repo_path: str,
    findings: List[Finding],
) -> int:
    """Verify population_size and learning_period capacity invariants inside a Repository."""
    checks = 0
    pop_obj = repo_obj.get("Population")
    pop_size: Optional[int] = None
    if not isinstance(pop_obj, dict) or not _is_strict_int(pop_obj.get("population_size")):
        findings.append(
            Finding(
                rule="invalid-capacity",
                file=rel_file,
                json_path=f"{repo_path}.Population.population_size",
                message="Repository.Population.population_size must be a positive integer.",
                remediation=(
                    f"Define a positive integer 'population_size' under "
                    f"{repo_path}.Population in {rel_file}."
                ),
            )
        )
    else:
        raw_pop = pop_obj["population_size"]
        checks += 1
        if raw_pop <= 0:
            findings.append(
                Finding(
                    rule="invalid-capacity",
                    file=rel_file,
                    json_path=f"{repo_path}.Population.population_size",
                    message=f"population_size must be > 0 (got {raw_pop}).",
                    remediation=(
                        f"Set 'population_size' to a positive integer at "
                        f"{repo_path}.Population in {rel_file}."
                    ),
                )
            )
        else:
            pop_size = raw_pop

    def _walk(
        node: Any,
        cur_path: str,
        active_lp: Optional[int],
        active_lp_mode: Optional[str],
        lp_path: Optional[str],
    ) -> None:
        nonlocal checks
        if isinstance(node, dict):
            cn = node.get("classname")
            next_lp = active_lp
            next_lp_mode = active_lp_mode
            next_lp_path = lp_path

            if isinstance(cn, str) and cn.endswith("LearningPeriodFunction"):
                checks += 1
                if active_lp is not None or lp_path is not None:
                    findings.append(
                        Finding(
                            rule="invalid-learning-period",
                            file=rel_file,
                            json_path=cur_path,
                            message=(
                                f"Nested {cn} inside an enclosing LearningPeriodFunction "
                                f"({lp_path}) is not supported."
                            ),
                            remediation=(
                                f"Remove nested LearningPeriodFunction at {cur_path} in {rel_file}."
                            ),
                        )
                    )

                raw_mode = node.get("mode")
                parsed_mode: Optional[str] = "fixed_period"
                if raw_mode is not None:
                    if isinstance(raw_mode, str) and raw_mode in VALID_LP_MODES:
                        parsed_mode = raw_mode
                    else:
                        parsed_mode = None
                        findings.append(
                            Finding(
                                rule="invalid-learning-period",
                                file=rel_file,
                                json_path=f"{cur_path}.mode",
                                message=(
                                    f"Invalid {cn} 'mode': {_format_value(raw_mode)} "
                                    f"(expected 'fixed_period' or 'sliding_window')."
                                ),
                                remediation=(
                                    f"Set 'mode' to 'fixed_period' or 'sliding_window' "
                                    f"(or omit for default 'fixed_period') at {cur_path} in {rel_file}."
                                ),
                            )
                        )

                raw_lp = node.get("learning_period")
                if not _is_strict_int(raw_lp) or raw_lp <= 0:
                    findings.append(
                        Finding(
                            rule="invalid-capacity",
                            file=rel_file,
                            json_path=f"{cur_path}.learning_period",
                            message=(
                                f"{cn}.learning_period must be a positive integer "
                                f"(got {_format_value(raw_lp)})."
                            ),
                            remediation=(
                                f"Set a positive integer 'learning_period' at "
                                f"{cur_path} in {rel_file}."
                            ),
                        )
                    )
                    next_lp = None
                    next_lp_mode = parsed_mode
                    next_lp_path = f"{cur_path}.learning_period"
                else:
                    next_lp = raw_lp
                    next_lp_mode = parsed_mode
                    next_lp_path = f"{cur_path}.learning_period"

            is_memory_backed_fn = isinstance(cn, str) and (
                cn.endswith("MedianFunction")
                or cn.endswith("RouletteWheelSelectionFunction")
                or cn == "WeightedAverageFunction"
            )
            effective_retention: Optional[str] = None
            if is_memory_backed_fn or "memory_retention" in node:
                raw_retention = node.get("memory_retention")
                if raw_retention is None:
                    effective_retention = "reset"
                elif (
                    isinstance(raw_retention, str)
                    and raw_retention in VALID_MEMORY_RETENTIONS
                ):
                    effective_retention = raw_retention
                else:
                    checks += 1
                    findings.append(
                        Finding(
                            rule="invalid-memory-retention",
                            file=rel_file,
                            json_path=f"{cur_path}.memory_retention",
                            message=(
                                f"Invalid 'memory_retention': {_format_value(raw_retention)} "
                                f"(expected 'reset' or 'rolling')."
                            ),
                            remediation=(
                                f"Set 'memory_retention' to 'reset' or 'rolling' "
                                f"(or omit for default 'reset') at {cur_path} in {rel_file}."
                            ),
                        )
                    )

                if (
                    effective_retention == "rolling"
                    and next_lp_mode == "sliding_window"
                ):
                    checks += 1
                    findings.append(
                        Finding(
                            rule="invalid-memory-retention",
                            file=rel_file,
                            json_path=f"{cur_path}.memory_retention",
                            message=(
                                f"'memory_retention': 'rolling' cannot be combined with "
                                f"enclosing LearningPeriodFunction 'mode': 'sliding_window' "
                                f"({next_lp_path})."
                            ),
                            remediation=(
                                f"Use 'memory_retention': 'reset' under 'sliding_window' "
                                f"or switch the enclosing LearningPeriodFunction to 'fixed_period' "
                                f"in {rel_file}."
                            ),
                        )
                    )

            if isinstance(cn, str):
                required_count_key: Optional[str] = None
                if cn.endswith("MultipleControlParameter"):
                    required_count_key = "number_of_objects"
                elif cn == "MultipleControlFunction":
                    required_count_key = "number_of_functions"
                if required_count_key is not None and required_count_key not in node:
                    checks += 1
                    findings.append(
                        Finding(
                            rule="capacity-mismatch",
                            file=rel_file,
                            json_path=f"{cur_path}.{required_count_key}",
                            message=(
                                f"{cn} is missing required '{required_count_key}' "
                                f"(expected population_size={pop_size})."
                            ),
                            remediation=(
                                f"Add '\"{required_count_key}\": {pop_size}' to {cn} at "
                                f"{cur_path} in {rel_file}."
                            ),
                        )
                    )

                required_cap_key: Optional[str] = None
                if cn.endswith("MedianFunction"):
                    required_cap_key = "storage_size"
                elif cn.endswith("RouletteWheelSelectionFunction"):
                    required_cap_key = "score_size"
                elif cn == "WeightedAverageFunction":
                    required_cap_key = "object_size"
                if required_cap_key is not None and required_cap_key not in node:
                    checks += 1
                    expected_hint = (
                        f"population_size({pop_size}) * learning_period({next_lp}) = "
                        f"{pop_size * next_lp}"
                        if (
                            pop_size is not None
                            and next_lp is not None
                            and effective_retention != "rolling"
                        )
                        else "a positive integer"
                    )
                    findings.append(
                        Finding(
                            rule="capacity-mismatch",
                            file=rel_file,
                            json_path=f"{cur_path}.{required_cap_key}",
                            message=(
                                f"{cn} is missing required '{required_cap_key}' "
                                f"(expected {expected_hint})."
                            ),
                            remediation=(
                                f"Add '{required_cap_key}' ({expected_hint}) to {cn} at "
                                f"{cur_path} in {rel_file}."
                            ),
                        )
                    )

            for count_key in POPULATION_COUNT_FIELDS:
                if count_key not in node:
                    continue
                checks += 1
                raw_val = node[count_key]
                field_path = f"{cur_path}.{count_key}"
                if not _is_strict_int(raw_val) or raw_val <= 0:
                    findings.append(
                        Finding(
                            rule="capacity-mismatch",
                            file=rel_file,
                            json_path=field_path,
                            message=(
                                f"{count_key} must be a positive integer matching "
                                f"population_size (got {_format_value(raw_val)})."
                            ),
                            remediation=(
                                f"Set '{count_key}' to match population_size "
                                f"({pop_size}) at {field_path} in {rel_file}."
                            ),
                        )
                    )
                elif pop_size is not None and raw_val != pop_size:
                    findings.append(
                        Finding(
                            rule="capacity-mismatch",
                            file=rel_file,
                            json_path=field_path,
                            message=(
                                f"{count_key}={raw_val} does not match "
                                f"population_size={pop_size}."
                            ),
                            remediation=(
                                f"Update '{count_key}' to {pop_size} (or align "
                                f"Population.population_size) at {field_path} in {rel_file}."
                            ),
                        )
                    )

            for cap_key in CAPACITY_FIELDS_UNDER_LP:
                if cap_key not in node:
                    continue
                checks += 1
                raw_cap = node[cap_key]
                field_path = f"{cur_path}.{cap_key}"
                if not _is_strict_int(raw_cap) or raw_cap <= 0:
                    findings.append(
                        Finding(
                            rule="capacity-mismatch",
                            file=rel_file,
                            json_path=field_path,
                            message=(
                                f"{cap_key} must be a positive integer "
                                f"(got {_format_value(raw_cap)})."
                            ),
                            remediation=(
                                f"Set '{cap_key}' to a positive integer at "
                                f"{field_path} in {rel_file}."
                            ),
                        )
                    )
                elif (
                    pop_size is not None
                    and next_lp is not None
                    and effective_retention != "rolling"
                ):
                    expected_cap = pop_size * next_lp
                    if raw_cap != expected_cap:
                        findings.append(
                            Finding(
                                rule="capacity-mismatch",
                                file=rel_file,
                                json_path=field_path,
                                message=(
                                    f"{cap_key}={raw_cap} does not match "
                                    f"population_size({pop_size}) * learning_period({next_lp}) "
                                    f"= {expected_cap}."
                                ),
                                remediation=(
                                    f"Update '{cap_key}' to {expected_cap} at {field_path} "
                                    f"(or update population_size / {next_lp_path}) in {rel_file}."
                                ),
                            )
                        )

            is_roulette = isinstance(cn, str) and cn.endswith(
                "RouletteWheelSelectionFunction"
            )
            for key, value in node.items():
                if (
                    key
                    in ("classname", "learning_period", "mode", "memory_retention")
                    + POPULATION_COUNT_FIELDS
                    + CAPACITY_FIELDS_UNDER_LP
                ):
                    continue
                # RouletteWheelSelectionFunction stores candidate objects in valued_objects_,
                # outside BaseFunction::functions_, so an enclosing LP consolidate() chain
                # does not propagate into candidate entries.
                if is_roulette and key == "object":
                    _walk(value, f"{cur_path}.{key}", None, None, None)
                else:
                    _walk(
                        value,
                        f"{cur_path}.{key}",
                        next_lp,
                        next_lp_mode,
                        next_lp_path,
                    )
        elif isinstance(node, list):
            for idx, item in enumerate(node):
                _walk(item, f"{cur_path}[{idx}]", active_lp, active_lp_mode, lp_path)

    _walk(repo_obj, repo_path, None, None, None)
    return checks


def _validate_structure_and_extract_experiments(
    data: Any, rel_file: str, findings: List[Finding]
) -> Optional[List[Tuple[int, Dict[str, Any]]]]:
    """Validate System -> Experiment[] -> Repository structure."""
    if not isinstance(data, dict):
        findings.append(
            Finding(
                rule="invalid-structure",
                file=rel_file,
                json_path="$",
                message="Top-level JSON value must be an object.",
                remediation=f"Wrap configuration in a top-level JSON object with 'System' in {rel_file}.",
            )
        )
        return None

    system = data.get("System")
    if not isinstance(system, dict):
        findings.append(
            Finding(
                rule="invalid-structure",
                file=rel_file,
                json_path="$.System",
                message="Missing or non-object 'System' section.",
                remediation=f"Provide a valid 'System' object at the root of {rel_file}.",
            )
        )
        return None

    experiments = system.get("Experiment")
    if not isinstance(experiments, list) or not experiments:
        findings.append(
            Finding(
                rule="invalid-structure",
                file=rel_file,
                json_path="$.System.Experiment",
                message="'System.Experiment' must be a non-empty array.",
                remediation=f"Provide at least one Experiment object in 'System.Experiment' in {rel_file}.",
            )
        )
        return None

    valid_repos: List[Tuple[int, Dict[str, Any]]] = []
    for idx, exp in enumerate(experiments):
        exp_path = f"$.System.Experiment[{idx}]"
        if not isinstance(exp, dict):
            findings.append(
                Finding(
                    rule="invalid-structure",
                    file=rel_file,
                    json_path=exp_path,
                    message="Experiment entry must be a JSON object.",
                    remediation=f"Replace non-object entry at {exp_path} in {rel_file}.",
                )
            )
            continue
        repo = exp.get("Repository")
        if not isinstance(repo, dict):
            findings.append(
                Finding(
                    rule="invalid-structure",
                    file=rel_file,
                    json_path=f"{exp_path}.Repository",
                    message="Experiment entry is missing a valid 'Repository' object.",
                    remediation=f"Add a valid 'Repository' object at {exp_path} in {rel_file}.",
                )
            )
            continue
        alg_name = repo.get("algorithm_name")
        if not isinstance(alg_name, str) or not alg_name.strip():
            findings.append(
                Finding(
                    rule="invalid-structure",
                    file=rel_file,
                    json_path=f"{exp_path}.Repository.algorithm_name",
                    message="Repository.algorithm_name must be a non-empty string.",
                    remediation=f"Set a non-empty 'algorithm_name' string at {exp_path}.Repository in {rel_file}.",
                )
            )
            continue
        prob = repo.get("Problem")
        if not isinstance(prob, dict):
            findings.append(
                Finding(
                    rule="invalid-structure",
                    file=rel_file,
                    json_path=f"{exp_path}.Repository.Problem",
                    message="Repository is missing a valid 'Problem' object.",
                    remediation=(
                        f"Add a 'Problem' object with a registered 'classname' at "
                        f"{exp_path}.Repository in {rel_file}."
                    ),
                )
            )
            continue
        prob_cn = prob.get("classname")
        if not isinstance(prob_cn, str) or not prob_cn.strip():
            findings.append(
                Finding(
                    rule="invalid-structure",
                    file=rel_file,
                    json_path=f"{exp_path}.Repository.Problem.classname",
                    message="Repository.Problem.classname must be a non-empty string.",
                    remediation=(
                        f"Set a registered Problem 'classname' string at "
                        f"{exp_path}.Repository.Problem in {rel_file}."
                    ),
                )
            )
            continue
        valid_repos.append((idx, repo))

    return valid_repos


def _format_index_range(indices: Sequence[int]) -> str:
    if not indices:
        return "[]"
    sorted_idx = sorted(indices)
    if len(sorted_idx) == 1:
        return f"[{sorted_idx[0]}]"
    if sorted_idx == list(range(sorted_idx[0], sorted_idx[-1] + 1)):
        return f"[{sorted_idx[0]}..{sorted_idx[-1]}] ({len(sorted_idx)} experiments)"
    preview = ", ".join(str(i) for i in sorted_idx[:5])
    if len(sorted_idx) > 5:
        preview += f", ... ({len(sorted_idx)} experiments)"
    return f"[{preview}]"


def _check_cross_file_alignment(
    parsed_repos_by_rel: Mapping[str, List[Tuple[int, Dict[str, Any]]]],
    findings: List[Finding],
) -> int:
    """Validate alignment across config.json, standalone example/*.json, aliases, and fully_exp.json."""
    checks = 0

    standalone_by_filename: Dict[str, Dict[str, Any]] = {}
    standalone_by_alg: Dict[str, Tuple[str, Dict[str, Any]]] = {}

    for rel_file, repos in sorted(parsed_repos_by_rel.items()):
        if not rel_file.startswith("example/"):
            continue
        filename = Path(rel_file).name
        if filename == MATRIX_CONFIG_FILENAME:
            continue
        stem = Path(rel_file).stem
        if len(repos) != 1:
            findings.append(
                Finding(
                    rule="standalone-layout",
                    file=rel_file,
                    json_path="$.System.Experiment",
                    message=(
                        f"Standalone example config must contain exactly 1 Experiment "
                        f"(found {len(repos)})."
                    ),
                    remediation=(
                        f"Keep one representative Experiment in {rel_file} or place "
                        f"multi-experiment suites in example/{MATRIX_CONFIG_FILENAME}."
                    ),
                )
            )
            continue

        _, repo_obj = repos[0]
        alg_name = repo_obj["algorithm_name"]
        checks += 1
        if alg_name != stem:
            findings.append(
                Finding(
                    rule="standalone-naming",
                    file=rel_file,
                    json_path="$.System.Experiment[0].Repository.algorithm_name",
                    message=(
                        f"Standalone algorithm_name '{alg_name}' does not match "
                        f"filename stem '{stem}'."
                    ),
                    remediation=(
                        f"Align 'algorithm_name' in {rel_file} with filename stem '{stem}'."
                    ),
                )
            )
        standalone_by_filename[filename] = repo_obj
        if filename not in BASELINE_STANDALONE_FILES and filename not in ALIAS_TO_CANONICAL_FILE:
            standalone_by_alg[alg_name] = (rel_file, repo_obj)

    # 1. config.json vs example/rand1bin_F0.5CR0.5.json
    if DEFAULT_CONFIG_FILENAME in parsed_repos_by_rel:
        cfg_repos = parsed_repos_by_rel[DEFAULT_CONFIG_FILENAME]
        if len(cfg_repos) != 1:
            checks += 1
            findings.append(
                Finding(
                    rule="default-config-layout",
                    file=DEFAULT_CONFIG_FILENAME,
                    json_path="$.System.Experiment",
                    message=(
                        f"Default config '{DEFAULT_CONFIG_FILENAME}' must contain exactly 1 "
                        f"Experiment (found {len(cfg_repos)})."
                    ),
                    remediation=(
                        f"Keep one default Experiment in {DEFAULT_CONFIG_FILENAME} aligned "
                        f"with example/{DEFAULT_CONFIG_REFERENCE_EXAMPLE}."
                    ),
                )
            )
        elif DEFAULT_CONFIG_REFERENCE_EXAMPLE in standalone_by_filename:
            checks += 1
            cfg_repo = cfg_repos[0][1]
            ref_repo = standalone_by_filename[DEFAULT_CONFIG_REFERENCE_EXAMPLE]
            for diff_path, actual_val, expected_val in collect_json_diffs(
                cfg_repo, ref_repo, "$.System.Experiment[0].Repository"
            ):
                findings.append(
                    Finding(
                        rule="default-config-drift",
                        file=DEFAULT_CONFIG_FILENAME,
                        json_path=diff_path,
                        message=(
                            f"Differs from example/{DEFAULT_CONFIG_REFERENCE_EXAMPLE}: "
                            f"got {_format_value(actual_val)}, expected {_format_value(expected_val)}."
                        ),
                        remediation=(
                            f"Align {DEFAULT_CONFIG_FILENAME} and "
                            f"example/{DEFAULT_CONFIG_REFERENCE_EXAMPLE} at {diff_path}."
                        ),
                    )
                )

    # 2. Backward-compatible aliases (e.g., example/SaDE.json -> example/SaDE_2005.json)
    for alias_name, canonical_name in sorted(ALIAS_TO_CANONICAL_FILE.items()):
        if alias_name not in standalone_by_filename:
            continue
        alias_rel = f"example/{alias_name}"
        if canonical_name not in standalone_by_filename:
            findings.append(
                Finding(
                    rule="alias-drift",
                    file=alias_rel,
                    json_path="$",
                    message=f"Canonical target 'example/{canonical_name}' for alias '{alias_rel}' is missing.",
                    remediation=f"Restore 'example/{canonical_name}' or update alias mapping.",
                )
            )
            continue

        checks += 1
        alias_norm = _normalize_learning_period_default_mode(
            standalone_by_filename[alias_name]
        )
        canonical_norm = _normalize_learning_period_default_mode(
            standalone_by_filename[canonical_name]
        )
        alias_norm.pop("algorithm_name", None)
        canonical_norm.pop("algorithm_name", None)

        for diff_path, actual_val, expected_val in collect_json_diffs(
            alias_norm, canonical_norm, "$.System.Experiment[0].Repository"
        ):
            findings.append(
                Finding(
                    rule="alias-drift",
                    file=alias_rel,
                    json_path=diff_path,
                    message=(
                        f"Alias '{alias_rel}' drifted from 'example/{canonical_name}': "
                        f"got {_format_value(actual_val)}, expected {_format_value(expected_val)}."
                    ),
                    remediation=(
                        f"Synchronize '{alias_rel}' with 'example/{canonical_name}' at {diff_path}."
                    ),
                )
            )

    # 3. example/fully_exp.json vs standalone example/<alg>.json
    matrix_rel = f"example/{MATRIX_CONFIG_FILENAME}"
    if matrix_rel not in parsed_repos_by_rel:
        return checks

    matrix_by_alg: Dict[str, List[Tuple[int, Dict[str, Any]]]] = {}
    for exp_idx, repo_obj in parsed_repos_by_rel[matrix_rel]:
        matrix_by_alg.setdefault(repo_obj["algorithm_name"], []).append((exp_idx, repo_obj))

    # Coverage check: all standalone adaptive DE algorithms must appear in fully_exp.json.
    for alg_name, (standalone_rel, _) in sorted(standalone_by_alg.items()):
        checks += 1
        if alg_name not in matrix_by_alg:
            findings.append(
                Finding(
                    rule="fully-exp-coverage",
                    file=matrix_rel,
                    json_path="$.System.Experiment",
                    message=(
                        f"Standalone algorithm '{alg_name}' ({standalone_rel}) is missing "
                        f"from {matrix_rel}."
                    ),
                    remediation=(
                        f"Add '{alg_name}' experiments to {matrix_rel} matching {standalone_rel}."
                    ),
                )
            )

    for alg_name in sorted(matrix_by_alg.keys()):
        checks += 1
        if alg_name not in standalone_by_alg:
            findings.append(
                Finding(
                    rule="fully-exp-orphan",
                    file=matrix_rel,
                    json_path="$.System.Experiment",
                    message=(
                        f"Algorithm '{alg_name}' in {matrix_rel} has no matching standalone "
                        f"example/{alg_name}.json file."
                    ),
                    remediation=(
                        f"Add standalone example/{alg_name}.json or remove/rename '{alg_name}' "
                        f"in {matrix_rel}."
                    ),
                )
            )

    # Problem matrix uniformity check across algorithms in fully_exp.json.
    problem_sets_by_alg: Dict[str, Set[str]] = {}
    for alg_name, entries in sorted(matrix_by_alg.items()):
        seen_probs: Set[str] = set()
        for exp_idx, repo_obj in entries:
            prob_name = repo_obj["Problem"]["classname"]
            if prob_name in seen_probs:
                findings.append(
                    Finding(
                        rule="fully-exp-problem-matrix",
                        file=matrix_rel,
                        json_path=f"$.System.Experiment[{exp_idx}].Repository.Problem.classname",
                        message=(
                            f"Duplicate problem '{prob_name}' for algorithm '{alg_name}' "
                            f"in {matrix_rel}."
                        ),
                        remediation=(
                            f"Remove duplicate '{prob_name}' entry for '{alg_name}' in {matrix_rel}."
                        ),
                    )
                )
            seen_probs.add(prob_name)
        problem_sets_by_alg[alg_name] = seen_probs

    if problem_sets_by_alg:
        ref_alg = sorted(problem_sets_by_alg.keys())[0]
        ref_set = problem_sets_by_alg[ref_alg]
        for alg_name, cur_set in sorted(problem_sets_by_alg.items()):
            if alg_name == ref_alg:
                continue
            checks += 1
            if cur_set != ref_set:
                missing_probs = sorted(ref_set - cur_set)
                extra_probs = sorted(cur_set - ref_set)
                detail_parts = []
                if missing_probs:
                    detail_parts.append(f"missing={missing_probs}")
                if extra_probs:
                    detail_parts.append(f"extra={extra_probs}")
                findings.append(
                    Finding(
                        rule="fully-exp-problem-matrix",
                        file=matrix_rel,
                        json_path="$.System.Experiment",
                        message=(
                            f"Algorithm '{alg_name}' problem set in {matrix_rel} differs from "
                            f"'{ref_alg}' ({', '.join(detail_parts)})."
                        ),
                        remediation=(
                            f"Ensure every algorithm in {matrix_rel} evaluates the exact same "
                            f"benchmark problem set."
                        ),
                    )
                )

    # Per-experiment Repository alignment (ignoring Problem) against standalone example/<alg>.json.
    for alg_name, entries in sorted(matrix_by_alg.items()):
        if alg_name not in standalone_by_alg:
            continue
        standalone_rel, standalone_repo = standalone_by_alg[alg_name]
        expected_repo = {
            k: v for k, v in standalone_repo.items() if k != "Problem"
        }

        # Group identical leaf diffs across problem copies of the same algorithm.
        grouped_diffs: Dict[Tuple[str, str, str], List[int]] = {}
        for exp_idx, repo_obj in entries:
            checks += 1
            actual_repo = {k: v for k, v in repo_obj.items() if k != "Problem"}
            for diff_path, actual_val, expected_val in collect_json_diffs(
                actual_repo, expected_repo, "Repository"
            ):
                key = (diff_path, _format_value(actual_val), _format_value(expected_val))
                grouped_diffs.setdefault(key, []).append(exp_idx)

        for (diff_path, actual_str, expected_str), exp_indices in sorted(grouped_diffs.items()):
            idx_summary = _format_index_range(exp_indices)
            findings.append(
                Finding(
                    rule="fully-exp-drift",
                    file=matrix_rel,
                    json_path=f"$.System.Experiment{idx_summary}.{diff_path}",
                    message=(
                        f"Algorithm '{alg_name}' in {matrix_rel} drifted from "
                        f"{standalone_rel}: got {actual_str}, expected {expected_str}."
                    ),
                    remediation=(
                        f"Update '{alg_name}' entries {idx_summary} in {matrix_rel} (or update "
                        f"{standalone_rel}) so both match at {diff_path}."
                    ),
                )
            )

    return checks


def run_config_verification(repo_root: Path) -> ConfigCheckReport:
    """Execute all configuration and registry consistency checks against repo_root."""
    report = ConfigCheckReport(repo_root=str(repo_root))

    registered_types, duplicate_types = extract_registered_types(
        repo_root / "src" / "adef.cpp"
    )
    report.registered_types_count = len(registered_types)
    for dup in duplicate_types:
        report.findings.append(
            Finding(
                rule="duplicate-registration",
                file="src/adef.cpp",
                json_path="$",
                message=f"Class '{dup}' is registered multiple times in src/adef.cpp.",
                remediation=f"Remove duplicate pm.register_type(\"{dup}\", ...) call in src/adef.cpp.",
            )
        )

    config_files, discovery_findings = discover_config_files(repo_root)
    report.findings.extend(discovery_findings)

    parsed_repos_by_rel: Dict[str, List[Tuple[int, Dict[str, Any]]]] = {}
    for cfg_path in config_files:
        rel_file = _rel_posix(cfg_path, repo_root)
        report.files_checked.append(rel_file)
        try:
            raw_text = cfg_path.read_text(encoding="utf-8")
            data = json.loads(raw_text)
        except (OSError, UnicodeDecodeError, json.JSONDecodeError) as exc:
            report.findings.append(
                Finding(
                    rule="json-parse",
                    file=rel_file,
                    json_path="$",
                    message=f"Failed to parse JSON file: {exc}",
                    remediation=f"Fix JSON syntax error in {rel_file}.",
                )
            )
            continue

        report.classnames_checked += _check_classnames_recursive(
            data, rel_file, registered_types, report.findings
        )

        valid_repos = _validate_structure_and_extract_experiments(
            data, rel_file, report.findings
        )
        if valid_repos is None:
            continue

        parsed_repos_by_rel[rel_file] = valid_repos
        for exp_idx, repo_obj in valid_repos:
            report.experiments_checked += 1
            report.capacity_checks += _check_repository_capacities(
                repo_obj,
                rel_file,
                f"$.System.Experiment[{exp_idx}].Repository",
                report.findings,
            )

    report.alignment_checks += _check_cross_file_alignment(
        parsed_repos_by_rel, report.findings
    )
    return report


def render_text_report(report: ConfigCheckReport) -> str:
    lines: List[str] = []
    lines.append("=== ADEF Configuration & Registry Consistency Check ===")
    lines.append(
        f"Checked:  {len(report.files_checked)} config files, "
        f"{report.experiments_checked} experiments, "
        f"{report.classnames_checked} classname refs "
        f"({report.registered_types_count} registered types), "
        f"{report.capacity_checks} capacity checks, "
        f"{report.alignment_checks} alignment checks"
    )
    if report.findings:
        lines.append("")
        lines.append(f"Findings ({len(report.findings)}):")
        for idx, item in enumerate(report.findings, start=1):
            lines.append(f"  {idx}. [{item.rule}] {item.file} @ {item.json_path}")
            lines.append(f"     Problem:     {item.message}")
            lines.append(f"     Remediation: {item.remediation}")
    lines.append("")
    if report.passed:
        lines.append("Verdict:  PASS (0 inconsistencies found)")
    else:
        lines.append(f"Verdict:  FAIL ({len(report.findings)} inconsistency finding(s))")
    return "\n".join(lines)


def _md_cell(text: str) -> str:
    return re.sub(r"\s*\r?\n\s*", " ", text).strip().replace("|", "\\|")


def _md_code_span(text: str) -> str:
    single = _md_cell(text)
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


def render_markdown_report(report: ConfigCheckReport) -> str:
    lines: List[str] = ["## Configuration & Registry Consistency Check", ""]
    lines.append("| Metric | Value |")
    lines.append("| --- | --- |")
    lines.append(f"| Config files checked | `{len(report.files_checked)}` |")
    lines.append(f"| Experiments checked | `{report.experiments_checked}` |")
    lines.append(
        f"| `classname` refs / registered types | "
        f"`{report.classnames_checked}` / `{report.registered_types_count}` |"
    )
    lines.append(f"| Capacity checks | `{report.capacity_checks}` |")
    lines.append(f"| Alignment checks | `{report.alignment_checks}` |")
    verdict = "**PASS**" if report.passed else f"**FAIL** (`{len(report.findings)}` findings)"
    lines.append(f"| Verdict | {verdict} |")
    lines.append("")

    if report.findings:
        lines.append("### Findings")
        lines.append("")
        lines.append("| Rule | File | JSON Path | Problem | Remediation |")
        lines.append("| --- | --- | --- | --- | --- |")
        for item in report.findings:
            lines.append(
                f"| {_md_code_span(item.rule)} | {_md_code_span(item.file)} | "
                f"{_md_code_span(item.json_path)} | "
                f"{_md_cell(item.message)} | {_md_cell(item.remediation)} |"
            )
        lines.append("")

    return "\n".join(lines)


def report_to_dict(report: ConfigCheckReport) -> Dict[str, Any]:
    return {
        "repo_root": report.repo_root,
        "passed": report.passed,
        "files_checked": list(report.files_checked),
        "registered_types_count": report.registered_types_count,
        "classnames_checked": report.classnames_checked,
        "experiments_checked": report.experiments_checked,
        "capacity_checks": report.capacity_checks,
        "alignment_checks": report.alignment_checks,
        "findings": [
            {
                "rule": item.rule,
                "file": item.file,
                "json_path": item.json_path,
                "message": item.message,
                "remediation": item.remediation,
            }
            for item in report.findings
        ],
    }


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=(
            "Validate JSON configuration syntax, PrototypeManager registry coverage, "
            "memory capacity alignment, and cross-file configuration consistency."
        )
    )
    parser.add_argument(
        "--repo",
        help="Path to the ADEF repository (default: auto-detected).",
    )
    parser.add_argument(
        "--json-out",
        help="Write a structured JSON verification report to this file path.",
    )
    parser.add_argument(
        "--markdown-out",
        help="Write a Markdown verification summary to this file path.",
    )
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)

    try:
        repo_root = detect_repo_root(args.repo)
        report = run_config_verification(repo_root)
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

    return 0 if report.passed else 1


if __name__ == "__main__":
    sys.exit(main())
