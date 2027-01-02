#!/usr/bin/env python3
"""Unit tests for scripts/verify_configs.py (stdlib unittest)."""

from __future__ import annotations

import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from typing import Any, Dict

REPO_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))

import verify_configs as vc  # noqa: E402


def _copy_minimal_repo(dst: Path) -> Path:
    """Create a self-contained temporary copy of src/adef.cpp, config.json, and example/."""
    (dst / "src").mkdir(parents=True, exist_ok=True)
    shutil.copy2(REPO_ROOT / "src" / "adef.cpp", dst / "src" / "adef.cpp")
    shutil.copy2(REPO_ROOT / "config.json", dst / "config.json")
    shutil.copytree(REPO_ROOT / "example", dst / "example")
    return dst


def _read_json(path: Path) -> Dict[str, Any]:
    return json.loads(path.read_text(encoding="utf-8"))


def _write_json(path: Path, data: Any) -> None:
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")


class TestRealRepositoryConsistency(unittest.TestCase):
    def test_real_repository_passes_all_checks(self) -> None:
        report = vc.run_config_verification(REPO_ROOT)
        self.assertTrue(report.passed, vc.render_text_report(report))
        self.assertEqual(report.findings, [])
        self.assertGreaterEqual(report.registered_types_count, 100)
        self.assertEqual(len(report.files_checked), 12)
        self.assertGreater(report.classnames_checked, 7000)
        self.assertGreater(report.experiments_checked, 180)
        self.assertGreater(report.capacity_checks, 100)
        self.assertGreater(report.alignment_checks, 180)

    def test_cli_succeeds_and_writes_json_and_markdown_reports(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            json_out = Path(td) / "config-report.json"
            md_out = Path(td) / "config-report.md"
            proc = subprocess.run(
                [
                    sys.executable,
                    "-B",
                    str(REPO_ROOT / "scripts" / "verify_configs.py"),
                    "--repo",
                    str(REPO_ROOT),
                    "--json-out",
                    str(json_out),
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
            self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
            self.assertIn("Verdict:  PASS", proc.stdout)
            payload = json.loads(json_out.read_text(encoding="utf-8"))
            self.assertTrue(payload["passed"])
            self.assertEqual(payload["findings"], [])
            md_text = md_out.read_text(encoding="utf-8")
            self.assertIn("## Configuration & Registry Consistency Check", md_text)
            self.assertIn("**PASS**", md_text)

    def test_cli_returns_exit_2_on_invalid_repo_path(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            proc = subprocess.run(
                [
                    sys.executable,
                    "-B",
                    str(REPO_ROOT / "scripts" / "verify_configs.py"),
                    "--repo",
                    td,
                ],
                check=False,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            self.assertEqual(proc.returncode, 2)
            self.assertIn("src/adef.cpp not found", proc.stderr)


class TestRegistryParsing(unittest.TestCase):
    def test_commented_out_registrations_are_ignored_and_duplicates_reported(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            adef_cpp = Path(td) / "adef.cpp"
            adef_cpp.write_text(
                """
                void register_all(PrototypeManager& pm) {
                    pm.register_type("Alpha", std::make_shared<Alpha>());
                    // pm.register_type("CommentedLine", std::make_shared<CommentedLine>());
                    /* pm.register_type("CommentedBlock", std::make_shared<CommentedBlock>()); */
                    pm.register_type("Split" "Literal", std::make_shared<SplitLiteral>());
                    pm->register_type("Alpha", std::make_shared<Alpha>());
                }
                """,
                encoding="utf-8",
            )
            registered, duplicates = vc.extract_registered_types(adef_cpp)
            self.assertEqual(registered, {"Alpha", "SplitLiteral"})
            self.assertEqual(duplicates, ["Alpha"])


class TestNegativeMutationDetection(unittest.TestCase):
    def test_detects_unregistered_classname_in_standalone_and_fully_exp(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            repo = _copy_minimal_repo(Path(td) / "repo")

            jde_path = repo / "example" / "jDE.json"
            jde = _read_json(jde_path)
            jde["System"]["Experiment"][0]["Repository"]["Repair"]["classname"] = "UnknownRepair"
            _write_json(jde_path, jde)

            full_path = repo / "example" / "fully_exp.json"
            full = _read_json(full_path)
            full["System"]["Experiment"][3]["Repository"]["Problem"]["classname"] = "MissingBench"
            _write_json(full_path, full)

            report = vc.run_config_verification(repo)
            self.assertFalse(report.passed)
            unreg = [f for f in report.findings if f.rule == "unregistered-classname"]
            self.assertEqual(len(unreg), 2)
            self.assertTrue(any(f.file == "example/jDE.json" and "UnknownRepair" in f.message for f in unreg))
            self.assertTrue(
                any(
                    f.file == "example/fully_exp.json"
                    and "Experiment[3]" in f.json_path
                    and "MissingBench" in f.message
                    for f in unreg
                )
            )

    def test_detects_commented_out_registration_in_adef_cpp(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            repo = _copy_minimal_repo(Path(td) / "repo")
            adef_cpp = repo / "src" / "adef.cpp"
            original = adef_cpp.read_text(encoding="utf-8")
            updated = original.replace(
                'pm.register_type("DepdFFunction",',
                '// pm.register_type("DepdFFunction",',
            )
            self.assertNotEqual(original, updated)
            adef_cpp.write_text(updated, encoding="utf-8")

            report = vc.run_config_verification(repo)
            self.assertFalse(report.passed)
            unreg = [f for f in report.findings if f.rule == "unregistered-classname"]
            self.assertGreaterEqual(len(unreg), 2)
            self.assertTrue(all("DepdFFunction" in f.message for f in unreg))

    def test_detects_fully_exp_drift_from_standalone_config(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            repo = _copy_minimal_repo(Path(td) / "repo")
            full_path = repo / "example" / "fully_exp.json"
            full = _read_json(full_path)

            # Mutate SDE's repair_policy on one experiment in fully_exp.json.
            mutated = False
            for exp in full["System"]["Experiment"]:
                if exp["Repository"]["algorithm_name"] == "SDE":
                    exp["Repository"]["Mutation"]["F"]["repair_policy"] = "clamp"
                    mutated = True
                    break
            self.assertTrue(mutated)
            _write_json(full_path, full)

            report = vc.run_config_verification(repo)
            self.assertFalse(report.passed)
            drifts = [f for f in report.findings if f.rule == "fully-exp-drift"]
            self.assertEqual(len(drifts), 1)
            self.assertIn("SDE", drifts[0].message)
            self.assertIn("repair_policy", drifts[0].json_path)
            self.assertIn("clamp", drifts[0].message)

    def test_detects_fully_exp_missing_algorithm_and_problem_mismatch(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            repo = _copy_minimal_repo(Path(td) / "repo")
            full_path = repo / "example" / "fully_exp.json"
            full = _read_json(full_path)

            # Drop all DEPD entries, drop one Sphere entry from jDE, duplicate one Rastrigin in SDE,
            # and rename one NSDE entry to an orphaned algorithm name.
            filtered = []
            dropped_jde_sphere = False
            duplicated_sde_rastrigin = False
            added_orphan = False
            for exp in full["System"]["Experiment"]:
                alg = exp["Repository"]["algorithm_name"]
                prob = exp["Repository"]["Problem"]["classname"]
                if alg == "DEPD":
                    continue
                if alg == "jDE" and prob == "Sphere" and not dropped_jde_sphere:
                    dropped_jde_sphere = True
                    continue
                filtered.append(exp)
                if alg == "SDE" and prob == "Rastrigin" and not duplicated_sde_rastrigin:
                    filtered.append(json.loads(json.dumps(exp)))
                    duplicated_sde_rastrigin = True
                if alg == "NSDE" and prob == "Sphere" and not added_orphan:
                    orphan = json.loads(json.dumps(exp))
                    orphan["Repository"]["algorithm_name"] = "OrphanAlgo"
                    filtered.append(orphan)
                    added_orphan = True
            self.assertTrue(dropped_jde_sphere)
            self.assertTrue(duplicated_sde_rastrigin)
            self.assertTrue(added_orphan)
            full["System"]["Experiment"] = filtered
            _write_json(full_path, full)

            report = vc.run_config_verification(repo)
            self.assertFalse(report.passed)
            rules = {f.rule for f in report.findings}
            self.assertIn("fully-exp-coverage", rules)
            self.assertIn("fully-exp-orphan", rules)
            self.assertIn("fully-exp-problem-matrix", rules)
            self.assertTrue(
                any("Duplicate problem 'Rastrigin'" in f.message for f in report.findings)
            )

    def test_detects_sade_alias_drift_and_config_json_drift(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            repo = _copy_minimal_repo(Path(td) / "repo")

            sade_path = repo / "example" / "SaDE.json"
            sade = _read_json(sade_path)
            sade["System"]["Experiment"][0]["Repository"]["Crossover"]["CR"]["ControlFunction"][
                "Function"
            ]["mean"]["mode"] = "sliding_window"
            _write_json(sade_path, sade)

            cfg_path = repo / "config.json"
            cfg = _read_json(cfg_path)
            cfg["System"]["Experiment"][0]["Repository"]["Mutation"]["F"]["ControlFunction"][
                "Function"
            ]["object"] = 0.7
            _write_json(cfg_path, cfg)

            report = vc.run_config_verification(repo)
            self.assertFalse(report.passed)
            rules = {f.rule for f in report.findings}
            self.assertIn("alias-drift", rules)
            self.assertIn("default-config-drift", rules)

    def test_detects_capacity_mismatches_for_all_capacity_fields(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            repo = _copy_minimal_repo(Path(td) / "repo")

            # 1. number_of_objects and number_of_functions mismatch in jDE.json
            jde_path = repo / "example" / "jDE.json"
            jde = _read_json(jde_path)
            jde_repo = jde["System"]["Experiment"][0]["Repository"]
            jde_repo["Mutation"]["F"]["ControlParameter"]["number_of_objects"] = 40
            jde_repo["Mutation"]["F"]["ControlFunction"]["number_of_functions"] = 60
            _write_json(jde_path, jde)

            # 2. storage_size mismatch in SaDE_2005.json
            sade_path = repo / "example" / "SaDE_2005.json"
            sade = _read_json(sade_path)
            sade["System"]["Experiment"][0]["Repository"]["Crossover"]["CR"]["ControlFunction"][
                "Function"
            ]["mean"]["object"]["storage_size"] = 2000
            _write_json(sade_path, sade)

            # 3. score_size and object_size mismatch in SaNSDE.json
            sansde_path = repo / "example" / "SaNSDE.json"
            sansde = _read_json(sansde_path)
            sansde_repo = sansde["System"]["Experiment"][0]["Repository"]
            sansde_repo["Mutation"]["F"]["ControlMechanism"]["ControlFunction"]["Function"][
                "object"
            ]["score_size"] = 1000
            sansde_repo["Crossover"]["CR"]["ControlFunction"]["Function"]["mean"]["object"][
                "object_size"
            ] = 1000
            _write_json(sansde_path, sansde)

            report = vc.run_config_verification(repo)
            self.assertFalse(report.passed)
            cap_findings = [f for f in report.findings if f.rule == "capacity-mismatch"]
            matched_fields = {f.json_path.rsplit(".", 1)[-1] for f in cap_findings}
            self.assertEqual(
                matched_fields,
                {
                    "number_of_objects",
                    "number_of_functions",
                    "storage_size",
                    "score_size",
                    "object_size",
                },
            )
            text_out = vc.render_text_report(report)
            self.assertIn("Verdict:  FAIL", text_out)
            self.assertIn("Remediation:", text_out)

    def test_detects_missing_required_capacity_field_and_invalid_json(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            repo = _copy_minimal_repo(Path(td) / "repo")

            sade_path = repo / "example" / "SaDE_2009.json"
            sade = _read_json(sade_path)
            del sade["System"]["Experiment"][0]["Repository"]["Crossover"]["CR"][
                "ControlFunction"
            ]["Function"]["mean"]["object"]["storage_size"]
            _write_json(sade_path, sade)

            bad_json = repo / "example" / "broken.json"
            bad_json.write_text("{ invalid json", encoding="utf-8")

            report = vc.run_config_verification(repo)
            self.assertFalse(report.passed)
            rules = {f.rule for f in report.findings}
            self.assertIn("capacity-mismatch", rules)
            self.assertIn("json-parse", rules)

            # Subprocess exits 1 on validation failure.
            proc = subprocess.run(
                [
                    sys.executable,
                    "-B",
                    str(REPO_ROOT / "scripts" / "verify_configs.py"),
                    "--repo",
                    str(repo),
                ],
                check=False,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            self.assertEqual(proc.returncode, 1, proc.stdout + proc.stderr)


if __name__ == "__main__":
    unittest.main()
