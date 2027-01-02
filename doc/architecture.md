# ADEF Project Architecture Map

Compact, searchable reference indexing ADEF's directory layout, core evolutionary flow, built-in adaptive DE algorithms, component registration touchpoints, test suites, and verification/CI entry points.

For in-depth class design and UML diagrams, see [documentation.md](documentation.md). For paper citations and algorithm notes, see [algorithms.md](algorithms.md). Public API contracts and JSON schemas live directly in the header files under [`include/`](../include).

---

## 1. Repository Layout

| Path | Contents |
| --- | --- |
| [`include/`](../include) | 125 public C++17 headers: core orchestration, DE operators, `cm/` parameter-control subsystem, `problem/` benchmarks, `util/math_tool.h`, and top-level entry [`include/adef.h`](../include/adef.h). |
| [`src/`](../src) | 56 C++ implementation files plus [`src/CMakeLists.txt`](../src/CMakeLists.txt), including [`src/main.cpp`](../src/main.cpp) and Prototype registration in [`src/adef.cpp`](../src/adef.cpp). |
| [`test/`](../test) | 21 C++ test suites registered via CTest and 3 Python `unittest` suites ([`test_verify_configs.py`](../test/test_verify_configs.py), [`test_verify_local.py`](../test/test_verify_local.py), [`test_verify_parity.py`](../test/test_verify_parity.py)). |
| [`example/`](../example) | 11 JSON algorithm configurations (`DEPD`, `NSDE`, `SaDE`, `SaDE_2005`, `SaDE_2009`, `SaNSDE`, `jDE`, `ISADE`, `SDE`, `rand1bin_F0.5CR0.5`, and multi-algorithm `fully_exp`). |
| [`scripts/`](../scripts) | [`verify_local.py`](../scripts/verify_local.py) (unified local build/test/config/parity runner), [`verify_configs.py`](../scripts/verify_configs.py) (JSON configuration & registry consistency checker), and [`verify_parity.py`](../scripts/verify_parity.py) (bit-for-bit numerical & RNG parity checker). |
| [`doc/`](../doc) | Architecture map (`architecture.md`), supported algorithms ([`algorithms.md`](algorithms.md)), detailed documentation ([`documentation.md`](documentation.md)), and UML diagrams. |
| [`.github/`](../.github) | CI workflows ([`cmake-multi-platform.yml`](../.github/workflows/cmake-multi-platform.yml), [`parity-check.yml`](../.github/workflows/parity-check.yml)) and [`PULL_REQUEST_TEMPLATE.md`](../.github/PULL_REQUEST_TEMPLATE.md). |
| [`thirdparty/json/`](../thirdparty/json) | Vendored [nlohmann/json](https://github.com/nlohmann/json) (`json.hpp`), included as `SYSTEM` headers. |
| [`CMakeLists.txt`](../CMakeLists.txt) | Root build policy (`adef_apply_target_policy`), sanitizer options, `adef` executable, and `adef_add_cpp_test(...)` CTest registrations. |
| [`CMakePresets.json`](../CMakePresets.json) | Standardized configure/build/test/workflow presets (`release`, `debug`, `debug-asan-ubsan`, and `ninja-*` variants). |
| [`config.json`](../config.json) | Default executable configuration (`rand1bin_F0.5CR0.5` on `Sphere` with `seed: 0`). |

---

## 2. Core Subsystems & Evolutionary Flow

### Execution & Per-Generation Lifecycle

```mermaid
flowchart TD
    Entry["main() -> adef::init_adef()"] --> Setup["PrototypeManager::register_type() + Configuration"]
    Setup --> Sys["System::run()"]
    Sys --> Exp["Experiment::run() (per run: clone Repository, derive Random, init)"]
    Exp --> Gen0["Generation 0: Initializer -> Evaluator(population) -> Statistics"]
    Gen0 --> Loop{"generation <= max_generation and !is_evolve_success"}
    Loop -- "Yes" --> Mut["DEReproduction (ReadOnlyPopulationScope) -> DEMutation (prepare_generation, sample vectors, prepare_individual, generate F)"]
    Mut --> Cross["DECrossover (prepare_generation, prepare_individual, generate CR) -> Repair"]
    Cross --> Eval["Evaluator::evaluate(offspring) -> Statistics::post_reproduction_statistic()"]
    Eval --> Sel["DEEnvironmentalSelection (per individual: f/cr select(), greedy parent vs offspring)"]
    Sel --> Cons["Repository::consolidate_control_mechanisms() (PostSelection updates + Function::consolidate)"]
    Cons --> Stat["Statistics::take_statistics()"]
    Stat --> Loop
    Loop -- "No" --> Out["ExperimentalStatistics & SystemStatistics CSV output"]
```

Key runtime invariants:
- `Experiment::run()` clones the prototype `Repository` per run, derives an independent per-run PRNG stream via `Random::derive(run_index)`, and calls `Repository::init(run_random)`.
- `DEMutation::init()` and `DECrossover::init()` store `f` / `cr` mechanisms in `Repository::parameters()` and register them with `Repository::register_control_mechanism(...)`.
- `DEReproduction::reproduce()` and `Repository::consolidate_control_mechanisms()` enter `Repository::ReadOnlyPopulationScope` so generation-scoped fitness summaries (`Repository::population_fitness_summary()`) are cached safely while parents are immutable.
- Parameter-control updates execute in two explicit phases: pre-reproduction (`prepare_generation()` / `prepare_individual()`) before `generate()`, and post-selection (`select()` per individual during `DEEnvironmentalSelection`, then `consolidate()` once after all `select()` calls finish).

### Subsystem Index

| Subsystem | Primary Classes & Entry Points | Headers / Sources | Details |
| --- | --- | --- | --- |
| **CLI & Registration** | `init_adef()`, `register_type()` | [`include/adef.h`](../include/adef.h), [`src/adef.cpp`](../src/adef.cpp), [`src/main.cpp`](../src/main.cpp) | Entry point; registers all built-in `Prototype` types. |
| **Configuration & Reflection** | `Prototype`, `PrototypeManager`, `Configuration`, `ConfigurationBuilder` / `JsonConfigurationBuilder`, `ConfigurationData` / `JsonConfigurationData` | [`include/Prototype.h`](../include/Prototype.h), [`include/PrototypeManager.h`](../include/PrototypeManager.h), [`include/Configuration.h`](../include/Configuration.h), [`src/PrototypeManager.cpp`](../src/PrototypeManager.cpp), [`src/Configuration.cpp`](../src/Configuration.cpp), [`src/JsonConfigurationBuilder.cpp`](../src/JsonConfigurationBuilder.cpp) | [Prototype](documentation.md#prototype), [Configuration](documentation.md#configuration). Direct C++ construction via constructors / `Config` structs / setters also works without JSON. |
| **Orchestration & State** | `System`, `SystemStatistics`, `Experiment`, `ExperimentalStatistics`, `Repository`, `Evolution`, `EvolutionaryState`, `Parameters`, `Statistics` | [`include/System.h`](../include/System.h), [`include/Experiment.h`](../include/Experiment.h), [`include/Repository.h`](../include/Repository.h), [`include/Evolution.h`](../include/Evolution.h), [`include/Parameters.h`](../include/Parameters.h), [`include/Statistics.h`](../include/Statistics.h) (+ matching `src/*.cpp`) | [System, Experiment, and Repository](documentation.md#system-experiment-and-repository), [Evolutionary flow](documentation.md#evolutionary-flow). |
| **PRNG** | `Random` (`Mt19937Random`), `EngineRandom<E>`, `Mt19937_64Random`, `MinstdRandRandom` | [`include/Random.h`](../include/Random.h), [`src/Random.cpp`](../src/Random.cpp) | Polymorphic URBG with deterministic per-run derivation (`derive()`), `uniform_int()`, `uniform_index()`, and `sample_exclusive_indices()`. |
| **Population & DE Operators** | `Population`, `Individual`, `Initializer`, `Evaluator`, `DEReproduction`, `DEMutation`, `DEVariantX` / `DERand`, `DEVariantY`, `DECrossover`, `DEVariantZ` / `DEBinomial`, `ReflectiveRepair`, `BoundedRepair`, `DEEnvironmentalSelection` | [`include/Population.h`](../include/Population.h), [`include/Individual.h`](../include/Individual.h), [`include/DEReproduction.h`](../include/DEReproduction.h), [`include/DEMutation.h`](../include/DEMutation.h), [`include/DECrossover.h`](../include/DECrossover.h), [`include/Repair.h`](../include/Repair.h), [`include/DEEnvironmentalSelection.h`](../include/DEEnvironmentalSelection.h) (+ matching `src/*.cpp`) | Base classes: `Reproduction`, `Mutation`, `Crossover`, `Repair`, `EnvironmentalSelection`. |
| **Control Mechanisms** | `BaseControlMechanism`, `ControlMechanism<T>`, `IndirectControlMechanism<T>`, `SadeCrControlMechanism`, `SdeFControlMechanism`, `ParameterRepairPolicy` | [`include/cm/cm.h`](../include/cm/cm.h), [`include/cm/BaseControlMechanism.h`](../include/cm/BaseControlMechanism.h), [`include/cm/ControlMechanism.h`](../include/cm/ControlMechanism.h), [`include/cm/IndirectControlMechanism.h`](../include/cm/IndirectControlMechanism.h), [`include/cm/SadeCrControlMechanism.h`](../include/cm/SadeCrControlMechanism.h), [`include/cm/SdeFControlMechanism.h`](../include/cm/SdeFControlMechanism.h), [`include/cm/ParameterRepairPolicy.h`](../include/cm/ParameterRepairPolicy.h) (+ `src/cm/*.cpp`) | [ControlMechanism](documentation.md#controlmechanism). Repair policies: `resample`, `clamp`, `fractional`, `reflect`, and asymmetric `{lower, upper}`. |
| **Control Range & Parameter** | `ControlRange<T>`, `BaseControlParameter`, `ControlParameter<T>`, `SingleControlParameter<T>`, `MultipleControlParameter<T>` | [`include/cm/cr/ControlRange.h`](../include/cm/cr/ControlRange.h), [`include/cm/cp/`](../include/cm/cp) | [ControlRange](documentation.md#controlrange), [ControlParameter](documentation.md#controlparameter). Supports bounded, half-open, and unbounded finite ranges. |
| **Control Function & Selection** | `ControlFunction`, `SingleControlFunction`, `MultipleControlFunction`, `ControlSelection`, `NonInfoControlSelection`, `AllOffspringControlSelection<T>`, `BetterOffspringControlSelection<T>` | [`include/cm/cf/`](../include/cm/cf), [`src/cm/cf/`](../src/cm/cf), [`include/cm/cs/`](../include/cm/cs), [`src/cm/cs/`](../src/cm/cs) | [ControlFunction](documentation.md#controlfunction), [ControlSelection](documentation.md#controlselection). |
| **Control Updates** | `ControlUpdate` (`UpdatePhase`, `UpdateScope`): `MinFitnessControlUpdate`, `MaxFitnessControlUpdate`, `AverageFitnessControlUpdate`, `BestFitnessControlUpdate` (`PreReproduction` / `Generation`); `CurrentFitnessControlUpdate`, `SdeFControlUpdate` (`PreReproduction` / `Individual`); `GenerationControlUpdate` (`PostSelection` / `Generation`) | [`include/cm/cu/`](../include/cm/cu), [`src/cm/cu/`](../src/cm/cu) | [ControlUpdate](documentation.md#controlupdate). |
| **Function Tree & Scoring** | Core: `BaseFunction`, `Function<T>`, `GatherInfoFunction<T>`, `ScoredFunction<T>`, `MemoryRetention` (`Reset` / `Rolling`). Leaf & distributions: `ConstantFunction`, `VariableFunction`, `UniformDisFunction`, `NormalDisFunction`, `CauchyDisFunction`. Composites & memory: `RandomSelectionFunction`, `RouletteWheelSelectionFunction`, `LearningPeriodFunction` (`fixed_period` / `sliding_window`), `MedianFunction`, `WeightedAverageFunction`. Generalized & legacy aliases: `ExtremumRatioFunction` (`DepdFFunction`), `FitnessGuidedFunction` (`IsadeFFunction`, `IsadeCrFunction`), `DifferentialCombinationFunction` (`SdeFFunction`), `ProbabilisticSwitchFunction` (legacy: `JdeFFunction`, `JdeCrFunction`). Scoring: `ScoringFunction`, `SuccessScoringFunction`, `ImprovedPercentageScoringFunction`. | [`include/cm/cf/func/`](../include/cm/cf/func), [`src/cm/cf/func/`](../src/cm/cf/func) | [Function](documentation.md#function). Prefer generalized functions (`ExtremumRatioFunction`, `FitnessGuidedFunction`, `DifferentialCombinationFunction`, `ProbabilisticSwitchFunction`) for new configs. |
| **Benchmark Problems** | `Problem` (`ProblemKind::MIN` / `MAX` direction helpers) + 28 classical benchmarks (`Sphere`, `Rastrigin`, `Rosenbrock`, `Ackley`, `Griewank`, `QuarticFunctionWithNoise`, etc.) | [`include/Problem.h`](../include/Problem.h), [`src/Problem.cpp`](../src/Problem.cpp), [`include/problem/problem.h`](../include/problem/problem.h), [`include/problem/basic/`](../include/problem/basic), [`src/problem/basic/QuarticFunctionWithNoise.cpp`](../src/problem/basic/QuarticFunctionWithNoise.cpp) | 27 basic problems are header-only; `QuarticFunctionWithNoise` has a `.cpp` file. |

---

## 3. Algorithm-to-Code Mapping

All built-in single-algorithm configs use `DEReproduction`, `DEMutation` (`DERand` + `DEVariantY` with 1 difference vector), `DECrossover` (`DEBinomial`), `ReflectiveRepair`, and `DEEnvironmentalSelection`, differing primarily in their `F` and `CR` `ControlMechanism` graphs.

| Algorithm | Config File(s) | `F` Control Components | `CR` Control Components | Relevant Test Targets |
| --- | --- | --- | --- | --- |
| **Baseline (`rand/1/bin`)** | [`config.json`](../config.json), [`example/rand1bin_F0.5CR0.5.json`](../example/rand1bin_F0.5CR0.5.json) | `RealControlMechanism` + `RealSingleControlParameter` + `RealConstantFunction` (`0.5`) | `RealControlMechanism` + `RealSingleControlParameter` + `RealConstantFunction` (`0.5`) | `adef_default_config`, `test_adaptive_de_integration` |
| **DEPD** | [`example/DEPD.json`](../example/DEPD.json) | `DepdFFunction` (extends `ExtremumRatioFunction`) + `MinFitnessControlUpdate` + `MaxFitnessControlUpdate` | `RealConstantFunction` (`0.5`) | `test_adaptive_de_integration`, `test_adaptive_de_bugfixes`, `test_control_update`, `test_generalized_functions` |
| **NSDE** | [`example/NSDE.json`](../example/NSDE.json) | `RealIndirectControlMechanism` (unbounded `RealControlRange`) -> `RealControlControlMechanism` + `RealControlRandomSelectionFunction` (`RealNormalDisFunction(0.5, 0.5)`, `RealCauchyDisFunction(0.0, 1.0)`) | `RealUniformDisFunction(0.0, 1.0)` | `test_adaptive_de_integration`, `test_control_mechanism`, `test_cm_init_and_sdef_update`, `test_learning_period_floor_and_control_range` |
| **SaDE_2005** (alias **SaDE**) | [`example/SaDE_2005.json`](../example/SaDE_2005.json), [`example/SaDE.json`](../example/SaDE.json) | `RealNormalDisFunction(0.5, 0.3)` on half-open `(0.0, 2.0]` | `SadeCrControlMechanism` + `RealNormalDisFunction` (mean: `RealLearningPeriodFunction` [`fixed_period`, `LP=50`] -> `RealMedianFunction`, stddev: `0.1`) + `RealBetterOffspringControlSelection` + `GenerationControlUpdate` | `test_adaptive_de_integration`, `test_adaptive_de_bugfixes`, `test_control_mechanism`, `test_generation_control_update`, `test_learning_period_floor_and_control_range`, `test_memory_retention`, `test_two_phase_update_lifecycle` |
| **SaDE_2009** | [`example/SaDE_2009.json`](../example/SaDE_2009.json) | Same as `SaDE_2005` (`(0.0, 2.0]`) | Same as `SaDE_2005` with `RealLearningPeriodFunction` `"mode": "sliding_window"` (`LP=50`) | `test_adaptive_de_integration`, `test_learning_period_floor_and_control_range`, `test_two_phase_update_lifecycle` |
| **SaNSDE** | [`example/SaNSDE.json`](../example/SaNSDE.json) | `RealIndirectControlMechanism` (unbounded `RealControlRange`) -> `RealControlControlMechanism` + `RealControlLearningPeriodFunction` (`LP=50`) -> `RealControlRouletteWheelSelectionFunction` (`SuccessScoringFunction`, Normal `(0.5, 0.3)` / Cauchy `(0.0, 1.0)`) + `RealControlAllOffspringControlSelection` + `GenerationControlUpdate` | `SadeCrControlMechanism` + `RealNormalDisFunction` (mean: `RealLearningPeriodFunction` -> `WeightedAverageFunction` + `ImprovedPercentageScoringFunction`, stddev: `0.1`) + `RealBetterOffspringControlSelection` + `GenerationControlUpdate` | `test_adaptive_de_integration`, `test_adaptive_de_bugfixes`, `test_control_selection`, `test_roulette_wheel_selection`, `test_learning_period_floor_and_control_range`, `test_memory_retention`, `test_two_phase_update_lifecycle` |
| **jDE** | [`example/jDE.json`](../example/jDE.json) | `MultipleControlFunction` + `JdeFFunction` + `RealBetterOffspringControlSelection` | `MultipleControlFunction` + `JdeCrFunction` + `RealBetterOffspringControlSelection` | `test_adaptive_de_integration`, `test_adaptive_de_bugfixes`, `test_generalized_functions` |
| **ISADE** | [`example/ISADE.json`](../example/ISADE.json) | `MultipleControlFunction` + `IsadeFFunction` (extends `FitnessGuidedFunction`) + `RealBetterOffspringControlSelection` + `MinFitnessControlUpdate` / `AverageFitnessControlUpdate` / `CurrentFitnessControlUpdate` | `MultipleControlFunction` + `IsadeCrFunction` (extends `FitnessGuidedFunction`) + same selection & updates | `test_adaptive_de_integration`, `test_adaptive_de_bugfixes`, `test_control_update`, `test_generalized_functions`, `test_problem_kind` |
| **SDE** | [`example/SDE.json`](../example/SDE.json) | `SdeFControlMechanism` (`repair_policy: "fractional"`, parent-generation snapshot) + `RealMultipleControlParameter` (deferred `initial_value`: `RealNormalDisFunction(0.5, 0.15)`) + `MultipleControlFunction` + `SdeFFunction` (extends `DifferentialCombinationFunction`) + `SdeFControlUpdate` | `RealNormalDisFunction(0.5, 0.15)` | `test_adaptive_de_integration`, `test_adaptive_de_bugfixes`, `test_cm_init_and_sdef_update`, `test_control_mechanism`, `test_control_update`, `test_parameter_repair_policy`, `test_generalized_functions`, `test_two_phase_update_lifecycle` |

> **Note**: [`example/fully_exp.json`](../example/fully_exp.json) bundles multiple algorithms into a single experiment suite and is intentionally excluded from `scripts/verify_parity.py`'s single-algorithm parity matrix.

### Complete Test Suite Index

**CTest entries (22 total in [`CMakeLists.txt`](../CMakeLists.txt))**:
- **Executable smoke test**: `adef_default_config` (runs `adef -file config.json`).
- **Algorithms & integration**: `test_adaptive_de_integration`, `test_adaptive_de_bugfixes`.
- **ControlMechanism & lifecycle**: `test_control_mechanism`, `test_control_selection` (`NEEDS_SOURCE_DIR`), `test_control_update`, `test_generation_control_update`, `test_cm_init_and_sdef_update`, `test_two_phase_update_lifecycle`, `test_parameter_repair_policy` (`NEEDS_SOURCE_DIR`).
- **Functions & memory**: `test_generalized_functions`, `test_learning_period_floor_and_control_range`, `test_memory_retention`, `test_roulette_wheel_selection`.
- **Core, RNG, Problem & Statistics**: `test_parameters`, `test_random` (`NEEDS_SOURCE_DIR`), `test_problem_kind` (`NEEDS_SOURCE_DIR`), `test_statistics`, `test_system_statistics_ordering`.
- **Direct C++ initialization**: `test_direct_init_foundations`, `test_direct_init_cm_and_functions`, `test_direct_init_orchestration` (`NEEDS_SOURCE_DIR`).

**Python `unittest` suites (3 total under `test/`)**:
- [`test/test_verify_configs.py`](../test/test_verify_configs.py): unit tests for `scripts/verify_configs.py` registry parsing, capacity checks, and cross-file drift detection.
- [`test/test_verify_local.py`](../test/test_verify_local.py): unit tests for `scripts/verify_local.py` CLI parsing, preset resolution, stage orchestration, and reporting.
- [`test/test_verify_parity.py`](../test/test_verify_parity.py): unit tests for `scripts/verify_parity.py` config discovery, `Parity-Allow-Changed` parsing, CSV diffing, and verdict evaluation.

---

## 4. Extension & Registration Checklist

| Adding... | Exact Files & Touchpoints |
| --- | --- |
| **Core or DE Operator `Prototype`** | 1. Add header under [`include/`](../include) (derive from `Prototype`, implement `setup()`, `clone()`, `clone_impl()`, and direct C++ constructors/setters as appropriate).<br>2. If not header-only, add `.cpp` under [`src/`](../src) and append it to `root_src` in [`src/CMakeLists.txt`](../src/CMakeLists.txt).<br>3. Include the header and call `pm.register_type(...)` inside `register_core_types()` or `register_evolution_types()` in [`src/adef.cpp`](../src/adef.cpp).<br>4. Add tests under [`test/`](../test) and register them in [`CMakeLists.txt`](../CMakeLists.txt). |
| **`ControlMechanism` / `ControlUpdate` / `ControlSelection` / `Function` / `ScoringFunction`** | 1. Add header under [`include/cm/`](../include/cm) (`cm/`, `cf/`, `cs/`, `cu/`, `cf/func/`, or `cf/func/sf/`) and include it in [`include/cm/cm.h`](../include/cm/cm.h).<br>2. If not header-only, add `.cpp` under the matching [`src/cm/`](../src/cm) subdirectory and append it to `cm_src`, `cf_src`, `cs_src`, `cu_src`, or `func_src` in [`src/CMakeLists.txt`](../src/CMakeLists.txt).<br>3. Register all concrete / template-alias class names inside `register_control_mechanism_types()` in [`src/adef.cpp`](../src/adef.cpp).<br>4. Add unit/lifecycle tests under [`test/`](../test) and register via `adef_add_cpp_test(...)` in [`CMakeLists.txt`](../CMakeLists.txt). |
| **`Problem`** | 1. Add header under [`include/problem/basic/`](../include/problem/basic) (deriving from `Problem` and passing the display name to `Problem("...")`) and include it in [`include/problem/problem.h`](../include/problem/problem.h).<br>2. If not header-only, add `.cpp` under `src/problem/basic/` and append it to `problem_src` in [`src/CMakeLists.txt`](../src/CMakeLists.txt).<br>3. Register the class name in `register_problem_types()` in [`src/adef.cpp`](../src/adef.cpp).<br>4. Cover default/direct initialization and behavior in [`test/test_direct_init_foundations.cpp`](../test/test_direct_init_foundations.cpp) (and [`test/test_problem_kind.cpp`](../test/test_problem_kind.cpp) if relevant). `scripts/verify_parity.py` auto-discovers `Problem::name()` from headers/sources and `src/adef.cpp`. |
| **Adaptive DE Algorithm** | 1. Compose existing or newly registered `ControlMechanism` / `Function` / `ControlSelection` / `ControlUpdate` components.<br>2. Add a single-algorithm config `example/<Algorithm>.json` (auto-discovered by `scripts/verify_parity.py`).<br>3. Add matching experiments for the algorithm to [`example/fully_exp.json`](../example/fully_exp.json) covering the shared benchmark problem matrix, and run `python3 scripts/verify_configs.py` to verify registry, capacity, and cross-file alignment.<br>4. Document references/config in [`doc/algorithms.md`](algorithms.md) and update the table in [`doc/architecture.md`](architecture.md).<br>5. Add a deterministic integration case in [`test/test_adaptive_de_integration.cpp`](../test/test_adaptive_de_integration.cpp). |
| **C++ Test Target** | 1. Create `test/<test_name>.cpp`.<br>2. Add one line in [`CMakeLists.txt`](../CMakeLists.txt): `adef_add_cpp_test(<test_name> [NEEDS_SOURCE_DIR] [TIMEOUT <sec>])`. This automatically applies C++17, `/W4` or `-Wall -Wextra -Wpedantic`, `ADEF_WARNINGS_AS_ERRORS`, sanitizer flags, output directory, and `ADEF_DEFAULT_TEST_TIMEOUT` (`120` s default). |

---

## 5. Verification & CI Entry Points

### Standardized CMake Presets ([`CMakePresets.json`](../CMakePresets.json))

Requires CMake >= 4.4 for `--preset` / `--workflow` (manual `cmake -B build` remains compatible with CMake >= 3.15). Personal overrides go in git-ignored `CMakeUserPresets.json`.

- Standard presets: `release`, `debug`, `debug-asan-ubsan` (non-MSVC GCC/Clang static build).
- Ninja presets: `ninja-release`, `ninja-debug`, `ninja-debug-asan-ubsan`.
- Single-command workflow: `cmake --workflow --preset release` (or `ninja-release`, `debug-asan-ubsan`, etc.).

### Unified Local Verification ([`scripts/verify_local.py`](../scripts/verify_local.py))

Runs out-of-source in an isolated temporary directory without modifying git state, tracked files, or existing `build/` folders:

- **Full pre-PR gate** (configure + build + CTest + Python `unittest` + `verify_configs.py` + `verify_parity.py --working-tree`):
  ```sh
  python3 scripts/verify_local.py
  ```
- **Fast iteration** (skips parity; still runs config consistency check):
  ```sh
  python3 scripts/verify_local.py --quick
  ```
- **Common flags**: `--preset <name>`, `--generator Ninja`, `--compiler clang++`, `--warnings-as-errors`, `--shared`, `--allow-changed <ids|all>`, `--markdown-out <path>`, `--json-out <path>`.

### Standalone Configuration & Registry Consistency Check ([`scripts/verify_configs.py`](../scripts/verify_configs.py))

Validates `config.json` and all `example/*.json` (including `example/fully_exp.json`) against active `PrototypeManager` registrations in `src/adef.cpp`, enforces `population_size` and `learning_period` capacity alignment (`number_of_objects`, `number_of_functions`, `storage_size`, `score_size`, `object_size`), and detects drift between `example/fully_exp.json`, standalone `example/<Algorithm>.json`, `example/SaDE.json`, and `config.json`.

### Standalone Parity Verification ([`scripts/verify_parity.py`](../scripts/verify_parity.py))

Builds `merge-base` and `HEAD` (or `--working-tree`) under the same OS/compiler/STL, runs `config.json` and all `example/*.json` (excluding `example/fully_exp.json`) across `Sphere` and `Rastrigin` (`runs=3`, `max_generations=1000`, deterministic seeds), and compares all per-run and summary CSVs byte-for-byte.

### GitHub Actions CI Workflows

| Workflow | Trigger | What It Verifies |
| --- | --- | --- |
| [`.github/workflows/cmake-multi-platform.yml`](../.github/workflows/cmake-multi-platform.yml) | `push` and `pull_request` to `develop` | Release matrix across `ubuntu-latest` (`g++`, `clang++`), `macos-latest` (`clang++`), and `windows-latest` (`cl`) for both `BUILD_SHARED_LIBS=OFF` and `ON` with `-DADEF_WARNINGS_AS_ERRORS=ON` (configure, build, CTest, `cmake --install`), Ubuntu `Debug` ASan/UBSan (`clang++` and `g++`, `detect_leaks=1:halt_on_error=1`), plus `config-and-scripts` (`scripts/verify_configs.py` and Python `unittest`). |
| [`.github/workflows/parity-check.yml`](../.github/workflows/parity-check.yml) | `pull_request` to `develop` and `workflow_dispatch` | Runs `python3 -m unittest discover -s test -p "test_*.py" -v` and `python3 scripts/verify_parity.py --compiler g++ --build-type Release`, parses `Parity-Allow-Changed:` from the PR description, publishes the per-algorithm `BIT-EXACT` vs. `CHANGED` summary, and uploads report artifacts. |
