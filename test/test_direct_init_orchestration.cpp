#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "adef.h"
#include "BoundedRepair.h"
#include "Configuration.h"
#include "Crossover.h"
#include "DEBinomial.h"
#include "DECrossover.h"
#include "DEEnvironmentalSelection.h"
#include "DEMutation.h"
#include "DERand.h"
#include "DEReproduction.h"
#include "DEVariantY.h"
#include "Evaluator.h"
#include "Evolution.h"
#include "Experiment.h"
#include "ExperimentalStatistics.h"
#include "Individual.h"
#include "Initializer.h"
#include "Mutation.h"
#include "Parameters.h"
#include "Population.h"
#include "Problem.h"
#include "PrototypeManager.h"
#include "Random.h"
#include "ReflectiveRepair.h"
#include "Repair.h"
#include "Repository.h"
#include "Statistics.h"
#include "System.h"
#include "SystemStatistics.h"
#include "cm/cm.h"
#include "problem/problem.h"

namespace {

bool require(bool condition, const std::string& message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << std::endl;
        return false;
    }
    return true;
}

template<typename ExceptionType, typename Callable>
bool require_throws(Callable&& fn, const std::string& message)
{
    try {
        fn();
    }
    catch (const ExceptionType&) {
        return true;
    }
    catch (const std::exception& ex) {
        std::cerr << "FAIL: " << message << " (caught unexpected exception: "
                  << ex.what() << ")" << std::endl;
        return false;
    }
    catch (...) {
        std::cerr << "FAIL: " << message << " (caught unknown exception)"
                  << std::endl;
        return false;
    }
    std::cerr << "FAIL: " << message << " (no exception thrown)" << std::endl;
    return false;
}

bool file_exists(const std::string& filename)
{
    std::ifstream ifs(filename, std::ios::binary);
    return ifs.is_open();
}

std::string read_file_text(const std::string& filename)
{
    std::ifstream ifs(filename, std::ios::binary);
    if (!ifs.is_open()) {
        throw std::runtime_error("Failed to open file: " + filename);
    }
    return std::string((std::istreambuf_iterator<char>(ifs)),
                       std::istreambuf_iterator<char>());
}

class TempFilesGuard
{
public:
    TempFilesGuard() = default;
    explicit TempFilesGuard(std::string filename)
    {
        files_.push_back(std::move(filename));
    }

    ~TempFilesGuard()
    {
        for (const auto& file : files_) {
            std::remove(file.c_str());
        }
    }

    void track(std::string filename)
    {
        files_.push_back(std::move(filename));
    }

    void track_experiment_csvs(const std::string& prefix,
                               unsigned int runs,
                               const std::vector<std::string>& item_suffixes = {})
    {
        track(prefix + ".csv");
        for (unsigned int r = 1; r <= runs; ++r) {
            const std::string run_prefix = prefix + "_run" + std::to_string(r);
            track(run_prefix + "_best_fitness.csv");
            for (const auto& suffix : item_suffixes) {
                track(run_prefix + "_" + suffix + ".csv");
            }
        }
    }

    void track_system_csvs(const std::string& prefix)
    {
        track(prefix + "_FEs.csv");
        track(prefix + "_Error.csv");
        track(prefix + "_Fitness_so_far.csv");
        track(prefix + "_success_performance.csv");
    }

    TempFilesGuard(const TempFilesGuard&) = delete;
    TempFilesGuard& operator=(const TempFilesGuard&) = delete;

private:
    std::vector<std::string> files_;
};

adef::Configuration load_json_config(const std::string& json_text,
                                     const std::string& filename)
{
    TempFilesGuard guard(filename);
    {
        std::ofstream ofs(filename, std::ios::binary);
        if (!ofs.is_open()) {
            throw std::runtime_error("Failed to create temp JSON: " + filename);
        }
        ofs << json_text;
    }

    adef::Configuration config;
    if (!config.load_config(filename)) {
        throw std::runtime_error("Failed to load test JSON: " + filename);
    }
    return config;
}

std::shared_ptr<adef::RealControlMechanism> make_constant_real_cm(
    double value,
    double lower = 0.0,
    double upper = 1.0)
{
    adef::RealControlMechanism::Config cfg;
    cfg.range = std::make_shared<adef::RealControlRange>(lower, upper);
    cfg.parameter = std::make_shared<adef::RealSingleControlParameter>();
    cfg.function = std::make_shared<adef::SingleControlFunction>(
        std::make_shared<adef::RealConstantFunction>(value));
    cfg.selection = std::make_shared<adef::NonInfoControlSelection>();
    return std::make_shared<adef::RealControlMechanism>(std::move(cfg));
}

adef::Repository::Config make_classic_de_repo_config(
    std::string algorithm_name = "ClassicDE",
    std::shared_ptr<adef::Problem> problem = nullptr,
    unsigned int max_generation = 10,
    std::size_t pop_size = 12,
    double f_val = 0.5,
    double cr_val = 0.5)
{
    adef::Repository::Config cfg;
    cfg.algorithm_name = std::move(algorithm_name);
    cfg.evolution = std::make_shared<adef::Evolution>(max_generation);
    cfg.problem = problem ? std::move(problem) : std::make_shared<adef::Sphere>(5);
    cfg.population = std::make_shared<adef::Population>(pop_size);
    cfg.reproduction = std::make_shared<adef::DEReproduction>();
    cfg.environmental_selection = std::make_shared<adef::DEEnvironmentalSelection>();
    cfg.mutation = std::make_shared<adef::DEMutation>(
        std::make_shared<adef::DERand>(),
        std::make_shared<adef::DEVariantY>(1),
        make_constant_real_cm(f_val));
    cfg.crossover = std::make_shared<adef::DECrossover>(
        std::make_shared<adef::DEBinomial>(),
        make_constant_real_cm(cr_val));
    cfg.repair = std::make_shared<adef::ReflectiveRepair>();
    return cfg;
}

std::shared_ptr<adef::Repository> make_classic_de_repo(
    std::string algorithm_name = "ClassicDE",
    std::shared_ptr<adef::Problem> problem = nullptr,
    unsigned int max_generation = 10,
    std::size_t pop_size = 12,
    double f_val = 0.5,
    double cr_val = 0.5,
    std::vector<adef::Statistics::Item> stat_items = {})
{
    auto cfg = make_classic_de_repo_config(
        std::move(algorithm_name),
        std::move(problem),
        max_generation,
        pop_size,
        f_val,
        cr_val);
    if (!stat_items.empty()) {
        cfg.statistics = std::make_shared<adef::Statistics>(std::move(stat_items));
    }
    return std::make_shared<adef::Repository>(std::move(cfg));
}

std::shared_ptr<adef::Repository> make_jde_repo(
    std::string algorithm_name,
    std::shared_ptr<adef::Problem> problem,
    unsigned int max_generation,
    unsigned int pop_size,
    std::vector<adef::Statistics::Item> stat_items)
{
    adef::RealControlMechanism::Config f_cfg;
    f_cfg.range = std::make_shared<adef::RealControlRange>(0.1, 1.0);
    f_cfg.parameter = std::make_shared<adef::RealMultipleControlParameter>(pop_size);
    f_cfg.function = std::make_shared<adef::MultipleControlFunction>(
        pop_size,
        std::make_shared<adef::JdeFFunction>(
            std::make_shared<adef::RealVariableFunction>(0.5),
            std::make_shared<adef::RealConstantFunction>(0.1),
            std::make_shared<adef::RealConstantFunction>(0.9),
            std::make_shared<adef::RealConstantFunction>(0.1)));
    f_cfg.selection = std::make_shared<adef::RealBetterOffspringControlSelection>();

    adef::RealControlMechanism::Config cr_cfg;
    cr_cfg.range = std::make_shared<adef::RealControlRange>(0.0, 1.0);
    cr_cfg.parameter = std::make_shared<adef::RealMultipleControlParameter>(pop_size);
    cr_cfg.function = std::make_shared<adef::MultipleControlFunction>(
        pop_size,
        std::make_shared<adef::JdeCrFunction>(
            std::make_shared<adef::RealVariableFunction>(0.9),
            std::make_shared<adef::RealConstantFunction>(0.1)));
    cr_cfg.selection = std::make_shared<adef::RealBetterOffspringControlSelection>();

    adef::Repository::Config cfg;
    cfg.algorithm_name = std::move(algorithm_name);
    cfg.evolution = std::make_shared<adef::Evolution>(max_generation);
    cfg.problem = std::move(problem);
    cfg.statistics = std::make_shared<adef::Statistics>(std::move(stat_items));
    cfg.population = std::make_shared<adef::Population>(pop_size);
    cfg.reproduction = std::make_shared<adef::DEReproduction>();
    cfg.environmental_selection = std::make_shared<adef::DEEnvironmentalSelection>();
    cfg.mutation = std::make_shared<adef::DEMutation>(
        std::make_shared<adef::DERand>(),
        std::make_shared<adef::DEVariantY>(1),
        std::make_shared<adef::RealControlMechanism>(std::move(f_cfg)));
    cfg.crossover = std::make_shared<adef::DECrossover>(
        std::make_shared<adef::DEBinomial>(),
        std::make_shared<adef::RealControlMechanism>(std::move(cr_cfg)));
    cfg.repair = std::make_shared<adef::ReflectiveRepair>();
    return std::make_shared<adef::Repository>(std::move(cfg));
}

std::shared_ptr<adef::Repository> make_sansde_repo(
    std::string algorithm_name,
    std::shared_ptr<adef::Problem> problem,
    unsigned int max_generation,
    unsigned int pop_size,
    unsigned int learning_period,
    std::vector<adef::Statistics::Item> stat_items)
{
    adef::RealControlRouletteWheelSelectionFunction::Config rws_cfg;
    rws_cfg.scoring_function = std::make_shared<adef::SuccessScoringFunction>();
    rws_cfg.score_size = pop_size * learning_period;
    rws_cfg.objects = {
        std::make_shared<adef::RealNormalDisFunction>(0.5, 0.3),
        std::make_shared<adef::RealCauchyDisFunction>(0.0, 1.0)
    };

    adef::RealControlControlMechanism::Config inner_f_cfg;
    inner_f_cfg.range = std::make_shared<adef::RealControlControlRange>();
    inner_f_cfg.parameter =
        std::make_shared<adef::RealControlMultipleControlParameter>(pop_size);
    inner_f_cfg.function = std::make_shared<adef::SingleControlFunction>(
        std::make_shared<adef::RealControlLearningPeriodFunction>(
            std::make_shared<adef::RealControlRouletteWheelSelectionFunction>(
                std::move(rws_cfg)),
            learning_period));
    inner_f_cfg.selection =
        std::make_shared<adef::RealControlAllOffspringControlSelection>();
    inner_f_cfg.updates = { std::make_shared<adef::GenerationControlUpdate>() };

    adef::RealIndirectControlMechanism::Config f_cfg;
    f_cfg.range = std::make_shared<adef::RealControlRange>();
    f_cfg.parameter = std::make_shared<adef::RealMultipleControlParameter>(pop_size);
    f_cfg.selection = std::make_shared<adef::NonInfoControlSelection>();
    f_cfg.inner_mechanism =
        std::make_shared<adef::RealControlControlMechanism>(std::move(inner_f_cfg));

    adef::WeightedAverageFunction::Config wa_cfg;
    wa_cfg.scoring_function =
        std::make_shared<adef::ImprovedPercentageScoringFunction>();
    wa_cfg.object_size = pop_size * learning_period;
    wa_cfg.initial_value = 0.5;

    adef::SadeCrControlMechanism::Config cr_cfg;
    cr_cfg.range = std::make_shared<adef::RealControlRange>(0.0, 1.0);
    cr_cfg.parameter = std::make_shared<adef::RealMultipleControlParameter>(pop_size);
    cr_cfg.function = std::make_shared<adef::SingleControlFunction>(
        std::make_shared<adef::RealNormalDisFunction>(
            std::make_shared<adef::RealLearningPeriodFunction>(
                std::make_shared<adef::WeightedAverageFunction>(std::move(wa_cfg)),
                learning_period),
            std::make_shared<adef::RealConstantFunction>(0.1)));
    cr_cfg.selection = std::make_shared<adef::RealBetterOffspringControlSelection>();
    cr_cfg.updates = { std::make_shared<adef::GenerationControlUpdate>() };

    adef::Repository::Config cfg;
    cfg.algorithm_name = std::move(algorithm_name);
    cfg.evolution = std::make_shared<adef::Evolution>(max_generation);
    cfg.problem = std::move(problem);
    cfg.statistics = std::make_shared<adef::Statistics>(std::move(stat_items));
    cfg.population = std::make_shared<adef::Population>(pop_size);
    cfg.reproduction = std::make_shared<adef::DEReproduction>();
    cfg.environmental_selection = std::make_shared<adef::DEEnvironmentalSelection>();
    cfg.mutation = std::make_shared<adef::DEMutation>(
        std::make_shared<adef::DERand>(),
        std::make_shared<adef::DEVariantY>(1),
        std::make_shared<adef::RealIndirectControlMechanism>(std::move(f_cfg)));
    cfg.crossover = std::make_shared<adef::DECrossover>(
        std::make_shared<adef::DEBinomial>(),
        std::make_shared<adef::SadeCrControlMechanism>(std::move(cr_cfg)));
    cfg.repair = std::make_shared<adef::ReflectiveRepair>();
    return std::make_shared<adef::Repository>(std::move(cfg));
}

// ============================================================================
// 1. DEMutation & DECrossover direct init, setters, getters, null-safety, clone
// ============================================================================
bool test_de_operators_direct_init()
{
    // Default construction preserves null slots
    {
        adef::DEMutation def_mut;
        const adef::DEMutation& const_def_mut = def_mut;
        if (!require(def_mut.variant_x() == nullptr &&
                         const_def_mut.variant_x() == nullptr &&
                         def_mut.variant_y() == nullptr &&
                         const_def_mut.variant_y() == nullptr &&
                         def_mut.f() == nullptr &&
                         const_def_mut.f() == nullptr,
                     "Default DEMutation must leave all component slots null")) {
            return false;
        }

        adef::DECrossover def_cr;
        const adef::DECrossover& const_def_cr = def_cr;
        if (!require(def_cr.variant_z() == nullptr &&
                         const_def_cr.variant_z() == nullptr &&
                         def_cr.cr() == nullptr &&
                         const_def_cr.cr() == nullptr,
                     "Default DECrossover must leave all component slots null")) {
            return false;
        }
    }

    auto vx1 = std::make_shared<adef::DERand>();
    auto vy1 = std::make_shared<adef::DEVariantY>(1);
    auto f1 = make_constant_real_cm(0.5);
    auto vz1 = std::make_shared<adef::DEBinomial>();
    auto cr1 = make_constant_real_cm(0.9);

    // Constructor rejects any null argument fail-fast
    if (!require_throws<std::invalid_argument>(
            [&]() { adef::DEMutation m(nullptr, vy1, f1); },
            "DEMutation(null, vy, f) must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() { adef::DEMutation m(vx1, nullptr, f1); },
            "DEMutation(vx, null, f) must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() { adef::DEMutation m(vx1, vy1, nullptr); },
            "DEMutation(vx, vy, null) must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() { adef::DECrossover c(nullptr, cr1); },
            "DECrossover(null, cr) must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() { adef::DECrossover c(vz1, nullptr); },
            "DECrossover(vz, null) must throw std::invalid_argument")) {
        return false;
    }

    // Direct construction stores shared_ptr handles directly without cloning
    adef::DEMutation mut(vx1, vy1, f1);
    const adef::DEMutation& const_mut = mut;
    if (!require(mut.variant_x() == vx1 && const_mut.variant_x() == vx1 &&
                     mut.variant_y() == vy1 && const_mut.variant_y() == vy1 &&
                     mut.f() == f1 && const_mut.f() == f1,
                 "DEMutation must store passed shared_ptr handles directly")) {
        return false;
    }

    adef::DECrossover cross(vz1, cr1);
    const adef::DECrossover& const_cross = cross;
    if (!require(cross.variant_z() == vz1 && const_cross.variant_z() == vz1 &&
                     cross.cr() == cr1 && const_cross.cr() == cr1,
                 "DECrossover must store passed shared_ptr handles directly")) {
        return false;
    }

    // Setters reject nullptr without mutating prior state
    if (!require_throws<std::invalid_argument>(
            [&]() { mut.set_variant_x(nullptr); },
            "DEMutation::set_variant_x(nullptr) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { mut.set_variant_y(nullptr); },
            "DEMutation::set_variant_y(nullptr) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { mut.set_f(nullptr); },
            "DEMutation::set_f(nullptr) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { cross.set_variant_z(nullptr); },
            "DECrossover::set_variant_z(nullptr) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { cross.set_cr(nullptr); },
            "DECrossover::set_cr(nullptr) must throw")) {
        return false;
    }
    if (!require(mut.variant_x() == vx1 && mut.variant_y() == vy1 && mut.f() == f1 &&
                     cross.variant_z() == vz1 && cross.cr() == cr1,
                 "Failed DE operator setters must preserve prior state")) {
        return false;
    }

    // Valid setters replace components directly without cloning
    auto vx2 = std::make_shared<adef::DERand>();
    auto vy2 = std::make_shared<adef::DEVariantY>(2);
    auto f2 = make_constant_real_cm(0.7);
    auto vz2 = std::make_shared<adef::DEBinomial>();
    auto cr2 = make_constant_real_cm(0.3);

    mut.set_variant_x(vx2);
    mut.set_variant_y(vy2);
    mut.set_f(f2);
    cross.set_variant_z(vz2);
    cross.set_cr(cr2);
    if (!require(mut.variant_x() == vx2 && mut.variant_y() == vy2 && mut.f() == f2 &&
                     cross.variant_z() == vz2 && cross.cr() == cr2,
                 "DE operator setters must store replacements directly")) {
        return false;
    }

    // setup() atomic failure preserves prior state
    {
        adef::PrototypeManager pm;
        adef::register_type(pm);
        auto bad_mut_cfg = load_json_config(R"({
            "classname": "DEMutation",
            "DEVariantX": { "classname": "DERand" },
            "DEVariantY": { "classname": "DERand" },
            "F": {
                "classname": "RealControlMechanism",
                "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
                "ControlParameter": { "classname": "RealSingleControlParameter" },
                "ControlFunction": {
                    "classname": "SingleControlFunction",
                    "Function": { "classname": "RealConstantFunction", "object": 0.5 }
                },
                "ControlSelection": { "classname": "NonInfoControlSelection" },
                "ControlUpdate": []
            }
        })", "test_dio_bad_mut.json");
        if (!require_throws<std::invalid_argument>(
                [&]() { mut.setup(bad_mut_cfg, pm); },
                "DEMutation::setup with incompatible DEVariantY must throw") ||
            !require(mut.variant_x() == vx2 && mut.variant_y() == vy2 && mut.f() == f2,
                     "Failed DEMutation::setup must preserve prior state")) {
            return false;
        }

        auto bad_cr_cfg = load_json_config(R"({
            "classname": "DECrossover",
            "DEVariantZ": { "classname": "DERand" },
            "CR": {
                "classname": "RealControlMechanism",
                "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
                "ControlParameter": { "classname": "RealSingleControlParameter" },
                "ControlFunction": {
                    "classname": "SingleControlFunction",
                    "Function": { "classname": "RealConstantFunction", "object": 0.5 }
                },
                "ControlSelection": { "classname": "NonInfoControlSelection" },
                "ControlUpdate": []
            }
        })", "test_dio_bad_cr.json");
        if (!require_throws<std::invalid_argument>(
                [&]() { cross.setup(bad_cr_cfg, pm); },
                "DECrossover::setup with incompatible DEVariantZ must throw") ||
            !require(cross.variant_z() == vz2 && cross.cr() == cr2,
                     "Failed DECrossover::setup must preserve prior state")) {
            return false;
        }
    }

    // clone() deep-copy isolation
    {
        auto mut_clone = mut.clone();
        auto cross_clone = cross.clone();
        if (!require(mut_clone != nullptr &&
                         mut_clone->variant_x() != mut.variant_x() &&
                         mut_clone->variant_y() != mut.variant_y() &&
                         mut_clone->f() != mut.f() &&
                         mut_clone->variant_y()->number_of_difference_vector() == 2 &&
                         cross_clone != nullptr &&
                         cross_clone->variant_z() != cross.variant_z() &&
                         cross_clone->cr() != cross.cr(),
                     "DEMutation::clone and DECrossover::clone must deep-copy components")) {
            return false;
        }
        mut_clone->variant_y()->set_number_of_difference_vector(1);
        mut_clone->f()->set_repair_policy(adef::ParameterRepairPolicy::clamp());
        cross_clone->cr()->set_repair_policy(adef::ParameterRepairPolicy::clamp());
        if (!require(mut.variant_y()->number_of_difference_vector() == 2 &&
                         mut.f()->repair_policy() ==
                             adef::ParameterRepairPolicy::resample() &&
                         cross.cr()->repair_policy() ==
                             adef::ParameterRepairPolicy::resample(),
                     "Mutating cloned DE operators must not affect originals")) {
            return false;
        }
    }

    // Null-safety guards on incomplete DEMutation and DECrossover
    {
        auto repos = make_classic_de_repo();
        repos->init(std::make_shared<adef::Random>(1u));

        adef::DEMutation incomplete_mut;
        if (!require_throws<std::logic_error>(
                [&]() { incomplete_mut.init(repos); },
                "Incomplete DEMutation::init must throw std::logic_error") ||
            !require_throws<std::logic_error>(
                [&]() { incomplete_mut.mutate(repos); },
                "Incomplete DEMutation::mutate must throw std::logic_error")) {
            return false;
        }

        // Complete DEMutation without init() (missing random_) fails fast in mutate()
        adef::DEMutation uninit_mut(vx1, vy1, f1);
        if (!require_throws<std::logic_error>(
                [&]() { uninit_mut.mutate(repos); },
                "DEMutation::mutate before init() must throw std::logic_error")) {
            return false;
        }

        adef::DECrossover incomplete_cr;
        auto ind_a = std::make_shared<adef::Individual>(3);
        auto ind_b = std::make_shared<adef::Individual>(3);
        if (!require_throws<std::logic_error>(
                [&]() { incomplete_cr.init(repos); },
                "Incomplete DECrossover::init must throw std::logic_error") ||
            !require_throws<std::logic_error>(
                [&]() { incomplete_cr.crossover(repos); },
                "Incomplete DECrossover::crossover(repos) must throw std::logic_error") ||
            !require_throws<std::logic_error>(
                [&]() { incomplete_cr.crossover(ind_a, ind_b, 0.5); },
                "Incomplete DECrossover::crossover(ind, ind, cr) must throw std::logic_error")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 2. Repository Config, auto-defaults, setters, init() guards, clone isolation
// ============================================================================
bool test_repository_direct_init()
{
    // Config auto-defaults algorithm_name + 4 algorithm-agnostic slots
    {
        auto cfg = make_classic_de_repo_config();
        cfg.algorithm_name = adef::Repository::Config{}.algorithm_name; // "algorithm"
        auto evo = cfg.evolution;
        auto prob = cfg.problem;
        auto pop = cfg.population;
        auto repro = cfg.reproduction;
        auto env = cfg.environmental_selection;
        auto mut = cfg.mutation;
        auto cross = cfg.crossover;
        auto rep = cfg.repair;

        auto repo = std::make_shared<adef::Repository>(std::move(cfg));
        if (!require(repo->algorithm_name() == "algorithm" &&
                         repo->statistics() != nullptr &&
                         repo->parameters() != nullptr &&
                         repo->initializer() != nullptr &&
                         repo->evaluator() != nullptr &&
                         repo->evolution() == evo &&
                         repo->problem() == prob &&
                         repo->population() == pop &&
                         repo->reproduction() == repro &&
                         repo->environmental_selection() == env &&
                         repo->mutation() == mut &&
                         repo->crossover() == cross &&
                         repo->repair() == rep,
                     "Repository(Config) must auto-default 4 generic slots and store required handles directly")) {
            return false;
        }

        // Verify auto-defaulted Repository can initialize and evolve cleanly
        repo->init(std::make_shared<adef::Random>(123u));
        repo->evolution()->evolve(repo);
        if (!require(repo->statistics()->number_of_fitness_evaluations() > 0,
                     "Auto-defaulted Repository must execute Evolution::evolve cleanly")) {
            return false;
        }
    }

    // Explicit non-null generic slots in Config are stored directly without cloning
    {
        auto cfg = make_classic_de_repo_config("ExplicitRepo");
        auto stats = std::make_shared<adef::Statistics>(
            std::vector<adef::Statistics::Item>{adef::Statistics::Item::f});
        auto params = std::make_shared<adef::Parameters>();
        auto init = std::make_shared<adef::Initializer>();
        auto eval = std::make_shared<adef::Evaluator>();
        cfg.statistics = stats;
        cfg.parameters = params;
        cfg.initializer = init;
        cfg.evaluator = eval;

        adef::Repository repo(std::move(cfg));
        if (!require(repo.algorithm_name() == "ExplicitRepo" &&
                         repo.statistics() == stats &&
                         repo.parameters() == params &&
                         repo.initializer() == init &&
                         repo.evaluator() == eval,
                     "Repository(Config) must store explicit generic slots directly")) {
            return false;
        }
    }

    // Each of the 8 required slots being null fails fast with std::invalid_argument
    {
        auto check_missing_required = [](const std::string& label, auto clear_fn) {
            auto cfg = make_classic_de_repo_config();
            clear_fn(cfg);
            return require_throws<std::invalid_argument>(
                [&]() { adef::Repository r(std::move(cfg)); },
                "Repository(Config) with null " + label + " must throw std::invalid_argument");
        };

        if (!check_missing_required("evolution", [](auto& c) { c.evolution = nullptr; }) ||
            !check_missing_required("problem", [](auto& c) { c.problem = nullptr; }) ||
            !check_missing_required("population", [](auto& c) { c.population = nullptr; }) ||
            !check_missing_required("reproduction", [](auto& c) { c.reproduction = nullptr; }) ||
            !check_missing_required("environmental_selection", [](auto& c) { c.environmental_selection = nullptr; }) ||
            !check_missing_required("mutation", [](auto& c) { c.mutation = nullptr; }) ||
            !check_missing_required("crossover", [](auto& c) { c.crossover = nullptr; }) ||
            !check_missing_required("repair", [](auto& c) { c.repair = nullptr; })) {
            return false;
        }
    }

    // All 13 setters: reject null on all 12 component slots (preserving prior state), store directly on valid
    {
        auto repo = make_classic_de_repo("OrigAlg");
        auto orig_evo = repo->evolution();
        auto orig_prob = repo->problem();
        auto orig_stats = repo->statistics();
        auto orig_params = repo->parameters();
        auto orig_init = repo->initializer();
        auto orig_eval = repo->evaluator();
        auto orig_pop = repo->population();
        auto orig_repro = repo->reproduction();
        auto orig_env = repo->environmental_selection();
        auto orig_mut = repo->mutation();
        auto orig_cross = repo->crossover();
        auto orig_rep = repo->repair();

        if (!require_throws<std::invalid_argument>([&]() { repo->set_evolution(nullptr); }, "set_evolution(null)") ||
            !require_throws<std::invalid_argument>([&]() { repo->set_problem(nullptr); }, "set_problem(null)") ||
            !require_throws<std::invalid_argument>([&]() { repo->set_statistics(nullptr); }, "set_statistics(null)") ||
            !require_throws<std::invalid_argument>([&]() { repo->set_parameters(nullptr); }, "set_parameters(null)") ||
            !require_throws<std::invalid_argument>([&]() { repo->set_initializer(nullptr); }, "set_initializer(null)") ||
            !require_throws<std::invalid_argument>([&]() { repo->set_evaluator(nullptr); }, "set_evaluator(null)") ||
            !require_throws<std::invalid_argument>([&]() { repo->set_population(nullptr); }, "set_population(null)") ||
            !require_throws<std::invalid_argument>([&]() { repo->set_reproduction(nullptr); }, "set_reproduction(null)") ||
            !require_throws<std::invalid_argument>([&]() { repo->set_environmental_selection(nullptr); }, "set_environmental_selection(null)") ||
            !require_throws<std::invalid_argument>([&]() { repo->set_mutation(nullptr); }, "set_mutation(null)") ||
            !require_throws<std::invalid_argument>([&]() { repo->set_crossover(nullptr); }, "set_crossover(null)") ||
            !require_throws<std::invalid_argument>([&]() { repo->set_repair(nullptr); }, "set_repair(null)")) {
            return false;
        }
        if (!require(repo->evolution() == orig_evo &&
                         repo->problem() == orig_prob &&
                         repo->statistics() == orig_stats &&
                         repo->parameters() == orig_params &&
                         repo->initializer() == orig_init &&
                         repo->evaluator() == orig_eval &&
                         repo->population() == orig_pop &&
                         repo->reproduction() == orig_repro &&
                         repo->environmental_selection() == orig_env &&
                         repo->mutation() == orig_mut &&
                         repo->crossover() == orig_cross &&
                         repo->repair() == orig_rep,
                     "Failed Repository setters must preserve prior state")) {
            return false;
        }

        auto new_evo = std::make_shared<adef::Evolution>(25);
        auto new_prob = std::make_shared<adef::Rastrigin>(4);
        auto new_stats = std::make_shared<adef::Statistics>();
        auto new_params = std::make_shared<adef::Parameters>();
        auto new_init = std::make_shared<adef::Initializer>();
        auto new_eval = std::make_shared<adef::Evaluator>();
        auto new_pop = std::make_shared<adef::Population>(10);
        auto new_repro = std::make_shared<adef::DEReproduction>();
        auto new_env = std::make_shared<adef::DEEnvironmentalSelection>();
        auto new_mut = std::make_shared<adef::DEMutation>(
            std::make_shared<adef::DERand>(),
            std::make_shared<adef::DEVariantY>(1),
            make_constant_real_cm(0.6));
        auto new_cross = std::make_shared<adef::DECrossover>(
            std::make_shared<adef::DEBinomial>(),
            make_constant_real_cm(0.8));
        auto new_rep = std::make_shared<adef::BoundedRepair>();

        repo->set_algorithm_name("RenamedAlg");
        repo->set_evolution(new_evo);
        repo->set_problem(new_prob);
        repo->set_statistics(new_stats);
        repo->set_parameters(new_params);
        repo->set_initializer(new_init);
        repo->set_evaluator(new_eval);
        repo->set_population(new_pop);
        repo->set_reproduction(new_repro);
        repo->set_environmental_selection(new_env);
        repo->set_mutation(new_mut);
        repo->set_crossover(new_cross);
        repo->set_repair(new_rep);

        if (!require(repo->algorithm_name() == "RenamedAlg" &&
                         repo->evolution() == new_evo &&
                         repo->problem() == new_prob &&
                         repo->statistics() == new_stats &&
                         repo->parameters() == new_params &&
                         repo->initializer() == new_init &&
                         repo->evaluator() == new_eval &&
                         repo->population() == new_pop &&
                         repo->reproduction() == new_repro &&
                         repo->environmental_selection() == new_env &&
                         repo->mutation() == new_mut &&
                         repo->crossover() == new_cross &&
                         repo->repair() == new_rep,
                     "Repository setters must store new values and pointers directly")) {
            return false;
        }

        // set_population invalidates cached population_fitness_summary_
        auto pop_a = std::make_shared<adef::Population>(
            std::vector<std::shared_ptr<adef::Individual>>{
                std::make_shared<adef::Individual>(std::vector<double>{0.0}, std::vector<double>{10.0}, 10.0)
            });
        auto pop_b = std::make_shared<adef::Population>(
            std::vector<std::shared_ptr<adef::Individual>>{
                std::make_shared<adef::Individual>(std::vector<double>{0.0}, std::vector<double>{42.0}, 42.0)
            });
        repo->set_population(pop_a);
        {
            auto scope = repo->enter_read_only_population_scope();
            const auto summary_a = repo->population_fitness_summary();
            repo->set_population(pop_b);
            const auto summary_b = repo->population_fitness_summary();
            if (!require(summary_a.min == 10.0 && summary_b.min == 42.0,
                         "set_population must clear cached population_fitness_summary_")) {
                return false;
            }
        }
    }

    // Repository::init() null-safety guards (stack object, null Random, all 12 missing slots)
    {
        auto rng = std::make_shared<adef::Random>(7u);

        // Stack-allocated Repository (not managed by shared_ptr)
        adef::Repository stack_repo(make_classic_de_repo_config());
        if (!require_throws<std::logic_error>(
                [&]() { stack_repo.init(rng); },
                "Stack Repository::init must throw std::logic_error")) {
            return false;
        }

        // Null Random argument
        auto full_repo = make_classic_de_repo();
        if (!require_throws<std::invalid_argument>(
                [&]() { full_repo->init(nullptr); },
                "Repository::init(nullptr) must throw std::invalid_argument")) {
            return false;
        }

        // Default-constructed Repository (all 12 slots missing)
        auto empty_repo = std::make_shared<adef::Repository>();
        if (!require_throws<std::logic_error>(
                [&]() { empty_repo->init(rng); },
                "Default Repository::init must throw std::logic_error")) {
            return false;
        }

        // Missing exactly 1 of each of the 12 slots on an incrementally assembled Repository
        for (int omit = 0; omit < 12; ++omit) {
            auto r = std::make_shared<adef::Repository>();
            if (omit != 0) r->set_evolution(std::make_shared<adef::Evolution>(5));
            if (omit != 1) r->set_problem(std::make_shared<adef::Sphere>(3));
            if (omit != 2) r->set_statistics(std::make_shared<adef::Statistics>());
            if (omit != 3) r->set_parameters(std::make_shared<adef::Parameters>());
            if (omit != 4) r->set_initializer(std::make_shared<adef::Initializer>());
            if (omit != 5) r->set_evaluator(std::make_shared<adef::Evaluator>());
            if (omit != 6) r->set_population(std::make_shared<adef::Population>(6));
            if (omit != 7) r->set_reproduction(std::make_shared<adef::DEReproduction>());
            if (omit != 8) r->set_environmental_selection(std::make_shared<adef::DEEnvironmentalSelection>());
            if (omit != 9) {
                r->set_mutation(std::make_shared<adef::DEMutation>(
                    std::make_shared<adef::DERand>(),
                    std::make_shared<adef::DEVariantY>(1),
                    make_constant_real_cm(0.5)));
            }
            if (omit != 10) {
                r->set_crossover(std::make_shared<adef::DECrossover>(
                    std::make_shared<adef::DEBinomial>(),
                    make_constant_real_cm(0.5)));
            }
            if (omit != 11) r->set_repair(std::make_shared<adef::ReflectiveRepair>());

            if (!require_throws<std::logic_error>(
                    [&]() { r->init(rng); },
                    "Repository::init missing slot #" + std::to_string(omit) +
                        " must throw std::logic_error") ||
                !require(r->random() == nullptr,
                         "Failed Repository::init must not commit random_")) {
                return false;
            }
        }
    }

    // Repository::clone() deep-copy isolation
    {
        auto orig = make_classic_de_repo("OrigClone", std::make_shared<adef::Sphere>(4), 10);
        auto cloned = orig->clone();
        if (!require(cloned != nullptr &&
                         cloned->algorithm_name() == "OrigClone" &&
                         cloned->problem() != orig->problem() &&
                         cloned->evolution() != orig->evolution() &&
                         cloned->mutation() != orig->mutation() &&
                         cloned->crossover() != orig->crossover(),
                     "Repository::clone must deep-copy all configured slots")) {
            return false;
        }
        cloned->set_algorithm_name("MutatedClone");
        cloned->evolution()->set_max_generation(99);
        if (!require(orig->algorithm_name() == "OrigClone" &&
                         orig->evolution()->max_generation() == 10,
                     "Mutating cloned Repository must not affect original")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 3. Experiment Config, dynamic name(), set_name/clear_name, run() guards, clone
// ============================================================================
bool test_experiment_direct_init()
{
    TempFilesGuard guard;

    // Default-constructed Experiment
    {
        adef::Experiment def_exp;
        if (!require(def_exp.name() == "experiment" &&
                         def_exp.number_of_runs() == 0 &&
                         def_exp.random() == nullptr &&
                         def_exp.statistics() == nullptr &&
                         def_exp.repository() == nullptr,
                     "Default Experiment getters must return expected defaults")) {
            return false;
        }
    }

    // Config rejects null repository
    if (!require_throws<std::invalid_argument>(
            []() {
                adef::Experiment::Config cfg;
                cfg.number_of_runs = 2;
                adef::Experiment exp(std::move(cfg));
            },
            "Experiment(Config) with null repository must throw std::invalid_argument")) {
        return false;
    }

    // Config auto-defaults random (auto-seeded) and statistics; derives name dynamically
    {
        auto repo = make_classic_de_repo("AutoAlg", std::make_shared<adef::Sphere>(4), 5, 10);
        adef::Experiment::Config cfg;
        cfg.repository = repo;

        adef::Experiment exp(std::move(cfg));
        const adef::Experiment& const_exp = exp;
        if (!require(exp.number_of_runs() == 0 &&
                         exp.random() != nullptr &&
                         exp.random()->is_auto_seeded() &&
                         exp.statistics() != nullptr &&
                         exp.repository() == repo &&
                         const_exp.repository() == repo &&
                         exp.name() == "AutoAlg_Sphere",
                     "Experiment(Config) must auto-seed Random, create ExperimentalStatistics, and derive name()")) {
            return false;
        }
    }

    // Dynamic name() derivation vs explicit override and CSV output prefixes
    {
        auto repo = make_classic_de_repo("DynAlg", std::make_shared<adef::Sphere>(4), 4, 10);
        auto rng = std::make_shared<adef::Random>(2026u);
        auto stats = std::make_shared<adef::ExperimentalStatistics>();

        adef::Experiment::Config cfg;
        cfg.number_of_runs = 1;
        cfg.random = rng;
        cfg.statistics = stats;
        cfg.repository = repo;

        auto exp = std::make_shared<adef::Experiment>(std::move(cfg));
        if (!require(exp->random() == rng &&
                         exp->statistics() == stats &&
                         exp->repository() == repo &&
                         exp->name() == "DynAlg_Sphere",
                     "Experiment(Config) must store explicit handles directly")) {
            return false;
        }

        // Dynamic updates without explicit name override
        exp->repository()->set_problem(std::make_shared<adef::Rastrigin>(4));
        if (!require(exp->name() == "DynAlg_Rastrigin",
                     "Experiment::name() must reflect Repository::set_problem immediately")) {
            return false;
        }

        exp->repository()->set_algorithm_name("DynAlgV2");
        if (!require(exp->name() == "DynAlgV2_Rastrigin",
                     "Experiment::name() must reflect Repository::set_algorithm_name immediately")) {
            return false;
        }

        auto repo_ackley = make_classic_de_repo("SwapAlg", std::make_shared<adef::Ackley>(4), 4, 10);
        exp->set_repository(repo_ackley);
        if (!require(exp->name() == "SwapAlg_Ackley",
                     "Experiment::name() must reflect Experiment::set_repository immediately")) {
            return false;
        }

        // Verify actual CSV filenames use the dynamically derived prefix (not stale DynAlg_Sphere)
        guard.track_experiment_csvs("SwapAlg_Ackley", 1);
        guard.track_experiment_csvs("DynAlg_Sphere", 1);
        exp->run();
        if (!require(file_exists("SwapAlg_Ackley.csv") &&
                         file_exists("SwapAlg_Ackley_run1_best_fitness.csv") &&
                         !file_exists("DynAlg_Sphere.csv"),
                     "Experiment::run() must use dynamic name() prefix without stale filenames")) {
            return false;
        }

        // Explicit name override freezes name() across Repository/Problem mutations until clear_name()
        exp->set_name("test_dio_explicit_exp");
        exp->repository()->set_problem(std::make_shared<adef::Rosenbrock>(4));
        exp->repository()->set_algorithm_name("IgnoredWhileExplicit");
        if (!require(exp->name() == "test_dio_explicit_exp",
                     "Explicit Experiment::set_name() must override dynamic derivation")) {
            return false;
        }

        guard.track_experiment_csvs("test_dio_explicit_exp", 1);
        exp->run();
        if (!require(file_exists("test_dio_explicit_exp.csv") &&
                         file_exists("test_dio_explicit_exp_run1_best_fitness.csv"),
                     "Experiment::run() must honor explicit set_name() prefix")) {
            return false;
        }

        exp->clear_name();
        if (!require(exp->name() == "IgnoredWhileExplicit_Rosenbrock",
                     "Experiment::clear_name() must restore dynamic name() derivation")) {
            return false;
        }
    }

    // Config::name explicit override + clone() isolation
    {
        auto repo = make_classic_de_repo("BaseAlg", std::make_shared<adef::Sphere>(4), 4, 10);
        adef::Experiment::Config cfg;
        cfg.number_of_runs = 2;
        cfg.random = std::make_shared<adef::Random>(55u);
        cfg.repository = repo;
        cfg.name = "explicit_from_cfg";

        adef::Experiment exp(std::move(cfg));
        auto exp_clone = exp.clone();
        if (!require(exp.name() == "explicit_from_cfg" &&
                         exp_clone->name() == "explicit_from_cfg" &&
                         exp_clone->number_of_runs() == 2 &&
                         exp_clone->random() != exp.random() &&
                         exp_clone->statistics() != exp.statistics() &&
                         exp_clone->repository() != exp.repository(),
                     "Experiment::clone must preserve explicit name and deep-copy components")) {
            return false;
        }
        exp_clone->clear_name();
        exp_clone->repository()->set_algorithm_name("CloneOnlyAlg");
        if (!require(exp.name() == "explicit_from_cfg" &&
                         exp_clone->name() == "CloneOnlyAlg_Sphere",
                     "Mutating cloned Experiment must not affect original")) {
            return false;
        }
    }

    // Setters reject null without mutating prior state
    {
        auto repo = make_classic_de_repo();
        auto rng = std::make_shared<adef::Random>(10u);
        auto stats = std::make_shared<adef::ExperimentalStatistics>();
        adef::Experiment exp;
        exp.set_number_of_runs(3);
        exp.set_random(rng);
        exp.set_statistics(stats);
        exp.set_repository(repo);

        if (!require_throws<std::invalid_argument>([&]() { exp.set_random(nullptr); }, "Experiment::set_random(null)") ||
            !require_throws<std::invalid_argument>([&]() { exp.set_statistics(nullptr); }, "Experiment::set_statistics(null)") ||
            !require_throws<std::invalid_argument>([&]() { exp.set_repository(nullptr); }, "Experiment::set_repository(null)")) {
            return false;
        }
        if (!require(exp.number_of_runs() == 3 &&
                         exp.random() == rng &&
                         exp.statistics() == stats &&
                         exp.repository() == repo,
                     "Failed Experiment setters must preserve prior state")) {
            return false;
        }
    }

    // Experiment::run() null-safety guards
    {
        auto repo = make_classic_de_repo("GuardAlg", std::make_shared<adef::Sphere>(4), 3, 10);
        auto rng = std::make_shared<adef::Random>(11u);
        auto stats = std::make_shared<adef::ExperimentalStatistics>();

        // Missing random_
        {
            adef::Experiment exp;
            exp.set_number_of_runs(1);
            exp.set_statistics(stats);
            exp.set_repository(repo);
            if (!require_throws<std::logic_error>(
                    [&]() { exp.run(); },
                    "Experiment::run with null random_ must throw std::logic_error")) {
                return false;
            }
        }
        // Missing statistics_
        {
            adef::Experiment exp;
            exp.set_number_of_runs(1);
            exp.set_random(rng);
            exp.set_repository(repo);
            if (!require_throws<std::logic_error>(
                    [&]() { exp.run(); },
                    "Experiment::run with null statistics_ must throw std::logic_error")) {
                return false;
            }
        }
        // Missing repository_
        {
            adef::Experiment exp;
            exp.set_number_of_runs(1);
            exp.set_random(rng);
            exp.set_statistics(stats);
            if (!require_throws<std::logic_error>(
                    [&]() { exp.run(); },
                    "Experiment::run with null repository_ must throw std::logic_error")) {
                return false;
            }
        }
        // Incomplete repository_ (fails fast in Repository::init before writing any files)
        {
            auto incomplete_repo = std::make_shared<adef::Repository>();
            incomplete_repo->set_algorithm_name("IncompleteRepo");
            incomplete_repo->set_problem(std::make_shared<adef::Sphere>(4));
            adef::Experiment exp;
            exp.set_number_of_runs(1);
            exp.set_random(rng);
            exp.set_statistics(stats);
            exp.set_repository(incomplete_repo);
            exp.set_name("test_dio_incomplete_repo");
            guard.track_experiment_csvs("test_dio_incomplete_repo", 1);

            if (!require_throws<std::logic_error>(
                    [&]() { exp.run(); },
                    "Experiment::run with incomplete Repository must throw std::logic_error") ||
                !require(!file_exists("test_dio_incomplete_repo.csv") &&
                             exp.run_seeds().empty(),
                         "Failed Experiment::run must not write CSVs or record uninitialized run seeds")) {
                return false;
            }
        }
    }

    return true;
}

// ============================================================================
// 4. System Config, setters, SystemStatistics order validation, guards, clone
// ============================================================================
class NullExperimentSystem : public adef::System
{
public:
    void inject_null_experiment()
    {
        experiments_.push_back(nullptr);
    }

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<NullExperimentSystem>(*this);
    }
};

bool test_system_direct_init()
{
    TempFilesGuard guard;

    auto make_exp = [](const std::string& alg,
                       std::shared_ptr<adef::Problem> prob,
                       adef::Random::SeedType seed) {
        adef::Experiment::Config ecfg;
        ecfg.number_of_runs = 1;
        ecfg.random = std::make_shared<adef::Random>(seed);
        ecfg.repository = make_classic_de_repo(alg, std::move(prob), 4, 10);
        return std::make_shared<adef::Experiment>(std::move(ecfg));
    };

    // Default System
    {
        adef::System def_sys;
        if (!require(def_sys.name() == "system" &&
                         def_sys.statistics() == nullptr &&
                         def_sys.experiments().empty(),
                     "Default System must initialize name to \"system\" and leave statistics/experiments empty")) {
            return false;
        }
        // Running default System with null statistics_ throws std::logic_error
        if (!require_throws<std::logic_error>(
                [&]() { def_sys.run(); },
                "Default System::run with null statistics_ must throw std::logic_error")) {
            return false;
        }
    }

    // Config defaults + direct shared_ptr storage
    {
        adef::System::Config cfg;
        adef::System sys(std::move(cfg));
        if (!require(sys.name() == "system" &&
                         sys.statistics() != nullptr &&
                         sys.experiments().empty(),
                     "System(Config{}) must default name, statistics, and empty experiments")) {
            return false;
        }

        auto exp_s = make_exp("AlgA", std::make_shared<adef::Sphere>(4), 1u);
        auto sys_stats = std::make_shared<adef::SystemStatistics>();
        adef::System::Config cfg2;
        cfg2.name = "custom_sys";
        cfg2.statistics = sys_stats;
        cfg2.experiments = { exp_s };

        adef::System sys2(std::move(cfg2));
        const adef::System& const_sys2 = sys2;
        if (!require(sys2.name() == "custom_sys" &&
                         sys2.statistics() == sys_stats &&
                         const_sys2.statistics() == sys_stats &&
                         sys2.experiments().size() == 1 &&
                         sys2.experiments()[0] == exp_s,
                     "System(Config) must store statistics and experiments directly without cloning")) {
            return false;
        }
    }

    // Config rejects null experiment element and custom order mismatch
    {
        auto exp_s = make_exp("AlgA", std::make_shared<adef::Sphere>(4), 1u);

        if (!require_throws<std::invalid_argument>(
                [&]() {
                    adef::System::Config cfg;
                    cfg.experiments = { exp_s, nullptr };
                    adef::System sys(std::move(cfg));
                },
                "System(Config) with null experiment element must throw std::invalid_argument")) {
            return false;
        }

        adef::SystemStatistics::Config bad_order_cfg;
        bad_order_cfg.problem_order_mode = adef::SystemStatistics::OrderMode::Custom;
        bad_order_cfg.problem_order = { "Rastrigin" };
        auto bad_stats = std::make_shared<adef::SystemStatistics>(std::move(bad_order_cfg));

        if (!require_throws<std::invalid_argument>(
                [&]() {
                    adef::System::Config cfg;
                    cfg.statistics = bad_stats;
                    cfg.experiments = { exp_s };
                    adef::System sys(std::move(cfg));
                },
                "System(Config) with mismatched SystemStatistics custom order must throw")) {
            return false;
        }
    }

    // Setters: strict Option A order validation + null rejection + strong exception guarantee
    {
        auto exp_sphere = make_exp("AlgA", std::make_shared<adef::Sphere>(4), 1u);
        auto exp_rastrigin = make_exp("AlgB", std::make_shared<adef::Rastrigin>(4), 2u);
        auto exp_ackley = make_exp("AlgC", std::make_shared<adef::Ackley>(4), 3u);

        // Incremental assembly on default System: add experiments first, then set custom statistics
        adef::System inc_sys;
        inc_sys.set_name("inc_sys");
        inc_sys.add_experiment(exp_sphere);
        inc_sys.add_experiment(exp_rastrigin);

        adef::SystemStatistics::Config custom_cfg;
        custom_cfg.problem_order_mode = adef::SystemStatistics::OrderMode::Custom;
        custom_cfg.problem_order = { "Rastrigin", "Sphere" };
        custom_cfg.algorithm_order_mode = adef::SystemStatistics::OrderMode::Custom;
        custom_cfg.algorithm_order = { "AlgB", "AlgA" };
        auto custom_stats = std::make_shared<adef::SystemStatistics>(std::move(custom_cfg));

        inc_sys.set_statistics(custom_stats);
        if (!require(inc_sys.name() == "inc_sys" &&
                         inc_sys.statistics() == custom_stats &&
                         inc_sys.experiments().size() == 2,
                     "Incremental System assembly (add_experiment then set_statistics) must succeed")) {
            return false;
        }

        // Null rejections preserve prior state
        if (!require_throws<std::invalid_argument>([&]() { inc_sys.set_statistics(nullptr); }, "System::set_statistics(null)") ||
            !require_throws<std::invalid_argument>([&]() { inc_sys.add_experiment(nullptr); }, "System::add_experiment(null)") ||
            !require_throws<std::invalid_argument>(
                [&]() { inc_sys.set_experiments({ exp_sphere, nullptr }); },
                "System::set_experiments with null element")) {
            return false;
        }

        // Order-violating mutations fail fast and preserve prior state
        adef::SystemStatistics::Config wrong_stats_cfg;
        wrong_stats_cfg.problem_order_mode = adef::SystemStatistics::OrderMode::Custom;
        wrong_stats_cfg.problem_order = { "Ackley" };
        auto wrong_stats = std::make_shared<adef::SystemStatistics>(std::move(wrong_stats_cfg));

        if (!require_throws<std::invalid_argument>(
                [&]() { inc_sys.set_statistics(wrong_stats); },
                "System::set_statistics violating custom order must throw") ||
            !require_throws<std::invalid_argument>(
                [&]() { inc_sys.set_experiments({ exp_sphere }); },
                "System::set_experiments missing custom order entry must throw") ||
            !require_throws<std::invalid_argument>(
                [&]() { inc_sys.add_experiment(exp_ackley); },
                "System::add_experiment introducing unexpected name must throw")) {
            return false;
        }
        if (!require(inc_sys.statistics() == custom_stats &&
                         inc_sys.experiments().size() == 2 &&
                         inc_sys.experiments()[0] == exp_sphere &&
                         inc_sys.experiments()[1] == exp_rastrigin,
                     "Failed System setters must leave statistics and experiments untouched")) {
            return false;
        }

        // Adding another experiment with already-present (problem, algorithm) pair is valid
        auto exp_dup_pair = make_exp("AlgA", std::make_shared<adef::Rastrigin>(4), 4u);
        inc_sys.add_experiment(exp_dup_pair);
        if (!require(inc_sys.experiments().size() == 3,
                     "add_experiment preserving exact distinct axis sets must succeed")) {
            return false;
        }

        // External handle mutation creating drift is caught at start of System::run()
        inc_sys.set_name("test_dio_drift_sys");
        guard.track_system_csvs("test_dio_drift_sys");
        exp_sphere->repository()->set_problem(std::make_shared<adef::Ackley>(4));
        if (!require_throws<std::invalid_argument>(
                [&]() { inc_sys.run(); },
                "System::run must fail fast when external Problem mutation breaks custom order") ||
            !require(!file_exists("test_dio_drift_sys_FEs.csv"),
                     "Failed System::run must not create any output CSV")) {
            return false;
        }
    }

    // Null experiment injected by subclass fails fast in System::run() with std::logic_error
    {
        NullExperimentSystem bad_sys;
        bad_sys.set_statistics(std::make_shared<adef::SystemStatistics>());
        bad_sys.inject_null_experiment();
        if (!require_throws<std::logic_error>(
                [&]() { bad_sys.run(); },
                "System::run with null Experiment element must throw std::logic_error")) {
            return false;
        }
    }

    // System::clone() deep-copy isolation
    {
        auto exp = make_exp("CloneAlg", std::make_shared<adef::Sphere>(4), 9u);
        adef::System::Config cfg;
        cfg.name = "sys_orig";
        cfg.experiments = { exp };
        adef::System orig(std::move(cfg));

        auto cloned = orig.clone();
        if (!require(cloned != nullptr &&
                         cloned->name() == "sys_orig" &&
                         cloned->statistics() != orig.statistics() &&
                         cloned->experiments().size() == 1 &&
                         cloned->experiments()[0] != orig.experiments()[0],
                     "System::clone must deep-copy statistics and experiments")) {
            return false;
        }
        cloned->set_name("sys_clone");
        cloned->experiments()[0]->set_number_of_runs(99);
        if (!require(orig.name() == "sys_orig" &&
                         orig.experiments()[0]->number_of_runs() == 1,
                     "Mutating cloned System must not affect original")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 5. Pure C++ end-to-end (classic DE, jDE, SaNSDE) bit-exact match with JSON
// ============================================================================
bool verify_cpp_vs_json_system(const std::string& tag,
                               std::shared_ptr<adef::Repository> cpp_repo,
                               const std::string& json_text,
                               unsigned int runs,
                               adef::Random::SeedType seed,
                               const std::string& exp_prefix_base)
{
    TempFilesGuard guard;
    const std::string cpp_sys_prefix = "test_dio_cpp_" + tag;
    const std::string json_sys_prefix = "test_dio_json_" + tag;
    const std::string cpp_exp_prefix = "test_dio_cpp_exp_" + tag;
    const std::string json_exp_prefix = exp_prefix_base;

    const std::vector<std::string> items = { "parents", "offspring", "f", "cr" };
    guard.track_system_csvs(cpp_sys_prefix);
    guard.track_system_csvs(json_sys_prefix);
    guard.track_experiment_csvs(cpp_exp_prefix, runs, items);
    guard.track_experiment_csvs(json_exp_prefix, runs, items);

    // Pure C++ assembly (zero JSON, zero PrototypeManager)
    adef::Experiment::Config exp_cfg;
    exp_cfg.number_of_runs = runs;
    exp_cfg.random = std::make_shared<adef::Random>(seed);
    exp_cfg.repository = std::move(cpp_repo);
    exp_cfg.name = cpp_exp_prefix;
    auto cpp_exp = std::make_shared<adef::Experiment>(std::move(exp_cfg));

    adef::System::Config sys_cfg;
    sys_cfg.name = cpp_sys_prefix;
    sys_cfg.experiments = { cpp_exp };
    auto cpp_sys = std::make_shared<adef::System>(std::move(sys_cfg));
    cpp_sys->run();

    // Equivalent JSON setup & execution
    adef::PrototypeManager pm;
    adef::register_type(pm);
    auto cfg = load_json_config(json_text, "test_dio_ref_" + tag + ".json");
    auto json_sys = adef::make_and_setup_type<adef::System>("System", cfg, pm);
    json_sys->run();

    auto json_exp = json_sys->experiments().at(0);
    if (!require(cpp_exp->run_seeds() == json_exp->run_seeds() &&
                     cpp_exp->statistics()->fes() == json_exp->statistics()->fes() &&
                     cpp_exp->statistics()->error() == json_exp->statistics()->error() &&
                     cpp_exp->statistics()->best_fitness() ==
                         json_exp->statistics()->best_fitness(),
                 tag + ": pure C++ run_seeds / ExperimentalStatistics must match JSON bit-exactly")) {
        return false;
    }

    // Compare Experiment CSV and all 4 SystemStatistics summary CSVs byte-for-byte
    if (!require(read_file_text(cpp_exp_prefix + ".csv") ==
                     read_file_text(json_exp_prefix + ".csv"),
                 tag + ": Experiment CSV must match JSON byte-for-byte")) {
        return false;
    }
    for (const std::string& suffix : { "_FEs.csv", "_Error.csv", "_Fitness_so_far.csv", "_success_performance.csv" }) {
        if (!require(read_file_text(cpp_sys_prefix + suffix) ==
                         read_file_text(json_sys_prefix + suffix),
                     tag + ": SystemStatistics " + suffix + " must match JSON byte-for-byte")) {
            return false;
        }
    }
    for (unsigned int r = 1; r <= runs; ++r) {
        const std::string cpp_run = cpp_exp_prefix + "_run" + std::to_string(r);
        const std::string json_run = json_exp_prefix + "_run" + std::to_string(r);
        for (const std::string& suffix : { "_best_fitness.csv", "_parents.csv", "_offspring.csv", "_f.csv", "_cr.csv" }) {
            if (!require(read_file_text(cpp_run + suffix) ==
                             read_file_text(json_run + suffix),
                         tag + ": run " + std::to_string(r) + suffix +
                             " must match JSON byte-for-byte")) {
                return false;
            }
        }
    }

    return true;
}

bool test_pure_cpp_end_to_end_matches_json()
{
    constexpr unsigned int kRuns = 2;
    constexpr unsigned int kMaxGen = 15;
    constexpr unsigned int kPopSize = 20;
    constexpr unsigned int kDim = 5;
    constexpr adef::Random::SeedType kSeed = 2026u;
    const std::vector<adef::Statistics::Item> kAllItems = {
        adef::Statistics::Item::parents,
        adef::Statistics::Item::offspring,
        adef::Statistics::Item::f,
        adef::Statistics::Item::cr
    };

    // 5a. Classic DE (rand/1/bin, F=0.5, CR=0.5)
    {
        auto cpp_repo = make_classic_de_repo(
            "rand1bin_F0.5CR0.5",
            std::make_shared<adef::Sphere>(kDim),
            kMaxGen,
            kPopSize,
            0.5,
            0.5,
            kAllItems);

        const std::string json_text = R"({
            "System": {
                "classname": "System",
                "name": "test_dio_json_classic",
                "SystemStatistics": { "classname": "SystemStatistics" },
                "Experiment": [{
                    "classname": "Experiment",
                    "number_of_runs": 2,
                    "Random": { "classname": "Random", "seed": 2026 },
                    "ExperimentalStatistics": { "classname": "ExperimentalStatistics" },
                    "Repository": {
                        "classname": "Repository",
                        "algorithm_name": "rand1bin_F0.5CR0.5",
                        "Evolution": { "classname": "Evolution", "max_generation": 15 },
                        "Problem": { "classname": "Sphere", "dimension_of_decision_space": 5 },
                        "Statistics": { "classname": "Statistics", "item": ["parents", "offspring", "f", "cr"] },
                        "Parameters": { "classname": "Parameters" },
                        "Initializer": { "classname": "Initializer" },
                        "Evaluator": { "classname": "Evaluator" },
                        "Population": {
                            "classname": "Population",
                            "population_size": 20,
                            "Individual": { "classname": "Individual" }
                        },
                        "Reproduction": { "classname": "DEReproduction" },
                        "EnvironmentalSelection": { "classname": "DEEnvironmentalSelection" },
                        "Mutation": {
                            "classname": "DEMutation",
                            "DEVariantX": { "classname": "DERand" },
                            "DEVariantY": { "classname": "DEVariantY", "number_of_difference_vector": 1 },
                            "F": {
                                "classname": "RealControlMechanism",
                                "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
                                "ControlParameter": { "classname": "RealSingleControlParameter" },
                                "ControlFunction": {
                                    "classname": "SingleControlFunction",
                                    "Function": { "classname": "RealConstantFunction", "object": 0.5 }
                                },
                                "ControlSelection": { "classname": "NonInfoControlSelection" },
                                "ControlUpdate": []
                            }
                        },
                        "Crossover": {
                            "classname": "DECrossover",
                            "DEVariantZ": { "classname": "DEBinomial" },
                            "CR": {
                                "classname": "RealControlMechanism",
                                "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
                                "ControlParameter": { "classname": "RealSingleControlParameter" },
                                "ControlFunction": {
                                    "classname": "SingleControlFunction",
                                    "Function": { "classname": "RealConstantFunction", "object": 0.5 }
                                },
                                "ControlSelection": { "classname": "NonInfoControlSelection" },
                                "ControlUpdate": []
                            }
                        },
                        "Repair": { "classname": "ReflectiveRepair" }
                    }
                }]
            }
        })";

        if (!verify_cpp_vs_json_system(
                "classic",
                std::move(cpp_repo),
                json_text,
                kRuns,
                kSeed,
                "rand1bin_F0.5CR0.5_Sphere")) {
            return false;
        }
    }

    // 5b. jDE
    {
        auto cpp_repo = make_jde_repo(
            "jDE",
            std::make_shared<adef::Rastrigin>(kDim),
            kMaxGen,
            kPopSize,
            kAllItems);

        const std::string json_text = R"({
            "System": {
                "classname": "System",
                "name": "test_dio_json_jde",
                "SystemStatistics": { "classname": "SystemStatistics" },
                "Experiment": [{
                    "classname": "Experiment",
                    "number_of_runs": 2,
                    "Random": { "classname": "Random", "seed": 2026 },
                    "ExperimentalStatistics": { "classname": "ExperimentalStatistics" },
                    "Repository": {
                        "classname": "Repository",
                        "algorithm_name": "jDE",
                        "Evolution": { "classname": "Evolution", "max_generation": 15 },
                        "Problem": { "classname": "Rastrigin", "dimension_of_decision_space": 5 },
                        "Statistics": { "classname": "Statistics", "item": ["parents", "offspring", "f", "cr"] },
                        "Parameters": { "classname": "Parameters" },
                        "Initializer": { "classname": "Initializer" },
                        "Evaluator": { "classname": "Evaluator" },
                        "Population": {
                            "classname": "Population",
                            "population_size": 20,
                            "Individual": { "classname": "Individual" }
                        },
                        "Reproduction": { "classname": "DEReproduction" },
                        "EnvironmentalSelection": { "classname": "DEEnvironmentalSelection" },
                        "Mutation": {
                            "classname": "DEMutation",
                            "DEVariantX": { "classname": "DERand" },
                            "DEVariantY": { "classname": "DEVariantY", "number_of_difference_vector": 1 },
                            "F": {
                                "classname": "RealControlMechanism",
                                "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.1, "upper_bound": 1.0 },
                                "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 20 },
                                "ControlFunction": {
                                    "classname": "MultipleControlFunction",
                                    "number_of_functions": 20,
                                    "Function": {
                                        "classname": "JdeFFunction",
                                        "object": { "classname": "RealVariableFunction", "object": 0.5 },
                                        "lower_bound": { "classname": "RealConstantFunction", "object": 0.1 },
                                        "upper_bound": { "classname": "RealConstantFunction", "object": 0.9 },
                                        "tau": { "classname": "RealConstantFunction", "object": 0.1 }
                                    }
                                },
                                "ControlSelection": { "classname": "RealBetterOffspringControlSelection" },
                                "ControlUpdate": []
                            }
                        },
                        "Crossover": {
                            "classname": "DECrossover",
                            "DEVariantZ": { "classname": "DEBinomial" },
                            "CR": {
                                "classname": "RealControlMechanism",
                                "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
                                "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 20 },
                                "ControlFunction": {
                                    "classname": "MultipleControlFunction",
                                    "number_of_functions": 20,
                                    "Function": {
                                        "classname": "JdeCrFunction",
                                        "object": { "classname": "RealVariableFunction", "object": 0.9 },
                                        "tau": { "classname": "RealConstantFunction", "object": 0.1 }
                                    }
                                },
                                "ControlSelection": { "classname": "RealBetterOffspringControlSelection" },
                                "ControlUpdate": []
                            }
                        },
                        "Repair": { "classname": "ReflectiveRepair" }
                    }
                }]
            }
        })";

        if (!verify_cpp_vs_json_system(
                "jde",
                std::move(cpp_repo),
                json_text,
                kRuns,
                kSeed,
                "jDE_Rastrigin")) {
            return false;
        }
    }

    // 5c. SaNSDE (with learning_period = 5 so LP consolidation fires multiple times within 15 gens)
    {
        constexpr unsigned int kLearningPeriod = 5;
        auto cpp_repo = make_sansde_repo(
            "SaNSDE",
            std::make_shared<adef::Sphere>(kDim),
            kMaxGen,
            kPopSize,
            kLearningPeriod,
            kAllItems);

        const std::string json_text = R"({
            "System": {
                "classname": "System",
                "name": "test_dio_json_sansde",
                "SystemStatistics": { "classname": "SystemStatistics" },
                "Experiment": [{
                    "classname": "Experiment",
                    "number_of_runs": 2,
                    "Random": { "classname": "Random", "seed": 2026 },
                    "ExperimentalStatistics": { "classname": "ExperimentalStatistics" },
                    "Repository": {
                        "classname": "Repository",
                        "algorithm_name": "SaNSDE",
                        "Evolution": { "classname": "Evolution", "max_generation": 15 },
                        "Problem": { "classname": "Sphere", "dimension_of_decision_space": 5 },
                        "Statistics": { "classname": "Statistics", "item": ["parents", "offspring", "f", "cr"] },
                        "Parameters": { "classname": "Parameters" },
                        "Initializer": { "classname": "Initializer" },
                        "Evaluator": { "classname": "Evaluator" },
                        "Population": {
                            "classname": "Population",
                            "population_size": 20,
                            "Individual": { "classname": "Individual" }
                        },
                        "Reproduction": { "classname": "DEReproduction" },
                        "EnvironmentalSelection": { "classname": "DEEnvironmentalSelection" },
                        "Mutation": {
                            "classname": "DEMutation",
                            "DEVariantX": { "classname": "DERand" },
                            "DEVariantY": { "classname": "DEVariantY", "number_of_difference_vector": 1 },
                            "F": {
                                "classname": "RealIndirectControlMechanism",
                                "ControlRange": { "classname": "RealControlRange" },
                                "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 20 },
                                "ControlSelection": { "classname": "NonInfoControlSelection" },
                                "ControlUpdate": [],
                                "ControlMechanism": {
                                    "classname": "RealControlControlMechanism",
                                    "ControlRange": { "classname": "RealControlControlRange" },
                                    "ControlParameter": { "classname": "RealControlMultipleControlParameter", "number_of_objects": 20 },
                                    "ControlFunction": {
                                        "classname": "SingleControlFunction",
                                        "Function": {
                                            "classname": "RealControlLearningPeriodFunction",
                                            "learning_period": 5,
                                            "object": {
                                                "classname": "RealControlRouletteWheelSelectionFunction",
                                                "scoring_function": { "classname": "SuccessScoringFunction" },
                                                "score_size": 100,
                                                "object": [
                                                    {
                                                        "classname": "RealNormalDisFunction",
                                                        "mean": { "classname": "RealConstantFunction", "object": 0.5 },
                                                        "stddev": { "classname": "RealConstantFunction", "object": 0.3 }
                                                    },
                                                    {
                                                        "classname": "RealCauchyDisFunction",
                                                        "location": { "classname": "RealConstantFunction", "object": 0.0 },
                                                        "scale": { "classname": "RealConstantFunction", "object": 1.0 }
                                                    }
                                                ]
                                            }
                                        }
                                    },
                                    "ControlSelection": { "classname": "RealControlAllOffspringControlSelection" },
                                    "ControlUpdate": [{ "classname": "GenerationControlUpdate" }]
                                }
                            }
                        },
                        "Crossover": {
                            "classname": "DECrossover",
                            "DEVariantZ": { "classname": "DEBinomial" },
                            "CR": {
                                "classname": "SadeCrControlMechanism",
                                "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
                                "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 20 },
                                "ControlFunction": {
                                    "classname": "SingleControlFunction",
                                    "Function": {
                                        "classname": "RealNormalDisFunction",
                                        "mean": {
                                            "classname": "RealLearningPeriodFunction",
                                            "learning_period": 5,
                                            "object": {
                                                "classname": "WeightedAverageFunction",
                                                "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
                                                "object_size": 100,
                                                "initial_value": 0.5
                                            }
                                        },
                                        "stddev": { "classname": "RealConstantFunction", "object": 0.1 }
                                    }
                                },
                                "ControlSelection": { "classname": "RealBetterOffspringControlSelection" },
                                "ControlUpdate": [{ "classname": "GenerationControlUpdate" }]
                            }
                        },
                        "Repair": { "classname": "ReflectiveRepair" }
                    }
                }]
            }
        })";

        if (!verify_cpp_vs_json_system(
                "sansde",
                std::move(cpp_repo),
                json_text,
                kRuns,
                kSeed,
                "SaNSDE_Sphere")) {
            return false;
        }
    }

    // 5d. Multi-problem x multi-algorithm pure C++ System with Input and Custom ordering
    {
        TempFilesGuard guard;
        const std::string input_prefix = "test_dio_multi_input";
        const std::string custom_prefix = "test_dio_multi_custom";
        guard.track_system_csvs(input_prefix);
        guard.track_system_csvs(custom_prefix);
        guard.track_experiment_csvs("test_dio_mi_e1", 1);
        guard.track_experiment_csvs("test_dio_mi_e2", 1);
        guard.track_experiment_csvs("test_dio_mi_e3", 1);

        auto make_multi_exp = [](const std::string& alg,
                                 std::shared_ptr<adef::Problem> prob,
                                 adef::Random::SeedType seed,
                                 const std::string& exp_name) {
            adef::Experiment::Config ecfg;
            ecfg.number_of_runs = 1;
            ecfg.random = std::make_shared<adef::Random>(seed);
            ecfg.repository = make_classic_de_repo(alg, std::move(prob), 5, 12);
            ecfg.name = exp_name;
            return std::make_shared<adef::Experiment>(std::move(ecfg));
        };

        // Input order: problems ["Sphere", "Bent Cigar"], algorithms ["jDE_like", "AlphaDE"]
        {
            adef::SystemStatistics::Config scfg;
            scfg.problem_order_mode = adef::SystemStatistics::OrderMode::Input;
            scfg.algorithm_order_mode = adef::SystemStatistics::OrderMode::Input;
            adef::System::Config syscfg;
            syscfg.name = input_prefix;
            syscfg.statistics =
                std::make_shared<adef::SystemStatistics>(std::move(scfg));
            syscfg.experiments = {
                make_multi_exp("jDE_like", std::make_shared<adef::Sphere>(4), 10u, "test_dio_mi_e1"),
                make_multi_exp("AlphaDE", std::make_shared<adef::BentCigar>(4), 20u, "test_dio_mi_e2"),
                make_multi_exp("AlphaDE", std::make_shared<adef::Sphere>(4), 30u, "test_dio_mi_e3")
            };
            adef::System sys(std::move(syscfg));
            sys.run();

            const std::string csv = read_file_text(input_prefix + "_FEs.csv");
            const auto pos_alg_jde = csv.find("jDE_like");
            const auto pos_alg_alpha = csv.find("AlphaDE");
            const auto pos_prob_sphere = csv.find("Sphere");
            const auto pos_prob_bent = csv.find("Bent Cigar");
            if (!require(pos_alg_jde != std::string::npos &&
                             pos_alg_alpha != std::string::npos &&
                             pos_alg_jde < pos_alg_alpha &&
                             pos_prob_sphere != std::string::npos &&
                             pos_prob_bent != std::string::npos &&
                             pos_prob_sphere < pos_prob_bent,
                         "Pure C++ System with OrderMode::Input must preserve first-appearance order")) {
                return false;
            }
        }

        // Custom order: reverse both axes
        {
            adef::SystemStatistics::Config scfg;
            scfg.problem_order_mode = adef::SystemStatistics::OrderMode::Custom;
            scfg.problem_order = { "Bent Cigar", "Sphere" };
            scfg.algorithm_order_mode = adef::SystemStatistics::OrderMode::Custom;
            scfg.algorithm_order = { "AlphaDE", "jDE_like" };
            adef::System::Config syscfg;
            syscfg.name = custom_prefix;
            syscfg.statistics =
                std::make_shared<adef::SystemStatistics>(std::move(scfg));
            syscfg.experiments = {
                make_multi_exp("jDE_like", std::make_shared<adef::Sphere>(4), 10u, "test_dio_mi_e1"),
                make_multi_exp("AlphaDE", std::make_shared<adef::BentCigar>(4), 20u, "test_dio_mi_e2")
            };
            adef::System sys(std::move(syscfg));
            sys.run();

            const std::string csv = read_file_text(custom_prefix + "_FEs.csv");
            const auto pos_alg_alpha = csv.find("AlphaDE");
            const auto pos_alg_jde = csv.find("jDE_like");
            const auto pos_prob_bent = csv.find("Bent Cigar");
            const auto pos_prob_sphere = csv.find("Sphere");
            if (!require(pos_alg_alpha != std::string::npos &&
                             pos_alg_jde != std::string::npos &&
                             pos_alg_alpha < pos_alg_jde &&
                             pos_prob_bent != std::string::npos &&
                             pos_prob_sphere != std::string::npos &&
                             pos_prob_bent < pos_prob_sphere,
                         "Pure C++ System with OrderMode::Custom must emit configured axis order")) {
                return false;
            }
        }
    }

    return true;
}

// ============================================================================
// 6. Custom C++ subclass injection without PrototypeManager registration
// ============================================================================
class CustomMaxProblem : public adef::Problem
{
public:
    CustomMaxProblem() : adef::Problem("CustomMaxPeak")
    {
        set_problem_kind(MAX);
        set_decision_space({ Boundary(-5.0, 5.0), Boundary(-5.0, 5.0) });
        set_objective_space(1, -100.0, 100.0);
        set_optimal_solution(100.0);
    }

    void setup(const adef::Configuration& config,
               const adef::PrototypeManager& pm) override
    {
        adef::Problem::setup(config, pm);
    }

    void evaluation_function(std::shared_ptr<adef::Individual> ind) const override
    {
        const double x0 = ind->variables(0) - 1.0;
        const double x1 = ind->variables(1) + 2.0;
        const double val = 100.0 - (x0 * x0 + x1 * x1);
        ind->objectives() = val;
        ind->set_fitness_value(val);
    }

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<CustomMaxProblem>(*this);
    }
};

class CountingMutation : public adef::DEMutation
{
public:
    CountingMutation(std::shared_ptr<adef::DEVariantX> vx,
                     std::shared_ptr<adef::DEVariantY> vy,
                     std::shared_ptr<adef::ControlMechanism<double>> f,
                     std::shared_ptr<int> counter) :
        adef::DEMutation(std::move(vx), std::move(vy), std::move(f)),
        counter_(std::move(counter))
    {
    }
    CountingMutation(const CountingMutation&) = default;

    void mutate(std::shared_ptr<adef::Repository> repos) const override
    {
        if (counter_) { ++(*counter_); }
        adef::DEMutation::mutate(std::move(repos));
    }

private:
    std::shared_ptr<int> counter_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<CountingMutation>(*this);
    }
};

class CountingCrossover : public adef::DECrossover
{
public:
    CountingCrossover(std::shared_ptr<adef::DEVariantZ> vz,
                      std::shared_ptr<adef::ControlMechanism<double>> cr,
                      std::shared_ptr<int> counter) :
        adef::DECrossover(std::move(vz), std::move(cr)),
        counter_(std::move(counter))
    {
    }
    CountingCrossover(const CountingCrossover&) = default;

    void crossover(std::shared_ptr<adef::Repository> repos) const override
    {
        if (counter_) { ++(*counter_); }
        adef::DECrossover::crossover(std::move(repos));
    }

private:
    std::shared_ptr<int> counter_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<CountingCrossover>(*this);
    }
};

class CountingRepair : public adef::ReflectiveRepair
{
public:
    explicit CountingRepair(std::shared_ptr<int> counter) :
        counter_(std::move(counter))
    {
    }
    CountingRepair(const CountingRepair&) = default;

    void repair(std::shared_ptr<adef::Repository> repos) const override
    {
        if (counter_) { ++(*counter_); }
        adef::ReflectiveRepair::repair(std::move(repos));
    }

private:
    std::shared_ptr<int> counter_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<CountingRepair>(*this);
    }
};

class CustomTaggedRepository : public adef::Repository
{
public:
    CustomTaggedRepository(Config cfg,
                           std::string tag,
                           std::shared_ptr<std::vector<std::string>> observed_tags) :
        adef::Repository(std::move(cfg)),
        tag_(std::move(tag)),
        observed_tags_(std::move(observed_tags))
    {
    }
    CustomTaggedRepository(const CustomTaggedRepository&) = default;

    void init(std::shared_ptr<adef::Random> random) override
    {
        if (observed_tags_) {
            observed_tags_->push_back(tag_);
        }
        adef::Repository::init(std::move(random));
    }

    const std::string& tag() const noexcept { return tag_; }

private:
    std::string tag_;
    std::shared_ptr<std::vector<std::string>> observed_tags_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<CustomTaggedRepository>(*this);
    }
};

class InMemoryExperimentalStatistics : public adef::ExperimentalStatistics
{
public:
    void take_statistics(std::shared_ptr<const adef::Repository> repos) override
    {
        auto tagged = std::dynamic_pointer_cast<const CustomTaggedRepository>(repos);
        if (tagged) {
            observed_repo_tags_.push_back(tagged->tag());
        }
        adef::ExperimentalStatistics::take_statistics(std::move(repos));
    }

    void output_statistics_on_run(
        std::shared_ptr<const adef::Repository> /*repos*/,
        const std::string& prefix) const override
    {
        recorded_run_prefixes_.push_back(prefix);
    }

    void output_statistics(const std::string& file_name) override
    {
        recorded_summary_file_ = file_name;
    }

    const std::vector<std::string>& observed_repo_tags() const noexcept
    {
        return observed_repo_tags_;
    }
    const std::vector<std::string>& recorded_run_prefixes() const noexcept
    {
        return recorded_run_prefixes_;
    }
    const std::string& recorded_summary_file() const noexcept
    {
        return recorded_summary_file_;
    }

private:
    std::vector<std::string> observed_repo_tags_;
    mutable std::vector<std::string> recorded_run_prefixes_;
    std::string recorded_summary_file_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<InMemoryExperimentalStatistics>(*this);
    }
};

bool test_custom_subclass_injection()
{
    TempFilesGuard guard;
    const std::string sys_prefix = "test_dio_custom_sys";
    guard.track_system_csvs(sys_prefix);

    auto mut_count = std::make_shared<int>(0);
    auto cross_count = std::make_shared<int>(0);
    auto repair_count = std::make_shared<int>(0);
    auto init_tags = std::make_shared<std::vector<std::string>>();

    adef::Repository::Config rcfg;
    rcfg.algorithm_name = "CustomAlg";
    rcfg.evolution = std::make_shared<adef::Evolution>(25);
    rcfg.problem = std::make_shared<CustomMaxProblem>();
    rcfg.population = std::make_shared<adef::Population>(16);
    rcfg.reproduction = std::make_shared<adef::DEReproduction>();
    rcfg.environmental_selection = std::make_shared<adef::DEEnvironmentalSelection>();
    rcfg.mutation = std::make_shared<CountingMutation>(
        std::make_shared<adef::DERand>(),
        std::make_shared<adef::DEVariantY>(1),
        make_constant_real_cm(0.6),
        mut_count);
    rcfg.crossover = std::make_shared<CountingCrossover>(
        std::make_shared<adef::DEBinomial>(),
        make_constant_real_cm(0.8),
        cross_count);
    rcfg.repair = std::make_shared<CountingRepair>(repair_count);

    auto custom_repo = std::make_shared<CustomTaggedRepository>(
        std::move(rcfg), "custom-tag-v1", init_tags);

    // Caller retains direct shared_ptr handle to inspect accumulated statistics
    auto custom_exp_stats = std::make_shared<InMemoryExperimentalStatistics>();

    adef::Experiment::Config ecfg;
    ecfg.number_of_runs = 2;
    ecfg.random = std::make_shared<adef::Random>(999u);
    ecfg.statistics = custom_exp_stats;
    ecfg.repository = custom_repo;
    auto exp = std::make_shared<adef::Experiment>(std::move(ecfg));

    adef::SystemStatistics::Config scfg;
    scfg.problem_order_mode = adef::SystemStatistics::OrderMode::Custom;
    scfg.problem_order = { "CustomMaxPeak" };
    scfg.algorithm_order_mode = adef::SystemStatistics::OrderMode::Custom;
    scfg.algorithm_order = { "CustomAlg" };
    auto sys_stats = std::make_shared<adef::SystemStatistics>(std::move(scfg));

    adef::System::Config syscfg;
    syscfg.name = sys_prefix;
    syscfg.statistics = sys_stats;
    syscfg.experiments = { exp };
    adef::System sys(std::move(syscfg));
    sys.run();

    // Caller-retained handle directly observes accumulated run results (no defensive clone)
    if (!require(custom_exp_stats->fes().size() == 2 &&
                     custom_exp_stats->error().size() == 2 &&
                     custom_exp_stats->best_fitness().size() == 2 &&
                     custom_exp_stats->recorded_summary_file() == "CustomAlg_CustomMaxPeak.csv" &&
                     custom_exp_stats->recorded_run_prefixes().size() == 2 &&
                     custom_exp_stats->recorded_run_prefixes()[0] == "CustomAlg_CustomMaxPeak_run1" &&
                     custom_exp_stats->recorded_run_prefixes()[1] == "CustomAlg_CustomMaxPeak_run2",
                 "Caller-retained custom ExperimentalStatistics handle must observe accumulated state")) {
        return false;
    }

    // Custom operators and polymorphic Repository::clone() were used on every run
    if (!require(*mut_count > 0 && *cross_count == *mut_count && *repair_count == *mut_count &&
                     init_tags->size() == 2 &&
                     (*init_tags)[0] == "custom-tag-v1" &&
                     (*init_tags)[1] == "custom-tag-v1" &&
                     custom_exp_stats->observed_repo_tags().size() == 2 &&
                     custom_exp_stats->observed_repo_tags()[0] == "custom-tag-v1" &&
                     custom_exp_stats->observed_repo_tags()[1] == "custom-tag-v1",
                 "Custom Mutation/Crossover/Repair/Repository subclasses must run polymorphically per run")) {
        return false;
    }

    // MAX optimization converges toward 100.0 and produces valid SystemStatistics CSVs
    if (!require(custom_exp_stats->best_fitness()[0] > 95.0 &&
                     custom_exp_stats->best_fitness()[1] > 95.0 &&
                     file_exists(sys_prefix + "_Fitness_so_far.csv") &&
                     read_file_text(sys_prefix + "_Fitness_so_far.csv").find("CustomMaxPeak") !=
                         std::string::npos,
                 "Custom MAX problem must converge and aggregate into SystemStatistics CSV")) {
        return false;
    }

    return true;
}

// ============================================================================
// 7. Hybrid JSON setup() + C++ setter overrides consistency
// ============================================================================
bool test_hybrid_json_setup_and_cpp_overrides()
{
    TempFilesGuard guard;

    adef::PrototypeManager pm;
    adef::register_type(pm);

    adef::Configuration json_cfg;
    const std::string jde_json_path =
        std::string(ADEF_SOURCE_DIR) + "/example/jDE.json";
    if (!require(json_cfg.load_config(jde_json_path),
                 "Failed to load example/jDE.json from ADEF_SOURCE_DIR")) {
        return false;
    }

    auto sys_a = adef::make_and_setup_type<adef::System>("System", json_cfg, pm);
    auto sys_b = adef::make_and_setup_type<adef::System>("System", json_cfg, pm);

    auto apply_hybrid_overrides = [&](std::shared_ptr<adef::System>& sys,
                                      const std::string& sys_name,
                                      std::shared_ptr<InMemoryExperimentalStatistics>& stats_out) {
        auto exp = sys->experiments().at(0);
        if (!require(exp->name() == "jDE_Sphere",
                     "Initial JSON setup Experiment::name() must be jDE_Sphere")) {
            return false;
        }

        // Swap Problem, shorten runs & generations, swap Random engine, tweak ControlMechanism
        exp->repository()->set_problem(std::make_shared<adef::Rastrigin>(6));
        exp->repository()->set_algorithm_name("jDE_Hybrid");
        exp->repository()->evolution()->set_max_generation(12);
        exp->set_number_of_runs(2);
        exp->set_random(std::make_shared<adef::Mt19937_64Random>(777u));

        stats_out = std::make_shared<InMemoryExperimentalStatistics>();
        exp->set_statistics(stats_out);

        auto mut = std::dynamic_pointer_cast<adef::DEMutation>(
            exp->repository()->mutation());
        if (!require(mut != nullptr && mut->f() != nullptr,
                     "JSON-loaded DEMutation::f() must be accessible for hybrid override")) {
            return false;
        }
        mut->f()->set_repair_policy(adef::ParameterRepairPolicy::clamp());

        if (!require(exp->name() == "jDE_Hybrid_Rastrigin",
                     "Hybrid post-setup overrides must update Experiment::name() immediately")) {
            return false;
        }

        // SystemStatistics custom order rejects stale names ("jDE"/"Sphere") and accepts new names
        adef::SystemStatistics::Config stale_cfg;
        stale_cfg.problem_order_mode = adef::SystemStatistics::OrderMode::Custom;
        stale_cfg.problem_order = { "Sphere" };
        auto stale_stats = std::make_shared<adef::SystemStatistics>(std::move(stale_cfg));
        if (!require_throws<std::invalid_argument>(
                [&]() { sys->set_statistics(stale_stats); },
                "System::set_statistics must reject stale problem name after hybrid swap")) {
            return false;
        }

        adef::SystemStatistics::Config updated_cfg;
        updated_cfg.problem_order_mode = adef::SystemStatistics::OrderMode::Custom;
        updated_cfg.problem_order = { "Rastrigin" };
        updated_cfg.algorithm_order_mode = adef::SystemStatistics::OrderMode::Custom;
        updated_cfg.algorithm_order = { "jDE_Hybrid" };
        sys->set_statistics(
            std::make_shared<adef::SystemStatistics>(std::move(updated_cfg)));
        sys->set_name(sys_name);
        return true;
    };

    const std::string sys_a_prefix = "test_dio_hybrid_a";
    const std::string sys_b_prefix = "test_dio_hybrid_b";
    guard.track_system_csvs(sys_a_prefix);
    guard.track_system_csvs(sys_b_prefix);

    std::shared_ptr<InMemoryExperimentalStatistics> stats_a;
    std::shared_ptr<InMemoryExperimentalStatistics> stats_b;
    if (!apply_hybrid_overrides(sys_a, sys_a_prefix, stats_a) ||
        !apply_hybrid_overrides(sys_b, sys_b_prefix, stats_b)) {
        return false;
    }

    sys_a->run();
    sys_b->run();

    // Determinism across identical hybrid overrides + updated output filename prefix
    if (!require(stats_a->fes() == stats_b->fes() &&
                     stats_a->error() == stats_b->error() &&
                     stats_a->best_fitness() == stats_b->best_fitness() &&
                     stats_a->recorded_summary_file() == "jDE_Hybrid_Rastrigin.csv" &&
                     stats_a->recorded_run_prefixes().size() == 2 &&
                     stats_a->recorded_run_prefixes()[0] == "jDE_Hybrid_Rastrigin_run1" &&
                     read_file_text(sys_a_prefix + "_Fitness_so_far.csv") ==
                         read_file_text(sys_b_prefix + "_Fitness_so_far.csv") &&
                     read_file_text(sys_a_prefix + "_Fitness_so_far.csv").find("Rastrigin") !=
                         std::string::npos &&
                     read_file_text(sys_a_prefix + "_Fitness_so_far.csv").find("jDE_Hybrid") !=
                         std::string::npos,
                 "Hybrid JSON + C++ overrides must be deterministic and consistent across Experiment and SystemStatistics")) {
        return false;
    }

    // Swapping entire Repository and explicit Experiment name override after setup()
    {
        auto exp = sys_a->experiments().at(0);
        auto replacement_repo = make_classic_de_repo(
            "ReplacedRepoAlg", std::make_shared<adef::Ackley>(5), 5, 10);
        exp->set_repository(replacement_repo);
        if (!require(exp->name() == "ReplacedRepoAlg_Ackley",
                     "Hybrid Experiment::set_repository must update dynamic name()")) {
            return false;
        }
        exp->set_name("hybrid_custom_prefix");
        if (!require(exp->name() == "hybrid_custom_prefix",
                     "Hybrid Experiment::set_name must override derived name")) {
            return false;
        }
        exp->clear_name();
        if (!require(exp->name() == "ReplacedRepoAlg_Ackley",
                     "Hybrid Experiment::clear_name must restore dynamic derivation")) {
            return false;
        }
    }

    return true;
}

} // namespace

int main()
{
    bool ok = true;
    ok = test_de_operators_direct_init() && ok;
    ok = test_repository_direct_init() && ok;
    ok = test_experiment_direct_init() && ok;
    ok = test_system_direct_init() && ok;
    ok = test_pure_cpp_end_to_end_matches_json() && ok;
    ok = test_custom_subclass_injection() && ok;
    ok = test_hybrid_json_setup_and_cpp_overrides() && ok;

    if (!ok) {
        std::cerr << "test_direct_init_orchestration FAILED" << std::endl;
        return 1;
    }
    std::cout << "test_direct_init_orchestration PASSED" << std::endl;
    return 0;
}
