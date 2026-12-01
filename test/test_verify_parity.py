#!/usr/bin/env python3
"""Unit tests for scripts/verify_parity.py (Python stdlib unittest only)."""

from __future__ import annotations

import contextlib
import json
import os
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from typing import Iterator
from unittest import mock

REPO_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))

import verify_parity as vp  # noqa: E402


def _write_python_wrapper(directory: Path, stem: str, script_path: Path) -> Path:
    """Create a cross-platform executable wrapper invoking script_path."""
    if os.name == "nt":
        wrapper = directory / f"{stem}.cmd"
        wrapper.write_text(
            f'@"{sys.executable}" "{script_path}" %*\r\n', encoding="utf-8"
        )
        return wrapper

    wrapper = directory / f"{stem}.sh"
    wrapper.write_text(
        f'#!/bin/sh\nexec "{sys.executable}" "{script_path}" "$@"\n',
        encoding="utf-8",
    )
    wrapper.chmod(wrapper.stat().st_mode | stat.S_IXUSR)
    return wrapper


@contextlib.contextmanager
def _isolated_git_env() -> Iterator[None]:
    """Temporarily isolate git calls from system and global git config files."""
    old_nosys = os.environ.get("GIT_CONFIG_NOSYSTEM")
    old_glob = os.environ.get("GIT_CONFIG_GLOBAL")
    os.environ["GIT_CONFIG_NOSYSTEM"] = "1"
    os.environ["GIT_CONFIG_GLOBAL"] = os.devnull
    try:
        yield
    finally:
        if old_nosys is None:
            os.environ.pop("GIT_CONFIG_NOSYSTEM", None)
        else:
            os.environ["GIT_CONFIG_NOSYSTEM"] = old_nosys
        if old_glob is None:
            os.environ.pop("GIT_CONFIG_GLOBAL", None)
        else:
            os.environ["GIT_CONFIG_GLOBAL"] = old_glob


def _make_minimal_config(
    *,
    algo_name: str = "TestAlgo",
    sys_name: str = "experiments",
    random_cfg: object = None,
    stat_items: object = None,
) -> dict:
    exp: dict = {
        "classname": "Experiment",
        "number_of_runs": 1,
        "ExperimentalStatistics": {"classname": "ExperimentalStatistics"},
        "Repository": {
            "classname": "Repository",
            "algorithm_name": algo_name,
            "Evolution": {"classname": "Evolution", "max_generation": 10},
            "Problem": {"classname": "Sphere"},
            "Statistics": {
                "classname": "Statistics",
                "item": ["parents", "offspring", "f", "cr"]
                if stat_items is None
                else stat_items,
            },
        },
    }
    if random_cfg is not None:
        exp["Random"] = random_cfg
    return {
        "System": {
            "classname": "System",
            "name": sys_name,
            "SystemStatistics": {"classname": "SystemStatistics"},
            "Experiment": [exp],
        }
    }


class TestConfigDiscoveryAndAliases(unittest.TestCase):
    def test_discover_real_repo_configs(self) -> None:
        discovered = vp.discover_configs(REPO_ROOT)
        expected_ids = {
            "config.json",
            "rand1bin_F0.5CR0.5",
            "DEPD",
            "ISADE",
            "jDE",
            "NSDE",
            "SaDE",
            "SaDE_2005",
            "SaDE_2009",
            "SaNSDE",
            "SDE",
        }
        self.assertTrue(expected_ids.issubset(set(discovered.keys())))
        self.assertNotIn("fully_exp", discovered)
        self.assertNotIn("fully_exp.json", discovered)

        ordered = vp.canonical_config_order(discovered.keys())
        self.assertEqual(ordered[0], "config.json")
        self.assertEqual(ordered[1], "rand1bin_F0.5CR0.5")

    def test_discover_missing_paths(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            self.assertEqual(vp.discover_configs(Path(td)), {})

    def test_alias_map_and_allow_changed_resolution(self) -> None:
        specs = {
            "config.json": vp.ConfigSpec("config.json", "config.json"),
            "SaNSDE": vp.ConfigSpec("SaNSDE", "example/SaNSDE.json"),
            "jDE": vp.ConfigSpec("jDE", "example/jDE.json"),
        }
        aliases = vp.build_config_alias_map(specs)

        allow_all, allowed, unknown = vp.resolve_allow_changed(
            ["config", "example/SaNSDE.json", "JDE.json", "none", "UnknownAlgo", "UnknownAlgo"],
            aliases,
        )
        self.assertFalse(allow_all)
        self.assertEqual(allowed, {"config.json", "SaNSDE", "jDE"})
        self.assertEqual(unknown, ["UnknownAlgo"])

        allow_all2, allowed2, unknown2 = vp.resolve_allow_changed(["ALL"], aliases)
        self.assertTrue(allow_all2)
        self.assertEqual(allowed2, set())
        self.assertEqual(unknown2, [])

        allow_all3, _, _ = vp.resolve_allow_changed(["*"], aliases)
        self.assertTrue(allow_all3)

    def test_select_config_ids_resolves_aliases_and_rejects_none_or_empty(self) -> None:
        specs = {
            "config.json": vp.ConfigSpec("config.json", "config.json"),
            "SaNSDE": vp.ConfigSpec("SaNSDE", "example/SaNSDE.json"),
            "jDE": vp.ConfigSpec("jDE", "example/jDE.json"),
        }
        aliases = vp.build_config_alias_map(specs)
        parser = vp.build_arg_parser()

        self.assertEqual(
            vp._select_config_ids(None, specs, aliases),
            ["config.json", "jDE", "SaNSDE"],
        )
        args_valid = parser.parse_args(["--configs", "example/SaNSDE.json,config"])
        self.assertEqual(
            vp._select_config_ids(args_valid.configs, specs, aliases),
            ["config.json", "SaNSDE"],
        )

        args_none = parser.parse_args(["--configs", "none"])
        with self.assertRaisesRegex(RuntimeError, r"Unknown --configs value\(s\): none"):
            vp._select_config_ids(args_none.configs, specs, aliases)

        args_empty = parser.parse_args(["--configs", ","])
        with self.assertRaisesRegex(RuntimeError, r"No valid configs selected via --configs"):
            vp._select_config_ids(args_empty.configs, specs, aliases)


class TestPrBodyParsing(unittest.TestCase):
    def test_various_directive_formats(self) -> None:
        body = "\n".join(
            [
                "## Summary",
                "Fixes SaNSDE and SDE.",
                "",
                "Parity-Allow-Changed: SaNSDE, `SDE`  # expected changes",
                "- **Parity-Allow-Changed**: jDE; example/DEPD.json",
                "<!-- parity-allow-changed: config.json -->",
                "<!--",
                "Parity-Allow-Changed: NSDE",
                "-->",
                "",
                "> Parity-Allow-Changed: SaDE",
                "Inline mention should not trigger: Parity-Allow-Changed: ISADE",
                "",
                "```markdown",
                "Parity-Allow-Changed: SaDE_2005",
                "```",
                "",
                "~~~text",
                "Parity-Allow-Changed: SaDE_2009",
                "~~~",
            ]
        )
        tokens = vp.parse_allow_changed_from_pr_body(body)
        self.assertEqual(
            tokens,
            ["SaNSDE", "SDE", "jDE", "example/DEPD.json", "config.json", "NSDE"],
        )

    def test_empty_and_none_directives(self) -> None:
        self.assertEqual(vp.parse_allow_changed_from_pr_body(""), [])
        self.assertEqual(
            vp.parse_allow_changed_from_pr_body("Parity-Allow-Changed: none"),
            [],
        )

    def test_markdown_bold_colon_backtick_key_and_inline_triple_backticks(self) -> None:
        body = "\n".join(
            [
                "```Parity-Allow-Changed: none``` can be used when nothing changes.",
                "",
                "**Parity-Allow-Changed:** SaNSDE",
                "__Parity-Allow-Changed:__ SDE",
                "`Parity-Allow-Changed`: jDE",
                "`Parity-Allow-Changed:` DEPD",
                "- **Parity-Allow-Changed:** ISADE",
                "`Parity-Allow-Changed: NSDE`",
            ]
        )
        tokens = vp.parse_allow_changed_from_pr_body(body)
        self.assertEqual(tokens, ["SaNSDE", "SDE", "jDE", "DEPD", "ISADE"])

    def test_pr_template_defaults_cleanly_and_supports_allowlist_edit(self) -> None:
        template_path = REPO_ROOT / ".github" / "PULL_REQUEST_TEMPLATE.md"
        self.assertTrue(template_path.is_file(), f"Missing {template_path}")
        template_text = template_path.read_text(encoding="utf-8")

        aliases = vp.build_config_alias_map(vp.discover_configs(REPO_ROOT))

        default_tokens = vp.parse_allow_changed_from_pr_body(template_text)
        self.assertEqual(default_tokens, [])
        allow_all, allowed_ids, unknown = vp.resolve_allow_changed(default_tokens, aliases)
        self.assertFalse(allow_all)
        self.assertEqual(allowed_ids, set())
        self.assertEqual(unknown, [])

        edited_text = template_text.replace(
            "Parity-Allow-Changed: none", "Parity-Allow-Changed: SaNSDE, SDE", 1
        )
        self.assertNotEqual(edited_text, template_text)
        edited_tokens = vp.parse_allow_changed_from_pr_body(edited_text)
        self.assertEqual(edited_tokens, ["SaNSDE", "SDE"])
        allow_all2, allowed_ids2, unknown2 = vp.resolve_allow_changed(edited_tokens, aliases)
        self.assertFalse(allow_all2)
        self.assertEqual(allowed_ids2, {"SaNSDE", "SDE"})
        self.assertEqual(unknown2, [])


class TestPrepareParityConfig(unittest.TestCase):
    def test_preserves_explicit_zero_seed_and_expands_problems(self) -> None:
        raw = _make_minimal_config(
            algo_name="rand1bin_F0.5CR0.5",
            random_cfg={"classname": "Random", "seed": 0},
            stat_items=["f"],  # intentionally incomplete
        )
        prepared, expected, seeds = vp.prepare_parity_config(
            raw_config=raw,
            problems=["Sphere", "Rastrigin"],
            runs=3,
            max_generations=200,
            forced_seed=None,
            default_seed=42,
        )
        self.assertEqual(seeds, [0])
        exps = prepared["System"]["Experiment"]
        self.assertEqual(len(exps), 2)
        self.assertEqual(exps[0]["Random"], {"classname": "Random", "seed": 0})
        self.assertEqual(exps[0]["number_of_runs"], 3)
        self.assertEqual(exps[0]["Repository"]["Evolution"]["max_generation"], 200)
        self.assertEqual(exps[0]["Repository"]["Problem"], {"classname": "Sphere"})
        self.assertEqual(exps[1]["Repository"]["Problem"], {"classname": "Rastrigin"})
        for exp in exps:
            items = exp["Repository"]["Statistics"]["item"]
            for req in vp.REQUIRED_STATISTICS_ITEMS:
                self.assertIn(req, items)

        # 2 problems * (1 summary + 3 runs * 5 files) + 4 system summary files = 36
        self.assertEqual(len(expected), 36)
        self.assertEqual(expected["experiments_success_performance.csv"], vp.SUMMARY_CATEGORY)
        self.assertEqual(expected["rand1bin_F0.5CR0.5_Sphere_run2_cr.csv"], "Sphere")
        self.assertEqual(expected["rand1bin_F0.5CR0.5_Rastrigin.csv"], "Rastrigin")

    def test_replaces_auto_seed_preserving_classname_and_supports_forced_seed(self) -> None:
        raw = _make_minimal_config(
            algo_name="jDE",
            random_cfg={"classname": "Mt19937_64Random", "seed": "auto"},
        )
        prepared, _, seeds = vp.prepare_parity_config(
            raw_config=raw,
            problems=["Sphere"],
            runs=2,
            max_generations=50,
            forced_seed=None,
            default_seed=99,
        )
        self.assertEqual(seeds, [99])
        self.assertEqual(
            prepared["System"]["Experiment"][0]["Random"],
            {"classname": "Mt19937_64Random", "seed": 99},
        )

        raw_fixed = _make_minimal_config(
            algo_name="jDE",
            random_cfg={"classname": "Random", "seed": 0},
        )
        prepared_forced, _, seeds_forced = vp.prepare_parity_config(
            raw_config=raw_fixed,
            problems=["Sphere"],
            runs=2,
            max_generations=50,
            forced_seed=777,
            default_seed=42,
        )
        self.assertEqual(seeds_forced, [777])
        self.assertEqual(
            prepared_forced["System"]["Experiment"][0]["Random"]["seed"], 777
        )

    def test_malformed_configs_raise_value_error(self) -> None:
        with self.assertRaises(ValueError):
            vp.prepare_parity_config({}, ["Sphere"], 1, 10, None, 42)
        with self.assertRaises(ValueError):
            vp.prepare_parity_config(
                {"System": {"name": "s", "Experiment": []}}, ["Sphere"], 1, 10, None, 42
            )

    def test_uses_problem_display_names_for_expected_files_and_classname_for_category(
        self,
    ) -> None:
        raw = _make_minimal_config(algo_name="jDE")
        prepared, expected, _ = vp.prepare_parity_config(
            raw_config=raw,
            problems=["BentCigar", "Schwefel1pt2", "Sphere"],
            runs=1,
            max_generations=20,
            forced_seed=42,
            default_seed=42,
        )
        exps = prepared["System"]["Experiment"]
        self.assertEqual(
            [e["Repository"]["Problem"]["classname"] for e in exps],
            ["BentCigar", "Schwefel1pt2", "Sphere"],
        )

        # Filenames use Problem::name() display strings while categories keep JSON classname.
        self.assertEqual(expected["jDE_Bent Cigar.csv"], "BentCigar")
        self.assertEqual(expected["jDE_Bent Cigar_run1_best_fitness.csv"], "BentCigar")
        self.assertEqual(expected["jDE_Bent Cigar_run1_f.csv"], "BentCigar")
        self.assertNotIn("jDE_BentCigar.csv", expected)
        self.assertEqual(expected["jDE_Schwefel 1.2.csv"], "Schwefel1pt2")
        self.assertEqual(expected["jDE_Sphere.csv"], "Sphere")

        # Explicit problem_display_names overrides built-in fallbacks.
        _, custom_expected, _ = vp.prepare_parity_config(
            raw_config=raw,
            problems=["BentCigar", "CustomProb"],
            runs=1,
            max_generations=10,
            forced_seed=42,
            default_seed=42,
            problem_display_names={
                "BentCigar": "BentCigar",
                "CustomProb": "Custom Problem 1.0",
            },
        )
        self.assertEqual(custom_expected["jDE_BentCigar.csv"], "BentCigar")
        self.assertEqual(custom_expected["jDE_Custom Problem 1.0.csv"], "CustomProb")

    def test_rejects_duplicate_problem_display_prefix_collision(self) -> None:
        raw = _make_minimal_config(algo_name="jDE")
        with self.assertRaises(ValueError):
            vp.prepare_parity_config(
                raw_config=raw,
                problems=["BentCigar", "BentCigarAlias"],
                runs=1,
                max_generations=10,
                forced_seed=42,
                default_seed=42,
                problem_display_names={
                    "BentCigar": "Bent Cigar",
                    "BentCigarAlias": "Bent Cigar",
                },
            )


class TestProblemDisplayNameResolutionAndParsing(unittest.TestCase):
    def test_discover_real_repo_problem_display_names(self) -> None:
        discovered = vp.discover_problem_display_names(REPO_ROOT)
        self.assertEqual(len(discovered), 28)

        # Every differing built-in display name matches the real C++ headers.
        differing = {k: v for k, v in discovered.items() if k != v}
        self.assertEqual(differing, vp.BUILTIN_PROBLEM_DISPLAY_NAMES)
        self.assertEqual(discovered["BentCigar"], "Bent Cigar")
        self.assertEqual(
            discovered["QuarticFunctionWithNoise"], "Quartic Function with Noise"
        )
        self.assertEqual(discovered["SixHumpCamelBack"], "Six-Hump Camel-Back")
        self.assertEqual(discovered["Sphere"], "Sphere")
        self.assertEqual(discovered["Rastrigin"], "Rastrigin")

    def test_discover_and_resolve_synthetic_cpp_sources(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            self.assertEqual(vp.discover_problem_display_names(root), {})
            fallback = vp.resolve_problem_display_names(root)
            self.assertEqual(fallback["BentCigar"], "Bent Cigar")

            hdr_dir = root / "include" / "problem" / "basic"
            src_dir = root / "src" / "problem" / "basic"
            hdr_dir.mkdir(parents=True)
            src_dir.mkdir(parents=True)

            # Inline ctor with comments, digit separator, and a renamed built-in.
            (hdr_dir / "CustomFunc.h").write_text(
                "/** Example:\n"
                ' * FakeDoc() : Problem("Do Not Match")\n'
                " */\n"
                '// CustomFunc() : Problem("Commented Out")\n'
                "class CustomFunc : public Problem {\n"
                "public:\n"
                "    static constexpr int kScale = 1'000'000;\n"
                '    CustomFunc() : Problem("Custom Func 2.0") {}\n'
                "};\n"
                "class BentCigar : public Problem {\n"
                "public:\n"
                '    BentCigar() : Problem("BentCigar") {}\n'
                "};\n",
                encoding="utf-8",
            )
            # Out-of-line ctor in .cpp.
            (src_dir / "OutOfLine.cpp").write_text(
                'OutOfLine::OutOfLine() : Problem("Out Of Line") {}\n'
                'Other::Wrong() : Problem("Mismatch") {}\n',
                encoding="utf-8",
            )
            # Custom register_type alias in src/adef.cpp.
            (root / "src" / "adef.cpp").write_text(
                'pm.register_type("CustomAlias", std::make_shared<CustomFunc>());\n'
                '// pm.register_type("IgnoredAlias", std::make_shared<CustomFunc>());\n',
                encoding="utf-8",
            )

            discovered = vp.discover_problem_display_names(root)
            self.assertEqual(discovered["CustomFunc"], "Custom Func 2.0")
            self.assertEqual(discovered["CustomAlias"], "Custom Func 2.0")
            self.assertEqual(discovered["OutOfLine"], "Out Of Line")
            self.assertEqual(discovered["BentCigar"], "BentCigar")
            self.assertNotIn("FakeDoc", discovered)
            self.assertNotIn("Wrong", discovered)
            self.assertNotIn("IgnoredAlias", discovered)

            # Resolved map overrides built-in fallback with source-tree definition.
            resolved = vp.resolve_problem_display_names(root)
            self.assertEqual(resolved["BentCigar"], "BentCigar")
            self.assertEqual(resolved["CustomFunc"], "Custom Func 2.0")
            self.assertEqual(resolved["Schwefel1pt2"], "Schwefel 1.2")

    def test_discover_cpp17_qualified_brace_noexcept_and_raw_string_cases(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            hdr_dir = root / "include" / "problem" / "basic"
            src_dir = root / "src"
            hdr_dir.mkdir(parents=True)
            src_dir.mkdir(parents=True)

            (hdr_dir / "Advanced.h").write_text(
                'const char* kDoc = R"(example " /* not a comment)";\n'
                "class Helper {\n"
                "    int x_;\n"
                "public:\n"
                "    Helper() : x_(0) {}\n"
                "};\n"
                "class QualBase : public adef::Problem {\n"
                "public:\n"
                '    QualBase() : adef::Problem("Qual Base") {}\n'
                "};\n"
                "class GlobalQual : public ::adef::Problem {\n"
                "public:\n"
                '    GlobalQual() : ::adef::Problem("Global Qual") {}\n'
                "};\n"
                "class BraceInit : public Problem {\n"
                "    int dim_;\n"
                "public:\n"
                "    BraceInit() : dim_{1'000}, Problem(\"Brace Init\") {}\n"
                "};\n"
                "class NestedInit : public Problem {\n"
                "    std::vector<double> data_;\n"
                "public:\n"
                "    NestedInit() : data_(std::vector<double>(3, 0.0)),\n"
                '                   adef::Problem{"Nested " /* c */ "Init"} {}\n'
                "};\n"
                "class NoexceptProb : public Problem {\n"
                "public:\n"
                '    NoexceptProb() noexcept : Problem(u8"Noexcept Prob") {}\n'
                "};\n"
                "class TemplateBase : public Base<int, double>, public Problem {\n"
                "public:\n"
                '    TemplateBase() : Base<int, double>(1, 2), Problem("Template Base") {}\n'
                "};\n"
                "class NonMatching : public MyProblem {\n"
                "public:\n"
                '    NonMatching() : MyProblem("Wrong Base") {\n'
                '        auto ignored = Problem("In Body");\n'
                "    }\n"
                "};\n"
                "class BadDelim : public Problem {\n"
                "public:\n"
                '    BadDelim() : Problem("Bad Delim"} {}\n'
                "};\n",
                encoding="utf-8",
            )
            (src_dir / "adef.cpp").write_text(
                'pm.register_type("Global" "Alias", std::make_shared<::adef::QualBase>());\n'
                'pm.register_type("NestedAlias", std::make_shared<adef::basic::BraceInit>());\n',
                encoding="utf-8",
            )

            discovered = vp.discover_problem_display_names(root)
            self.assertEqual(discovered["QualBase"], "Qual Base")
            self.assertEqual(discovered["GlobalQual"], "Global Qual")
            self.assertEqual(discovered["BraceInit"], "Brace Init")
            self.assertEqual(discovered["NestedInit"], "Nested Init")
            self.assertEqual(discovered["NoexceptProb"], "Noexcept Prob")
            self.assertEqual(discovered["TemplateBase"], "Template Base")
            self.assertEqual(discovered["GlobalAlias"], "Qual Base")
            self.assertEqual(discovered["NestedAlias"], "Brace Init")
            self.assertNotIn("Helper", discovered)
            self.assertNotIn("NonMatching", discovered)
            self.assertNotIn("BadDelim", discovered)

    def test_parse_problems_splits_commas_deduplicates_and_rejects_empty(self) -> None:
        self.assertEqual(
            vp.parse_problems(["Sphere,BentCigar"]), ["Sphere", "BentCigar"]
        )
        self.assertEqual(
            vp.parse_problems(["Sphere, Rastrigin;BentCigar", "Sphere"]),
            ["Sphere", "Rastrigin", "BentCigar"],
        )
        parser = vp.build_arg_parser()
        args = parser.parse_args(["--problems", "BentCigar,Sphere", "Rastrigin"])
        self.assertEqual(
            vp.parse_problems(args.problems), ["BentCigar", "Sphere", "Rastrigin"]
        )

        for empty_input in ([], [""], [","], [" , ; "]):
            with self.assertRaises(RuntimeError):
                vp.parse_problems(empty_input)


class TestOutputComparisonAndRunner(unittest.TestCase):
    def test_compare_output_directories_exact_and_diffs(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            b_dir = root / "base"
            h_dir = root / "head"
            b_dir.mkdir()
            h_dir.mkdir()

            (b_dir / "a_Sphere.csv").write_bytes(b"FEs,Error,best_fitness\n100,0,1e-6\n")
            (h_dir / "a_Sphere.csv").write_bytes(b"FEs,Error,best_fitness\n100,0,1e-6\n")
            (b_dir / "experiments_FEs.csv").write_bytes(b"Problem/Algorithm,a,\nSphere,100,\n")
            (h_dir / "experiments_FEs.csv").write_bytes(b"Problem/Algorithm,a,\nSphere,100,\n")

            expected = {
                "a_Sphere.csv": "Sphere",
                "experiments_FEs.csv": vp.SUMMARY_CATEGORY,
            }
            diffs, counts, total = vp.compare_output_directories(
                b_dir, h_dir, expected, expected
            )
            self.assertEqual(diffs, [])
            self.assertEqual(total, 2)
            self.assertEqual(counts["Sphere"], (1, 1))
            self.assertEqual(counts[vp.SUMMARY_CATEGORY], (1, 1))

            # Introduce numeric difference on line 2 and CRLF vs LF difference
            (h_dir / "a_Sphere.csv").write_bytes(b"FEs,Error,best_fitness\n150,0,1e-6\n")
            (h_dir / "experiments_FEs.csv").write_bytes(b"Problem/Algorithm,a,\r\nSphere,100,\r\n")
            (h_dir / "extra.csv").write_bytes(b"x\n1\n")

            diffs2, counts2, total2 = vp.compare_output_directories(
                b_dir, h_dir, expected, expected
            )
            self.assertEqual(total2, 3)
            self.assertEqual(len(diffs2), 3)
            by_name = {d.filename: d for d in diffs2}
            self.assertEqual(by_name["a_Sphere.csv"].first_diff_line, 2)
            self.assertEqual(by_name["a_Sphere.csv"].base_preview, "100,0,1e-6")
            self.assertEqual(by_name["a_Sphere.csv"].head_preview, "150,0,1e-6")
            self.assertEqual(by_name["experiments_FEs.csv"].first_diff_line, 1)
            self.assertIn("\\r\\n", by_name["experiments_FEs.csv"].head_preview or "")
            self.assertIn("only present in HEAD", by_name["extra.csv"].reason)
            self.assertEqual(counts2["Sphere"], (0, 1))
            self.assertEqual(counts2[vp.OTHER_CATEGORY], (0, 1))

    def test_first_line_diff_focuses_on_late_column_difference(self) -> None:
        prefix = ",".join(f"0.{i:04d}" for i in range(40))
        base_bytes = f"{prefix},0.1111,0.5000\n".encode("utf-8")
        head_bytes = f"{prefix},0.9999,0.5000\n".encode("utf-8")
        line_no, base_prev, head_prev = vp.compute_first_line_diff(
            base_bytes, head_bytes, max_preview=80
        )
        self.assertEqual(line_no, 1)
        self.assertIn("0.1111", base_prev)
        self.assertIn("0.9999", head_prev)
        self.assertNotEqual(base_prev, head_prev)

    def test_run_adef_for_config_handles_missing_empty_truncated_and_errors(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            script = root / "fake_adef.py"
            script.write_text(
                "import json, pathlib, sys\n"
                "cfg = json.loads(pathlib.Path(sys.argv[2]).read_text(encoding='utf-8'))\n"
                "mode = cfg['mode']\n"
                "if mode == 'fail':\n"
                "    print('boom')\n"
                "    sys.exit(3)\n"
                "elif mode == 'ok':\n"
                "    pathlib.Path('out.csv').write_text('h\\n1\\n', encoding='utf-8')\n"
                "elif mode == 'empty':\n"
                "    pathlib.Path('out.csv').write_text('', encoding='utf-8')\n"
                "elif mode == 'header_only':\n"
                "    pathlib.Path('out.csv').write_text('h\\n', encoding='utf-8')\n"
                "elif mode == 'missing':\n"
                "    pass\n",
                encoding="utf-8",
            )
            wrapper = _write_python_wrapper(root, "fake_adef", script)

            expected = {"out.csv": "Sphere"}
            for mode, expect_ok, err_substr in [
                ("ok", True, ""),
                ("fail", False, "exited with code 3"),
                ("missing", False, "missing 1 expected"),
                ("empty", False, "empty 1 expected"),
                ("header_only", False, "header-only/truncated"),
            ]:
                cfg_path = root / f"cfg_{mode}.json"
                cfg_path.write_text(json.dumps({"mode": mode}), encoding="utf-8")
                out_dir = root / f"out_{mode}"
                outcome = vp.run_adef_for_config(
                    wrapper, cfg_path, out_dir, expected, [42], timeout_seconds=30
                )
                self.assertEqual(outcome.success, expect_ok, f"mode={mode}")
                if err_substr:
                    self.assertIn(err_substr, outcome.error_message)

            # Verify 2-line header-only success_performance.csv is rejected as truncated,
            # while a 3-line file (2 header lines + 1 problem row) passes.
            sp_script = root / "fake_sp.py"
            sp_script.write_text(
                "import json, pathlib, sys\n"
                "cfg = json.loads(pathlib.Path(sys.argv[2]).read_text(encoding='utf-8'))\n"
                "content = 'Problem/Algorithm,jDE,,,,\\n,NFE,SRun,SRate,SP\\n'\n"
                "if cfg['with_row']:\n"
                "    content += 'Sphere,30000,3,1,30000,\\n'\n"
                "pathlib.Path('experiments_success_performance.csv').write_text(\n"
                "    content, encoding='utf-8'\n"
                ")\n",
                encoding="utf-8",
            )
            sp_wrapper = _write_python_wrapper(root, "fake_sp", sp_script)

            sp_expected = {"experiments_success_performance.csv": vp.SUMMARY_CATEGORY}
            cfg_no_row = root / "cfg_sp_no_row.json"
            cfg_no_row.write_text(json.dumps({"with_row": False}), encoding="utf-8")
            out_no_row = vp.run_adef_for_config(
                sp_wrapper, cfg_no_row, root / "out_sp_no_row", sp_expected, [42], 30
            )
            self.assertFalse(out_no_row.success)
            self.assertIn("header-only/truncated", out_no_row.error_message)

            cfg_with_row = root / "cfg_sp_with_row.json"
            cfg_with_row.write_text(json.dumps({"with_row": True}), encoding="utf-8")
            out_with_row = vp.run_adef_for_config(
                sp_wrapper, cfg_with_row, root / "out_sp_with_row", sp_expected, [42], 30
            )
            self.assertTrue(out_with_row.success)

    def test_compare_output_directories_detects_nested_files(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            b_dir = root / "base"
            h_dir = root / "head"
            (b_dir / "sub").mkdir(parents=True)
            (h_dir / "sub").mkdir(parents=True)
            (b_dir / "sub" / "nested.csv").write_bytes(b"a\n1\n")
            (h_dir / "sub" / "nested.csv").write_bytes(b"a\n2\n")
            diffs, _, total = vp.compare_output_directories(b_dir, h_dir, {}, {})
            self.assertEqual(total, 1)
            self.assertEqual(len(diffs), 1)
            self.assertEqual(diffs[0].filename, "sub/nested.csv")

    def test_validate_expected_outputs_only_requires_three_lines_for_summary_sp(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            out_dir = Path(td)
            # A 1-run per-problem CSV has 1 header line + 1 data row (2 lines).
            (out_dir / "jDE_custom_success_performance.csv").write_text(
                "FEs,Error,best_fitness\n100,0,0\n", encoding="utf-8"
            )
            _, err = vp._validate_expected_outputs(
                out_dir,
                {"jDE_custom_success_performance.csv": "CustomSuccessPerformance"},
            )
            self.assertIsNone(err)

    def test_prepare_run_tasks_avoids_slug_collisions_and_skips_failed_pairs(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            base_src = root / "base"
            head_src = root / "head"
            work_root = root / "work"
            for side_dir in (base_src, head_src):
                (side_dir / "example").mkdir(parents=True)
                (side_dir / "example" / "my algo.json").write_text(
                    json.dumps(_make_minimal_config(algo_name="AlgoA")),
                    encoding="utf-8",
                )
                (side_dir / "example" / "my_algo.json").write_text(
                    json.dumps(_make_minimal_config(algo_name="AlgoB")),
                    encoding="utf-8",
                )
            # Corrupt only base side of broken_cfg to confirm head side is not scheduled.
            (base_src / "example" / "broken.json").write_text("{bad", encoding="utf-8")
            (head_src / "example" / "broken.json").write_text(
                json.dumps(_make_minimal_config(algo_name="Broken")),
                encoding="utf-8",
            )

            base_cfgs = vp.discover_configs(base_src)
            head_cfgs = vp.discover_configs(head_src)
            args = vp.build_arg_parser().parse_args(["--runs", "1", "--max-generations", "5"])
            tasks, errors = vp._prepare_run_tasks(
                config_ids=["my algo", "my_algo", "broken"],
                base_src=base_src,
                head_src=head_src,
                base_configs=base_cfgs,
                head_configs=head_cfgs,
                work_root=work_root,
                problems=["Sphere"],
                args=args,
            )

            self.assertNotEqual(
                tasks[("base", "my algo")].out_dir, tasks[("base", "my_algo")].out_dir
            )
            self.assertNotEqual(
                tasks[("base", "my algo")].config_path,
                tasks[("base", "my_algo")].config_path,
            )
            self.assertIn(("base", "broken"), errors)
            self.assertNotIn(("base", "broken"), tasks)
            self.assertNotIn(("head", "broken"), tasks)

    def test_renamed_problem_display_name_reports_changed_not_error(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            base_src = root / "base_src"
            head_src = root / "head_src"
            work_root = root / "work"

            for side_dir, display_name in (
                (base_src, "Bent Cigar"),
                (head_src, "BentCigar"),
            ):
                (side_dir / "example").mkdir(parents=True)
                (side_dir / "include" / "problem" / "basic").mkdir(parents=True)
                (side_dir / "example" / "jDE.json").write_text(
                    json.dumps(_make_minimal_config(algo_name="jDE")),
                    encoding="utf-8",
                )
                (side_dir / "include" / "problem" / "basic" / "BentCigar.h").write_text(
                    "class BentCigar : public Problem {\n"
                    f'    BentCigar() : Problem("{display_name}") {{}}\n'
                    "};\n",
                    encoding="utf-8",
                )

            def _make_fake_exe(stem: str, display_name: str) -> Path:
                script = root / f"{stem}.py"
                script.write_text(
                    "import pathlib\n"
                    f"name = {display_name!r}\n"
                    "prefix = f'jDE_{name}'\n"
                    "pathlib.Path(f'{prefix}.csv').write_text('h\\n1\\n', encoding='utf-8')\n"
                    "for s in ('best_fitness', 'parents', 'offspring', 'f', 'cr'):\n"
                    "    pathlib.Path(f'{prefix}_run1_{s}.csv').write_text("
                    "'h\\n1\\n', encoding='utf-8')\n"
                    "for s in ('FEs', 'Error', 'Fitness_so_far'):\n"
                    "    pathlib.Path(f'experiments_{s}.csv').write_text("
                    "f'h\\n{name},1\\n', encoding='utf-8')\n"
                    "pathlib.Path('experiments_success_performance.csv').write_text("
                    "f'h1\\nh2\\n{name},1,1,1,1\\n', encoding='utf-8')\n",
                    encoding="utf-8",
                )
                return _write_python_wrapper(root, stem, script)

            base_exe = _make_fake_exe("fake_base", "Bent Cigar")
            head_exe = _make_fake_exe("fake_head", "BentCigar")

            base_cfgs = vp.discover_configs(base_src)
            head_cfgs = vp.discover_configs(head_src)
            all_specs = {**base_cfgs, **head_cfgs}
            args = vp.build_arg_parser().parse_args(["--runs", "1", "--max-generations", "5"])

            tasks, errors = vp._prepare_run_tasks(
                config_ids=["jDE"],
                base_src=base_src,
                head_src=head_src,
                base_configs=base_cfgs,
                head_configs=head_cfgs,
                work_root=work_root,
                problems=["BentCigar"],
                args=args,
            )
            self.assertEqual(errors, {})
            outcomes = vp._execute_run_tasks(tasks, base_exe, head_exe, jobs=1, timeout_seconds=30)
            results = vp._collate_config_results(
                config_ids=["jDE"],
                all_specs=all_specs,
                base_configs=base_cfgs,
                head_configs=head_cfgs,
                allow_all=False,
                allowed_ids=set(),
                prep_errors=errors,
                run_tasks=tasks,
                outcomes=outcomes,
            )

            self.assertEqual(len(results), 1)
            res = results[0]
            self.assertEqual(res.status, vp.STATUS_CHANGED)
            self.assertEqual(res.category_counts["BentCigar"], (0, 12))
            self.assertEqual(res.category_counts[vp.SUMMARY_CATEGORY], (0, 4))
            diff_names = {d.filename for d in res.diffs}
            self.assertIn("jDE_Bent Cigar.csv", diff_names)
            self.assertIn("jDE_BentCigar.csv", diff_names)

    def test_rmtree_robust_handles_readonly_retries_and_strict_mode(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)

            # Read-only files (and read-only directory on POSIX) are removed cleanly.
            ro_tree = root / "ro_tree"
            ro_sub = ro_tree / "sub"
            ro_sub.mkdir(parents=True)
            ro_file = ro_sub / "data.csv"
            ro_file.write_text("a,b\n1,2\n", encoding="utf-8")
            os.chmod(ro_file, stat.S_IREAD)
            if os.name != "nt":
                os.chmod(ro_sub, stat.S_IRUSR | stat.S_IXUSR)

            vp._rmtree_robust(ro_tree, strict=True)
            self.assertFalse(ro_tree.exists())

            # Transient failure inside _on_exc propagates so the retry loop runs.
            retry_tree = root / "retry_tree"
            retry_tree.mkdir()
            locked_file = retry_tree / "locked.csv"
            locked_file.write_text("x\n1\n", encoding="utf-8")

            real_rmtree = shutil.rmtree
            real_unlink = os.unlink
            attempts = {"rmtree": 0, "unlink": 0}

            def flaky_unlink(*args: object, **kwargs: object) -> None:
                attempts["unlink"] += 1
                if attempts["unlink"] == 1:
                    raise PermissionError("temporarily locked")
                real_unlink(*args, **kwargs)

            def flaky_rmtree(p: object, **kwargs: object) -> None:
                attempts["rmtree"] += 1
                if attempts["rmtree"] == 1:
                    cb = kwargs.get("onexc") or kwargs.get("onerror")
                    assert callable(cb)
                    exc = PermissionError("temporarily locked")
                    exc_arg = exc if "onexc" in kwargs else (PermissionError, exc, None)
                    cb(os.unlink, str(locked_file), exc_arg)
                    return
                real_rmtree(p, **kwargs)

            with mock.patch.object(os, "unlink", side_effect=flaky_unlink), mock.patch.object(
                vp.shutil, "rmtree", side_effect=flaky_rmtree
            ), mock.patch.object(vp.time, "sleep") as sleep_mock:
                vp._rmtree_robust(retry_tree, strict=True)

            self.assertEqual(attempts["rmtree"], 2)
            self.assertEqual(sleep_mock.call_count, 1)
            self.assertFalse(retry_tree.exists())

            # Persistent failure respects strict=False vs strict=True after 3 attempts.
            stuck_tree = root / "stuck_tree"
            stuck_tree.mkdir()
            stuck_file = stuck_tree / "stuck.csv"
            stuck_file.write_text("x\n1\n", encoding="utf-8")

            def always_locked_rmtree(_p: object, **kwargs: object) -> None:
                cb = kwargs.get("onexc") or kwargs.get("onerror")
                assert callable(cb)
                exc = PermissionError("permanently locked")
                exc_arg = exc if "onexc" in kwargs else (PermissionError, exc, None)
                cb(os.unlink, str(stuck_file), exc_arg)

            with mock.patch.object(
                os, "unlink", side_effect=PermissionError("permanently locked")
            ), mock.patch.object(
                vp.shutil, "rmtree", side_effect=always_locked_rmtree
            ) as rmtree_mock, mock.patch.object(vp.time, "sleep") as sleep_mock:
                vp._rmtree_robust(stuck_tree, strict=False)
                self.assertEqual(rmtree_mock.call_count, 3)
                self.assertEqual(sleep_mock.call_count, 2)
                self.assertTrue(stuck_tree.exists())

                rmtree_mock.reset_mock()
                sleep_mock.reset_mock()
                with self.assertRaisesRegex(RuntimeError, "Failed to remove directory"):
                    vp._rmtree_robust(stuck_tree, strict=True)
                self.assertEqual(rmtree_mock.call_count, 3)
                self.assertEqual(sleep_mock.call_count, 2)


class TestVerdictAndReporting(unittest.TestCase):
    def test_evaluate_verdict_strict_and_advisory(self) -> None:
        r_exact = vp.ConfigResult(
            "jDE", "example/jDE.json", vp.STATUS_BIT_EXACT, True, "Pass"
        )
        r_added = vp.ConfigResult(
            "NewAlg", "example/NewAlg.json", vp.STATUS_ADDED, True, "New"
        )
        r_chg_exp = vp.ConfigResult(
            "SaNSDE", "example/SaNSDE.json", vp.STATUS_CHANGED, True, "Expected"
        )
        r_chg_unexp = vp.ConfigResult(
            "SDE", "example/SDE.json", vp.STATUS_CHANGED, False, "Unexpected"
        )
        r_rem_unexp = vp.ConfigResult(
            "DEPD", "example/DEPD.json", vp.STATUS_REMOVED, False, "Unexpected"
        )
        r_err = vp.ConfigResult(
            "ISADE", "example/ISADE.json", vp.STATUS_ERROR, False, "Error"
        )

        self.assertEqual(vp.evaluate_verdict([r_exact, r_added, r_chg_exp], False), (True, 0))
        self.assertEqual(vp.evaluate_verdict([r_exact, r_chg_unexp], False), (False, 1))
        self.assertEqual(vp.evaluate_verdict([r_exact, r_chg_unexp], True), (True, 0))
        self.assertEqual(vp.evaluate_verdict([r_exact, r_rem_unexp], False), (False, 1))
        self.assertEqual(vp.evaluate_verdict([r_exact, r_rem_unexp], True), (True, 0))
        # Errors always fail even in advisory mode
        self.assertEqual(vp.evaluate_verdict([r_exact, r_err], True), (False, 1))
        self.assertEqual(vp.evaluate_verdict([r_chg_unexp, r_err], True), (False, 1))

    def test_advisory_verdict_label_fails_when_error_and_unexpected_change_coexist(
        self,
    ) -> None:
        r_exact = vp.ConfigResult(
            "jDE", "example/jDE.json", vp.STATUS_BIT_EXACT, True, "Pass"
        )
        r_chg_unexp = vp.ConfigResult(
            "SaNSDE", "example/SaNSDE.json", vp.STATUS_CHANGED, False, "Unexpected drift"
        )
        r_err = vp.ConfigResult(
            "ISADE", "example/ISADE.json", vp.STATUS_ERROR, False, "Execution error"
        )

        def _make_report(results: list[vp.ConfigResult]) -> vp.ParityReport:
            passed, _ = vp.evaluate_verdict(results, advisory=True)
            return vp.ParityReport(
                base_commit="1111111111111111111111111111111111111111",
                head_commit="2222222222222222222222222222222222222222",
                base_description="develop",
                head_description="HEAD",
                platform_info="Linux x86_64",
                compiler_info="GNU 13.3.0",
                build_type="Release",
                problems=["Sphere"],
                runs=1,
                max_generations=10,
                forced_seed=None,
                default_seed=42,
                allow_all=False,
                allow_changed=[],
                unrecognized_allow_changed=[],
                advisory=True,
                results=results,
                passed=passed,
                total_duration_seconds=1.0,
            )

        err_report = _make_report([r_chg_unexp, r_err])
        self.assertFalse(err_report.passed)
        self.assertEqual(vp._verdict_label(err_report), "FAIL")
        err_md = vp.render_markdown_report(err_report)
        self.assertIn("**FAIL**", err_md)
        self.assertNotIn("PASS (advisory)", err_md)
        err_txt = vp.render_text_report(err_report)
        self.assertIn("Verdict: FAIL", err_txt)
        self.assertNotIn("PASS (advisory)", err_txt)

        adv_report = _make_report([r_exact, r_chg_unexp])
        self.assertTrue(adv_report.passed)
        self.assertEqual(vp._verdict_label(adv_report), "PASS (advisory)")
        self.assertIn("**PASS (advisory)**", vp.render_markdown_report(adv_report))
        self.assertIn("Verdict: PASS (advisory)", vp.render_text_report(adv_report))

    def test_markdown_text_and_json_report_rendering(self) -> None:
        r_exact = vp.ConfigResult(
            config_id="jDE",
            rel_path="example/jDE.json",
            status=vp.STATUS_BIT_EXACT,
            allowed=True,
            assessment="Pass",
            total_files_compared=36,
            differing_files=0,
            category_counts={"Sphere": (16, 16), "Rastrigin": (16, 16), "summary": (4, 4)},
            seeds_used=[42],
            details="All 36 files identical (seed=42)",
        )
        r_chg = vp.ConfigResult(
            config_id="SaNSDE",
            rel_path="example/SaNSDE.json",
            status=vp.STATUS_CHANGED,
            allowed=False,
            assessment="Unexpected drift",
            total_files_compared=36,
            differing_files=1,
            category_counts={"Sphere": (15, 16), "Rastrigin": (16, 16), "summary": (4, 4)},
            diffs=[
                vp.FileDiff(
                    filename="SaNSDE_Sphere.csv",
                    category="Sphere",
                    reason="byte mismatch (sha256 aaa vs bbb)",
                    first_diff_line=2,
                    base_preview="30000,0,1e-6",
                    head_preview="30500,0,2e-6",
                )
            ],
            seeds_used=[42],
            details="1/36 files differ; first diff: SaNSDE_Sphere.csv:L2",
        )
        report = vp.ParityReport(
            base_commit="1111111111111111111111111111111111111111",
            head_commit="2222222222222222222222222222222222222222",
            base_description="merge-base of develop and HEAD",
            head_description="HEAD",
            platform_info="Linux x86_64",
            compiler_info="GNU 13.3.0",
            build_type="Release",
            problems=["Sphere", "Rastrigin"],
            runs=3,
            max_generations=1000,
            forced_seed=None,
            default_seed=42,
            allow_all=False,
            allow_changed=[],
            unrecognized_allow_changed=["TypoAlgo"],
            advisory=False,
            results=[r_exact, r_chg],
            passed=False,
            total_duration_seconds=12.34,
        )

        md = vp.render_markdown_report(report)
        self.assertIn("`BIT-EXACT`", md)
        self.assertIn("`CHANGED`", md)
        self.assertIn("Parity-Allow-Changed: SaNSDE", md)
        self.assertIn("TypoAlgo", md)
        self.assertIn("SaNSDE_Sphere.csv", md)

        txt = vp.render_text_report(report)
        self.assertIn("BIT-EXACT", txt)
        self.assertIn("CHANGED", txt)
        self.assertIn("Verdict: FAIL", txt)

        serialized = json.dumps(vp.report_to_dict(report))
        loaded = json.loads(serialized)
        self.assertFalse(loaded["passed"])
        self.assertEqual(len(loaded["results"]), 2)

    def test_markdown_and_text_reports_preserve_worktree_label_and_escape_multiline_details(
        self,
    ) -> None:
        r_err = vp.ConfigResult(
            config_id="jDE",
            rel_path="example/jDE.json",
            status=vp.STATUS_ERROR,
            allowed=False,
            assessment="Execution error",
            details="HEAD failed: exit 1:\nterminate called\n  what(): bad | ```fence```",
        )
        report = vp.ParityReport(
            base_commit="1111111111111111111111111111111111111111",
            head_commit="222222222222-worktree",
            base_description="merge-base of develop and HEAD",
            head_description="working tree based on 222222222222",
            platform_info="Linux x86_64",
            compiler_info="GNU 13.3.0",
            build_type="Release",
            problems=["Sphere"],
            runs=1,
            max_generations=10,
            forced_seed=None,
            default_seed=42,
            allow_all=False,
            allow_changed=[],
            unrecognized_allow_changed=["bad`token"],
            advisory=False,
            results=[r_err],
            passed=False,
            total_duration_seconds=1.5,
        )
        md = vp.render_markdown_report(report)
        self.assertIn("`222222222222-worktree`", md)
        self.assertIn("``bad`token``", md)
        table_rows = [ln for ln in md.splitlines() if ln.startswith("| `jDE` |")]
        self.assertEqual(len(table_rows), 1)
        self.assertTrue(table_rows[0].endswith(" |"))
        self.assertIn("terminate called what(): bad \\| ```fence```", table_rows[0])
        self.assertIn("````text", md)

        txt = vp.render_text_report(report)
        self.assertIn("222222222222-worktree", txt)
        txt_rows = [ln for ln in txt.splitlines() if ln.startswith("jDE ")]
        self.assertEqual(len(txt_rows), 1)
        self.assertIn("terminate called what(): bad", txt_rows[0])

    def test_normalize_argv_allows_dash_prefixed_cmake_args(self) -> None:
        parser = vp.build_arg_parser()
        args = parser.parse_args(
            vp._normalize_argv(
                [
                    "--cmake-arg",
                    "-DBUILD_SHARED_LIBS=ON",
                    "--cmake-arg=-DCMAKE_CXX_FLAGS=-O2",
                ]
            )
        )
        self.assertEqual(
            args.cmake_arg,
            ["-DBUILD_SHARED_LIBS=ON", "-DCMAKE_CXX_FLAGS=-O2"],
        )


class TestGitHelpers(unittest.TestCase):
    def _git(self, repo: Path, *args: str) -> str:
        env = os.environ.copy()
        env["GIT_CONFIG_NOSYSTEM"] = "1"
        env["GIT_CONFIG_GLOBAL"] = os.devnull
        proc = subprocess.run(
            ["git", "-C", str(repo), *args],
            check=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            env=env,
        )
        return proc.stdout.strip()

    def test_merge_base_resolution_and_extract_does_not_touch_working_tree(self) -> None:
        root = Path(tempfile.mkdtemp(prefix="adef-parity-test-"))
        try:
            repo = root / "repo"
            repo.mkdir()

            self._git(repo, "init", "-b", "develop")
            self._git(repo, "config", "user.email", "test@example.com")
            self._git(repo, "config", "user.name", "Test User")

            (repo / "file.txt").write_text("base-v1\n", encoding="utf-8")
            self._git(repo, "add", "file.txt")
            self._git(repo, "commit", "-m", "Initial base commit")
            mb_sha = self._git(repo, "rev-parse", "HEAD")

            # Create feature branch at mb_sha
            self._git(repo, "checkout", "-b", "feat/test")
            (repo / "file.txt").write_text("feature-v2\n", encoding="utf-8")
            self._git(repo, "add", "file.txt")
            self._git(repo, "commit", "-m", "Feature commit")
            feat_sha = self._git(repo, "rev-parse", "HEAD")

            # Advance develop independently to verify true merge-base lookup
            self._git(repo, "checkout", "develop")
            (repo / "other.txt").write_text("develop-advance\n", encoding="utf-8")
            self._git(repo, "add", "other.txt")
            self._git(repo, "commit", "-m", "Advance develop")

            # Return to feature branch and add an untracked file
            self._git(repo, "checkout", "feat/test")
            (repo / "untracked.tmp").write_text("keep-me\n", encoding="utf-8")

            status_before = self._git(repo, "status", "--porcelain")
            branch_before = self._git(repo, "rev-parse", "--abbrev-ref", "HEAD")

            with _isolated_git_env():
                base_sha, head_sha, _, _ = vp.resolve_base_and_head(
                    repo=repo,
                    base_ref=None,
                    base_commit=None,
                    head_ref="HEAD",
                    working_tree=False,
                )
                self.assertEqual(base_sha, mb_sha)
                self.assertEqual(head_sha, feat_sha)

                b_extract = root / "b_src"
                h_extract = root / "h_src"
                vp.extract_git_tree(repo, base_sha, b_extract)
                vp.extract_git_tree(repo, head_sha, h_extract)
                self.assertEqual(
                    (b_extract / "file.txt").read_text(encoding="utf-8"), "base-v1\n"
                )
                self.assertEqual(
                    (h_extract / "file.txt").read_text(encoding="utf-8"), "feature-v2\n"
                )
                self.assertFalse((h_extract / "untracked.tmp").exists())

            self.assertEqual(self._git(repo, "status", "--porcelain"), status_before)
            self.assertEqual(
                self._git(repo, "rev-parse", "--abbrev-ref", "HEAD"), branch_before
            )
        finally:
            vp._rmtree_robust(root)

    def test_working_tree_and_head_ref_cannot_be_combined(self) -> None:
        parser = vp.build_arg_parser()
        args = parser.parse_args(["--working-tree", "--head-ref", "HEAD"])
        with self.assertRaises(RuntimeError):
            vp.execute_parity_check(args)

    def test_empty_problems_is_rejected_by_execute_parity_check(self) -> None:
        parser = vp.build_arg_parser()
        args = parser.parse_args(["--problems", ","])
        with self.assertRaises(RuntimeError):
            vp.execute_parity_check(args)

    def test_detect_default_base_ref_prefers_develop_over_main_without_origin_develop(
        self,
    ) -> None:
        root = Path(tempfile.mkdtemp(prefix="adef-parity-baseref-"))
        try:
            repo = root / "repo"
            repo.mkdir()
            self._git(repo, "init", "-b", "develop")
            self._git(repo, "config", "user.email", "test@example.com")
            self._git(repo, "config", "user.name", "Test User")
            (repo / "a.txt").write_text("v1\n", encoding="utf-8")
            self._git(repo, "add", "a.txt")
            self._git(repo, "commit", "-m", "develop base")
            dev_sha = self._git(repo, "rev-parse", "HEAD")

            self._git(repo, "checkout", "-b", "feat/x")
            (repo / "a.txt").write_text("v2\n", encoding="utf-8")
            self._git(repo, "add", "a.txt")
            self._git(repo, "commit", "-m", "intermediate")
            mid_sha = self._git(repo, "rev-parse", "HEAD")
            self._git(repo, "branch", "main", mid_sha)

            (repo / "a.txt").write_text("v3\n", encoding="utf-8")
            self._git(repo, "add", "a.txt")
            self._git(repo, "commit", "-m", "feature tip")
            head_sha = self._git(repo, "rev-parse", "HEAD")

            with _isolated_git_env():
                ref, mb = vp._detect_default_base_ref(repo, head_sha)

            self.assertEqual(ref, "develop")
            self.assertEqual(mb, dev_sha)
        finally:
            vp._rmtree_robust(root)

    def test_dash_prefixed_or_empty_git_refs_are_rejected(self) -> None:
        with _isolated_git_env():
            for bad_ref in ("--independent", "--all", "-a", ""):
                with self.assertRaises(RuntimeError):
                    vp.resolve_base_and_head(
                        repo=REPO_ROOT,
                        base_ref=bad_ref,
                        base_commit=None,
                        head_ref="HEAD",
                        working_tree=False,
                    )
                with self.assertRaises(RuntimeError):
                    vp.resolve_base_and_head(
                        repo=REPO_ROOT,
                        base_ref=None,
                        base_commit=bad_ref,
                        head_ref="HEAD",
                        working_tree=False,
                    )
                with self.assertRaises(RuntimeError):
                    vp.resolve_base_and_head(
                        repo=REPO_ROOT,
                        base_ref=None,
                        base_commit=None,
                        head_ref=bad_ref,
                        working_tree=False,
                    )


if __name__ == "__main__":
    unittest.main()
