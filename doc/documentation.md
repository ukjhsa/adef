# ADEF Documentation
The documentation consists of many parts, and each part follows section **Description**, **Diagram**, **Usage**, and **Design issue**. Description explains the meaning of entire hierarchy. Diagram illuminates the inheritance relations or workflow. Usage demonstrates how to use its operations and gives examples. Design issue describes what problems meet and the reason to use.

=

Table of contents:
- [Prototype](#prototype)
- [PrototypeManager](#prototypemanager)
- [Configuration](#configuration)
- [System, Experiment, and Repository](#system-experiment-and-repository)
- [EvolutionaryState](#evolutionarystate)
- [Evolutionary flow](#evolutionary-flow)
- [ControlMechanism](#controlmechanism)
    - [ControlRange](#controlrange)
    - [ControlParameter](#controlparameter)
    - [ControlSelection](#controlselection)
    - [ControlUpdate](#controlupdate)
    - [ControlFunction](#controlfunction)
- [Function](#function)

=

## Prototype
Header: [`include/Prototype.h`](../include/Prototype.h)
##### Description
All classes supported the following feature are derived from `Prototype`:
- change the implementation class by class name on the configuration file.
- configure its internal states on the configuration file.

See also `PrototypeManager`.

##### Diagram
See [`include/Prototype.h`](../include/Prototype.h) and derived class headers under [`include/`](../include).

##### Usage
If a class `A` derived from `Prototype`, it must implements three functions:

1. `setup(...)` to specify how to configure its internal states.
2. `clone()` and 
3. private function `clone_impl()` to support the virtual copy constructor.

```cpp
class A : public Prototype
{
public:
    std::shared_ptr<A> clone() const
    {
        return std::dynamic_pointer_cast<A>(clone_impl());
    }
    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        // configure the internal states.
    }
private:
    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<A>(*this);
    }
};
```

Classes which can change the implementation class by class name must be registered to `PrototypeManager`. (see usage of `PrototypeManager`)

##### Design issue
To change the implementation class by class name
- classes must be derived from the common base class.
- ADEF must has the support of Reflection. (see `PrototypeManager`)

Why `setup(...)` accept parameter `PrototypeManager`?
- It is trivial that `Configuration` is used to configure.
- The class name used to change the implementation class is also a part of the configuration data, therefore it exists to configured.

The use of virtual copy constructor
- If we want to copy an individual but we just have its `Prototype` type, we can call `clone()` to do it.

## PrototypeManager
Header: [`include/PrototypeManager.h`](../include/PrototypeManager.h)
##### Description
`PrototypeManager` implements the simple mechanism of [Reflection](https://en.wikipedia.org/wiki/Reflection_(computer_programming)). It takes the pair of class name as key and class instance as value.

##### Diagram
It contains member data of the map of class name to class instance derived from `Prototype`.

##### Usage
How to register the class `A`?
- `A` have to derive from `Prototype`.
- The use of `register_type(...)` in function `adef::register_type(...)` inside `adef::init_adef(...)`.
    - Suppose the name to register is `A_name` and the instance to register is the call of default constructor. See the documentation of `std::make_shared` if you want to use the custom constructor.

```cpp
pm.register_type("A_name", std::make_shared<A>());
```

How to return the cloned class `A`?
- The use of `make_type(...)` by name, for example, `A_name`.

Some helpful global functions:
- `adef::make_and_setup_type(config, pm)` to get the class name from configuration, then do `make_type(...)` and call `setup(...)` of returning class.
- `adef::make_and_setup_type(name, config, pm)` to get configuration of `name` then do `adef::make_and_setup_type(config, pm)`.

##### Design issue
The mechanism of Reflection
- In order to change the implementation class by class name, there must has a storage that can get the instance by its name.

## Configuration
Header: [`include/Configuration.h`](../include/Configuration.h)
##### Description
`Configuration` provides interfaces to access the configuration data.

There are three kinds of the configuration data:
- object : consists of members.
    - member: name-value pair. name is `std::string` and value is value accessed by name.
- array : consists of elements.
    - element: value accessed through the ordered index.
- value : can be a null, `true`, `false`, `std::string`, number (including `int`, `unsigned int`, and `double`), object or array.

##### Diagram
![configuration](adef__ConfigurationDiagram.png)

It has member data:
- `ConfigurationData`: base class to store the configuration data.
- `ConfigurationBuilder`: base class to create `ConfigurationData`.

If the configuration file is written in [JSON](http://www.json.org/), then it use `JsonConfigurationBuilder` to create `JsonConfigurationData` in function `load_config(...)`.

##### Usage
The configuration format of each class is documented in its header under [`include/`](../include).

Operations:
- `load_config(...)` to load the configuration data from the file.
- `is_xxxxx()` to check whether the configuration data belongs to `xxxxx`.
- `get_config(name)` and `get_xxxxx_value(name)` are the use of object.
- `get_config(index)`, `get_array_size()`and `get_xxxxx_value(index)` are the use of array.
- `get_xxxxx_value()` and `get_value<xxxxx>()` are the use of value.

##### Design issue
Why the base class `ConfigurationData` and `ConfigurationBuilder` exist, are they just JSON?
- For the extension of XML or other formats in the future. i.e., `XmlConfigurationData` is designed to derive from `ConfigurationData` and created by `XmlConfigurationBuilder`.

The design of interface
- They may not complete for other formats.

## System, Experiment, and Repository
- `System`: [`include/System.h`](../include/System.h)
- `Experiment`: [`include/Experiment.h`](../include/Experiment.h)
- `Repository`: [`include/Repository.h`](../include/Repository.h)

##### Description
`System` is the architectural facade of ADEF and it provides a simple interface `System::run()` to use.

Each execution has a variety of experiments, and each experiment contains the number of runs and informations of the algorithm. That is, `System` has many `Experiment`, each `Experiment` has one `Repository`, and `Repository` has total evolutionary states. (see `EvolutionaryState`)

##### Diagram
![image](adef__SystemLevelDiagram.png)

`System` has member data:
- The name of the current execution.
- `SystemStatistics`: the statistics of total experiments.
- `Experiment`: the experiment.
    - The name of the experiment.
    - The number of runs.
    - `ExperimentalStatistics`: the statistics of total runs.
    - `Repository`: informations of the algorithm.
        - The name of the current algorithm.
        - `Evolution`: the evolutionary flow. (see Evolutionary flow)
        - `Problem`: the problem to be solved.
        - `Statistics`: the statistics of total generations in a run.
        - `Parameters`: the parameters storage.
        - `Initializer`: to initialize population.
        - `Evaluator`: to evaluate the objectives of individuals.
        - `Population`
            - population: the parents of each generation and the population survived to the next generation.
            - offpsring: the offspring of each generation.
        - `Individual`: contains decision variables, objective values, and fitness value.
        - `Reproduction`: The process of reproduction.
        - `EnvironmentalSelection`: The process of environmental selection.
        - `Mutation`: The process of mutation.
        - `Crossover`: The process of crossover.
        - `Repair`: The process of repairing invalid individuals.

##### Usage
Users call `System::run()` to execute and it uses `Experiment::run()` inside to start the evolution according to `Evolution::evolve(...)`.

The statistics
- best, worst, mean, standard deviation, and success performance. See `SystemStatistics`.
- FEs, error, and best fitness on each experiment. See `ExperimentalStatistics`.
- fitness so far, and items on each run. See `Statistics`.

Optimization direction (`Problem::ProblemKind`: `MIN` / `MAX`)
- `Problem` parses optional JSON field `"kind"` (`"min"` [default when omitted or `null`] or `"max"`; invalid types or unknown values throw `std::domain_error` without mutating prior state) and exposes `Problem::problem_type()` along with direction-aware comparison and optimality helpers (`is_better()`, `is_better_or_equal()`, `improvement()`, `worst_fitness()`, `is_optimal_reached()`, `error_to_optimal()`).
- **Per-run statistics & termination (`Statistics`, `Evolution`)**:
  - `Statistics::init()` initializes `best_fitness_so_far()` to `std::numeric_limits<double>::max()` for `MIN` and `std::numeric_limits<double>::lowest()` for `MAX`, and resets observed-fitness tracking.
  - `Statistics::take_statistics()` and `Statistics::update_best_fitness_so_far()` track the generation best and best-so-far according to `Problem::problem_type()` (minimum for `MIN`, maximum for `MAX`).
  - `Statistics::is_evolve_success()` returns `false` before any fitness has been recorded, and otherwise checks `best_fitness_so_far < optimal || |best_fitness_so_far - optimal| < success_error` for `MIN` and `best_fitness_so_far > optimal || |best_fitness_so_far - optimal| < success_error` for `MAX`.
  - `Statistics::evolve_error()` returns `0.0` on success and the non-negative gap to `optimal_solution()` otherwise (`best_fitness_so_far - optimal` for `MIN`, `optimal - best_fitness_so_far` for `MAX`).
- **System-level summary aggregation (`SystemStatistics`)**:
  - `FEs` (`_FEs.csv`) and non-negative `Error` (`_Error.csv`) always treat smaller values as `best` and larger values as `worst`.
  - `best_fitness` (`_Fitness_so_far.csv`) treats smaller values as `best` and larger values as `worst` for `MIN`, and larger values as `best` and smaller values as `worst` for `MAX`.
- **Selection and parameter-control feedback**:
  - `DEEnvironmentalSelection::select()`, `BetterOffspringControlSelection::select()`, and `SuccessScoringFunction::calculate_score()` share a single acceptance predicate driven by `Problem::problem_type()` (`offspring <= parent` for `MIN`, `offspring >= parent` for `MAX`; defaulting to `MIN` in standalone usage without a `Problem`).
  - `ImprovedPercentageScoringFunction::calculate_score()` computes `parent - offspring` for `MIN` and `offspring - parent` for `MAX`.
  - `ScoringFunction::init(repos)` syncs `Problem::problem_type()` and is automatically propagated through `ScoredFunction::init(repos)` (including `WeightedAverageFunction` and `RouletteWheelSelectionFunction`).

Configurable output ordering in `SystemStatistics`
- `SystemStatistics` writes four summary CSV files (`<prefix>_FEs.csv`, `<prefix>_Error.csv`, `<prefix>_Fitness_so_far.csv`, and `<prefix>_success_performance.csv`) with problems along the vertical axis (rows) and algorithms along the horizontal axis (columns, including each `NFE,SRun,SRate,SP` group in `_success_performance.csv`).
- Two optional, independent JSON fields — `"problem_order"` and `"algorithm_order"` — control the ordering of each axis (also configurable programmatically via `SystemStatistics::OrderMode`, `SystemStatistics::Config` with `explicit SystemStatistics(Config)`, `set_problem_order_mode()`, `set_problem_order()`, `set_algorithm_order_mode()`, and `set_algorithm_order()`):
  - **omitted, `null`, or `"name"`** (default): ascending `std::string` lexicographical (byte) order (for example, uppercase `"SaDE"` precedes lowercase `"jDE"`), preserving exact backward compatibility with existing configurations.
  - **`"input"`**: order of first appearance as recorded by `take_statistics()` (matching the `"Experiment"` array order when run through `System::run()`). Re-recording a name or `(problem, algorithm)` pair preserves its original first-appearance position without duplication.
  - **array of strings (`string[]`)**: explicit custom order.
- Matching is exact and case-sensitive against `Problem::name()` (display name, **not** the `PrototypeManager` JSON `classname` — for example, `"Bent Cigar"` rather than `"BentCigar"`) and `Repository::algorithm_name()`.
- Custom `string[]` lists must be an **exact permutation** of the distinct names present on that axis:
  - Duplicates, invalid types, unknown mode strings, and non-string array elements throw `std::invalid_argument` during `SystemStatistics::setup()` (leaving prior state unchanged on failure).
  - Missing or unexpected names (including `classname` vs. `Problem::name()` mismatches) throw `std::invalid_argument` naming the axis and offending entries. An empty list `[]` is valid only when `0` distinct names exist on that axis. Sparse `(problem, algorithm)` matrices remain valid as long as the distinct problem and algorithm sets match their custom lists.
  - Through `System`, custom lists are validated during `System::setup()` (after all `Experiment` entries are initialized) and at the start of `System::run()`, before any experiment executes. In standalone `SystemStatistics::output_statistics()`, validation runs before any of the four CSV files is created, opened, or truncated.
- Repeated `SystemStatistics::setup()` calls replace any prior ordering configuration and clear recorded statistics and first-appearance tracking; `Prototype::clone()` preserves deep-copy isolation.
- In `SystemStatistics::Config`, pairing `OrderMode::Name` or `OrderMode::Input` with a non-empty custom list throws `std::invalid_argument` fail-fast (an empty list `{}` with `OrderMode::Custom` remains valid for zero-experiment sets).

Direct C++ initialization (Core Foundations & `Problem` Hierarchy)
- Core foundation classes can be constructed and configured directly in C++ without JSON configuration files while preserving default constructors (for `PrototypeManager` compatibility), fail-fast atomic validation (`std::invalid_argument` / `std::domain_error`, leaving prior state unchanged on failure), and `Prototype::clone()` deep-copy isolation:
  - **`Problem` base class & custom C++ subclasses**:
    - `Problem::Boundary` (`lower_bound_`, `upper_bound_`, default-initialized to `0.0`) is public.
    - Protected helpers — `set_problem_kind()`, uniform and per-dimension `set_decision_space()`, uniform and per-dimension `set_objective_space()`, and `set_optimal_solution()` — atomically validate finite bounds (`lower_bound <= upper_bound`), finite optima, and valid `ProblemKind` (`MIN` / `MAX`). Keeping general space-mutating helpers `protected` prevents external callers from breaking dimension invariants on fixed-dimension benchmarks.
    ```cpp
    class WeightedMaxProblem : public adef::Problem
    {
    public:
        WeightedMaxProblem() : adef::Problem("WeightedMax")
        {
            set_problem_kind(MAX);
            set_decision_space({ Boundary(-5.0, 5.0), Boundary(0.0, 10.0) });
            set_objective_space(1, -1000.0, 1000.0);
            set_optimal_solution(100.0);
        }
        void setup(const adef::Configuration& config,
                   const adef::PrototypeManager& pm) override
        {
            adef::Problem::setup(config, pm);
        }
        void evaluation_function(std::shared_ptr<adef::Individual> ind) const override
        {
            const double val = 100.0 - ind->variables(0) * ind->variables(0)
                                     - (ind->variables(1) - 5.0) * (ind->variables(1) - 5.0);
            ind->objectives() = val;
            ind->set_fitness_value(val);
        }
    private:
        std::shared_ptr<adef::Prototype> clone_impl() const override
        {
            return std::make_shared<WeightedMaxProblem>(*this);
        }
    };
    ```
  - **Built-in benchmark problems (`include/problem/basic/`)**:
    - All 28 built-in benchmarks populate their standard defaults immediately upon default construction (matching `setup()` when optional JSON fields are omitted, including `HappyCat::alpha() == 0.125`, `HGBat::alpha() == 0.25`, and `GeneralizedSchwefel2pt26` dynamic optimum `-418.982887272433799807913601398 * dim`), so default-constructed instances are immediately usable without calling `setup()` (`QuarticFunctionWithNoise` still requires `init(repos)` to bind `Random` before evaluating noise).
    - The 15 configurable 4-field benchmarks (`Ackley`, `BentCigar`, `Discus`, `GeneralizedPenalizedNo1`, `GeneralizedPenalizedNo2`, `GeneralizedSchwefel2pt26`, `Griewank`, `Katsuura`, `Rastrigin`, `Rosenbrock`, `Schwefel1pt2`, `Schwefel2pt21`, `Schwefel2pt22`, `Sphere`, `Step`) provide parameterized constructors (`explicit Benchmark(dim, lb = ..., ub = ..., optimal = ...)`; `GeneralizedSchwefel2pt26` accepts `std::optional<Object> optimal = std::nullopt`) and public `void` setters (`set_dimension_of_decision_space()`, `set_decision_space_bounds()`, `set_optimal_solution()`). `HappyCat` and `HGBat` additionally accept `alpha` in their constructors and expose `set_alpha()` / `alpha()`. `QuarticFunctionWithNoise` exposes `explicit QuarticFunctionWithNoise(dim)` and `set_dimension_of_decision_space()` while keeping `[-1.28, 1.28]` bounds and `0.0` optimum fixed. All 18 configurable benchmarks reject `dim == 0`, non-finite values, or `lower_bound > upper_bound` with `std::invalid_argument`, and repeated `setup()` calls cleanly replace prior decision-space boundaries.
    - The 10 fixed-dimension benchmarks (`Branin`, `GoldsteinPrice`, `HartmanNo1`, `HartmanNo2`, `Kowalik`, `ShekelFoxholes`, `ShekelNo1`, `ShekelNo2`, `ShekelNo3`, `SixHumpCamelBack`) populate exact fixed dimensions, bounds, and optima on default construction and do not expose public dimension/bound mutators.
  - **Core evolutionary states & containers**:
    - **`Individual`**: default construction zero-initializes `fitness_` (`0.0`). Direct constructors `Individual(dim_var, dim_obj = 1, fitness = 0.0)` and `Individual(variables, objectives = {}, fitness = 0.0)` complement `resize_variables()`, `resize_objectives()`, `set_variables()`, and `set_objectives()`. Note that built-in single-objective `Problem::evaluate()` writes `objectives(0)`, so pass at least one objective slot (e.g., `Individual(dim)` or `Individual(vars, {0.0})`) when evaluating directly without `init()`.
    - **`Population` (layered `std::shared_ptr` ownership)**:
      - Prototype-replication overloads — `Population(size, prototype = nullptr)` and `set_individuals(size, prototype = nullptr)` — create `size` independent slots by cloning `prototype` `size` times (or constructing `size` default `Individual` instances when `prototype` is omitted/null).
      - Explicit vector overloads — `Population(std::vector<std::shared_ptr<Individual>>)` and `set_individuals(std::vector<std::shared_ptr<Individual>>)` — store the provided `std::shared_ptr<Individual>` instances directly without cloning and reject any null element with `std::invalid_argument` (preserving prior state). Calling `Population::clone()` always deep-copies every slot independently.
    - **`Evolution`**: default-initializes `max_generation_` to `0`; exposes `explicit Evolution(unsigned int max_generation)`, `set_max_generation()`, and `max_generation()`.
    - **`Statistics`**: exposes `explicit Statistics(std::vector<Item> items, double success_error = 0.00001)`, `set_items()`, `set_success_error()`, `items()`, and `success_error()`. Rejects invalid/duplicate items and negative/non-finite `success_error` with `std::invalid_argument` (preserving prior state), and resets runtime statistics on valid configuration changes consistently with `setup()`.
    - **`DEVariantY`**: default-initializes `number_of_difference_vector_` to `1`; exposes `explicit DEVariantY(unsigned int)`, `set_number_of_difference_vector()`, and `number_of_difference_vector()`, rejecting `0` with `std::invalid_argument` across constructor, setter, and `setup()`.
    - **`Repository::clone()`**: dispatches polymorphically through `clone_impl()` so custom `Repository` subclasses preserve their dynamic type and state when cloned (for example, per run inside `Experiment::run()`).

Direct C++ initialization (DE Operators & Top-Level Orchestration)
- DE operators and top-level orchestration classes support direct C++ assembly, custom C++ subclass injection without `PrototypeManager` registration, and hybrid JSON `setup()` + C++ setter overrides while preserving default constructibility, fail-fast atomic validation, and `Prototype::clone()` deep-copy isolation:
  - **`DEMutation` & `DECrossover`**:
    - `DEMutation(variant_x, variant_y, f)` and `DECrossover(variant_z, cr)` validate all arguments are non-null (`std::invalid_argument`) and store the passed `std::shared_ptr` instances directly without cloning.
    - Expose `void` setters (`set_variant_x()`, `set_variant_y()`, `set_f()`; `set_variant_z()`, `set_cr()`, rejecting `nullptr` while preserving prior state) and `const`/non-`const` getters (`variant_x()`, `variant_y()`, `f()`; `variant_z()`, `cr()`).
    - `init()`, `mutate()`, and `crossover()` fail fast with `std::logic_error` if required slots are unset on an incrementally assembled instance.
  - **`Repository`**:
    - Exposes nested aggregate `Repository::Config` (`algorithm_name` defaulting to `"algorithm"` plus all 12 component slots) and `explicit Repository(Config)`.
    - Algorithm-agnostic generic slots (`parameters`, `initializer`, `evaluator`, `statistics`) automatically default to standard instances when left `nullptr` in `Config`; strategic slots (`evolution`, `problem`, `population`, `reproduction`, `environmental_selection`, `mutation`, `crossover`, `repair`) are required and fail fast with `std::invalid_argument` when `nullptr`.
    - Exposes `void` setters for `algorithm_name` and all 12 component slots (rejecting `nullptr` on all 12 component slots while preserving prior state and clearing cached population fitness summary on `set_population()`).
    - `Repository::init(random)` validates `random != nullptr` (`std::invalid_argument`), `std::shared_ptr` ownership (`std::logic_error`), and all 12 component slots (`std::logic_error`) before mutating state.
  - **`Experiment`**:
    - Exposes nested aggregate `Experiment::Config` (`number_of_runs = 0`, optional `random` [auto-seeded `Random` when `nullptr`, matching omitted `"Random"` in JSON], optional `statistics` [`ExperimentalStatistics` when `nullptr`], required `repository`, and optional `std::optional<std::string> name`) and `explicit Experiment(Config)`.
    - Exposes `void` setters (`set_number_of_runs()`, `set_random()`, `set_statistics()`, `set_repository()`, `set_name()`, `clear_name()`) and getters (`name()`, `number_of_runs()`, `random()`, `run_seeds()`, `statistics()`, `repository()`).
    - **Dynamic `name()` derivation**: When no explicit override is active (`Config::name` is `std::nullopt`, after `setup()`, or after `clear_name()`), `name()` and all CSV output prefixes in `run()` dynamically derive `repository()->algorithm_name() + "_" + repository()->problem()->name()`. Post-`setup()` overrides to `Repository`, `Problem`, or `algorithm_name` take effect immediately without stale filename prefixes. Setting an explicit name via `Config::name` or `set_name()` freezes the prefix until `clear_name()` or a subsequent `setup()` call.
    - `Experiment::run()` validates `random_`, `statistics_`, and `repository_` upfront with `std::logic_error`.
  - **`System`**:
    - Exposes nested aggregate `System::Config` (`name = "system"`, optional `statistics` [`SystemStatistics` when `nullptr`], `experiments` defaulting to empty and rejecting null elements) and `explicit System(Config)` validating any `SystemStatistics` custom axis ordering before committing.
    - Exposes `void` setters (`set_name()`, `set_statistics()`, `set_experiments()`, `add_experiment()`) and getters (`name()`, `statistics()`, `experiments()`), keeping `SystemStatistics` custom axis-order validation consistent across mutations (preserving prior state on failure) and at the start of `System::run()`.
    - `System::run()` validates `statistics_ != nullptr` and non-null `experiments_` elements (`std::logic_error`) as well as custom axis ordering (`std::invalid_argument`) before executing any experiment or creating CSV files.

Layered `std::shared_ptr` ownership policy
- **General composition slots (stored directly without cloning)**: `System`, `Experiment`, `Repository`, `DEMutation`, `DECrossover`, `ControlMechanism`, `IndirectControlMechanism`, `SingleControlFunction`, `ControlParameter` initial functions, `ScoredFunction::set_scoring_function()`, and explicit vector constructors/setters on `Population` and `MultipleControlFunction`. Storing handles directly avoids cascading deep copies during bottom-up assembly and lets callers retain handles to inspect accumulated state (for example, custom `ExperimentalStatistics` or `SystemStatistics`). `Experiment::run()` continues to call `repository_->clone()` per run so each run remains completely isolated.
- **`N`-copy prototype replication (clones `size` times)**: `Population(size, prototype)` and `MultipleControlFunction(size, prototype)` clone `prototype` once per slot so individuals and per-individual functions never share mutable state.
- **Composite `Function` named children (clones on mount)**: Composite `Function` constructors and setters clone each child before assigning its internal slot name (`"mean"`, `"stddev"`, `"object"`, etc.), so passing the same `std::shared_ptr` to multiple slots (e.g., `RealNormalDisFunction(c, c)`) never clobbers lookup names.
- **`ControlledObject<std::shared_ptr<T>>` elements (clones via `ControlledObject::create`)**: `ConstantFunction`, `VariableFunction`, `RandomSelectionFunction`, and `RouletteWheelSelectionFunction` clone `std::shared_ptr<Prototype>` values so candidate function pointers remain distinct during feedback recording.

Pure C++ end-to-end assembly example (no JSON file or `PrototypeManager`):
```cpp
#include <memory>
#include "adef.h"
#include "DEBinomial.h"
#include "DECrossover.h"
#include "DEEnvironmentalSelection.h"
#include "DEMutation.h"
#include "DERand.h"
#include "DEReproduction.h"
#include "DEVariantY.h"
#include "Evolution.h"
#include "Experiment.h"
#include "Population.h"
#include "Random.h"
#include "ReflectiveRepair.h"
#include "Repository.h"
#include "System.h"
#include "cm/cm.h"
#include "problem/basic/Sphere.h"

auto make_const_cm = [](double val) {
    adef::RealControlMechanism::Config cfg;
    cfg.range = std::make_shared<adef::RealControlRange>(0.0, 1.0);
    cfg.parameter = std::make_shared<adef::RealSingleControlParameter>();
    cfg.function = std::make_shared<adef::SingleControlFunction>(
        std::make_shared<adef::RealConstantFunction>(val));
    cfg.selection = std::make_shared<adef::NonInfoControlSelection>();
    return std::make_shared<adef::RealControlMechanism>(std::move(cfg));
};

adef::Repository::Config repo_cfg;
repo_cfg.algorithm_name = "DE_rand_1_bin";
repo_cfg.evolution = std::make_shared<adef::Evolution>(500);
repo_cfg.problem = std::make_shared<adef::Sphere>(10);
// parameters, initializer, evaluator, and statistics auto-default when null
repo_cfg.population = std::make_shared<adef::Population>(50);
repo_cfg.reproduction = std::make_shared<adef::DEReproduction>();
repo_cfg.environmental_selection = std::make_shared<adef::DEEnvironmentalSelection>();
repo_cfg.mutation = std::make_shared<adef::DEMutation>(
    std::make_shared<adef::DERand>(),
    std::make_shared<adef::DEVariantY>(1),
    make_const_cm(0.5));
repo_cfg.crossover = std::make_shared<adef::DECrossover>(
    std::make_shared<adef::DEBinomial>(),
    make_const_cm(0.9));
repo_cfg.repair = std::make_shared<adef::ReflectiveRepair>();

adef::Experiment::Config exp_cfg;
exp_cfg.number_of_runs = 3;
exp_cfg.random = std::make_shared<adef::Random>(42u); // omit for auto-seeded Random
exp_cfg.repository = std::make_shared<adef::Repository>(std::move(repo_cfg));

adef::System::Config sys_cfg;
sys_cfg.name = "pure_cpp_demo";
sys_cfg.experiments = { std::make_shared<adef::Experiment>(std::move(exp_cfg)) };

adef::System system(std::move(sys_cfg));
system.run();
```

Custom C++ subclass injection example (caller retains `shared_ptr` handles without `PrototypeManager`):
```cpp
auto my_stats = std::make_shared<MyExperimentalStatistics>(); // custom subclass
repo_cfg.problem = std::make_shared<WeightedMaxProblem>();    // custom Problem subclass

adef::Experiment::Config exp_cfg;
exp_cfg.number_of_runs = 5;
exp_cfg.random = std::make_shared<adef::Random>(1234u);
exp_cfg.statistics = my_stats; // stored directly without cloning
exp_cfg.repository = std::make_shared<adef::Repository>(std::move(repo_cfg));

adef::Experiment exp(std::move(exp_cfg));
exp.run();
// Caller observes accumulated results directly through my_stats
const auto& best_per_run = my_stats->best_fitness();
```

Hybrid JSON `setup()` + C++ setter overrides example:
```cpp
adef::PrototypeManager pm;
adef::register_type(pm);
adef::Configuration config;
config.load_config("example/jDE.json");

auto system = adef::make_and_setup_type<adef::System>("System", config, pm);
auto exp = system->experiments().at(0);

// Override Problem, PRNG engine, repair policy, and run count in C++
exp->repository()->set_problem(std::make_shared<adef::Rastrigin>(10));
// exp->name() immediately updates from "jDE_Sphere" to "jDE_Rastrigin"
exp->set_random(std::make_shared<adef::Mt19937_64Random>(2026u));
exp->set_number_of_runs(5);
auto mut = std::dynamic_pointer_cast<adef::DEMutation>(exp->repository()->mutation());
mut->f()->set_repair_policy(adef::ParameterRepairPolicy::clamp());

// Update SystemStatistics ordering to match the overridden Problem name
adef::SystemStatistics::Config stats_cfg;
stats_cfg.problem_order_mode = adef::SystemStatistics::OrderMode::Custom;
stats_cfg.problem_order = { "Rastrigin" };
system->set_statistics(std::make_shared<adef::SystemStatistics>(std::move(stats_cfg)));
system->run();
```

Read-only population fitness summary scope
- `enter_read_only_population_scope()` returns a re-entrant RAII guard (`Repository::ReadOnlyPopulationScope`) bounding a phase during which `population()` is invariant (for example, `DEReproduction::reproduce()`, `DEMutation::mutate()`, `DECrossover::crossover()`, and `Repository::consolidate_control_mechanisms()`, excluding `repair()`).
- `has_read_only_population_scope()` reports whether a read-only scope is currently active.
- `population_fitness_summary()` returns a single-pass `PopulationFitnessSummary` (`count`, `min`, `max`, `average`). Inside an active scope, it is computed lazily on first request and reused across all `ControlUpdate`s and `ControlMechanism`s until the outermost scope exits (including on exceptions); outside a scope, it computes directly on demand without caching. `Repository::clone()` resets both the scope depth and cached summary, and `Repository::init()` clears any cached summary.

Central `ControlMechanism` registry and post-selection consolidation
- `register_control_mechanism(mechanism)` registers a `BaseControlMechanism` with `Repository` (ignoring null pointers and deduplicating by pointer identity while preserving registration order). Built-in operators (`DEMutation::init()`, `DECrossover::init()`) register their mechanisms automatically; custom evolutionary states owning additional mechanisms (such as strategy selectors or population-size controllers) can register them during `init()`.
- `control_mechanisms()` returns the registered mechanisms in registration order.
- `consolidate_control_mechanisms()` enters a `ReadOnlyPopulationScope` and calls `consolidate(repos)` once on each registered mechanism after environmental selection completes for a generation.
- `Repository::clone()` starts with an empty registry, and `Repository::init()` clears the registry before re-initializing evolutionary states.

##### Design issue
What is the difference between `System` and `Experiment`?
- The system can have one or many experiments and output statistics of all experiments.

What is the difference between `Experiment` and `Repository`?
- `Experiment` has informations that includes the number of runs and what algorithm, stored in `Repository`, to be used.

Why there need `Repository` to contain informations of the algorithm?
- Because the parameters of function is variable in different evolutionary process, ADEF encapsulates them into the single parameter `Repository` so that we can extract superclass/interface to use. Operations of `Repository` are primarily getters, supplemented by the scoped read-only population fitness summary to share population-level statistics safely during reproduction without mutating `Population` or caching across phases.

## EvolutionaryState
Header: [`include/EvolutionaryState.h`](../include/EvolutionaryState.h)
##### Description
Classes that participate the evolutionaray process are derived from `EvolutionaryState`.

As above mentioned, these evolutionary states accept `Repository` as a parameter of their function (of superclass at least.)

##### Diagram
See [`include/EvolutionaryState.h`](../include/EvolutionaryState.h) and derived state headers under [`include/`](../include).

##### Usage
If a class `A` derived from `EvolutionaryState`, it must implements function:
- `init(...)` to initialize the current state from other states if needed.

```cpp
class A : public EvolutionaryState
{
public:
    void init(std::shared_ptr<Repository> repos) override
    {
        // initialize the internal states from other states if needed.
    }
};
```

##### Design issue
What initialization needs informations from others?
- For example, the initialization of the dimension of decision variables of `Individual` needs the dimension of decision space from `Problem`.

## Evolutionary flow
##### Description
The flow of Evolutionary algorithm implemented by `Evolution::evolve(...)`.

##### Diagram
![image](evolution__flow.png)

##### Usage
The use of flow
- Users only need to implement `Reproduction` or `EnvironmentalSelection` or their derived classes if the flow satisfied.
- The order of `Mutation`, `Crossover` and `Repair` in `Reproduction` are flexible
    - in DE, their order is `Mutation`, `Crossover` then `Repair`. See `DEReproduction`.
    - in GA, their order is maybe `Crossover`, `Mutation` then `Repair`.
- `Statistics` is used after the following position:
    - `Initializer`: statistics of the initial population.
    - `Reproduction`: statistics of the population of parents and offsprings on each generation.
    - `EnvironmentalSelection` (and post-selection consolidation): statistics of the current population on each generation.
- Two-phase parameter-control update lifecycle per active generation ($G \ge 1$):
    1. **Pre-reproduction preparation**: inside `Reproduction`, operators invoke `prepare_generation(repos)` once before the per-individual loop and `prepare_individual(repos)` before `generate(repos)` for each individual. Preparation runs strictly on active generations before offspring creation and never runs after termination stops the loop.
    2. **Feedback recording**: inside `EnvironmentalSelection::select(repos)`, parent–offspring comparisons call `ControlMechanism::select(repos)` to buffer outcomes for generation $G$.
    3. **Post-selection consolidation**: after `EnvironmentalSelection::select(repos)` finishes for all individuals (and when `population_size() > 0`), `Evolution::evolve(...)` invokes `repos->consolidate_control_mechanisms()`, which calls `consolidate(repos)` once per registered `ControlMechanism` inside a `ReadOnlyPopulationScope`. No consolidation runs before generation 1 finishes (no $G = 0$ bootstrap pass).

##### Design issue
Why the choice of implementing different `Reproduction` and `EnvironmentalSelection` instead of implementing different `Evolution` on the flow?
- Implementing different `Evolution` is an alternative, but here ADEF want users write each operators likes mutation or crossover to focus on the feature of changing implementation classes dynamically. Overriding the flow only when it is necessary, and `Reproduction` too.

## ControlMechanism
Headers: [`include/cm/BaseControlMechanism.h`](../include/cm/BaseControlMechanism.h), [`include/cm/ControlMechanism.h`](../include/cm/ControlMechanism.h)
##### Description
`ControlMechanism` represents the mechanism of adjusting the object.

In order to adjust the object, the following subjects are concerned:
- The type
- The range
- The location and amount
- The information source
- The timing to adjust
- The way to adjust

In DE, *F* and *CR* are objects and subjects represent
- they are `double`.
- they have the lower bound and upper bound to check whether they are valid.
- they are dependent or independent to each individual, and they are the same or different.
- they are adjusted by no additional information, the relation between parent and offspring, or the feature of current population.
- they are adjusted on mutation, crossover, or environmental selection.
- they are constant, changeable, generated by distribution or specific formula.

Therefore there are classes to support each subject
- Object type according to the template type
- `ControlRange` manages the range.
- `ControlParameter` manages objects, and `ControlFunction` manages `Function`.
- `ControlSelection` use the relation between parent and offspring and `ControlUpdate` use the feature of current population.
- The call of `ControlMechanism::prepare_generation(...)` / `ControlMechanism::prepare_individual(...)` (or standalone `ControlMechanism::prepare(...)`), `ControlMechanism::generate(...)`, `ControlMechanism::select(...)`, and `ControlMechanism::consolidate(...)`.
- `Function` specifies the formula.

See following subsection for the details to adjust the object.

##### Diagram
![image](adef__ControlMechanismDiagram.png)

`ControlMechanism` is derived from `BaseControlMechanism`, the base abstract class, and has subclasses:
- `SadeCrControlMechanism`: used by parameter CR in the SaDE algorithm.
- `SdeFControlMechanism`: used by parameter F in the SDE algorithm.
- `IndirectControlMechanism`: used by parameter F in the both NSDE and SaNSDE algorithm.

##### Usage
See the header comments in [`include/cm/ControlMechanism.h`](../include/cm/ControlMechanism.h) and its subclasses for required `Parameters` keys and JSON configuration contracts.

If there is a parameter which is declared by `ControlMechanism`, the lifecycle in each generation $G \ge 1$ is split into two explicit phases:

**Pre-reproduction preparation** (inside `Reproduction` / operators):
1. Enter a read-only population scope via `repos->enter_read_only_population_scope()` while `repos->population()` is invariant.
2. Call `prepare_generation(repos)` once before the per-individual loop (when `pop_size > 0`).
3. Inside the per-individual loop (after storing `"target_index"`), call `prepare_individual(repos)` first, then call `generate(repos)` to get the new parameter.

**Feedback recording and post-selection consolidation**:
4. Call `select(repos)` inside `EnvironmentalSelection` for each individual to record parent–offspring outcomes.
5. After all `select(repos)` calls for generation $G$ complete, `Evolution::evolve(...)` invokes `repos->consolidate_control_mechanisms()`, which calls `consolidate(repos)` once on every registered `ControlMechanism`.

```cpp
void DECrossover::crossover(std::shared_ptr<Repository> repos) const
{
    auto scope = repos->enter_read_only_population_scope();
    // cr is ControlMechanism<double> type
    auto cr = std::dynamic_pointer_cast<ControlMechanism<double>>(cr_);

    if (pop_size > 0) {
        // pre-reproduction generation-level preparation once before the loop
        cr->prepare_generation(repos);
    }
    for each individual in population {

        repos->parameters()->store("target_index", idx);

        // pre-reproduction individual-level preparation (no-op if no
        // PreReproduction Individual-scoped ControlUpdate exists)
        cr->prepare_individual(repos);
        // then generate the new CR value
        auto crossover_rate = cr->generate(repos);

        do crossover.
        
        // it can NOT call cr->select(repos) because offspring is incomplete
        // see DEEnvironmentalSelection::select(repos)
        // post-selection consolidation runs via repos->consolidate_control_mechanisms()
        // in Evolution::evolve() after EnvironmentalSelection::select(repos) completes
    }
}
```

Standalone callers may invoke `prepare(repos)` for single-individual pre-reproduction preparation and `consolidate(repos)` for post-selection consolidation. For custom subclasses:
- Direct subclasses of `BaseControlMechanism` that override `prepare(...)` and `consolidate(...)` automatically support the two-tier preparation interface because `BaseControlMechanism::prepare_generation(...)` defaults to a no-op and `BaseControlMechanism::prepare_individual(...)` defaults to forwarding to `prepare(...)`.
- Subclasses of `ControlMechanism<T>` that customize preparation or consolidation routing should override `resolve_update_target(...)` (as `SadeCrControlMechanism` does), `resolve_update_parameter(...)` / `resolve_consolidate_parameter(...)`, or override `prepare_generation(...)`, `prepare_individual(...)`, and `consolidate(...)` directly, because `ControlMechanism<T>`'s two-tier preparation methods do not dispatch through `prepare(...)`.

The parameter *F* and *CR* in DE:
- The parameter *F* is the member data of `DEMutation` and *CR* is the member data of `DECrossover`.
- Both parameters are declared by `BaseControlMechanism`.
- During `init(...)`, operators store them in `Parameters` (for `DEEnvironmentalSelection`) and register them with `Repository::register_control_mechanism(...)` so `Evolution::evolve(...)` consolidates them automatically after environmental selection.

```cpp
class DECrossover : public Crossover
{
    // skip other attributes and operations
private:
    std::shared_ptr<BaseControlMechanism> cr_;
};

void DECrossover::init(std::shared_ptr<Repository> repos)
{
    repos->parameters()->store("cr", cr_);
    if (cr_) {
        cr_->init(repos);
        repos->register_control_mechanism(cr_);
    }
}
```

##### Design issue
Why the use of calling `select(...)` inside `EnvironmentalSelection`?
- `select(...)` uses the relation between parent and offspring so it must be called after `Reproduction` which reproduces complete offspring.

Why parameters *F* and *CR* are declared by `BaseControlMechanism`?
- They are not necessary to expose the template type of `ControlMechanism` to other evolutionary states, so `DEEnvironmentalSelection` does.
- `dynamic_cast` to actual type only on the use of `generate(...)`,i.e., in `DEMutation` and `DECrossover`.

By issues above, why parameters *F* and *CR* are the member data of `DEMutation` and `DECrossover`?
- This issue has no absolute solution. ADEF takes the reason they just come from mutation and crossover.

What is the difference between `ControlMechanism` and its subclasses?
- `SadeCrControlMechanism`: routes both pre-reproduction and post-selection `ControlUpdate`s to the sub-function `"mean"` via `resolve_update_target(...)` (and records into `"mean"` during `select(...)`).
- `SdeFControlMechanism`: defaults `"repair_policy"` to `"fractional"` when omitted (can still be overridden in JSON; inherits `ControlMechanism::generate(...)` directly without overriding it) and exposes a synchronous parent-generation `ControlParameter` snapshot during pre-reproduction preparation so same-generation `F` writes do not affect subsequent individuals in the same generation; during post-selection `consolidate(...)`, `resolve_consolidate_parameter()` exposes the latest `parameter_` directly.
- `IndirectControlMechanism`:
    - it has a data member declared by `ControlMechanism`.
    - it has no own `ControlFunction`, the function is obtained from the data member instead.
    - `prepare(...)`, `prepare_generation(...)`, and `prepare_individual(...)` coordinate pre-reproduction preparation with the inner `ControlMechanism` before preparing the selected leaf function.
    - `select(...)` delegates parent–offspring feedback to both the outer leaf and the inner `ControlMechanism`.
    - `consolidate(...)` discovers all unique candidate and active leaf functions (via `for_each_controlled_function()` union `for_each_generated_object()`), applies outer `PostSelection` `ControlUpdate`s and `leaf->consolidate()` once per unique leaf (so even unselected candidate leaves advance learning-period windows), and then calls `cm_->consolidate(repos)`.
    - shares the same configurable `"repair_policy"` and unified initialization/generation validation path as `ControlMechanism`.

##### C++ API Migration Notes (Two-Phase Parameter-Control Update Lifecycle)
As part of separating pre-reproduction preparation from post-selection consolidation (Issue #36), the following intentional C++ API breaking changes apply to custom C++ extensions (all JSON configurations remain 100% backward-compatible):
- **`BaseFunction` / `Function<T>`**:
  - `virtual void update() = 0` has been replaced by two explicit virtual lifecycle hooks with default child-traversal implementations:
    - `virtual void prepare()` (pre-reproduction preparation; distribution and formula nodes such as `NormalDisFunction`, `DepdFFunction`, `JdeFFunction`, `IsadeFFunction`, `SdeFFunction` override `prepare()`).
    - `virtual void consolidate()` (post-selection feedback/period consolidation; feedback and schedule nodes such as `MedianFunction`, `WeightedAverageFunction`, `RouletteWheelSelectionFunction`, `LearningPeriodFunction` override `consolidate()`).
  - Leaf-holding control functions (such as `ConstantFunction`, `VariableFunction`, `RandomSelectionFunction`, `RouletteWheelSelectionFunction`) override `for_each_controlled_function(...) const` so `IndirectControlMechanism::consolidate()` can discover and consolidate all candidate leaves, including leaves unselected in a given generation.
- **`ControlUpdate`**:
  - Added `enum class UpdatePhase { PreReproduction, PostSelection }` and `virtual UpdatePhase update_phase() const` (defaults to `UpdatePhase::PreReproduction`).
  - `GenerationControlUpdate` returns `UpdatePhase::PostSelection`. Custom post-selection `ControlUpdate` subclasses should override `update_phase()` to return `UpdatePhase::PostSelection`.
- **`BaseControlMechanism` / `ControlMechanism<T>`**:
  - `update(repos)`, `update_generation(repos)`, and `update_individual(repos)` have been replaced by `prepare(repos)`, `prepare_generation(repos)`, `prepare_individual(repos)`, and `consolidate(repos)`.
  - Custom operators that own a `BaseControlMechanism` should call `repos->register_control_mechanism(cm)` during `init(repos)` so `Evolution::evolve(...)` invokes `consolidate(repos)` automatically after environmental selection.
  - Standalone C++ harnesses driving a `ControlMechanism` directly without `Evolution::evolve(...)` should call `prepare_generation(repos)` / `prepare_individual(repos)` (or `prepare(repos)`) before `generate(repos)`, `select(repos)` during selection, and `consolidate(repos)` once after all `select(repos)` calls for the generation finish.
- **`LearningPeriodFunction`**:
  - Eliminated the legacy `G - 1` shift: `LearningPeriodFunction::consolidate()` now evaluates natural completed 1-indexed generation numbers (`G >= 1 && G % LP == 0` for `fixed_period`; `G >= LP` with trailing window `[G - LP + 1, G]` for `sliding_window`). Direct unit tests calling `LearningPeriodFunction` should call `prepare()` before `generate()`, record generation `G` outcomes, and call `record({ G }, "generation")` + `consolidate()` at the end of generation `G`.

##### Out-of-Range Repair Policy (`"repair_policy"`)
Both `ControlMechanism` and `IndirectControlMechanism` (as well as subclasses such as `SadeCrControlMechanism` and `SdeFControlMechanism`) support an optional JSON field `"repair_policy"` that governs how out-of-range numeric values are handled uniformly across **both** `Function`-based `initial_value` initialization (`init(...)`) and per-generation parameter generation (`generate(...)`):

- **Default (omitted or `null`)**:
  - `ControlMechanism` / `IndirectControlMechanism` / `SadeCrControlMechanism`: `"resample"` (100% backward-compatible with all existing JSON configurations).
  - `SdeFControlMechanism`: `"fractional"` (preserving backward compatibility with existing SDE JSON configurations that omit `"repair_policy"`, while still allowing explicit JSON overrides).
- **Supported policies**:
  1. `"resample"`: Re-invokes the generator until `ControlRange::is_valid(...)` holds, guarded by a finite retry cap (`ParameterRepairPolicy::kDefaultMaxResampleAttempts = 100000`) that throws `std::runtime_error` on exhaustion (preventing infinite loops).
  2. `"clamp"`: Saturates values below `lower_bound` to `lower_bound` and values above `upper_bound` to `upper_bound`.
  3. `"fractional"`: Maps out-of-range floating-point values via `std::abs(x - std::trunc(x))` (output domain $[0, 1)$), matching SDE's fractional repair without needing a custom `generate()` override.
  4. `"reflect"`: Reflects out-of-range values into finite, closed bounds $[L, U]$ in $O(1)$ time (overflow-safe for both floating-point and integer types).
  5. Asymmetric per-side object `{ "lower": "resample"|"clamp", "upper": "resample"|"clamp" }`: Applies independent actions to lower-bound and upper-bound violations (for example, JADE/SHADE $F$ on $(0.0, 1.0]$ with `{ "lower": "resample", "upper": "clamp" }`).

JSON examples:
```json
// Clamp CR to [0.0, 1.0]
"CR": {
    "classname": "RealControlMechanism",
    "repair_policy": "clamp",
    "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
    ...
}

// JADE / SHADE style F on (0.0, 1.0]: resample <= 0.0, clamp > 1.0 to 1.0
"F": {
    "classname": "RealControlMechanism",
    "repair_policy": { "lower": "resample", "upper": "clamp" },
    "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0, "lower_inclusive": false },
    ...
}
```

**Initialization invariants**:
- Every value stored into `ControlParameter` during `init(...)` or `generate(...)` strictly satisfies `ControlRange::is_valid(...)`.
- Explicitly configured numeric **constant** `"initial_value"` values outside `ControlRange` always **fail fast** with `std::invalid_argument` during `setup(...)` (and `init(...)`), regardless of `"repair_policy"` (constants are never silently repaired).
- Omitted `"initial_value"` (as used by `DEPD` and `jDE`) remains valid without error.

**Non-finite value (`NaN`, `±Inf`) handling**:
- Pure resampling (`"resample"` or `{ "lower": "resample", "upper": "resample" }`): rejects non-finite values because `ControlRange::is_valid(...)` returns `false`, and retries up to the retry cap (`100000`) before throwing `std::runtime_error`.
- Deterministic / clamping policies (`"clamp"`, `"fractional"`, `"reflect"`, and any asymmetric policy where either side is `"clamp"`): fail fast with `std::runtime_error` if the generator produces `NaN` or `±Inf`. Non-finite values are never silently converted into finite bounds.

**`ControlRange` compatibility rules** (validated fail-fast with `std::invalid_argument` during `setup(...)` and `set_repair_policy(...)`):

| Policy | Compatible `ControlRange` Domains | Incompatible (Fails Fast in `setup()`) |
| --- | --- | --- |
| `"resample"` | All valid arithmetic and non-arithmetic `ControlRange`s (closed, half-open, open, one-sided, unbounded) | None |
| `"clamp"` | Arithmetic `ControlRange` with at least one finite bound where every configured bound is closed (`[a, b]`, `[a, +∞)`, `(-∞, b]`) | Non-arithmetic; completely unbounded `(-∞, +∞)`; any open endpoint `(a, b]`, `[a, b)`, `(a, b)`, `(a, +∞)`, `(-∞, b)` |
| `"fractional"` | Floating-point `ControlRange` containing $[0, 1)$ (i.e., lower unbounded or $< 0$ or closed $0$; upper unbounded or $\ge 1$, such as `[0, 1]`, `[0, 1)`, `[-1, 2]`, `[0, +∞)`, `(-∞, 1]`) | Non-arithmetic; integer `ControlRange`; open lower $0$ `(0, 1]`; lower $> 0$ `[0.4, 1]`; upper $< 1$ `[0, 0.9]` |
| `"reflect"` | Bounded arithmetic `ControlRange` with both endpoints closed (`[a, b]`) | Non-arithmetic; one-sided or unbounded ranges; any open endpoint |
| `{"lower": L, "upper": U}` | Arithmetic `ControlRange` where each side using `"clamp"` has a finite, closed bound on that side (sides using `"resample"` accept closed, open, or unbounded endpoints) | Non-arithmetic; `"lower": "clamp"` on open/unbounded lower; `"upper": "clamp"` on open/unbounded upper; missing `"lower"`/`"upper"` keys or unsupported side actions |

##### Direct C++ Initialization (`ControlMechanism`, `ControlParameter`, `ControlFunction`)
All parameter-control components can be constructed and mutated directly in C++ without JSON files or `PrototypeManager`, preserving default constructibility, fail-fast atomic validation (`std::invalid_argument`, leaving prior state unchanged on failure), and `Prototype::clone()` deep-copy isolation:

- **`ControlMechanism<T>`**:
  - Exposes nested aggregate `ControlMechanism<T>::Config` (`range`, `parameter`, `function`, `selection`, optional `updates` [defaults to empty], optional `std::optional<ParameterRepairPolicy> repair_policy` [defaults to `default_repair_policy()`]) with `explicit ControlMechanism(Config)`.
  - Exposes `void` setters (`set_range()`, `set_parameter()`, `set_function()`, `set_selection()`, `set_updates()`, `set_repair_policy()`) validating cross-field invariants whenever companion components are present, plus read-only getters (`range()`, `parameter()`, `function()`, `selection()`, `updates()`, `repair_policy()`).
- **`IndirectControlMechanism<T>`**:
  - Exposes nested aggregate `IndirectControlMechanism<T>::Config` (`range`, `parameter`, `selection`, `updates`, `inner_mechanism`, optional `repair_policy`), `explicit IndirectControlMechanism(Config)`, `set_inner_mechanism()`, and `inner_mechanism()`. Calling `set_function()` is disallowed at compile time (`= delete`) and rejected with `std::invalid_argument` if invoked polymorphically through `ControlMechanism<T>&`.
- **`SadeCrControlMechanism` & `SdeFControlMechanism`**:
  - Both expose `using Config = ControlMechanism<double>::Config` and `explicit Class(Config)`. When `config.repair_policy` is `std::nullopt`, `SdeFControlMechanism` resolves to `ParameterRepairPolicy::fractional()` (matching `setup()`), and `set_parameter()` invalidates any cached parent-generation snapshot.
- **`ControlParameter`**:
  - `SingleControlParameter<T>` (arithmetic specialization): parameterized constructors and `void` setters for omitted initial value, constant `Object`, and `std::shared_ptr<Function<Object>>` (rejecting null), plus `clear_initial_value()`.
  - `MultipleControlParameter<T>`: arithmetic specialization supports `(number_of_objects)`, `(number_of_objects, initial_value)`, `(number_of_objects, initial_function)`, `set_number_of_objects()`, `set_initial_value()`, and `clear_initial_value()`; non-arithmetic specialization supports `(number_of_objects)` and `set_number_of_objects()`.
- **`ControlFunction`**:
  - `SingleControlFunction`: `explicit SingleControlFunction(std::shared_ptr<BaseFunction>)`, `set_function()`, and `function()`.
  - `MultipleControlFunction`: prototype-replication `(number_of_functions, prototype)` (cloning `prototype` independently for each slot) and explicit `std::vector<std::shared_ptr<BaseFunction>>` overloads (storing provided pointers directly without cloning), `set_functions()`, `number_of_functions()`, and `functions()`. Repeated `MultipleControlFunction::setup()` calls atomically replace prior functions.

Layered `std::shared_ptr` ownership and cloning semantics across the parameter-control subsystem:

| Category | Ownership & Cloning Contract |
| --- | --- |
| General composition slots (`ControlMechanism`, `IndirectControlMechanism`, `SingleControlFunction`, `ControlParameter` initial-value function, `ScoredFunction` scoring function, explicit `std::vector` on `MultipleControlFunction`) | Stores the passed `std::shared_ptr` directly without defensive cloning. |
| Prototype-replication container (`MultipleControlFunction(count, prototype)`) | Clones `prototype` `count` times so every slot maintains independent state. |
| Composite `Function` named children (`UniformDisFunction`, `NormalDisFunction`, `CauchyDisFunction`, `ProbabilisticSwitchFunction`, `LearningPeriodFunction`, `FitnessGuidedFunction`, `Isade*`, `Jde*`, `ExtremumRatioFunction`, `DepdFFunction`, `DifferentialCombinationFunction`, `SdeFFunction`) | Clones each child before setting its internal lookup name (`set_function_name()`), so passing the same `shared_ptr` to multiple slots (for example, `RealNormalDisFunction(c, c)`) never aliases or overwrites child names. |
| Function-valued `ControlledObject<std::shared_ptr<T>>` elements (`ConstantFunction`, `VariableFunction`, `RandomSelectionFunction`, `RouletteWheelSelectionFunction`) | Clones elements via `ControlledObject::create(...)` so candidate `Function` instances remain isolated. |

Example (constructing a SaDE-style `SadeCrControlMechanism` purely in C++ without `PrototypeManager`):
```cpp
auto cr_cm = std::make_shared<adef::SadeCrControlMechanism>(
    adef::SadeCrControlMechanism::Config{
        std::make_shared<adef::RealControlRange>(0.0, 1.0),
        std::make_shared<adef::RealMultipleControlParameter>(50),
        std::make_shared<adef::SingleControlFunction>(
            std::make_shared<adef::RealNormalDisFunction>(
                std::make_shared<adef::RealLearningPeriodFunction>(
                    std::make_shared<adef::RealMedianFunction>(50, 0.5),
                    50,
                    adef::LearningPeriodMode::SlidingWindow),
                std::make_shared<adef::RealConstantFunction>(0.1))),
        std::make_shared<adef::RealBetterOffspringControlSelection>(),
        { std::make_shared<adef::GenerationControlUpdate>() },
        std::nullopt
    });
```

### ControlRange
Header: [`include/cm/cr/ControlRange.h`](../include/cm/cr/ControlRange.h)
##### Description
`ControlRange` manages the valid numeric domain of the object.

It has two template versions

1. arithmetic type (`IntegerControlRange`, `RealControlRange`).
    - supports closed (`[a, b]`), half-open (`(a, b]`, `[a, b)`), open (`(a, b)`), one-sided (`[a, +∞)`, `(a, +∞)`, `(-∞, b]`, `(-∞, b)`), and unbounded finite domains (`(-∞, +∞)`).
    - rejects non-finite values (`NaN`, `±Inf`) in `is_valid(...)` even when unbounded.
    - fails fast with `std::invalid_argument` during `setup()` or bound mutation on non-finite bounds, `lower_bound > upper_bound`, equal bounds with an open endpoint, empty open intervals with no representable values (e.g., integer `(1, 2)` or adjacent/extreme open floating-point bounds), non-integer bounds for `IntegerControlRange`, or endpoint inclusivity flags specified without the corresponding bound.
2. non-arithmetic type (`IntegerControlControlRange`, `RealControlControlRange`).
    - has no definition of a numeric range and always returns `true` from `is_valid(...)`.
    - see the non-arithmetic specialization in [`include/cm/cr/ControlRange.h`](../include/cm/cr/ControlRange.h).

##### Diagram
See [`include/cm/cr/ControlRange.h`](../include/cm/cr/ControlRange.h).

##### Usage
JSON configuration fields for numeric `ControlRange` (all optional):
- `"lower_bound"`: finite number or `null`/omitted (default: unbounded below).
- `"upper_bound"`: finite number or `null`/omitted (default: unbounded above).
- `"lower_inclusive"`: boolean (default: `true` when `"lower_bound"` is set; invalid if `"lower_bound"` is omitted/`null`).
- `"upper_inclusive"`: boolean (default: `true` when `"upper_bound"` is set; invalid if `"upper_bound"` is omitted/`null`).

Examples:
```json
// Closed [0.0, 1.0] (100% backward compatible)
{ "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 }

// Half-open (0.0, 2.0] (e.g., SaDE F)
{ "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 2.0, "lower_inclusive": false }

// Unbounded finite reals (-inf, +inf) (e.g., NSDE / SaNSDE F)
{ "classname": "RealControlRange" }
```

Operations:
- `is_valid(object)` checks whether `object` is finite (for floating-point types) and satisfies the configured lower/upper bounds.
- Read-only boundary metadata (for downstream consumers such as out-of-range repair policies):
  - `has_lower_bound()` / `has_upper_bound()`
  - `lower_bound()` / `upper_bound()` (returning `const std::optional<Object>&`)
  - `is_lower_inclusive()` / `is_upper_inclusive()` (returns `false` when unbounded on that side)
  - `is_bounded()` / `is_unbounded()`
- Programmatic configuration: `set_bounds(...)`, `set_lower_bound(val, inclusive = true)`, `clear_lower_bound()`, `set_upper_bound(val, inclusive = true)`, `clear_upper_bound()`.

It is used in `ControlMechanism::generate(...)` and `ControlMechanism::init(...)` via the configured `"repair_policy"` (defaulting to bounded rejection resampling):

```cpp
object = generate_with_repair_policy(*func, *range_, repair_policy_);
// Guarantees range_->is_valid(object) holds for every stored value
return object;
```

##### Design issue
The template specialization for non-arithmetic type
- In current version, the type is concerned with `std::shared_ptr<RealFunction>` and it has no concept of range.

### ControlParameter
Header: [`include/cm/cp/ControlParameter.h`](../include/cm/cp/ControlParameter.h)
##### Description
`ControlParameter` is the storage of new objects generated by `Function::generate(...)`.

According to the ownership of objects on each individual, it has two implementation classes
- All individuals use the unique object, that is, the object is dependent to the use of other individuals.
    - use `SingleControlParameter`.
- All individuals has its own object, that is, objects are independent to each individual.
    - use `MultipleControlParameter`.

Like `ControlRange`, both `SingleControlParameter` and `MultipleControlParameter` have two template versions:
1. arithmetic type (`Integer*`, `Real*`).
    - supports an optional `"initial_value"` configuration (omitted default, numeric constant, or `Function` object). `ControlParameter` only parses and stores this metadata; it has **no dependency on `ControlRange`** and does not execute `Function::generate()` on its own. `ControlMechanism` / `IndirectControlMechanism` own constant validation, `Function`-based initialization, and out-of-range repair.
2. non-arithmetic type (`IntegerControl*`, `RealControl*`).
    - has no `"initial_value"` configuration and inherits the default metadata accessors (`constant_initial_value()` returning `std::nullopt`, `initial_value_function()` returning `nullptr`) and no-op `BaseControlParameter::init(repos)`.

Note that the ownership of objects does **NOT** imply the information source. Individuals have its own object, but it is possible to collect objects from all individuals to adjust.

See `Function` for the details to generate the object.

##### Diagram
![image](adef__ControlParameterSubsystem__ControlParameterDiagram.png)

It also has superclass `BaseControlParameter`.

##### Usage
Operations
- `save(object, index)` to store the object and mark `already_generated` as `true`.
- `set_initial_object(object, index)` to store an initial object while keeping `already_generated` as `false` (used by `ControlMechanism::init(...)`).
- `load(index)` to load the object.
- `number_of_objects()` to return the number of objects.
- `constant_initial_value()` to inspect an explicitly configured numeric constant `"initial_value"` (`std::optional<Object>`, `std::nullopt` if omitted, `Function`-based, or non-arithmetic).
- `initial_value_function()` to inspect a configured `Function`-based `"initial_value"` (`std::shared_ptr<Function<Object>>`, `nullptr` if none).
- `init(repos)` defaults to a no-op on `BaseControlParameter` and is no longer overridden by `SingleControlParameter` / `MultipleControlParameter` to sample `Function`-based initial values.

The following operations manages the flag of already generated:
- `is_already_generated(index)` to return the flag.
- `reset_already_generated(index)` to reset the flag for a single index.
- `reset_all_already_generated()` to reset the flags for all managed objects (used by `ControlMechanism::prepare_generation(...)` when no `PreReproduction` individual-scoped `ControlUpdate` exists).

The parameter `index` is ignored by `SingleControlParameter` because it has only one object.

##### C++ API Migration Notes (`ControlParameter` Decoupling)
As part of centralizing out-of-range repair and initialization inside `ControlMechanism` (Issue #6), the following intentional C++ API breaking changes apply to `ControlParameter` (all JSON configurations remain 100% backward-compatible):
- **Removed `ControlRange` overloads**: `ControlParameter::validate_initial_value(const ControlRange<Object>&)` and `ControlParameter::init(std::shared_ptr<Repository>, const ControlRange<Object>&)` have been removed, and `ControlParameter` headers no longer depend on `ControlRange`.
- **No standalone `Function`-based `init(repos)` execution**: Calling `SingleControlParameter::init(repos)` or `MultipleControlParameter::init(repos)` directly no longer invokes `initial_value_function()->generate()`.
- **Migration**: C++ callers and tests that need range-validated constant checks or `Function`-based `initial_value` initialization must initialize through `ControlMechanism::setup(...)` / `ControlMechanism::init(repos)` (or `IndirectControlMechanism`), rather than invoking `ControlParameter::init(repos)` or `ControlParameter::init(repos, range)` directly. Standalone `ControlParameter` usage remains valid for storage (`save`, `load`, `set_initial_object`, `already_generated` flags), metadata inspection (`constant_initial_value()`, `initial_value_function()`), and `Prototype::clone()` isolation.

They are used in `ControlMechanism::generate(...)`

```cpp
if (is_already_generated(index))
{
    return object loaded from ControlParameter
}
else {
    generate the newer object
    save object to ControlParameter
    return object
}
```

##### Design issue
What the use does `BaseControlParameter` have?
- It is not necessary to expose the template type of `ControlParameter` to others. For examples, `MaxFitnessControlUpdate` does not load object from it, but `SdeFControlUpdate` does.

Why the parameter `index` exist in its operations?
- There is one `ControlMechanism` used by many individuals, so it have to separate which individual uses from population.

Why `is_already_generated(index)` and `reset_already_generated(index)` exist?
- To returning the same result last time if it doesn't reset.
- `IndirectControlMechanism` must need this feature.

### ControlSelection
Header: [`include/cm/cs/ControlSelection.h`](../include/cm/cs/ControlSelection.h)
##### Description
`ControlSelection` use the relation between parent and offspring to adjust the object.

It has many way to use the relation between parent and offspring:
- don't use it
    - use `NonInfoControlSelection`
- check whether offspring is better than or equal to parent
    - use `BetterOffspringControlSelection`
- record every parent/offspring outcome (both improved and non-improved) so scoring functions such as `SuccessScoringFunction` receive both successes and failures
    - use `AllOffspringControlSelection`

See `Function` for the details to adjust the object.

##### Diagram
![image](adef__ControlSelectionSubsystem__ControlSelectionDiagram.png)

##### Usage
See the subclass headers under [`include/cm/cs/`](../include/cm/cs) for required `Parameters` keys.

`select(repos, base_parameter, base_function)` to use the relation between parent and offspring.

It is used in `ControlMechanism::select(...)`

```cpp
void select(std::shared_ptr<Repository> repos)
{
    call ControlSelection::select(...);
}
```

##### Design issue
Why `select(repos, base_parameter, base_function)` accept these parameters?
- `Repository` is to pass information including parent, offspring, target_index, etc.
- `BaseControlParameter` is to adjust the object by loading object from `ControlParameter`.
- `BaseFunction` is to adjust the object. See `Function` for the details.

### ControlUpdate
Header: [`include/cm/cu/ControlUpdate.h`](../include/cm/cu/ControlUpdate.h)
##### Description
`ControlUpdate` use the feature of current population to adjust the object.

Each `ControlUpdate` declares both its lifecycle **phase** (`UpdatePhase`) and its execution **granularity** (`UpdateScope`):
- `UpdatePhase::PreReproduction` (default for custom `ControlUpdate` subclasses; executed before parameter generation in generation $G \ge 1$):
    - Generation-scoped (`UpdateScope::Generation`, invariant across individuals within a generation):
        - the average fitness: `AverageFitnessControlUpdate` (reads `Repository::population_fitness_summary()`)
        - the best fitness according to `Problem::problem_type()`: `BestFitnessControlUpdate` (reads `Repository::population_fitness_summary()`, recording `summary.min` for `MIN` and `summary.max` for `MAX` under `"best"`)
        - the maximum fitness: `MaxFitnessControlUpdate` (reads `Repository::population_fitness_summary()`)
        - the minimum fitness: `MinFitnessControlUpdate` (reads `Repository::population_fitness_summary()`)
    - Individual-scoped (`UpdateScope::Individual`, varies per individual or has per-individual side effects / RNG draws; also the safe default for custom `ControlUpdate` subclasses):
        - the fitness of current individual: `CurrentFitnessControlUpdate`
        - the procedure of F value in the SDE algorithm: `SdeFControlUpdate`
- `UpdatePhase::PostSelection` (executed once per completed generation after all parent–offspring `select()` calls finish):
    - Generation-scoped (`UpdateScope::Generation`):
        - the current completed generation number: `GenerationControlUpdate`

See `Function` for the details to adjust the object.

##### Diagram
![image](adef__ControlUpdateSubsystem__ControlUpdateDiagram.png)

##### Usage
See the subclass headers under [`include/cm/cu/`](../include/cm/cu) for required `Parameters` keys.

- `update_scope()` declares whether this `ControlUpdate` is `UpdateScope::Generation` or `UpdateScope::Individual` (defaults to `UpdateScope::Individual`).
- `update_phase()` declares whether this `ControlUpdate` executes during `UpdatePhase::PreReproduction` or `UpdatePhase::PostSelection` (defaults to `UpdatePhase::PreReproduction`).
- `update(repos, base_parameter, base_function)` applies the update to the target function while remaining stateless and `const`.

They are used in `ControlMechanism::prepare_generation(...)`, `ControlMechanism::prepare_individual(...)` (and standalone `ControlMechanism::prepare(...)`) for `PreReproduction` updates, and in `ControlMechanism::consolidate(...)` for `PostSelection` updates:

```cpp
void prepare_generation(std::shared_ptr<Repository> repos)
{
    for each unique function in ControlFunction {
        for each PreReproduction Generation-scoped ControlUpdate {
            call ControlUpdate::update(repos, update_param, target);
        }
        if (no PreReproduction Individual-scoped ControlUpdate exists) {
            call function->prepare();
        }
    }
    if (no PreReproduction Individual-scoped ControlUpdate exists) {
        call parameter_->reset_all_already_generated();
    }
}

void prepare_individual(std::shared_ptr<Repository> repos)
{
    if (no PreReproduction Individual-scoped ControlUpdate exists) {
        return; // no-op
    }
    for each PreReproduction Individual-scoped ControlUpdate {
        call ControlUpdate::update(repos, update_param, target);
    }
    call function->prepare();
    call parameter_->reset_already_generated(target_index);
}

void consolidate(std::shared_ptr<Repository> repos)
{
    for each unique function in ControlFunction {
        for each PostSelection ControlUpdate {
            call ControlUpdate::update(repos, consolidate_param, target);
        }
        call function->consolidate();
    }
}
```

##### Design issue
Why `update(repos, base_parameter, base_function)` accept these parameters?
- `Repository` is to pass information including target_index, population fitness summary, population size, generation, etc.
- `BaseControlParameter` is to adjust the object by loading object from `ControlParameter`.
- `BaseFunction` is to adjust the object. See `Function` for the details.

Why split `ControlUpdate` across `UpdatePhase` (`PreReproduction` vs. `PostSelection`) and `UpdateScope` (`Generation` vs. `Individual`)?
- Separating pre-reproduction preparation from post-selection consolidation eliminates the structural ambiguity between reading current-population inputs before generating parameters and consolidating buffered parent–offspring feedback after selection finishes (removing `G - 1` workarounds and preventing premature consolidation on generation 1 or wasted preparation after termination).
- Within pre-reproduction preparation, separating generation-level and individual-level granularity ensures each unique function prepares once per generation whenever there are no individual-scoped pre-reproduction updates, while preserving per-individual `Function::prepare()` and RNG ordering whenever an individual-scoped update (such as `CurrentFitnessControlUpdate` or `SdeFControlUpdate`) is present.

### ControlFunction
Header: [`include/cm/cf/ControlFunction.h`](../include/cm/cf/ControlFunction.h)
##### Description
`ControlFunction` is the storage of `Function` that adjusts the object.

According to the adjustment of the object, it has the following usage
- the adjustment doesn't need additional informations.
    - use `SingleControlFunction`.
- the adjustment needs informations that is dependent to other individuals.
    - use `SingleControlFunction`.
- the adjustment needs informations that is independent to each individual.
    - use `MultipleControlFunction`.

##### Diagram
![image](adef__ControlFunctionSubsystem__ControlFunctionDiagram.png)

The subclasses manages one or many `BaseFunction`.

##### Usage
Operations
- `at(index)` to return the function.
- `number_of_functions()` to return the number of unique managed functions (`1` for `SingleControlFunction` when set, `N` for `MultipleControlFunction`).
- `for_each_function(func)` to invoke `func` once for each unique managed function (used by `ControlMechanism::prepare_generation(...)` and `ControlMechanism::consolidate(...)`).

The parameter `index` is ignored by `SingleControlFunction` because it has only one function.

They are used in `ControlMechanism::generate(...)`

```cpp
function = ControlFunction::at(index)
object = generate the newer object from function
save object to ControlParameter
return object
```

##### Design issue
Why the use of `SingleControlFunction` when the adjustment doesn't need additional informations?
- It means there are no information to adjust, that is the adjustment doesn't be effected by others, so the usage of `SingleControlFunction` or `MultipleControlFunction` are fine, and the choice of `SingleControlFunction` uses less memory.

Why the parameter `index` exist in its operations?
- There is one `ControlMechanism` used by many individuals, so it have to separate which individual uses from population.

## Function
Headers: [`include/cm/cf/func/BaseFunction.h`](../include/cm/cf/func/BaseFunction.h), [`include/cm/cf/func/Function.h`](../include/cm/cf/func/Function.h)
##### Description
`Function` represents the method to adjust the object.

The adjustment can be seen as the formula with many inputs and one output. Implementations of `ControlSelection` and `ControlUpdate` are the process of passing inputs into the formula, and its calculation result is the output, the adjusted object.

The output is obtained by calling `generate()`. The formula generates the calculation result according to its internal states across two explicit lifecycle operations—`prepare()` (pre-reproduction synchronization of distribution/formula parameters) and `consolidate()` (post-selection aggregation of buffered parent–offspring feedback or periodic schedules)—while `record(...)` passes inputs into it. For example, suppose there is a Normal distribution with mean and standard deviation:

1. use `record(...)` to pass the newer value of mean and/or standard deviation into the formula.
2. use `prepare()` before parameter generation to pull the latest mean and standard deviation used by the distribution.
3. use `generate()` to generate random number according to the Normal distribution.
4. after environmental selection records parent–offspring feedback via `record(...)`, use `consolidate()` to aggregate buffered feedback into updated state for subsequent generations.

Note that `record(...)` does **NOT** change values used by the distribution immediately; `consolidate()` aggregates feedback at the end of a completed generation and `prepare()` synchronizes formula/distribution parameters before the next generation's draws.

`Function` implements the [Composite pattern](https://en.wikipedia.org/wiki/Composite_pattern) so that the input is also `Function`.

For example, there is also the Normal distribution with mean and standard deviation. The value of the mean may be a constant value or a dynamic value generated by the uniform distribution or a feedback-driven `LearningPeriodFunction`, so the mean can be seen as the output of the child formula.

Let's give the same example to explain more details: there is the Normal distribution `NormalDis` with mean `mean` and standard deviation `stddev`. Both `mean` and `stddev` are `Function`s:

1. during pre-reproduction, `prepare()` traverses children (`mean->prepare()`, `stddev->prepare()`) and refreshes `NormalDis`'s active mean and standard deviation from `mean->generate()` and `stddev->generate()` without triggering feedback consolidation.
2. `generate()` draws random numbers from `NormalDis` with the prepared mean and standard deviation.
3. during environmental selection, `record(...)` buffers parent–offspring outcomes into feedback nodes (such as `mean`).
4. after environmental selection completes, `consolidate()` traverses children (`mean->consolidate()`, `stddev->consolidate()`) to finalize completed-generation feedback or learning-period updates.

The value generated by `mean` is based on what formula the `mean` is, and `NormalDis` use its output as `NormalDis`'s mean.

You can see that `Function` has tree structures caused by the Composite pattern. The Composite and Leaf Component listed below:
- Composite
    - `CauchyDisFunction`
    - `NormalDisFunction`
    - `UniformDisFunction`
    - `LearningPeriodFunction`
    - `FitnessGuidedFunction` (backward-compatible legacy specializations: `IsadeFFunction`, `IsadeCrFunction`)
    - `ProbabilisticSwitchFunction` (backward-compatible legacy classes: `JdeFFunction`, `JdeCrFunction`)
    - `ExtremumRatioFunction` (backward-compatible legacy alias: `DepdFFunction`)
    - `DifferentialCombinationFunction` (backward-compatible legacy specialization: `SdeFFunction`)
- Leaf Component
    - `ConstantFunction`
    - `VariableFunction`
    - `GatherInfoFunction`
        - `MedianFunction`
    - `RandomSelectionFunction`
    - `ScoredFunction`
        - `RouletteWheelSelectionFunction`
        - `WeightedAverageFunction`

##### Diagram
See the headers under [`include/cm/cf/func/`](../include/cm/cf/func).

It has superclass `BaseFunction`.

Although `Function` has the ability to support Composite, Leaf Component is derived from it for the convenience. (see Design issue)

##### Usage
See the subclass headers under [`include/cm/cf/func/`](../include/cm/cf/func) for configuration keys and `record(...)` contracts.

Operations:
- `add_function(function)` to add a component.
- `get_function(name)` and `get_all_controlfunctions()` to return the component by its name or all components.
- `set_function_name(name)` and `function_name()` to set/get the function name.
- `number_of_parameters()` to return the number of parameters to be record.

Mainly operations to adjust the object:
- `generate()` to generate the new object.

It is used in `ControlMechanism::generate(...)`

```cpp
object = Function::generate()
save object to ControlParameter
return object
```

- `record(params, name)` to pass inputs into the component called name.
- `record(params, parent, offspring, name)` is similar to above but it needs parent and offspring used in `ControlSelection`.

They are used in `ControlSelection::select(...)` and `ControlUpdate::update(...)`

- `prepare()` to synchronize formula/distribution state before parameter generation (default implementation recursively calls `prepare()` on child functions). Used in `ControlMechanism::prepare_generation(...)`, `ControlMechanism::prepare_individual(...)`, and `ControlMechanism::prepare(...)`.
- `consolidate()` to aggregate buffered parent–offspring feedback or advance periodic/learning-period state once a generation finishes environmental selection (default implementation recursively calls `consolidate()` on child functions). Used in `ControlMechanism::consolidate(...)`. As defense-in-depth, `LearningPeriodFunction::consolidate()` also tracks the last consolidated generation so repeated calls within the same generation trigger its wrapped `object->consolidate()` at most once.
- `for_each_controlled_function(func)` to visit any `BaseFunction` instances held as controlled objects (such as candidate distributions inside `RandomSelectionFunction` or `RouletteWheelSelectionFunction`), enabling `IndirectControlMechanism::consolidate(...)` to consolidate all candidate leaves—including leaves unselected in the current generation.

Learning-period modes (`LearningPeriodFunction`):
- Optional JSON field `"mode"` selects the learning-period consolidation schedule and memory windowing behavior (invalid values fail fast with `std::invalid_argument` during `setup()`):
  - `"fixed_period"` (default when omitted or `null`): consolidates at the end of 1-indexed completed generations $G = LP, 2 \cdot LP, \dots$ ($G \ge 1 \text{ and } G \bmod LP == 0$) over outcomes recorded during the just-completed $LP$-generation block and clears period memory on each consolidation (unless the wrapped function opts into `"memory_retention": "rolling"`, see below) so generations $G + 1 \dots G + LP$ use the updated value (used by `SaDE_2005` and `SaNSDE`).
  - `"sliding_window"`: performs no consolidation during warm-up generations $1 \dots LP - 1$, then consolidates at the end of every completed generation $G \ge LP$ over outcomes strictly from the trailing $LP$ completed generations $[G - LP + 1, G]$ and advances the active recording generation to $G + 1$ so generation $G + 1$ uses the updated value (used by `SaDE_2009`).
- In `"sliding_window"` mode, `LearningPeriodFunction` drives generation-age windowing on wrapped memory-backed `Function` leaves (`MedianFunction`, `WeightedAverageFunction`, or `RouletteWheelSelectionFunction`) through `BaseFunction`'s generation-window hooks (`set_generation_window_mode()`, `reset_generation_window()`, `set_active_generation()`, `evict_before_generation()`), which propagate recursively across intermediate composite `Function` subtrees (such as `NormalDisFunction`, `CauchyDisFunction`, or `ProbabilisticSwitchFunction`). Eviction is strictly by generation age ($LP$ generations)—not fixed scalar entry count—so empty generations still advance the window and expire older records. Because generation-age windowing conflicts with sample-count rolling retention, `"sliding_window"` cannot be combined with any wrapped child component configured with `"memory_retention": "rolling"` (fails fast with `std::invalid_argument` during `setup()`).
- Nested `LearningPeriodFunction` instances sharing the same `consolidate()` chain (directly or through intermediate composite `Function` children, regardless of whether the outer mode is `"fixed_period"` or `"sliding_window"`) are rejected during `setup()` with `std::invalid_argument`. Function-valued candidates held as controlled objects (such as candidate distributions inside `RealControlRouletteWheelSelectionFunction` or `RealControlRandomSelectionFunction` updated independently by `IndirectControlMechanism`) remain supported and may each wrap their own `LearningPeriodFunction`.

Post-consolidation memory retention (`MedianFunction`, `WeightedAverageFunction`, `RouletteWheelSelectionFunction`):
- Optional JSON field `"memory_retention"` (also accessible via `set_memory_retention()` / `memory_retention()` using `MemoryRetention` in `cm/cf/func/MemoryRetention.h`) controls whether recorded sample buffers are cleared or retained across `consolidate()` calls on `MedianFunction` (`IntegerMedianFunction`, `RealMedianFunction`), `WeightedAverageFunction`, and `RouletteWheelSelectionFunction` (`Integer`, `Real`, `IntegerControl`, `RealControl`):
  - `"reset"` (default when omitted or `null`): clears the recorded sample buffer after each `consolidate()` call (batch / reset-on-consolidate semantics; 100% backward-compatible with all existing configurations).
  - `"rolling"`: retains recorded entries across `consolidate()` calls as a trailing fixed-capacity sample window with strict FIFO eviction bounded by the function's configured capacity (`storage_size`, `object_size`, or per-candidate `score_size`). While fewer than $K$ entries have been recorded, all recorded entries are retained without zero-padding; once $K$ entries are stored, each new `record()` evicts the oldest entry.
- Any other value (wrong type, unknown string, or wrong casing) fails fast with `std::invalid_argument` during `setup()` without mutating prior state.
- Degenerate and lifecycle invariants in `"rolling"` mode:
  - `MedianFunction`: preserves `initial_value` (or current median) while `0` entries have been recorded; `storage_size == 0` is a safe no-op.
  - `WeightedAverageFunction`: preserves `initial_value` (or current weighted average) whenever no positive-score entry exists in the retained buffer; `object_size == 0` is a safe no-op.
  - `RouletteWheelSelectionFunction`: recomputes each candidate's mean score from its retained trailing `score_size` scores (preserving uniform fallback when all candidate scores are non-positive, and still applying optional `"probability_floor"`); `score_size == 0` safely discards scores without invoking `ScoringFunction::calculate_score()` while still rejecting unknown candidates.
  - Repeated `setup()` calls reset retained buffers, counters, and active generation-window state cleanly (and revert `"memory_retention"` to `"reset"` if omitted/`null`).
  - `Prototype::clone()` preserves deep-copy isolation of retained buffers, FIFO write cursors, and configured `MemoryRetention`.
- Example (standalone rolling median recomputed every generation over the 50 most recent samples without wrapping in `LearningPeriodFunction`):
  ```json
  {
      "classname": "RealMedianFunction",
      "storage_size": 50,
      "initial_value": 0.5,
      "memory_retention": "rolling"
  }
  ```
- Interaction with `LearningPeriodFunction`:
  - Standalone (no `LearningPeriodFunction`): consolidates every generation over the trailing $K$ samples.
  - Inside `LearningPeriodFunction` with `"mode": "fixed_period"`: valid; consolidates every $LP$ completed generations over the trailing $K$ samples retained across period boundaries.
  - Inside `LearningPeriodFunction` with `"mode": "sliding_window"`: disallowed (throws `std::invalid_argument` during `setup()`). Programmatically, `set_generation_window_mode(true)` and `set_memory_retention(MemoryRetention::Rolling)` are likewise mutually exclusive.

Comparison of memory/window policies:

| Policy | Configuration | When `consolidate()` runs | What is evicted | Effect of empty generations |
| --- | --- | --- | --- | --- |
| Reset-on-consolidate (default) | `"memory_retention": "reset"` (or omitted/`null`), standalone or in `LearningPeriodFunction` `"fixed_period"` | Every generation (standalone) or every $LP$ generations (`fixed_period`) | Entire buffer cleared after each `consolidate()` (FIFO-capped at $K$ within a single batch) | Empty batch leaves prior `MedianFunction` / `WeightedAverageFunction` value unchanged and resets `RouletteWheelSelectionFunction` scores to `0` (uniform fallback) |
| Sample-count rolling retention | `"memory_retention": "rolling"`, standalone or in `LearningPeriodFunction` `"fixed_period"` | Every generation (standalone) or every $LP$ generations (`fixed_period`) | Only the oldest sample when recorded count exceeds capacity $K$ (`storage_size` / `object_size` / per-candidate `score_size`) | Does **not** evict older samples; the same trailing $\le K$ samples remain retained |
| Generation-age sliding window | `LearningPeriodFunction` `"mode": "sliding_window"` (with inner `"memory_retention"` omitted/`null`/`"reset"`) | Every generation $G \ge LP$ after warm-up ($1 \dots LP - 1$) | All generation-tagged buckets older than $G - LP + 1$ (strictly by generation age, not scalar sample count) | Counts as an elapsed generation and expires records older than $LP$ generations |

Probability floor (`RouletteWheelSelectionFunction`):
- Optional JSON field `"probability_floor"` (non-negative finite `double`, default `0.0`; also accessible via `set_probability_floor()` / `probability_floor()`) specifies an additive floor $\varepsilon$ applied to each candidate's non-negative raw score prior to normalization.
- When omitted or `0.0`, strict zero-weight normalization is preserved (matching `SaNSDE` 2008).
- When $\varepsilon > 0$, each candidate receives pre-normalization weight $\max(\text{raw score}_k, 0) + \varepsilon$ (with zero-trial candidates treated as $0.0 + \varepsilon = \varepsilon$, never `NaN`), preventing candidate starvation after zero-win periods (matching `SaDE` 2009). Negative or non-finite values fail fast with `std::invalid_argument`.

Generalized semantically named `Function` components (and backward-compatible legacy aliases):
- **`FitnessGuidedFunction`** (consolidating `IsadeFFunction` and `IsadeCrFunction`):
  - Adapts a real-valued parameter with probability `"tau"`: when `"current"` is strictly better than `"average"` (per `Problem::problem_type()`), returns $\text{lower\_bound} + (\text{object} - \text{lower\_bound}) \cdot \text{ratio}$ (with the same overflow-safe half-scaling and exact `MIN`/`MAX` negation duality); when `"average"` is better than or equal to `"current"`, draws uniformly from $[\text{lower\_bound}, \text{upper\_bound})$ (returning `lower_bound` if equal, and rejecting non-finite or inverted bounds with `std::invalid_argument`); otherwise retains `"object"`.
  - Requires `"object"`, `"average"`, `"current"`, `"tau"`, and exactly one of `"best"` (direction-agnostic, pair with `BestFitnessControlUpdate`), `"min"` (`MIN`-only), or `"max"` (`MAX`-only). Optional `"lower_bound"` (default `0.0`) and `"upper_bound"` (default `1.0`) accept any real-valued `Function` or `null`.
  - During `init(repos)`, pairing `"min"` with `Problem::MAX` or `"max"` with `Problem::MIN` fails fast with `std::invalid_argument`.
  - Legacy `IsadeFFunction` (fixed `[0.1, 1.0]`) and `IsadeCrFunction` (fixed `[0.0, 1.0]`) remain 100% backward-compatible in both C++ and JSON.
  - Example (ISADE $F$ with customizable bounds and direction-agnostic `"best"`):
    ```json
    {
        "classname": "FitnessGuidedFunction",
        "object": { "classname": "RealVariableFunction", "object": 0.5 },
        "best": { "classname": "RealVariableFunction" },
        "average": { "classname": "RealVariableFunction" },
        "current": { "classname": "RealVariableFunction" },
        "tau": { "classname": "RealConstantFunction", "object": 0.1 },
        "lower_bound": { "classname": "RealConstantFunction", "object": 0.1 },
        "upper_bound": { "classname": "RealConstantFunction", "object": 1.0 }
    }
    ```
- **`ProbabilisticSwitchFunction<T>`** (generalizing `JdeFFunction` and `JdeCrFunction`):
  - Registered under all four controlled-type aliases: `IntegerProbabilisticSwitchFunction`, `RealProbabilisticSwitchFunction`, `IntegerControlProbabilisticSwitchFunction`, and `RealControlProbabilisticSwitchFunction`.
  - Composes `"object"` (`Function<Object>`, default/retained branch compatible with `BetterOffspringControlSelection` / `AllOffspringControlSelection`), `"candidate"` (`Function<Object>`, replacement branch), and `"probability"` (`Function<double>`, always real-valued regardless of `T`).
  - `prepare()` refreshes the cached `probability` and starts a new preparation cycle. `generate()` rejects non-finite probabilities with `std::invalid_argument`, draws $r \sim \mathcal{U}[0, 1)$, and selects `candidate` when $r < \text{probability}$ or `object` otherwise. Each branch runs `prepare()` on its first selection in that cycle and `generate()` on every selection. This keeps stochastic parameters stable across `"resample"` attempts and prevents unused branches from consuming random draws.
  - Generation-window updates propagate recursively through `object`, `candidate`, and `probability` subtrees (via `BaseFunction`), including unselected and composite branches. A wrapping `LearningPeriodFunction` in `"sliding_window"` mode rejects `"memory_retention": "rolling"` anywhere in those child subtrees.
  - Legacy `JdeFFunction` (preserving its historical `lower_bound + u * upper_bound` span semantics) and `JdeCrFunction` remain 100% backward-compatible in both C++ and JSON.
  - Example (jDE $F$ using true interval endpoints $[0.1, 1.0)$):
    ```json
    {
        "classname": "RealProbabilisticSwitchFunction",
        "object": { "classname": "RealVariableFunction", "object": 0.5 },
        "candidate": {
            "classname": "RealUniformDisFunction",
            "lower_bound": { "classname": "RealConstantFunction", "object": 0.1 },
            "upper_bound": { "classname": "RealConstantFunction", "object": 1.0 }
        },
        "probability": { "classname": "RealConstantFunction", "object": 0.1 }
    }
    ```
- **`ExtremumRatioFunction`** (generalizing `DepdFFunction`):
  - Computes $\max(\text{lower\_bound}, 1 - \min(|\min|, |\max|) / \max(|\min|, |\max|))$ (returning `lower_bound` when `min == max`, and $\max(\text{lower\_bound}, 0.0)$ when $|\min| = |\max|$).
  - Requires `"min"` and `"max"`; optional `"lower_bound"` defaults to `0.0` when omitted or `null`. Legacy `DepdFFunction` remains 100% backward-compatible (requiring `"lower_bound"`).
  - Example (DEPD $F$):
    ```json
    {
        "classname": "ExtremumRatioFunction",
        "min": { "classname": "RealVariableFunction" },
        "max": { "classname": "RealVariableFunction" },
        "lower_bound": { "classname": "RealConstantFunction", "object": 0.4 }
    }
    ```
- **`DifferentialCombinationFunction`** (generalizing and fixing `SdeFFunction`):
  - Computes $p_0 + \text{scale}() \cdot \sum_{j=0}^{(m-1)/2 - 1} (p_{2j+1} - p_{2j+2})$ for odd `number_of_parameters` $m \ge 3$ (failing fast with `std::invalid_argument` during `setup()` on `0`, `1`, even, negative, or non-integer values).
  - Both `record` overloads accept the parameter vector when the name is empty or matches the function's own name, such as `"mean"` when nested in a normal distribution. A size mismatch throws `std::logic_error`. Other names route to the matching child (`"scale"` on `DifferentialCombinationFunction`, `"rand"` on legacy `SdeFFunction`), returning `false` if no child matches. When mounted under a parent slot with the same name as its own scaling child (for example, `DifferentialCombinationFunction` in `RealCauchyDisFunction`'s `"scale"` slot), `cauchy->record(params, "scale")` updates the differential function itself; to update the inner `"scale"` child directly from C++, address the child instance explicitly:
    ```cpp
    auto dc = cauchy->get_function("scale");
    cauchy->record({0.4, 0.9, 0.1}, "scale");  // updates dc (outputs 0.8 when inner scale is 0.5)
    dc->get_function("scale")->record({0.25}); // updates inner scale child to 0.25 (dc now outputs 0.6)
    ```
  - Legacy `SdeFFunction` remains 100% backward-compatible (retaining child name `"rand"`) while gaining odd-count validation and named `record(..., "rand")` forwarding.
  - Example (SDE $F$):
    ```json
    {
        "classname": "DifferentialCombinationFunction",
        "scale": {
            "classname": "RealNormalDisFunction",
            "mean": { "classname": "RealConstantFunction", "object": 0.0 },
            "stddev": { "classname": "RealConstantFunction", "object": 0.5 }
        },
        "number_of_parameters": 3
    }
    ```

Hardened `setup()` validation across `Function` classes:
- Required and optional child functions, function-valued controlled objects, and `"scoring_function"` on `ScoredFunction` subclasses (`RouletteWheelSelectionFunction`, `WeightedAverageFunction`) must specify a non-empty, registered `classname` compatible with the expected type. The parser checks compatibility before invoking the child's `setup()`. Optional children may be omitted or `null`.
- `RandomSelectionFunction` and `RouletteWheelSelectionFunction` require a non-empty `object` array during `setup()` (while preserving the `std::logic_error` guard in `generate()` for default-constructed instances). The `bool` specializations of `ConstantFunction`, `VariableFunction`, `RandomSelectionFunction`, and `RouletteWheelSelectionFunction` accept JSON `true` and `false` and reject numeric substitutes.
- `FitnessGuidedFunction`, `ProbabilisticSwitchFunction`, `ExtremumRatioFunction`, `DifferentialCombinationFunction`, their legacy counterparts (`IsadeFFunction`, `IsadeCrFunction`, `JdeFFunction`, `JdeCrFunction`, `DepdFFunction`, `SdeFFunction`), and existing composite/container/scored/memory functions (`NormalDisFunction`, `CauchyDisFunction`, `UniformDisFunction`, `RandomSelectionFunction`, `RouletteWheelSelectionFunction`, `WeightedAverageFunction`, `MedianFunction`, `GatherInfoFunction`, `ScoredFunction`, `LearningPeriodFunction`, `ConstantFunction`, `VariableFunction`) validate child/element types and numeric formats—including non-negative integer capacity/period fields (`score_size`, `object_size`, `storage_size`, `learning_period`) within `unsigned int` range while still permitting explicit `0`—fail-fast with `std::invalid_argument` (preserving prior valid state on failure) and atomically replace prior state on repeated `setup()` calls. `NormalDisFunction::generate()` (finite `mean` and `stddev >= 0`, returning `mean` directly when `stddev == 0`), `CauchyDisFunction::generate()` (finite `location` and `scale > 0`), `UniformDisFunction::generate()` (finite bounds/span with `lower_bound <= upper_bound`), and `FitnessGuidedFunction::generate()` (unconditional upfront finite bounds validation prior to RNG consumption) guard against invalid distribution parameters with `std::invalid_argument`.

Direct C++ initialization across `Function` subclasses:
- **Leaf, selection, and memory functions**:
  - `ConstantFunction<T>(object)` / `set_object()` / `object()` (rejects null on `std::shared_ptr` variants; clones via `ControlledObject::create(...)`).
  - `VariableFunction<T>(object)` / `set_object()` / `object()` (preserves empty/`nullptr` support; clones non-null `std::shared_ptr` values via `ControlledObject::create(...)`).
  - `RandomSelectionFunction<T>(objects)` / `set_objects()` / `objects()` (rejects empty lists and null `std::shared_ptr` elements; clones each candidate independently).
  - `MedianFunction<T>(storage_size, initial_value, retention = MemoryRetention::Reset)` / `set_storage_size()` / `set_initial_value()` / `set_memory_retention()` / `storage_size()` / `initial_value()` / `memory_retention()`.
  - `ScoredFunction<T>::set_scoring_function()` (rejects null; stores directly without cloning) and `scoring_function()`.
  - `WeightedAverageFunction(WeightedAverageFunction::Config)` / `set_object_size()` / `set_initial_value()` / `object_size()` / `initial_value()`.
  - `RouletteWheelSelectionFunction<T>(Config)` / `set_score_size()` / `set_objects()` / `score_size()` / `objects()` (alongside `set_probability_floor()` / `probability_floor()` and `set_memory_retention()` / `memory_retention()`).
- **Period-gating function (`LearningPeriodFunction<T>`)**:
  - `LearningPeriodFunction<T>(object, learning_period, mode = LearningPeriodMode::FixedPeriod)` and `set_object()` / `set_learning_period()` / `set_mode()` instantiate the internal `"generation"` (`IntegerVariableFunction`) child directly without requiring `PrototypeManager`, enforce all nesting and `SlidingWindow` vs. `MemoryRetention::Rolling` invariants, and synchronize generation-window mode on `"object"`.
- **Distribution functions (`UniformDisFunction<T>`, `NormalDisFunction<T>`, `CauchyDisFunction<T>`)**:
  - Accept strongly typed `FunctionPtr` children in constructors and `void` setters (`set_lower_bound()` / `set_upper_bound()`, `set_mean()` / `set_stddev()`, `set_location()` / `set_scale()`), cloning each child before naming so passing the same `shared_ptr` to both slots (e.g., `RealNormalDisFunction(c, c)`) never clobbers child lookup names.
  - Also provide scalar convenience constructors (`RealUniformDisFunction(0.1, 1.0)`, `IntegerUniformDisFunction(0, 10)`, `RealNormalDisFunction(0.5, 0.3)`, `RealCauchyDisFunction(0.0, 1.0)`) that validate scalar parameters fail-fast and automatically wrap them into `ConstantFunction<T>` children.
- **Composite & generalized formula functions**:
  - `ProbabilisticSwitchFunction<T>(object, candidate, probability)` and `set_object()` / `set_candidate()` / `set_probability()`.
  - `FitnessGuidedFunction` exposes public `enum class BestInputMode { Best, Min, Max }`, aggregate `Config`, `explicit FitnessGuidedFunction(Config)`, `set_object()` / `set_best_input()` / `set_average()` / `set_current()` / `set_tau()` / `set_lower_bound()` / `set_upper_bound()` (passing `nullptr` restores defaults `0.0` / `1.0`), and `best_input_mode()`. `IsadeCrFunction` and `IsadeFFunction` expose 5-child aggregate `Config` structs (excluding bound overrides) and disallow `set_lower_bound()` / `set_upper_bound()` to preserve fixed `[0.0, 1.0]` / `[0.1, 1.0]` bounds.
  - `JdeCrFunction(object, tau)` and `JdeFFunction(object, lower_bound, upper_bound, tau)` with matching `void` setters.
  - `ExtremumRatioFunction(min_fn, max_fn, lower_bound = nullptr)` with `set_min()` / `set_max()` / `set_lower_bound()` (clearing optional `lower_bound` restores `0.0`), and `DepdFFunction(min_fn, max_fn, lower_bound)` requiring a non-null `lower_bound`.
  - `DifferentialCombinationFunction(scale_fn, number_of_parameters)` (`set_scale()`, `set_number_of_parameters()`) and `SdeFFunction(rand_fn, number_of_parameters)` (`set_rand()`, `set_number_of_parameters()`), enforcing odd `number_of_parameters >= 3`.

##### Design issue
What the use does `BaseFunction` have?
- It is not necessary to expose the template type, mainly `generate()`, to others if they just use `prepare()`, `consolidate()`, or `record(...)`.

Why `Function` has the ability to support Composite, doesn't use `CompositeFunction`?
- This is also an alternative. If it is used, users have to check whether the function is Composite, through additional interface such as `is_composite()`, to access the component for the use of passing inputs.

Why `record(...)` needs these parameters?
- `params` is `std::any` because `Function` not only accepts the `Object` type but also other types, e.g. `LearningPeriodFunction`'s `Object` type depends on component `object` while it also accepts an `int` parameter into component `generation`.
- `params` is `std::vector` because it is possible to accept many inputs.
- `name` is used to specify what component to pass. If it is empty, inputs is accepted by this function.
- `parent` and `offspring` are used in `ControlSelection`.
