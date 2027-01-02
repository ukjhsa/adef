#!/usr/bin/env python3
"""Unit tests for CMakePresets.json and scripts/verify_local.py (stdlib unittest)."""

from __future__ import annotations

import contextlib
import io
import json
import os
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from typing import Dict, List, Mapping, Optional, Sequence, Tuple

REPO_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))

import verify_local as vl  # noqa: E402


EXPECTED_PRESETS: Tuple[str, ...] = (
    "release",
    "debug",
    "debug-asan-ubsan",
    "ninja-release",
    "ninja-debug",
    "ninja-debug-asan-ubsan",
)


def _write_executable_wrapper(directory: Path, stem: str, script_path: Path) -> Path:
    """Create a cross-platform executable wrapper invoking script_path via Python."""
    if os.name == "nt":
        wrapper = directory / f"{stem}.cmd"
        wrapper.write_text(
            f'@"{sys.executable}" -B "{script_path}" %*\r\n', encoding="utf-8"
        )
        return wrapper

    wrapper = directory / stem
    wrapper.write_text(
        f'#!/bin/sh\nexec "{sys.executable}" -B "{script_path}" "$@"\n',
        encoding="utf-8",
    )
    wrapper.chmod(wrapper.stat().st_mode | stat.S_IXUSR)
    return wrapper


def _parse_cmake_version(cmake_bin: str) -> Optional[Tuple[int, int, int]]:
    try:
        proc = subprocess.run(
            [cmake_bin, "--version"],
            check=False,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
    except OSError:
        return None
    if proc.returncode != 0:
        return None
    match = re.search(r"cmake version\s+(\d+)\.(\d+)\.(\d+)", proc.stdout)
    if not match:
        return None
    return int(match.group(1)), int(match.group(2)), int(match.group(3))


class TestCMakePresetsValidation(unittest.TestCase):
    def test_repo_cmake_presets_structure_and_resolution(self) -> None:
        presets_path = REPO_ROOT / "CMakePresets.json"
        self.assertTrue(presets_path.is_file(), f"Missing {presets_path}")
        doc = json.loads(presets_path.read_text(encoding="utf-8"))

        self.assertEqual(doc["version"], 12)
        self.assertEqual(
            doc["cmakeMinimumRequired"], {"major": 4, "minor": 4, "patch": 0}
        )
        self.assertIn("$schema", doc)
        self.assertTrue(str(doc["$schema"]).startswith("https://"))

        cfg_by_name = {p["name"]: p for p in doc["configurePresets"]}
        bld_by_name = {p["name"]: p for p in doc["buildPresets"]}
        tst_by_name = {p["name"]: p for p in doc["testPresets"]}
        wf_by_name = {p["name"]: p for p in doc["workflowPresets"]}

        self.assertTrue(cfg_by_name["base"]["hidden"])
        self.assertEqual(
            cfg_by_name["base"]["binaryDir"], "${sourceDir}/build/${presetName}"
        )
        self.assertTrue(cfg_by_name["base"]["warnings"]["unusedCli"])
        self.assertEqual(cfg_by_name["base"]["cacheVariables"]["BUILD_TESTING"], "ON")
        self.assertEqual(
            cfg_by_name["base"]["cacheVariables"]["GENERATE_EXECUTABLE"], "ON"
        )

        self.assertTrue(tst_by_name["test-base"]["hidden"])
        self.assertTrue(tst_by_name["test-base"]["output"]["outputOnFailure"])
        self.assertEqual(
            tst_by_name["test-base"]["output"]["testOutputTruncation"], "middle"
        )
        self.assertEqual(
            tst_by_name["test-base"]["execution"]["noTestsAction"], "error"
        )

        for name in EXPECTED_PRESETS:
            self.assertIn(name, cfg_by_name)
            self.assertFalse(cfg_by_name[name].get("hidden", False))
            self.assertIn(name, bld_by_name)
            self.assertEqual(bld_by_name[name]["configurePreset"], name)
            self.assertIn(name, tst_by_name)
            self.assertEqual(tst_by_name[name]["configurePreset"], name)
            self.assertIn(name, wf_by_name)
            self.assertEqual(
                wf_by_name[name]["steps"],
                [
                    {"type": "configure", "name": name},
                    {"type": "build", "name": name},
                    {"type": "test", "name": name},
                ],
            )

        rel = vl.resolve_configure_preset(REPO_ROOT, "release")
        self.assertIsNone(rel.generator)
        self.assertEqual(rel.build_type, "Release")
        self.assertEqual(rel.cache_variables["CMAKE_BUILD_TYPE"], "Release")

        dbg = vl.resolve_configure_preset(REPO_ROOT, "debug")
        self.assertIsNone(dbg.generator)
        self.assertEqual(dbg.build_type, "Debug")

        san = vl.resolve_configure_preset(REPO_ROOT, "debug-asan-ubsan")
        self.assertIsNone(san.generator)
        self.assertEqual(san.build_type, "Debug")
        self.assertEqual(san.cache_variables["BUILD_SHARED_LIBS"], "OFF")
        self.assertEqual(san.cache_variables["ADEF_ENABLE_ASAN"], "ON")
        self.assertEqual(san.cache_variables["ADEF_ENABLE_UBSAN"], "ON")
        self.assertEqual(san.test_env["ASAN_OPTIONS"], "halt_on_error=1")
        self.assertEqual(
            san.test_env["UBSAN_OPTIONS"], "print_stacktrace=1:halt_on_error=1"
        )

        nrel = vl.resolve_configure_preset(REPO_ROOT, "ninja-release")
        self.assertEqual(nrel.generator, "Ninja")
        self.assertEqual(nrel.build_type, "Release")

        nsan = vl.resolve_configure_preset(REPO_ROOT, "ninja-debug-asan-ubsan")
        self.assertEqual(nsan.generator, "Ninja")
        self.assertEqual(nsan.build_type, "Debug")
        self.assertEqual(nsan.cache_variables["ADEF_ENABLE_ASAN"], "ON")
        self.assertEqual(nsan.cache_variables["ADEF_ENABLE_UBSAN"], "ON")
        self.assertEqual(nsan.test_env["ASAN_OPTIONS"], "halt_on_error=1")

    def test_cmake_lists_all_presets_when_cmake_4_4_available(self) -> None:
        cmake_bin = shutil.which("cmake")
        if not cmake_bin:
            self.skipTest("cmake not available on PATH")
        version = _parse_cmake_version(cmake_bin)
        if version is None or version < (4, 4, 0):
            self.skipTest(f"cmake >= 4.4 required for v12 presets (found {version})")

        proc = subprocess.run(
            [cmake_bin, "--list-presets=all"],
            cwd=str(REPO_ROOT),
            check=False,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        self.assertEqual(proc.returncode, 0, proc.stdout)
        for header in (
            "Available configure presets:",
            "Available build presets:",
            "Available test presets:",
            "Available workflow presets:",
        ):
            self.assertIn(header, proc.stdout)
        for name in EXPECTED_PRESETS:
            self.assertGreaterEqual(proc.stdout.count(f'"{name}"'), 4, name)


class TestPresetResolutionEdgeCases(unittest.TestCase):
    def test_includes_user_presets_inheritance_and_env_handling(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "base-presets.json").write_text(
                json.dumps(
                    {
                        "version": 12,
                        "configurePresets": [
                            {
                                "name": "parent-a",
                                "hidden": True,
                                "generator": "Ninja",
                                "cacheVariables": {
                                    "CMAKE_BUILD_TYPE": {"type": "STRING", "value": "RelWithDebInfo"},
                                    "SHARED_OPT": True,
                                    "SHARED_KEY": "from-a",
                                },
                                "environment": {
                                    "CFG_VAR": "from-cfg",
                                    "DROP_ME": "initial",
                                    "EXPANDED": "$penv{MY_TEST_ENV}/sub",
                                },
                            },
                            {
                                "name": "parent-b",
                                "hidden": True,
                                "generator": "Unix Makefiles",
                                "cacheVariables": {
                                    "SHARED_KEY": "from-b",
                                    "ONLY_B": "yes",
                                },
                            },
                        ],
                    }
                ),
                encoding="utf-8",
            )
            (root / "CMakePresets.json").write_text(
                json.dumps(
                    {
                        "version": 12,
                        "include": ["base-presets.json"],
                        "configurePresets": [
                            {
                                "name": "combined",
                                "inherits": ["parent-a", "parent-b"],
                                "cacheVariables": {"CHILD_OPT": "1"},
                            }
                        ],
                        "testPresets": [
                            {
                                "name": "combined",
                                "configurePreset": "combined",
                                "environment": {
                                    "DROP_ME": None,
                                    "TEST_ONLY": "ok",
                                },
                            }
                        ],
                    }
                ),
                encoding="utf-8",
            )
            (root / "CMakeUserPresets.json").write_text(
                json.dumps(
                    {
                        "version": 12,
                        "configurePresets": [
                            {
                                "name": "user-custom",
                                "inherits": "combined",
                                "cacheVariables": {"CMAKE_BUILD_TYPE": "Debug"},
                            }
                        ],
                        "testPresets": [
                            {
                                "name": "user-custom",
                                "configurePreset": "user-custom",
                                "inheritConfigureEnvironment": False,
                                "environment": {"ONLY_TEST": "1"},
                            }
                        ],
                    }
                ),
                encoding="utf-8",
            )

            resolved = vl.resolve_configure_preset(
                root, "combined", base_env={"MY_TEST_ENV": "/opt/sdk"}
            )
            self.assertEqual(resolved.generator, "Ninja")
            self.assertEqual(resolved.build_type, "RelWithDebInfo")
            self.assertEqual(resolved.cache_variables["SHARED_KEY"], "from-a")
            self.assertEqual(resolved.cache_variables["ONLY_B"], "yes")
            self.assertEqual(resolved.cache_variables["SHARED_OPT"], "ON")
            self.assertEqual(resolved.cache_variables["CHILD_OPT"], "1")
            self.assertEqual(resolved.test_env["CFG_VAR"], "from-cfg")
            self.assertEqual(resolved.test_env["EXPANDED"], "/opt/sdk/sub")
            self.assertIsNone(resolved.test_env["DROP_ME"])
            self.assertEqual(resolved.test_env["TEST_ONLY"], "ok")

            user_res = vl.resolve_configure_preset(root, "user-custom")
            self.assertEqual(user_res.build_type, "Debug")
            self.assertEqual(user_res.test_env, {"ONLY_TEST": "1"})

            with self.assertRaisesRegex(RuntimeError, "Unknown or hidden configure preset"):
                vl.resolve_configure_preset(root, "parent-a")
            with self.assertRaisesRegex(RuntimeError, "Available configure presets: combined, user-custom"):
                vl.resolve_configure_preset(root, "does-not-exist")

    def test_circular_inheritance_raises_runtime_error(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "CMakePresets.json").write_text(
                json.dumps(
                    {
                        "version": 12,
                        "configurePresets": [
                            {"name": "a", "inherits": "b"},
                            {"name": "b", "inherits": "a"},
                        ],
                    }
                ),
                encoding="utf-8",
            )
            with self.assertRaisesRegex(RuntimeError, "Circular inheritance"):
                vl.resolve_configure_preset(root, "a")

    def test_preset_env_precedence_macros_compiler_and_windows_case_insensitivity(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "CMakePresets.json").write_text(
                json.dumps(
                    {
                        "version": 12,
                        "configurePresets": [
                            {
                                "name": "custom-tc",
                                "generator": "Ninja",
                                "cacheVariables": {
                                    "CMAKE_BUILD_TYPE": "Release",
                                    "CMAKE_CXX_COMPILER": "clang++",
                                    "ADEF_WARNINGS_AS_ERRORS": "ON",
                                    "BUILD_SHARED_LIBS": "ON",
                                },
                                "environment": {
                                    "SDK_ROOT": "/opt/sdk",
                                    "SHARED_VAR": "from-configure",
                                    "Path": "$env{SDK_ROOT}/bin;$penv{PATH}",
                                },
                            }
                        ],
                        "buildPresets": [
                            {
                                "name": "build-base",
                                "hidden": True,
                                "environment": {
                                    "SHARED_VAR": "from-build-base",
                                    "BUILD_BASE_ONLY": "yes",
                                },
                            },
                            {
                                "name": "custom-tc",
                                "inherits": "build-base",
                                "configurePreset": "custom-tc",
                                "configuration": "Release",
                                "environment": {
                                    "BUILD_EXTRA": "$env{SDK_ROOT}/build",
                                },
                            },
                        ],
                        "testPresets": [
                            {
                                "name": "test-parent",
                                "hidden": True,
                                "environment": {
                                    "SHARED_VAR": "from-test-parent",
                                    "INHERITED_ONLY": "keep",
                                },
                            },
                            {
                                "name": "custom-tc",
                                "inherits": "test-parent",
                                "configurePreset": "custom-tc",
                                "configuration": "Release",
                                "environment": {
                                    "TEST_BIN": "$env{SDK_ROOT}/tests",
                                    "asan_options": None,
                                },
                            },
                        ],
                    }
                ),
                encoding="utf-8",
            )

            base_env = {"PATH": "/usr/bin", "ASAN_OPTIONS": "detect_leaks=1"}
            resolved = vl.resolve_configure_preset(
                root, "custom-tc", base_env=base_env, case_insensitive_env=True
            )
            self.assertEqual(resolved.compiler, "clang++")
            self.assertEqual(resolved.configure_env["Path"], "/opt/sdk/bin;/usr/bin")
            # CMakePresets spec: inherited build/test env < configurePreset env < own env.
            self.assertEqual(resolved.build_env["SHARED_VAR"], "from-configure")
            self.assertEqual(resolved.build_env["BUILD_BASE_ONLY"], "yes")
            self.assertEqual(resolved.build_env["BUILD_EXTRA"], "/opt/sdk/build")
            self.assertEqual(resolved.test_env["SHARED_VAR"], "from-configure")
            self.assertEqual(resolved.test_env["INHERITED_ONLY"], "keep")
            self.assertEqual(resolved.test_env["TEST_BIN"], "/opt/sdk/tests")
            self.assertIsNone(resolved.test_env["asan_options"])

            applied = vl._apply_env_overrides(
                resolved.test_env, base_env=base_env, case_insensitive=True
            )
            self.assertEqual(applied["PATH"], "/opt/sdk/bin;/usr/bin")
            self.assertNotIn("Path", applied)
            self.assertNotIn("ASAN_OPTIONS", applied)
            self.assertNotIn("asan_options", applied)

    def test_detect_repo_root_resolves_git_root_from_subdirectory_with_cmakelists(self) -> None:
        # F:/adef/src contains src/CMakeLists.txt; detect_repo_root must still return REPO_ROOT.
        old_nosys = os.environ.get("GIT_CONFIG_NOSYSTEM")
        old_glob = os.environ.get("GIT_CONFIG_GLOBAL")
        os.environ["GIT_CONFIG_NOSYSTEM"] = "1"
        os.environ["GIT_CONFIG_GLOBAL"] = os.devnull
        try:
            self.assertEqual(vl.detect_repo_root(str(REPO_ROOT / "src")), REPO_ROOT)
        finally:
            if old_nosys is None:
                os.environ.pop("GIT_CONFIG_NOSYSTEM", None)
            else:
                os.environ["GIT_CONFIG_NOSYSTEM"] = old_nosys
            if old_glob is None:
                os.environ.pop("GIT_CONFIG_GLOBAL", None)
            else:
                os.environ["GIT_CONFIG_GLOBAL"] = old_glob


class TestCliAndCommandBuilders(unittest.TestCase):
    def test_mode_flags_and_mutual_exclusivity(self) -> None:
        parser = vl.build_arg_parser()

        args_default = parser.parse_args([])
        self.assertEqual(vl._resolve_mode(args_default), vl.MODE_FULL)

        args_quick = parser.parse_args(["--quick"])
        self.assertEqual(vl._resolve_mode(args_quick), vl.MODE_QUICK)

        args_mode_quick = parser.parse_args(["--mode", "quick"])
        self.assertEqual(vl._resolve_mode(args_mode_quick), vl.MODE_QUICK)

        args_mode_full = parser.parse_args(["--mode", "full"])
        self.assertEqual(vl._resolve_mode(args_mode_full), vl.MODE_FULL)

        with contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit):
                parser.parse_args(["--mode", "full", "--quick"])

            with self.assertRaises(SystemExit):
                parser.parse_args(["--base-ref", "develop", "--base-commit", "HEAD"])

    def test_normalize_argv_handles_dash_prefixed_cmake_args(self) -> None:
        parser = vl.build_arg_parser()
        args = parser.parse_args(
            vl._normalize_argv(
                [
                    "--cmake-arg",
                    "-DFOO=BAR",
                    "--parity-cmake-arg",
                    "-DBAZ=1",
                    "--cmake-arg=-DQUX=2",
                ]
            )
        )
        self.assertEqual(args.cmake_arg, ["-DFOO=BAR", "-DQUX=2"])
        self.assertEqual(args.parity_cmake_arg, ["-DBAZ=1"])

    def test_command_builders_with_and_without_preset(self) -> None:
        repo = Path("/repo/adef")
        bld = Path("/tmp/work/build")

        cfg_manual = vl.build_configure_command(
            repo,
            bld,
            preset=None,
            build_type="Debug",
            explicit_build_type="Debug",
            explicit_generator="Ninja",
            compiler="clang++",
            warnings_as_errors=True,
            shared_libs=True,
            cmake_args=["-DCUSTOM=1"],
        )
        self.assertEqual(
            cfg_manual,
            [
                "cmake",
                "-S",
                str(repo),
                "-B",
                str(bld),
                "-DCMAKE_BUILD_TYPE=Debug",
                "-DBUILD_TESTING=ON",
                "-DGENERATE_EXECUTABLE=ON",
                "-G",
                "Ninja",
                "-DCMAKE_CXX_COMPILER=clang++",
                "-DADEF_WARNINGS_AS_ERRORS=ON",
                "-DBUILD_SHARED_LIBS=ON",
                "-DCUSTOM=1",
            ],
        )

        cfg_preset = vl.build_configure_command(
            repo,
            bld,
            preset="ninja-debug-asan-ubsan",
            build_type="Debug",
            explicit_build_type=None,
            explicit_generator=None,
            compiler="clang++",
            warnings_as_errors=True,
            shared_libs=False,
            cmake_args=[],
        )
        self.assertEqual(
            cfg_preset,
            [
                "cmake",
                "--preset",
                "ninja-debug-asan-ubsan",
                "-S",
                str(repo),
                "-B",
                str(bld),
                "-DCMAKE_CXX_COMPILER=clang++",
                "-DADEF_WARNINGS_AS_ERRORS=ON",
            ],
        )

        bld_cmd = vl.build_build_command(bld, build_type="Release", build_jobs=4)
        self.assertEqual(
            bld_cmd,
            ["cmake", "--build", str(bld), "--config", "Release", "--parallel", "4"],
        )

        ctest_cmd = vl.build_ctest_command(bld, build_type="Release")
        self.assertEqual(
            ctest_cmd,
            [
                "ctest",
                "--test-dir",
                str(bld),
                "--build-config",
                "Release",
                "--output-on-failure",
                "--no-tests=error",
            ],
        )

        py_cmd = vl.build_python_tests_command("/usr/bin/python3")
        self.assertEqual(
            py_cmd,
            [
                "/usr/bin/python3",
                "-B",
                "-m",
                "unittest",
                "discover",
                "-s",
                "test",
                "-p",
                "test_*.py",
                "-v",
            ],
        )

        cfg_check_cmd = vl.build_config_check_command(
            "/usr/bin/python3",
            repo,
            config_json_out=Path("/tmp/work/config-check-report.json"),
        )
        self.assertEqual(
            cfg_check_cmd,
            [
                "/usr/bin/python3",
                "-B",
                str(repo / "scripts" / "verify_configs.py"),
                "--repo",
                str(repo),
                "--json-out",
                str(Path("/tmp/work/config-check-report.json")),
            ],
        )

        parity_cmd = vl.build_parity_command(
            python_executable="/usr/bin/python3",
            repo_root=repo,
            parity_work_dir=Path("/tmp/work/parity-work"),
            parity_json_out=Path("/tmp/work/parity-report.json"),
            parity_build_type="Release",
            generator="Ninja",
            compiler="clang++",
            build_jobs=4,
            allow_changed=["SaNSDE,SDE"],
            base_ref="origin/develop",
            base_commit=None,
            parity_cmake_args=["-DCMAKE_CXX_FLAGS=-O2"],
            parity_configs=["jDE"],
            parity_problems=["Sphere"],
            parity_runs=1,
            parity_max_generations=50,
            parity_jobs=2,
            parity_timeout=60,
            advisory_parity=True,
            verbose=True,
        )
        self.assertIn("--working-tree", parity_cmd)
        self.assertIn("--generator", parity_cmd)
        self.assertIn("Ninja", parity_cmd)
        self.assertIn("--compiler", parity_cmd)
        self.assertIn("clang++", parity_cmd)
        self.assertIn("--allow-changed=SaNSDE,SDE", parity_cmd)
        self.assertIn("--base-ref=origin/develop", parity_cmd)
        self.assertIn("--cmake-arg=-DCMAKE_CXX_FLAGS=-O2", parity_cmd)
        self.assertIn("--advisory", parity_cmd)
        self.assertIn("--verbose", parity_cmd)


class TestOutputParsersAndParityJson(unittest.TestCase):
    def test_extract_compiler_info(self) -> None:
        self.assertEqual(
            vl.extract_compiler_info(
                "-- The CXX compiler identification is Clang 23.1.5\n", "clang++"
            ),
            "Clang 23.1.5",
        )
        self.assertEqual(vl.extract_compiler_info("no match", "g++"), "g++")
        self.assertEqual(vl.extract_compiler_info("no match", None), "default C++ compiler")

    def test_summarize_ctest_output(self) -> None:
        self.assertEqual(
            vl.summarize_ctest_output(
                "100% tests passed, 0 tests failed out of 22\n", 0
            ),
            "22/22 tests passed",
        )
        self.assertEqual(
            vl.summarize_ctest_output("100% tests passed out of 22\n", 0),
            "22/22 tests passed",
        )
        self.assertEqual(
            vl.summarize_ctest_output(
                "91% tests passed, 2 tests failed out of 22\n", 8
            ),
            "20/22 tests passed (2 failed, exit 8)",
        )
        # Prefer the final CTest summary line if earlier test output mimics the format.
        self.assertEqual(
            vl.summarize_ctest_output(
                "100% tests passed, 0 tests failed out of 1\n"
                "50% tests passed, 1 tests failed out of 2\n",
                8,
            ),
            "1/2 tests passed (1 failed, exit 8)",
        )
        self.assertEqual(
            vl.summarize_ctest_output("No tests were found!!!\n", 8),
            "No tests found (exit 8)",
        )

    def test_summarize_unittest_output(self) -> None:
        ok, msg = vl.summarize_unittest_output("Ran 42 tests in 1.234s\n\nOK\n", 0)
        self.assertTrue(ok)
        self.assertEqual(msg, "42 tests passed")

        ok_ansi, msg_ansi = vl.summarize_unittest_output(
            "Ran 7 tests in 0.123s\n\n\x1b[32mOK\x1b[0m\n", 0
        )
        self.assertTrue(ok_ansi)
        self.assertEqual(msg_ansi, "7 tests passed")

        ok_ansi_fail, msg_ansi_fail = vl.summarize_unittest_output(
            "Ran 7 tests in 0.123s\n\n\x1b[31mFAILED (failures=2)\x1b[0m\n", 1
        )
        self.assertFalse(ok_ansi_fail)
        self.assertIn("FAILED (failures=2)", msg_ansi_fail)

        ok_skip, msg_skip = vl.summarize_unittest_output(
            "Ran 10 tests in 0.500s\n\nOK (skipped=1)\n", 0
        )
        self.assertTrue(ok_skip)
        self.assertEqual(msg_skip, "10 tests passed (OK (skipped=1))")

        ok_zero, msg_zero = vl.summarize_unittest_output("Ran 0 tests in 0.000s\n\nOK\n", 0)
        self.assertFalse(ok_zero)
        self.assertIn("No Python unit tests discovered", msg_zero)

        ok_fail, msg_fail = vl.summarize_unittest_output(
            "Ran 12 tests in 0.400s\n\nFAILED (failures=1)\n", 1
        )
        self.assertFalse(ok_fail)
        self.assertIn("FAILED (failures=1)", msg_fail)

    def test_summarize_config_check_output(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            ok_missing, msg_missing = vl.summarize_config_check_output(
                root / "missing.json", 0
            )
            self.assertFalse(ok_missing)
            self.assertIn("without producing a valid JSON report", msg_missing)

            ok_json = root / "ok.json"
            ok_json.write_text(
                json.dumps(
                    {
                        "passed": True,
                        "files_checked": ["config.json", "example/jDE.json"],
                        "experiments_checked": 2,
                        "classnames_checked": 73,
                        "findings": [],
                    }
                ),
                encoding="utf-8",
            )
            ok, msg = vl.summarize_config_check_output(ok_json, 0)
            self.assertTrue(ok)
            self.assertEqual(msg, "2 configs, 2 experiments, 73 classnames verified")

            fail_json = root / "fail.json"
            fail_json.write_text(
                json.dumps(
                    {
                        "passed": False,
                        "files_checked": ["config.json"],
                        "findings": [{"rule": "unregistered-classname"}],
                    }
                ),
                encoding="utf-8",
            )
            ok_fail, msg_fail = vl.summarize_config_check_output(fail_json, 1)
            self.assertFalse(ok_fail)
            self.assertEqual(msg_fail, "1 inconsistency finding(s) (exit 1)")

    def test_parse_parity_json_verdicts(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            self.assertIsNone(vl.parse_parity_json(root / "missing.json"))

            corrupt = root / "corrupt.json"
            corrupt.write_text("{bad", encoding="utf-8")
            self.assertIsNone(vl.parse_parity_json(corrupt))

            exact_json = root / "exact.json"
            exact_json.write_text(
                json.dumps(
                    {
                        "base_commit": "1111111111111111111111111111111111111111",
                        "head_commit": "222222222222-worktree",
                        "passed": True,
                        "advisory": False,
                        "allow_all": False,
                        "allow_changed": ["SaNSDE"],
                        "unrecognized_allow_changed": ["TypoAlgo"],
                        "build_error": None,
                        "results": [
                            {"config_id": "jDE", "status": "BIT-EXACT", "allowed": True},
                            {"config_id": "SaNSDE", "status": "CHANGED", "allowed": True},
                        ],
                    }
                ),
                encoding="utf-8",
            )
            summary = vl.parse_parity_json(exact_json)
            assert summary is not None
            self.assertEqual(summary.verdict, vl.STATUS_PASS)
            self.assertIn("1 BIT-EXACT", summary.counts_summary)
            self.assertIn("1 CHANGED (expected)", summary.counts_summary)
            self.assertEqual(summary.unrecognized_allow_changed, ["TypoAlgo"])
            self.assertEqual(summary.unexpected_configs, [])

            adv_json = root / "advisory.json"
            adv_json.write_text(
                json.dumps(
                    {
                        "passed": True,
                        "advisory": True,
                        "results": [
                            {"config_id": "SDE", "status": "CHANGED", "allowed": False}
                        ],
                    }
                ),
                encoding="utf-8",
            )
            adv_summary = vl.parse_parity_json(adv_json)
            assert adv_summary is not None
            self.assertEqual(adv_summary.verdict, "PASS (advisory)")
            self.assertEqual(adv_summary.unexpected_configs, ["SDE"])

            fail_json = root / "fail.json"
            fail_json.write_text(
                json.dumps(
                    {
                        "passed": False,
                        "advisory": False,
                        "results": [
                            {"config_id": "DEPD", "status": "CHANGED", "allowed": False},
                            {"config_id": "ISADE", "status": "ERROR", "allowed": False},
                        ],
                    }
                ),
                encoding="utf-8",
            )
            fail_summary = vl.parse_parity_json(fail_json)
            assert fail_summary is not None
            self.assertEqual(fail_summary.verdict, vl.STATUS_FAIL)
            self.assertEqual(fail_summary.unexpected_configs, ["DEPD"])
            self.assertEqual(fail_summary.error_configs, ["ISADE"])


class TestStageOrchestrationAndFailureHandling(unittest.TestCase):
    def _write_json_out(self, cmd: Sequence[str], payload: dict) -> None:
        idx = list(cmd).index("--json-out")
        Path(cmd[idx + 1]).write_text(json.dumps(payload), encoding="utf-8")

    def _write_config_ok(self, cmd: Sequence[str]) -> None:
        self._write_json_out(
            cmd,
            {
                "passed": True,
                "files_checked": ["config.json", "example/jDE.json"],
                "experiments_checked": 2,
                "classnames_checked": 73,
                "findings": [],
            },
        )

    def _is_config_check_cmd(self, cmd: Sequence[str]) -> bool:
        return any("verify_configs.py" in token for token in cmd)

    def test_quick_mode_with_preset_runs_five_stages_and_cleans_temp_dir(self) -> None:
        recorded: List[Tuple[List[str], Optional[Path], Optional[Mapping[str, str]]]] = []

        def fake_runner(
            cmd: Sequence[str],
            cwd: Optional[Path],
            env: Optional[Mapping[str, str]],
        ) -> vl.CommandOutcome:
            cmd_list = list(cmd)
            recorded.append((cmd_list, cwd, env))
            if cmd_list[0] == "cmake" and "--build" not in cmd_list:
                return vl.CommandOutcome(
                    0, "-- The CXX compiler identification is Clang 23.1.5\n", 0.4
                )
            if cmd_list[0] == "cmake" and "--build" in cmd_list:
                return vl.CommandOutcome(0, "build ok\n", 0.8)
            if cmd_list[0] == "ctest":
                return vl.CommandOutcome(
                    0, "100% tests passed, 0 tests failed out of 22\n", 0.5
                )
            if self._is_config_check_cmd(cmd_list):
                self._write_config_ok(cmd_list)
                return vl.CommandOutcome(0, "Verdict: PASS\n", 0.1)
            return vl.CommandOutcome(0, "Ran 35 tests in 0.200s\n\nOK\n", 0.2)

        parser = vl.build_arg_parser()
        args = parser.parse_args(
            ["--repo", str(REPO_ROOT), "--preset", "ninja-debug-asan-ubsan", "--quick"]
        )
        stream = io.StringIO()
        report = vl.execute_verification(args, command_runner=fake_runner, stream=stream)

        self.assertTrue(report.passed)
        self.assertEqual(report.mode, vl.MODE_QUICK)
        self.assertEqual(report.build_type, "Debug")
        self.assertEqual(report.generator, "Ninja")
        self.assertEqual(report.compiler_info, "Clang 23.1.5")
        self.assertEqual(len(recorded), 5)
        self.assertFalse(Path(report.work_dir).exists())

        # Configure uses --preset + isolated -B outside repo.
        cfg_cmd = recorded[0][0]
        self.assertIn("--preset", cfg_cmd)
        self.assertIn("ninja-debug-asan-ubsan", cfg_cmd)
        b_idx = cfg_cmd.index("-B")
        self.assertNotIn(str(REPO_ROOT / "build"), cfg_cmd[b_idx + 1])

        # CTest receives sanitizer env from testPreset.
        ctest_env = recorded[2][2]
        assert ctest_env is not None
        self.assertEqual(ctest_env["ASAN_OPTIONS"], "halt_on_error=1")
        self.assertEqual(
            ctest_env["UBSAN_OPTIONS"], "print_stacktrace=1:halt_on_error=1"
        )

        # Python tests and config check run with PYTHONDONTWRITEBYTECODE=1.
        py_env = recorded[3][2]
        assert py_env is not None
        self.assertEqual(py_env["PYTHONDONTWRITEBYTECODE"], "1")
        cfg_check_env = recorded[4][2]
        assert cfg_check_env is not None
        self.assertEqual(cfg_check_env["PYTHONDONTWRITEBYTECODE"], "1")

        by_id = {s.stage_id: s for s in report.stages}
        self.assertEqual(by_id[vl.STAGE_CONFIGURE].status, vl.STATUS_PASS)
        self.assertEqual(by_id[vl.STAGE_BUILD].status, vl.STATUS_PASS)
        self.assertEqual(by_id[vl.STAGE_CTEST].status, vl.STATUS_PASS)
        self.assertEqual(by_id[vl.STAGE_PYTHON_TESTS].status, vl.STATUS_PASS)
        self.assertEqual(by_id[vl.STAGE_CONFIG_CHECK].status, vl.STATUS_PASS)
        self.assertEqual(by_id[vl.STAGE_PARITY].status, vl.STATUS_SKIPPED)
        self.assertEqual(report.parity_summary.verdict, vl.STATUS_SKIPPED)

    def test_full_mode_executes_all_six_stages_and_forwards_options(self) -> None:
        recorded_cmds: List[List[str]] = []

        def fake_runner(
            cmd: Sequence[str],
            cwd: Optional[Path],
            env: Optional[Mapping[str, str]],
        ) -> vl.CommandOutcome:
            cmd_list = list(cmd)
            recorded_cmds.append(cmd_list)
            if cmd_list[0] == "cmake" and "--build" not in cmd_list:
                return vl.CommandOutcome(
                    0, "-- The CXX compiler identification is GNU 15.2.0\n", 0.3
                )
            if cmd_list[0] == "cmake":
                return vl.CommandOutcome(0, "built\n", 0.5)
            if cmd_list[0] == "ctest":
                return vl.CommandOutcome(
                    0, "100% tests passed, 0 tests failed out of 22\n", 0.4
                )
            if "unittest" in cmd_list:
                return vl.CommandOutcome(0, "Ran 50 tests in 0.300s\n\nOK\n", 0.3)
            if self._is_config_check_cmd(cmd_list):
                self._write_config_ok(cmd_list)
                return vl.CommandOutcome(0, "Verdict: PASS\n", 0.1)
            self._write_json_out(
                cmd_list,
                {
                    "base_commit": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
                    "head_commit": "bbbbbbbbbbbb-worktree",
                    "passed": True,
                    "advisory": False,
                    "allow_all": False,
                    "allow_changed": ["SaNSDE"],
                    "build_error": None,
                    "results": [
                        {"config_id": "jDE", "status": "BIT-EXACT", "allowed": True},
                        {"config_id": "SaNSDE", "status": "CHANGED", "allowed": True},
                    ],
                },
            )
            return vl.CommandOutcome(0, "parity ok\n", 1.2)

        parser = vl.build_arg_parser()
        args = parser.parse_args(
            [
                "--repo",
                str(REPO_ROOT),
                "--preset",
                "ninja-release",
                "--compiler",
                "clang++",
                "--allow-changed",
                "SaNSDE",
            ]
        )
        report = vl.execute_verification(args, command_runner=fake_runner, stream=io.StringIO())

        self.assertTrue(report.passed)
        self.assertEqual(len(recorded_cmds), 6)
        parity_cmd = recorded_cmds[5]
        self.assertIn("--working-tree", parity_cmd)
        self.assertIn("--generator", parity_cmd)
        self.assertIn("Ninja", parity_cmd)
        self.assertIn("--compiler", parity_cmd)
        self.assertIn("clang++", parity_cmd)
        self.assertIn("--allow-changed=SaNSDE", parity_cmd)
        self.assertEqual(report.parity_summary.verdict, vl.STATUS_PASS)
        self.assertIn("1 BIT-EXACT", report.parity_summary.counts_summary)

    def test_preset_forwards_build_env_compiler_and_configure_env_to_build_and_parity(
        self,
    ) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            repo = root / "repo"
            repo.mkdir()
            (repo / "CMakeLists.txt").write_text(
                "cmake_minimum_required(VERSION 3.15)\nproject(dummy LANGUAGES CXX)\n",
                encoding="utf-8",
            )
            (repo / "CMakePresets.json").write_text(
                json.dumps(
                    {
                        "version": 12,
                        "configurePresets": [
                            {
                                "name": "tc",
                                "generator": "Ninja",
                                "cacheVariables": {
                                    "CMAKE_BUILD_TYPE": "Debug",
                                    "CMAKE_CXX_COMPILER": "clang++-custom",
                                    "ADEF_WARNINGS_AS_ERRORS": "ON",
                                    "BUILD_SHARED_LIBS": "ON",
                                },
                                "environment": {
                                    "CUSTOM_TOOLCHAIN_VAR": "from-cfg",
                                },
                            }
                        ],
                        "buildPresets": [
                            {
                                "name": "tc",
                                "configurePreset": "tc",
                                "configuration": "Debug",
                                "environment": {"BUILD_ONLY_VAR": "from-build"},
                            }
                        ],
                    }
                ),
                encoding="utf-8",
            )

            recorded: List[Tuple[List[str], Optional[Mapping[str, str]]]] = []

            def fake_runner(
                cmd: Sequence[str],
                cwd: Optional[Path],
                env: Optional[Mapping[str, str]],
            ) -> vl.CommandOutcome:
                cmd_list = list(cmd)
                recorded.append((cmd_list, env))
                if cmd_list[0] == "cmake" and "--build" not in cmd_list:
                    return vl.CommandOutcome(0, "configured\n", 0.1)
                if cmd_list[0] == "cmake":
                    return vl.CommandOutcome(0, "built\n", 0.1)
                if cmd_list[0] == "ctest":
                    return vl.CommandOutcome(0, "100% tests passed out of 1\n", 0.1)
                if "unittest" in cmd_list:
                    return vl.CommandOutcome(0, "Ran 1 test in 0.01s\n\nOK\n", 0.01)
                if self._is_config_check_cmd(cmd_list):
                    self._write_config_ok(cmd_list)
                    return vl.CommandOutcome(0, "Verdict: PASS\n", 0.01)
                self._write_json_out(
                    cmd_list,
                    {
                        "passed": True,
                        "advisory": False,
                        "allow_all": False,
                        "allow_changed": [],
                        "unrecognized_allow_changed": ["BadAlgo"],
                        "results": [
                            {"config_id": "jDE", "status": "BIT-EXACT", "allowed": True}
                        ],
                    },
                )
                return vl.CommandOutcome(0, "parity ok\n", 0.1)

            args = vl.build_arg_parser().parse_args(
                ["--repo", str(repo), "--preset", "tc", "--allow-changed", "BadAlgo"]
            )
            report = vl.execute_verification(
                args, command_runner=fake_runner, stream=io.StringIO()
            )
            self.assertTrue(report.passed)
            self.assertEqual(report.compiler, "clang++-custom")
            self.assertTrue(report.warnings_as_errors)
            self.assertTrue(report.shared_libs)

            # Stage 2 build receives both configure_env and build_env.
            build_env = recorded[1][1]
            assert build_env is not None
            self.assertEqual(build_env["CUSTOM_TOOLCHAIN_VAR"], "from-cfg")
            self.assertEqual(build_env["BUILD_ONLY_VAR"], "from-build")

            # Stage 6 parity receives preset compiler and configure_env + PYTHONDONTWRITEBYTECODE.
            parity_cmd, parity_env = recorded[5]
            self.assertIn("--compiler", parity_cmd)
            self.assertIn("clang++-custom", parity_cmd)
            assert parity_env is not None
            self.assertEqual(parity_env["CUSTOM_TOOLCHAIN_VAR"], "from-cfg")
            self.assertEqual(parity_env["PYTHONDONTWRITEBYTECODE"], "1")

            # Unrecognized allow-changed warning surfaces in stage summary, text, and Markdown.
            self.assertEqual(report.parity_summary.unrecognized_allow_changed, ["BadAlgo"])
            self.assertIn("BadAlgo", report.stages[-1].summary)
            self.assertIn("BadAlgo", vl.render_text_report(report))
            md = vl.render_markdown_report(report)
            self.assertIn("BadAlgo", md)
            self.assertIn("| Parity configuration |", md)

    def test_fail_fast_at_every_stage(self) -> None:
        for fail_stage in vl.ALL_STAGE_IDS:
            with self.subTest(fail_stage=fail_stage):
                executed_stages: List[str] = []

                def make_runner(target_fail: str) -> vl.CommandRunner:
                    def runner(
                        cmd: Sequence[str],
                        cwd: Optional[Path],
                        env: Optional[Mapping[str, str]],
                    ) -> vl.CommandOutcome:
                        cmd_list = list(cmd)
                        if cmd_list[0] == "cmake" and "--build" not in cmd_list:
                            executed_stages.append(vl.STAGE_CONFIGURE)
                            if target_fail == vl.STAGE_CONFIGURE:
                                return vl.CommandOutcome(1, "CMake Error: bad config\n", 0.1)
                            return vl.CommandOutcome(0, "configured\n", 0.1)
                        if cmd_list[0] == "cmake":
                            executed_stages.append(vl.STAGE_BUILD)
                            if target_fail == vl.STAGE_BUILD:
                                return vl.CommandOutcome(2, "error: compile failure\n", 0.1)
                            return vl.CommandOutcome(0, "built\n", 0.1)
                        if cmd_list[0] == "ctest":
                            executed_stages.append(vl.STAGE_CTEST)
                            if target_fail == vl.STAGE_CTEST:
                                return vl.CommandOutcome(
                                    8, "95% tests passed, 1 tests failed out of 22\n", 0.1
                                )
                            return vl.CommandOutcome(
                                0, "100% tests passed, 0 tests failed out of 22\n", 0.1
                            )
                        if "unittest" in cmd_list:
                            executed_stages.append(vl.STAGE_PYTHON_TESTS)
                            if target_fail == vl.STAGE_PYTHON_TESTS:
                                return vl.CommandOutcome(
                                    1, "Ran 10 tests in 0.1s\n\nFAILED (failures=1)\n", 0.1
                                )
                            return vl.CommandOutcome(0, "Ran 10 tests in 0.1s\n\nOK\n", 0.1)
                        if self._is_config_check_cmd(cmd_list):
                            executed_stages.append(vl.STAGE_CONFIG_CHECK)
                            if target_fail == vl.STAGE_CONFIG_CHECK:
                                self._write_json_out(
                                    cmd_list,
                                    {
                                        "passed": False,
                                        "files_checked": ["config.json"],
                                        "findings": [{"rule": "unregistered-classname"}],
                                    },
                                )
                                return vl.CommandOutcome(1, "config drift\n", 0.1)
                            self._write_config_ok(cmd_list)
                            return vl.CommandOutcome(0, "Verdict: PASS\n", 0.1)

                        executed_stages.append(vl.STAGE_PARITY)
                        if target_fail == vl.STAGE_PARITY:
                            self._write_json_out(
                                cmd_list,
                                {
                                    "passed": False,
                                    "advisory": False,
                                    "results": [
                                        {
                                            "config_id": "jDE",
                                            "status": "CHANGED",
                                            "allowed": False,
                                        }
                                    ],
                                },
                            )
                            return vl.CommandOutcome(1, "unexpected drift in jDE\n", 0.1)
                        return vl.CommandOutcome(0, "ok\n", 0.1)

                    return runner

                args = vl.build_arg_parser().parse_args(["--repo", str(REPO_ROOT)])
                stream = io.StringIO()
                report = vl.execute_verification(
                    args, command_runner=make_runner(fail_stage), stream=stream
                )
                self.assertFalse(report.passed)
                self.assertEqual(report.failed_stages, [fail_stage])

                fail_idx = vl.ALL_STAGE_IDS.index(fail_stage)
                self.assertEqual(executed_stages, list(vl.ALL_STAGE_IDS[: fail_idx + 1]))
                for idx, st in enumerate(report.stages):
                    if idx < fail_idx:
                        self.assertEqual(st.status, vl.STATUS_PASS)
                    elif idx == fail_idx:
                        self.assertEqual(st.status, vl.STATUS_FAIL)
                    else:
                        self.assertEqual(st.status, vl.STATUS_SKIPPED)
                self.assertIn("output (exit", stream.getvalue())

    def test_keep_going_runs_independent_stages_and_respects_build_dependencies(self) -> None:
        # Case 1: ctest fails -> python-tests and parity still run.
        executed: List[str] = []

        def runner_ctest_fail(
            cmd: Sequence[str],
            cwd: Optional[Path],
            env: Optional[Mapping[str, str]],
        ) -> vl.CommandOutcome:
            cmd_list = list(cmd)
            if cmd_list[0] == "cmake" and "--build" not in cmd_list:
                executed.append(vl.STAGE_CONFIGURE)
                return vl.CommandOutcome(0, "ok\n", 0.1)
            if cmd_list[0] == "cmake":
                executed.append(vl.STAGE_BUILD)
                return vl.CommandOutcome(0, "ok\n", 0.1)
            if cmd_list[0] == "ctest":
                executed.append(vl.STAGE_CTEST)
                return vl.CommandOutcome(8, "90% tests passed, 2 tests failed out of 20\n", 0.1)
            if "unittest" in cmd_list:
                executed.append(vl.STAGE_PYTHON_TESTS)
                return vl.CommandOutcome(0, "Ran 15 tests in 0.1s\n\nOK\n", 0.1)
            if self._is_config_check_cmd(cmd_list):
                executed.append(vl.STAGE_CONFIG_CHECK)
                self._write_config_ok(cmd_list)
                return vl.CommandOutcome(0, "Verdict: PASS\n", 0.1)
            executed.append(vl.STAGE_PARITY)
            self._write_json_out(
                cmd_list,
                {
                    "passed": True,
                    "advisory": False,
                    "results": [{"config_id": "jDE", "status": "BIT-EXACT", "allowed": True}],
                },
            )
            return vl.CommandOutcome(0, "parity ok\n", 0.1)

        args = vl.build_arg_parser().parse_args(["--repo", str(REPO_ROOT), "--keep-going"])
        report = vl.execute_verification(args, command_runner=runner_ctest_fail, stream=io.StringIO())
        self.assertFalse(report.passed)
        self.assertEqual(report.failed_stages, [vl.STAGE_CTEST])
        self.assertEqual(executed, list(vl.ALL_STAGE_IDS))

        # Case 2: configure fails -> build and ctest remain skipped even with --keep-going.
        executed2: List[str] = []

        def runner_cfg_fail(
            cmd: Sequence[str],
            cwd: Optional[Path],
            env: Optional[Mapping[str, str]],
        ) -> vl.CommandOutcome:
            cmd_list = list(cmd)
            if cmd_list[0] == "cmake":
                executed2.append(vl.STAGE_CONFIGURE)
                return vl.CommandOutcome(1, "configure failed\n", 0.1)
            if "unittest" in cmd_list:
                executed2.append(vl.STAGE_PYTHON_TESTS)
                return vl.CommandOutcome(0, "Ran 15 tests in 0.1s\n\nOK\n", 0.1)
            if self._is_config_check_cmd(cmd_list):
                executed2.append(vl.STAGE_CONFIG_CHECK)
                self._write_config_ok(cmd_list)
                return vl.CommandOutcome(0, "Verdict: PASS\n", 0.1)
            executed2.append(vl.STAGE_PARITY)
            return vl.CommandOutcome(2, "ERROR: git failed\n", 0.1)

        report2 = vl.execute_verification(args, command_runner=runner_cfg_fail, stream=io.StringIO())
        self.assertFalse(report2.passed)
        self.assertEqual(
            executed2,
            [
                vl.STAGE_CONFIGURE,
                vl.STAGE_PYTHON_TESTS,
                vl.STAGE_CONFIG_CHECK,
                vl.STAGE_PARITY,
            ],
        )
        by_id = {s.stage_id: s for s in report2.stages}
        self.assertEqual(by_id[vl.STAGE_BUILD].status, vl.STATUS_SKIPPED)
        self.assertEqual(by_id[vl.STAGE_CTEST].status, vl.STATUS_SKIPPED)
        self.assertEqual(by_id[vl.STAGE_PYTHON_TESTS].status, vl.STATUS_PASS)
        self.assertEqual(by_id[vl.STAGE_CONFIG_CHECK].status, vl.STATUS_PASS)
        self.assertEqual(by_id[vl.STAGE_PARITY].status, vl.STATUS_FAIL)

    def test_zero_python_tests_and_missing_reports_fail_explicitly(self) -> None:
        def runner_bad(
            cmd: Sequence[str],
            cwd: Optional[Path],
            env: Optional[Mapping[str, str]],
        ) -> vl.CommandOutcome:
            cmd_list = list(cmd)
            if cmd_list[0] == "cmake" or cmd_list[0] == "ctest":
                return vl.CommandOutcome(0, "100% tests passed, 0 tests failed out of 1\n", 0.1)
            if "unittest" in cmd_list:
                return vl.CommandOutcome(0, "Ran 0 tests in 0.000s\n\nOK\n", 0.1)
            # Both verify_configs and verify_parity exit 0 without creating --json-out files.
            return vl.CommandOutcome(0, "silent\n", 0.1)

        args = vl.build_arg_parser().parse_args(["--repo", str(REPO_ROOT), "--keep-going"])
        report = vl.execute_verification(args, command_runner=runner_bad, stream=io.StringIO())
        self.assertFalse(report.passed)
        self.assertEqual(
            report.failed_stages,
            [vl.STAGE_PYTHON_TESTS, vl.STAGE_CONFIG_CHECK, vl.STAGE_PARITY],
        )

    def test_keep_work_dir_and_explicit_work_dir_reuse(self) -> None:
        def ok_runner(
            cmd: Sequence[str],
            cwd: Optional[Path],
            env: Optional[Mapping[str, str]],
        ) -> vl.CommandOutcome:
            cmd_list = list(cmd)
            if "unittest" in cmd_list:
                return vl.CommandOutcome(0, "Ran 2 tests in 0.01s\n\nOK\n", 0.01)
            if self._is_config_check_cmd(cmd_list):
                self._write_config_ok(cmd_list)
                return vl.CommandOutcome(0, "Verdict: PASS\n", 0.01)
            return vl.CommandOutcome(0, "100% tests passed, 0 tests failed out of 1\n", 0.01)

        args_keep = vl.build_arg_parser().parse_args(
            ["--repo", str(REPO_ROOT), "--quick", "--keep-work-dir"]
        )
        rep_keep = vl.execute_verification(args_keep, command_runner=ok_runner, stream=io.StringIO())
        kept_path = Path(rep_keep.work_dir)
        try:
            self.assertTrue(kept_path.exists())
        finally:
            vl._rmtree_robust(kept_path)

        with tempfile.TemporaryDirectory() as td:
            explicit = Path(td) / "explicit-work"
            stale = explicit / "build" / "stale.txt"
            stale.parent.mkdir(parents=True)
            stale.write_text("old", encoding="utf-8")

            args_exp = vl.build_arg_parser().parse_args(
                ["--repo", str(REPO_ROOT), "--quick", "--work-dir", str(explicit)]
            )
            rep_exp = vl.execute_verification(args_exp, command_runner=ok_runner, stream=io.StringIO())
            self.assertTrue(rep_exp.passed)
            self.assertTrue(explicit.exists())
            self.assertFalse(stale.exists())

    def test_prepare_work_root_rejects_repo_overlap_and_non_directory_paths(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td).resolve()
            repo = root / "build" / "nested-repo"
            repo.mkdir(parents=True)
            (repo / "CMakeLists.txt").write_text("project(x)\n", encoding="utf-8")
            existing_build = repo / "build"
            existing_build.mkdir()
            marker = existing_build / "keep.txt"
            marker.write_text("must survive", encoding="utf-8")

            # Repo root itself and any path inside repo must be rejected without touching build/.
            with self.assertRaisesRegex(RuntimeError, "must be outside the repository root"):
                vl._prepare_work_root(str(repo), repo)
            with self.assertRaisesRegex(RuntimeError, "must be outside the repository root"):
                vl._prepare_work_root(str(repo / "subdir"), repo)
            # Parent dir whose build/ subdir contains repo must also be rejected.
            with self.assertRaisesRegex(RuntimeError, "overlaps the repository root"):
                vl._prepare_work_root(str(root), repo)
            self.assertTrue(marker.is_file())

            # Regular file path as --work-dir must raise RuntimeError cleanly.
            regular_file = root / "not_a_dir.txt"
            regular_file.write_text("file", encoding="utf-8")
            with self.assertRaisesRegex(RuntimeError, "not a directory"):
                vl._prepare_work_root(str(regular_file), repo)

            # Stale directory at parity-report.json inside a valid external work-dir is cleaned.
            safe_work = root / "safe-work"
            (safe_work / "parity-report.json").mkdir(parents=True)
            ((safe_work / "parity-report.json") / "nested.txt").write_text("x", encoding="utf-8")
            prepared, created = vl._prepare_work_root(str(safe_work), repo)
            self.assertEqual(prepared, safe_work)
            self.assertFalse(created)
            self.assertFalse((safe_work / "parity-report.json").exists())


class TestReportingAndMain(unittest.TestCase):
    def test_text_markdown_and_json_rendering_including_escaping(self) -> None:
        report = vl.VerificationReport(
            repo_root="/repo/adef",
            mode=vl.MODE_FULL,
            preset="ninja-release",
            build_type="Release",
            parity_build_type="Release",
            generator="Ninja",
            compiler="clang++",
            compiler_info="Clang 23.1.5",
            warnings_as_errors=True,
            shared_libs=False,
            allow_changed=["SaNSDE"],
            platform_info="Linux x86_64",
            work_dir="/tmp/adef-verify-123",
            stages=[
                vl.StageResult(
                    stage_id=vl.STAGE_CONFIGURE,
                    label="Configure",
                    status=vl.STATUS_PASS,
                    duration_seconds=0.5,
                    command=["cmake", "--preset", "ninja-release", "-B", "/tmp/build"],
                    return_code=0,
                    summary="Configured (Clang 23.1.5, Release)",
                ),
                vl.StageResult(
                    stage_id=vl.STAGE_BUILD,
                    label="Build",
                    status=vl.STATUS_FAIL,
                    duration_seconds=1.2,
                    command=["cmake", "--build", "/tmp/build", "--config", "Release"],
                    return_code=1,
                    summary="CMake build failed | ```fence```",
                    output="error: bad | ```code```",
                ),
            ],
            parity_summary=vl.ParitySummary(
                verdict=vl.STATUS_SKIPPED,
                counts_summary="earlier stage failed",
            ),
            passed=False,
            failed_stages=[vl.STAGE_BUILD],
            total_duration_seconds=1.7,
        )

        txt = vl.render_text_report(report)
        self.assertIn("=== ADEF Local Verification Summary ===", txt)
        self.assertIn("preset=ninja-release", txt)
        self.assertIn("Verdict:     FAIL (failed: build)", txt)
        self.assertIn("[configure] cmake --preset ninja-release", txt)

        md = vl.render_markdown_report(report)
        self.assertIn("## Local Verification Summary", md)
        self.assertIn("**FAIL** (failed: `build`)", md)
        self.assertIn("CMake build failed \\| ```fence```", md)
        self.assertIn("````text", md)

        payload = json.loads(json.dumps(vl.report_to_dict(report)))
        self.assertFalse(payload["passed"])
        self.assertEqual(payload["failed_stages"], ["build"])
        self.assertEqual(len(payload["stages"]), 2)

    def test_main_returns_exit_2_on_invalid_preset(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            md_out = Path(td) / "report.md"
            proc = subprocess.run(
                [
                    sys.executable,
                    "-B",
                    str(REPO_ROOT / "scripts" / "verify_local.py"),
                    "--repo",
                    str(REPO_ROOT),
                    "--preset",
                    "nonexistent-preset",
                    "--markdown-out",
                    str(md_out),
                ],
                check=False,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            self.assertEqual(proc.returncode, 2)
            self.assertIn("Unknown or hidden configure preset", proc.stderr)
            self.assertFalse(md_out.exists())


class TestWorkspaceCleanlinessSubprocess(unittest.TestCase):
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

    def _snapshot_tree(self, root: Path) -> Dict[str, bytes]:
        snap: Dict[str, bytes] = {}
        for path in sorted(root.rglob("*")):
            if ".git" in path.relative_to(root).parts:
                continue
            if path.is_file():
                snap[path.relative_to(root).as_posix()] = path.read_bytes()
        return snap

    def test_real_subprocess_leaves_clean_and_dirty_repo_untouched(self) -> None:
        root = Path(tempfile.mkdtemp(prefix="adef-local-clean-test-"))
        try:
            repo = root / "repo"
            tools = root / "tools"
            out_reports = root / "reports"
            repo.mkdir()
            tools.mkdir()
            out_reports.mkdir()

            self._git(repo, "init", "-b", "develop")
            self._git(repo, "config", "user.email", "test@example.com")
            self._git(repo, "config", "user.name", "Test User")

            (repo / "CMakeLists.txt").write_text(
                "cmake_minimum_required(VERSION 3.15)\nproject(dummy LANGUAGES CXX)\n",
                encoding="utf-8",
            )
            (repo / "CMakePresets.json").write_text(
                json.dumps(
                    {
                        "version": 12,
                        "configurePresets": [
                            {
                                "name": "release",
                                "binaryDir": "${sourceDir}/build/release",
                                "cacheVariables": {"CMAKE_BUILD_TYPE": "Release"},
                            }
                        ],
                    }
                ),
                encoding="utf-8",
            )
            (repo / "test").mkdir()
            (repo / "test" / "test_sample.py").write_text(
                "import unittest\n"
                "class SampleTest(unittest.TestCase):\n"
                "    def test_ok(self):\n"
                "        self.assertEqual(1 + 1, 2)\n",
                encoding="utf-8",
            )
            (repo / "scripts").mkdir()
            (repo / "scripts" / "verify_configs.py").write_text(
                "import json, pathlib, sys\n"
                "args = sys.argv[1:]\n"
                "json_out = pathlib.Path(args[args.index('--json-out') + 1])\n"
                "json_out.parent.mkdir(parents=True, exist_ok=True)\n"
                "json_out.write_text(json.dumps({\n"
                "    'passed': True,\n"
                "    'files_checked': ['config.json'],\n"
                "    'experiments_checked': 1,\n"
                "    'classnames_checked': 34,\n"
                "    'findings': [],\n"
                "}), encoding='utf-8')\n"
                "print('Verdict:  PASS (0 inconsistencies found)')\n",
                encoding="utf-8",
            )
            (repo / "scripts" / "verify_parity.py").write_text(
                "import json, pathlib, sys\n"
                "args = sys.argv[1:]\n"
                "assert '--working-tree' in args\n"
                "json_out = pathlib.Path(args[args.index('--json-out') + 1])\n"
                "json_out.parent.mkdir(parents=True, exist_ok=True)\n"
                "json_out.write_text(json.dumps({\n"
                "    'base_commit': '1111111111111111111111111111111111111111',\n"
                "    'head_commit': '111111111111-worktree',\n"
                "    'passed': True,\n"
                "    'advisory': False,\n"
                "    'allow_all': False,\n"
                "    'allow_changed': [],\n"
                "    'build_error': None,\n"
                "    'results': [{'config_id': 'jDE', 'status': 'BIT-EXACT', 'allowed': True}],\n"
                "}), encoding='utf-8')\n"
                "print('Verdict: PASS (1 BIT-EXACT, 0 CHANGED (unexpected))')\n",
                encoding="utf-8",
            )

            self._git(repo, "add", ".")
            self._git(repo, "commit", "-m", "Initial synthetic repo")

            # Create stub cmake and ctest tools outside repo.
            cmake_py = tools / "fake_cmake.py"
            cmake_py.write_text(
                "import pathlib, sys\n"
                "args = sys.argv[1:]\n"
                "if '--build' in args:\n"
                "    bdir = pathlib.Path(args[args.index('--build') + 1])\n"
                "    assert bdir.is_dir(), f'missing build dir {bdir}'\n"
                "    print('Built target adef')\n"
                "else:\n"
                "    bdir = pathlib.Path(args[args.index('-B') + 1])\n"
                "    bdir.mkdir(parents=True, exist_ok=True)\n"
                "    (bdir / 'CMakeCache.txt').write_text('OK=1\\n', encoding='utf-8')\n"
                "    print('-- The CXX compiler identification is Clang 23.1.5')\n",
                encoding="utf-8",
            )
            ctest_py = tools / "fake_ctest.py"
            ctest_py.write_text(
                "import pathlib, sys\n"
                "args = sys.argv[1:]\n"
                "tdir = pathlib.Path(args[args.index('--test-dir') + 1])\n"
                "assert (tdir / 'CMakeCache.txt').is_file()\n"
                "assert '--output-on-failure' in args\n"
                "print('100% tests passed, 0 tests failed out of 3')\n",
                encoding="utf-8",
            )
            _write_executable_wrapper(tools, "cmake", cmake_py)
            _write_executable_wrapper(tools, "ctest", ctest_py)

            env = os.environ.copy()
            env.pop("PYTHONDONTWRITEBYTECODE", None)
            env["PATH"] = str(tools) + os.pathsep + env.get("PATH", "")
            env["GIT_CONFIG_NOSYSTEM"] = "1"
            env["GIT_CONFIG_GLOBAL"] = os.devnull

            # Run 1: clean repo, full mode, without -B on the outer python invocation.
            status_before_clean = self._git(repo, "status", "--porcelain")
            branch_before_clean = self._git(repo, "rev-parse", "--abbrev-ref", "HEAD")
            snap_before_clean = self._snapshot_tree(repo)

            md_path = out_reports / "verify.md"
            json_path = out_reports / "verify.json"
            proc1 = subprocess.run(
                [
                    sys.executable,
                    str(REPO_ROOT / "scripts" / "verify_local.py"),
                    "--repo",
                    str(repo),
                    "--preset",
                    "release",
                    "--markdown-out",
                    str(md_path),
                    "--json-out",
                    str(json_path),
                ],
                cwd=str(repo),
                env=env,
                check=False,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            self.assertEqual(proc1.returncode, 0, proc1.stdout)
            self.assertEqual(self._git(repo, "status", "--porcelain"), status_before_clean)
            self.assertEqual(
                self._git(repo, "rev-parse", "--abbrev-ref", "HEAD"), branch_before_clean
            )
            self.assertEqual(self._snapshot_tree(repo), snap_before_clean)
            self.assertFalse((repo / "build").exists())
            self.assertFalse((repo / "scripts" / "__pycache__").exists())
            self.assertFalse((repo / "test" / "__pycache__").exists())

            report_data = json.loads(json_path.read_text(encoding="utf-8"))
            self.assertTrue(report_data["passed"])
            self.assertEqual(report_data["parity_summary"]["verdict"], "PASS")
            self.assertFalse(Path(report_data["work_dir"]).exists())
            self.assertIn("Local Verification Summary", md_path.read_text(encoding="utf-8"))

            # Run 2: dirty repo (modified tracked file + untracked file), quick mode.
            (repo / "CMakeLists.txt").write_text(
                "cmake_minimum_required(VERSION 3.15)\nproject(dummy_mod LANGUAGES CXX)\n",
                encoding="utf-8",
            )
            (repo / "local_notes.txt").write_text("keep untouched\n", encoding="utf-8")

            status_before_dirty = self._git(repo, "status", "--porcelain")
            snap_before_dirty = self._snapshot_tree(repo)

            proc2 = subprocess.run(
                [
                    sys.executable,
                    str(REPO_ROOT / "scripts" / "verify_local.py"),
                    "--repo",
                    str(repo),
                    "--quick",
                ],
                cwd=str(repo),
                env=env,
                check=False,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            self.assertEqual(proc2.returncode, 0, proc2.stdout)
            self.assertEqual(self._git(repo, "status", "--porcelain"), status_before_dirty)
            self.assertEqual(self._snapshot_tree(repo), snap_before_dirty)
            self.assertIn("SKIPPED (quick mode)", proc2.stdout)
        finally:
            vl._rmtree_robust(root)


if __name__ == "__main__":
    unittest.main()
