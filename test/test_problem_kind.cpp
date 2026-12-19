#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "adef.h"
#include "Configuration.h"
#include "DEEnvironmentalSelection.h"
#include "Evolution.h"
#include "Experiment.h"
#include "ExperimentalStatistics.h"
#include "Individual.h"
#include "Parameters.h"
#include "Population.h"
#include "Problem.h"
#include "PrototypeManager.h"
#include "Random.h"
#include "Repository.h"
#include "Statistics.h"
#include "System.h"
#include "SystemStatistics.h"
#include "cm/ControlMechanism.h"
#include "cm/cf/func/IsadeCrFunction.h"
#include "cm/cf/func/IsadeFFunction.h"
#include "cm/cf/func/RouletteWheelSelectionFunction.h"
#include "cm/cf/func/VariableFunction.h"
#include "cm/cf/func/WeightedAverageFunction.h"
#include "cm/cf/func/sf/ImprovedPercentageScoringFunction.h"
#include "cm/cf/func/sf/SuccessScoringFunction.h"
#include "cm/cp/SingleControlParameter.h"
#include "cm/cs/BetterOffspringControlSelection.h"
#include "cm/cu/BestFitnessControlUpdate.h"
#include "json.hpp"

#ifndef ADEF_SOURCE_DIR
#define ADEF_SOURCE_DIR "."
#endif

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
        std::cerr << "FAIL: " << message << " (caught unknown exception)" << std::endl;
        return false;
    }
    std::cerr << "FAIL: " << message << " (no exception thrown)" << std::endl;
    return false;
}

bool approx_equal(double lhs, double rhs, double tolerance = 1e-12)
{
    return std::abs(lhs - rhs) <= tolerance;
}

bool approx_printed(double actual, double expected)
{
    const double tol = std::max(1e-9, 1e-5 * std::abs(expected));
    return std::abs(actual - expected) <= tol;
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
        std::ofstream ofs(filename);
        ofs << json_text;
    }

    adef::Configuration config;
    if (!config.load_config(filename)) {
        throw std::runtime_error("Failed to load test configuration: " + filename);
    }
    return config;
}

std::string read_file_text(const std::string& filename)
{
    std::ifstream ifs(filename);
    if (!ifs.is_open()) {
        throw std::runtime_error("Failed to open file: " + filename);
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

std::vector<std::string> split_lines(const std::string& text)
{
    std::vector<std::string> lines;
    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(line);
    }
    return lines;
}

std::vector<std::string> split_csv_row(const std::string& line)
{
    std::vector<std::string> cols;
    std::string field;
    for (char ch : line) {
        if (ch == ',') {
            cols.push_back(field);
            field.clear();
        }
        else {
            field.push_back(ch);
        }
    }
    cols.push_back(field);
    return cols;
}

class TestRepository : public adef::Repository
{
public:
    TestRepository()
    {
        parameters_ = std::make_shared<adef::Parameters>();
    }

    void set_problem(std::shared_ptr<adef::Problem> prob) { problem_ = std::move(prob); }
    void set_population(std::shared_ptr<adef::Population> pop) { population_ = std::move(pop); }
    void set_offspring(std::shared_ptr<adef::Population> off) { offspring_ = std::move(off); }
    void set_random(std::shared_ptr<adef::Random> rnd) { random_ = std::move(rnd); }
};

// Concrete Problem delegating setup() directly to Problem::setup()
class ConfigurableProblem : public adef::Problem
{
public:
    explicit ConfigurableProblem(const std::string& name = "ConfigurableProblem") :
        adef::Problem(name)
    {
    }

    void set_problem_kind_raw(ProblemKind kind)
    {
        problem_kind_ = kind;
    }

    void set_optimal_raw(Object optimal)
    {
        optimal_solution_ = optimal;
    }

    void evaluation_function(std::shared_ptr<adef::Individual> individual) const override
    {
        Object sum = 0.0;
        for (unsigned int idx = 0; idx < dimension_of_decision_space_; ++idx) {
            sum += individual->variables(idx) * individual->variables(idx);
        }
        const Object value = (problem_kind_ == MAX) ? (optimal_solution_ - sum)
                                                    : (optimal_solution_ + sum);
        individual->objectives() = value;
        individual->set_fitness_value(value);
    }

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<ConfigurableProblem>(*this);
    }
};

// Maximization dual of Sphere: g(x) = optimal_solution - sum(x_i^2)
class NegatedSphereProblem : public adef::Problem
{
public:
    NegatedSphereProblem() : adef::Problem("NegatedSphere")
    {
        problem_kind_ = MAX;
    }

    void setup(const adef::Configuration& config, const adef::PrototypeManager& /*pm*/) override
    {
        problem_kind_ = MAX;

        auto dim_ds_config = config.get_config("dimension_of_decision_space");
        dimension_of_decision_space_ = dim_ds_config.is_null()
                                           ? 30
                                           : dim_ds_config.get_uint_value();

        auto lb_ds_config = config.get_config("lower_bound_of_decision_space");
        const auto lb_ds = lb_ds_config.is_null()
                               ? -100.0
                               : lb_ds_config.get_value<Object>();

        auto ub_ds_config = config.get_config("upper_bound_of_decision_space");
        const auto ub_ds = ub_ds_config.is_null()
                               ? 100.0
                               : ub_ds_config.get_value<Object>();
        boundaries_of_decision_space_.assign(dimension_of_decision_space_,
                                             Boundary(lb_ds, ub_ds));

        dimension_of_objective_space_ = 1;

        auto optimal_config = config.get_config("optimal_solution");
        optimal_solution_ = optimal_config.is_null()
                                ? 0.0
                                : optimal_config.get_value<Object>();
    }

    void evaluation_function(std::shared_ptr<adef::Individual> individual) const override
    {
        Object sum = 0.0;
        for (unsigned int idx = 0; idx < dimension_of_decision_space_; ++idx) {
            sum += individual->variables(idx) * individual->variables(idx);
        }
        const Object value = (optimal_solution_ == 0.0) ? (-sum) : (optimal_solution_ - sum);
        individual->objectives() = value;
        individual->set_fitness_value(value);
    }

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<NegatedSphereProblem>(*this);
    }
};

// Scripted problem for deterministic multi-run SystemStatistics verification
class ScriptedDirectionProblem : public adef::Problem
{
public:
    ScriptedDirectionProblem(const std::string& name,
                             ProblemKind kind,
                             Object optimal,
                             std::shared_ptr<unsigned int> next_run_index,
                             std::size_t pop_size,
                             std::vector<double> run_final_fitness) :
        adef::Problem(name),
        next_run_index_(std::move(next_run_index)),
        pop_size_(pop_size),
        run_final_fitness_(std::move(run_final_fitness))
    {
        problem_kind_ = kind;
        dimension_of_decision_space_ = 2;
        boundaries_of_decision_space_.assign(2, Boundary(-10.0, 10.0));
        dimension_of_objective_space_ = 1;
        boundaries_of_objective_space_.assign(1, Boundary(-1000.0, 1000.0));
        optimal_solution_ = optimal;
    }

    void setup(const adef::Configuration&, const adef::PrototypeManager&) override
    {
    }

    void init(std::shared_ptr<adef::Repository> repos) override
    {
        adef::Problem::init(repos);
        current_run_ = (*next_run_index_)++;
        eval_count_ = 0;
    }

    void evaluation_function(std::shared_ptr<adef::Individual> individual) const override
    {
        ++eval_count_;
        // Run 0 reaches its scripted value on initial evaluation (G=0)
        // Run 1 reaches its scripted value on generation 2 (eval_count > 2 * pop_size)
        // Run 2+ always evaluates to its scripted non-optimal value
        const double target = run_final_fitness_.at(current_run_);
        const double non_optimal = (problem_kind_ == MAX)
                                       ? (optimal_solution_ - 50.0)
                                       : (optimal_solution_ + 50.0);
        double value = non_optimal;
        if (current_run_ == 0) {
            value = target;
        }
        else if (current_run_ == 1) {
            value = (eval_count_ > 2 * pop_size_) ? target : non_optimal;
        }
        else {
            value = target;
        }
        individual->objectives() = value;
        individual->set_fitness_value(value);
    }

private:
    std::shared_ptr<unsigned int> next_run_index_;
    std::size_t pop_size_;
    std::vector<double> run_final_fitness_;
    unsigned int current_run_ = 0;
    mutable unsigned int eval_count_ = 0;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<ScriptedDirectionProblem>(*this);
    }
};

class InspectableSystemStatistics : public adef::SystemStatistics
{
public:
    using adef::SystemStatistics::Item;
    using adef::SystemStatistics::calculate_statistics_items;

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<InspectableSystemStatistics>(*this);
    }
};

std::shared_ptr<adef::Population> make_population_with_fitness(
    const std::vector<double>& fitnesses,
    const std::vector<double>& vars,
    const adef::PrototypeManager& pm,
    const std::string& tag)
{
    auto pop_cfg = load_json_config(
        R"({"classname":"Population","population_size":)" +
            std::to_string(fitnesses.size()) +
            R"(,"Individual":{"classname":"Individual"}})",
        "test_pk_pop_" + tag + ".json");
    auto pop = adef::make_and_setup_type<adef::Population>(pop_cfg, pm);

    auto prob = std::make_shared<ConfigurableProblem>();
    auto prob_cfg = load_json_config(
        R"({"classname":"ConfigurableProblem","dimension_of_decision_space":1,"lower_bound_of_decision_space":-10.0,"upper_bound_of_decision_space":10.0,"dimension_of_objective_space":1})",
        "test_pk_init_prob_" + tag + ".json");
    prob->setup(prob_cfg, pm);

    auto init_repos = std::make_shared<TestRepository>();
    init_repos->set_problem(prob);
    pop->init(init_repos);

    for (std::size_t idx = 0; idx < fitnesses.size(); ++idx) {
        pop->at(idx)->set_fitness_value(fitnesses[idx]);
        if (idx < vars.size()) {
            pop->at(idx)->variables(0) = vars[idx];
        }
    }
    return pop;
}

struct ParsedSystemItem {
    double best = 0.0;
    double worst = 0.0;
    double mean = 0.0;
    double stddev = 0.0;
};

std::map<std::string, std::map<std::string, ParsedSystemItem>>
parse_system_item_csv(const std::string& filename)
{
    const std::string text = read_file_text(filename);
    const std::size_t first_nl = text.find('\n');
    if (first_nl == std::string::npos) {
        throw std::runtime_error("Missing header in System item CSV: " + filename);
    }
    std::string header = text.substr(0, first_nl);
    if (!header.empty() && header.back() == '\r') {
        header.pop_back();
    }
    const auto header_cols = split_csv_row(header);
    std::vector<std::string> algorithms;
    for (std::size_t idx = 1; idx < header_cols.size(); ++idx) {
        if (!header_cols[idx].empty()) {
            algorithms.push_back(header_cols[idx]);
        }
    }

    std::map<std::string, std::map<std::string, ParsedSystemItem>> result;
    std::size_t pos = first_nl + 1;
    while (pos < text.size()) {
        while (pos < text.size() && (text[pos] == '\r' || text[pos] == '\n')) {
            ++pos;
        }
        if (pos >= text.size()) {
            break;
        }
        const std::size_t comma = text.find(',', pos);
        if (comma == std::string::npos) {
            throw std::runtime_error("Malformed row in " + filename);
        }
        const std::string problem = text.substr(pos, comma - pos);
        pos = comma + 1;

        for (const auto& alg : algorithms) {
            if (text[pos] == '"') {
                ++pos;
                const std::size_t close_quote = text.find('"', pos);
                const auto vals = split_lines(text.substr(pos, close_quote - pos));
                result[problem][alg] = {
                    std::stod(vals.at(0)),
                    std::stod(vals.at(1)),
                    std::stod(vals.at(2)),
                    std::stod(vals.at(3))
                };
                pos = close_quote + 1;
                if (pos < text.size() && text[pos] == ',') {
                    ++pos;
                }
            }
            else if (text[pos] == ',') {
                ++pos;
            }
        }
    }
    return result;
}

struct ParsedSpCell {
    bool has_nfe = false;
    double nfe = 0.0;
    unsigned int srun = 0;
    double srate = 0.0;
    bool has_sp = false;
    double sp = 0.0;
};

std::map<std::string, std::map<std::string, ParsedSpCell>>
parse_system_sp_csv(const std::string& filename)
{
    const auto lines = split_lines(read_file_text(filename));
    const auto header_cols = split_csv_row(lines.at(0));
    std::vector<std::string> algorithms;
    for (std::size_t idx = 1; idx < header_cols.size(); idx += 4) {
        if (!header_cols[idx].empty()) {
            algorithms.push_back(header_cols[idx]);
        }
    }

    std::map<std::string, std::map<std::string, ParsedSpCell>> result;
    for (std::size_t row = 2; row < lines.size(); ++row) {
        if (lines[row].empty()) {
            continue;
        }
        const auto cols = split_csv_row(lines[row]);
        const std::string problem = cols.at(0);
        for (std::size_t alg_idx = 0; alg_idx < algorithms.size(); ++alg_idx) {
            const std::size_t base = 1 + alg_idx * 4;
            ParsedSpCell cell;
            if (!cols.at(base).empty()) {
                cell.has_nfe = true;
                cell.nfe = std::stod(cols.at(base));
            }
            cell.srun = static_cast<unsigned int>(std::stoul(cols.at(base + 1)));
            cell.srate = std::stod(cols.at(base + 2));
            if (!cols.at(base + 3).empty()) {
                cell.has_sp = true;
                cell.sp = std::stod(cols.at(base + 3));
            }
            result[problem][algorithms[alg_idx]] = cell;
        }
    }
    return result;
}

// ============================================================================
// 1. Problem::setup() hardening & direction-aware helpers
// ============================================================================
bool test_problem_setup_and_helpers()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);
    pm.register_type("ConfigurableProblem", std::make_shared<ConfigurableProblem>());

    // 1a. Default omitted / null / "min" / "max" + repeated setup() reset
    auto prob = std::make_shared<ConfigurableProblem>();
    {
        auto cfg_max = load_json_config(R"({
            "classname": "ConfigurableProblem",
            "kind": "max",
            "dimension_of_decision_space": 3,
            "lower_bound_of_decision_space": -5.0,
            "upper_bound_of_decision_space": 7.0,
            "dimension_of_objective_space": 1,
            "optimal_solution": 42.0
        })", "test_pk_prob_max.json");
        prob->setup(cfg_max, pm);
        if (!require(prob->problem_type() == adef::Problem::MAX &&
                         prob->dimension_of_decision_space() == 3 &&
                         approx_equal(prob->lower_bound_of_decision_space(0), -5.0) &&
                         approx_equal(prob->upper_bound_of_decision_space(2), 7.0) &&
                         approx_equal(prob->optimal_solution(), 42.0),
                     "Problem::setup with kind=\"max\" must configure MAX and bounds")) {
            return false;
        }

        // Invalid kind must throw std::domain_error AND preserve prior state
        const std::vector<std::string> invalid_kinds = {
            R"({"classname":"ConfigurableProblem","kind":"maximize"})",
            R"({"classname":"ConfigurableProblem","kind":"MAX"})",
            R"({"classname":"ConfigurableProblem","kind":1})",
            R"({"classname":"ConfigurableProblem","kind":true})",
            R"({"classname":"ConfigurableProblem","kind":[]})"
        };
        for (std::size_t idx = 0; idx < invalid_kinds.size(); ++idx) {
            auto bad_cfg = load_json_config(
                invalid_kinds[idx],
                "test_pk_prob_bad_" + std::to_string(idx) + ".json");
            if (!require_throws<std::domain_error>(
                    [&]() { prob->setup(bad_cfg, pm); },
                    "Invalid Problem \"kind\" case " + std::to_string(idx) +
                        " must throw std::domain_error")) {
                return false;
            }
            if (!require(prob->problem_type() == adef::Problem::MAX &&
                             prob->dimension_of_decision_space() == 3 &&
                             approx_equal(prob->lower_bound_of_decision_space(0), -5.0) &&
                             approx_equal(prob->optimal_solution(), 42.0),
                         "Failed Problem::setup must preserve prior state")) {
                return false;
            }
        }

        // Repeated setup() with omitted kind resets to MIN and replaces bounds
        auto cfg_default = load_json_config(R"({
            "classname": "ConfigurableProblem",
            "dimension_of_decision_space": 3,
            "lower_bound_of_decision_space": -1.0,
            "upper_bound_of_decision_space": 2.0,
            "dimension_of_objective_space": 1,
            "optimal_solution": 0.0
        })", "test_pk_prob_reset.json");
        prob->setup(cfg_default, pm);
        if (!require(prob->problem_type() == adef::Problem::MIN &&
                         approx_equal(prob->lower_bound_of_decision_space(0), -1.0) &&
                         approx_equal(prob->upper_bound_of_decision_space(2), 2.0) &&
                         approx_equal(prob->optimal_solution(), 0.0),
                     "Repeated Problem::setup with omitted kind must reset to MIN and replace bounds")) {
            return false;
        }

        // Explicit null kind resets from MAX to MIN
        prob->setup(cfg_max, pm);
        auto cfg_null = load_json_config(R"({
            "classname": "ConfigurableProblem",
            "kind": null
        })", "test_pk_prob_null.json");
        prob->setup(cfg_null, pm);
        if (!require(prob->problem_type() == adef::Problem::MIN,
                     "Problem::setup with kind=null must reset to MIN")) {
            return false;
        }
    }

    // 1b. Direction helpers for MIN and MAX
    {
        using P = adef::Problem;
        const double nan = std::numeric_limits<double>::quiet_NaN();

        // is_better / is_better_or_equal
        if (!require(P::is_better(P::MIN, 1.0, 2.0) &&
                         !P::is_better(P::MIN, 2.0, 1.0) &&
                         !P::is_better(P::MIN, 2.0, 2.0) &&
                         P::is_better(P::MAX, 2.0, 1.0) &&
                         !P::is_better(P::MAX, 1.0, 2.0) &&
                         !P::is_better(P::MAX, 2.0, 2.0),
                     "Problem::is_better must respect MIN/MAX and strict inequality")) {
            return false;
        }
        if (!require(P::is_better_or_equal(P::MIN, 1.0, 2.0) &&
                         P::is_better_or_equal(P::MIN, 2.0, 2.0) &&
                         !P::is_better_or_equal(P::MIN, 3.0, 2.0) &&
                         P::is_better_or_equal(P::MAX, 3.0, 2.0) &&
                         P::is_better_or_equal(P::MAX, 2.0, 2.0) &&
                         !P::is_better_or_equal(P::MAX, 1.0, 2.0),
                     "Problem::is_better_or_equal must respect MIN/MAX and ties")) {
            return false;
        }
        if (!require(!P::is_better(P::MIN, nan, 1.0) &&
                         !P::is_better(P::MIN, 1.0, nan) &&
                         !P::is_better(P::MAX, nan, 1.0) &&
                         !P::is_better(P::MAX, 1.0, nan) &&
                         !P::is_better_or_equal(P::MIN, nan, 1.0) &&
                         !P::is_better_or_equal(P::MAX, nan, 1.0),
                     "Problem comparisons with NaN must return false")) {
            return false;
        }

        // improvement
        if (!require(approx_equal(P::improvement(P::MIN, 10.0, 7.0), 3.0) &&
                         approx_equal(P::improvement(P::MIN, 10.0, 10.0), 0.0) &&
                         approx_equal(P::improvement(P::MIN, 10.0, 14.0), -4.0) &&
                         approx_equal(P::improvement(P::MAX, 10.0, 13.0), 3.0) &&
                         approx_equal(P::improvement(P::MAX, 10.0, 10.0), 0.0) &&
                         approx_equal(P::improvement(P::MAX, 10.0, 6.0), -4.0),
                     "Problem::improvement must return positive on improvement for MIN and MAX")) {
            return false;
        }

        // worst_fitness
        if (!require(P::worst_fitness(P::MIN) == std::numeric_limits<double>::max() &&
                         P::worst_fitness(P::MAX) == std::numeric_limits<double>::lowest(),
                     "Problem::worst_fitness must return max() for MIN and lowest() for MAX")) {
            return false;
        }

        // is_optimal_reached & error_to_optimal (positive, zero, negative optima + boundaries)
        if (!require(!P::is_optimal_reached(P::MIN, 0.25, 0.0, 0.25) &&
                         approx_equal(P::error_to_optimal(P::MIN, 0.25, 0.0, 0.25), 0.25) &&
                         P::is_optimal_reached(P::MIN, 0.24, 0.0, 0.25) &&
                         approx_equal(P::error_to_optimal(P::MIN, 0.24, 0.0, 0.25), 0.0) &&
                         P::is_optimal_reached(P::MIN, -0.5, 0.0, 0.0) &&
                         !P::is_optimal_reached(P::MIN, 0.0, 0.0, 0.0) &&
                         approx_equal(P::error_to_optimal(P::MIN, 0.0, 0.0, 0.0), 0.0),
                     "Problem MIN optimality and error boundaries failed")) {
            return false;
        }
        if (!require(!P::is_optimal_reached(P::MAX, 99.75, 100.0, 0.25) &&
                         approx_equal(P::error_to_optimal(P::MAX, 99.75, 100.0, 0.25), 0.25) &&
                         P::is_optimal_reached(P::MAX, 99.76, 100.0, 0.25) &&
                         approx_equal(P::error_to_optimal(P::MAX, 99.76, 100.0, 0.25), 0.0) &&
                         P::is_optimal_reached(P::MAX, 100.5, 100.0, 0.0) &&
                         approx_equal(P::error_to_optimal(P::MAX, 100.5, 100.0, 0.0), 0.0) &&
                         !P::is_optimal_reached(P::MAX, 100.0, 100.0, 0.0) &&
                         approx_equal(P::error_to_optimal(P::MAX, 100.0, 100.0, 0.0), 0.0) &&
                         !P::is_optimal_reached(P::MAX, -50.5, -50.0, 0.25) &&
                         approx_equal(P::error_to_optimal(P::MAX, -50.5, -50.0, 0.25), 0.5) &&
                         P::is_optimal_reached(P::MAX, -50.1, -50.0, 0.25) &&
                         P::is_optimal_reached(P::MAX, -49.9, -50.0, 0.0) &&
                         !P::is_optimal_reached(P::MAX, nan, 100.0, 1.0),
                     "Problem MAX optimality and error boundaries failed")) {
            return false;
        }

        // Invalid enum value must fail fast with std::domain_error
        const auto bad_kind = static_cast<P::ProblemKind>(99);
        if (!require_throws<std::domain_error>(
                [&]() { (void)P::is_better(bad_kind, 1.0, 2.0); },
                "is_better with invalid enum must throw std::domain_error") ||
            !require_throws<std::domain_error>(
                [&]() { (void)P::is_better_or_equal(bad_kind, 1.0, 2.0); },
                "is_better_or_equal with invalid enum must throw std::domain_error") ||
            !require_throws<std::domain_error>(
                [&]() { (void)P::improvement(bad_kind, 1.0, 2.0); },
                "improvement with invalid enum must throw std::domain_error") ||
            !require_throws<std::domain_error>(
                [&]() { (void)P::worst_fitness(bad_kind); },
                "worst_fitness with invalid enum must throw std::domain_error") ||
            !require_throws<std::domain_error>(
                [&]() { (void)P::is_optimal_reached(bad_kind, 1.0, 0.0, 0.1); },
                "is_optimal_reached with invalid enum must throw std::domain_error") ||
            !require_throws<std::domain_error>(
                [&]() { (void)P::error_to_optimal(bad_kind, 1.0, 0.0, 0.1); },
                "error_to_optimal with invalid enum must throw std::domain_error")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 2. Statistics & Evolution termination for MAX and MIN
// ============================================================================
bool test_statistics_and_evolution_max()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    auto max_prob = std::make_shared<ConfigurableProblem>("MaxProb");
    auto max_prob_cfg = load_json_config(R"({
        "classname": "ConfigurableProblem",
        "kind": "max",
        "dimension_of_decision_space": 2,
        "lower_bound_of_decision_space": -10.0,
        "upper_bound_of_decision_space": 10.0,
        "dimension_of_objective_space": 1,
        "optimal_solution": 100.0
    })", "test_pk_stats_max_prob.json");
    max_prob->setup(max_prob_cfg, pm);

    auto stats_cfg = load_json_config(
        R"({"classname":"Statistics","success_error":0.25,"item":[]})",
        "test_pk_stats_cfg.json");

    auto repos = std::make_shared<TestRepository>();
    repos->set_problem(max_prob);

    // 2a. Before any take_statistics(): must NOT falsely succeed on MAX even without init()
    {
        auto stats = adef::make_and_setup_type<adef::Statistics>(stats_cfg, pm);
        if (!require(!stats->is_evolve_success(repos),
                     "Statistics before take_statistics() must not falsely succeed on MAX")) {
            return false;
        }
        if (!require(stats->evolve_error(repos) > 0.0,
                     "Statistics::evolve_error before take_statistics() on MAX must be positive")) {
            return false;
        }

        // init() with MAX problem sets best_fitness_so_far to lowest()
        stats->init(repos);
        if (!require(stats->best_fitness_so_far() == std::numeric_limits<double>::lowest() &&
                         !stats->is_evolve_success(repos) &&
                         stats->evolve_error(repos) > 0.0,
                     "Statistics::init(MAX) must initialize best_fitness_so_far to lowest()")) {
            return false;
        }
    }

    // 2b. Direct take_statistics() WITHOUT prior init() on MAX problem (including negative fitness)
    {
        auto stats = adef::make_and_setup_type<adef::Statistics>(stats_cfg, pm);
        repos->set_population(make_population_with_fitness({ -50.0, -10.0, -30.0 }, { 0, 0, 0 }, pm, "max_s1"));
        stats->take_statistics(repos);
        if (!require(approx_equal(stats->best_fitness().back(), -10.0) &&
                         approx_equal(stats->best_fitness_so_far(), -10.0) &&
                         !stats->is_evolve_success(repos) &&
                         approx_equal(stats->evolve_error(repos), 110.0),
                     "Direct take_statistics() on MAX must pick max fitness (-10.0) and non-negative error (110.0)")) {
            return false;
        }

        // Worse generation should not regress best_fitness_so_far
        repos->set_population(make_population_with_fitness({ -80.0, -25.0, -40.0 }, { 0, 0, 0 }, pm, "max_s2"));
        stats->take_statistics(repos);
        if (!require(approx_equal(stats->best_fitness().back(), -25.0) &&
                         approx_equal(stats->best_fitness_so_far(), -10.0),
                     "Worse MAX generation must not overwrite best_fitness_so_far")) {
            return false;
        }

        // Clone isolation before reaching optimal
        auto stats_clone = stats->clone();

        // Exact boundary (optimal - success_error = 99.75) -> still false
        repos->set_population(make_population_with_fitness({ 10.0, 99.75, 50.0 }, { 0, 0, 0 }, pm, "max_s3"));
        stats->take_statistics(repos);
        if (!require(approx_equal(stats->best_fitness_so_far(), 99.75) &&
                         !stats->is_evolve_success(repos) &&
                         approx_equal(stats->evolve_error(repos), 0.25),
                     "Exact MAX boundary (optimal - success_error) must not succeed yet")) {
            return false;
        }

        // Within tolerance (99.80) -> success, error == 0.0
        repos->set_population(make_population_with_fitness({ 5.0, 99.80, 99.75 }, { 0, 0, 0 }, pm, "max_s4"));
        stats->take_statistics(repos);
        if (!require(approx_equal(stats->best_fitness_so_far(), 99.80) &&
                         stats->is_evolve_success(repos) &&
                         approx_equal(stats->evolve_error(repos), 0.0),
                     "MAX fitness within success_error must succeed with error == 0")) {
            return false;
        }

        // Cloned stats must remain unaffected at -10.0
        if (!require(approx_equal(stats_clone->best_fitness_so_far(), -10.0) &&
                         !stats_clone->is_evolve_success(repos),
                     "Cloned Statistics must stay isolated from source")) {
            return false;
        }

        // NaN recovery in take_statistics (index 0 is NaN, index 1 is finite)
        auto nan_stats = adef::make_and_setup_type<adef::Statistics>(stats_cfg, pm);
        nan_stats->init(repos);
        const double nan = std::numeric_limits<double>::quiet_NaN();
        repos->set_population(make_population_with_fitness({ nan, 12.5, 8.0 }, { 0, 0, 0 }, pm, "max_nan"));
        nan_stats->take_statistics(repos);
        if (!require(approx_equal(nan_stats->best_fitness_so_far(), 12.5),
                     "Statistics::take_statistics must recover finite best when index 0 is NaN")) {
            return false;
        }
    }

    // 2c. Negative optimal value on MAX (-50.0) & surpassed optimal with success_error == 0.0
    {
        auto neg_opt_prob = std::make_shared<ConfigurableProblem>("NegOptMax");
        neg_opt_prob->set_problem_kind_raw(adef::Problem::MAX);
        neg_opt_prob->set_optimal_raw(-50.0);

        auto zero_err_cfg = load_json_config(
            R"({"classname":"Statistics","success_error":0.0,"item":[]})",
            "test_pk_stats_zero_err.json");
        auto stats = adef::make_and_setup_type<adef::Statistics>(zero_err_cfg, pm);

        auto r = std::make_shared<TestRepository>();
        r->set_problem(neg_opt_prob);
        stats->init(r);

        r->set_population(make_population_with_fitness({ -60.0, -50.0 }, { 0, 0 }, pm, "neg_opt_eq"));
        stats->take_statistics(r);
        if (!require(!stats->is_evolve_success(r) &&
                         approx_equal(stats->evolve_error(r), 0.0),
                     "Exact optimal on MAX with success_error=0.0 must not trigger early stop")) {
            return false;
        }

        r->set_population(make_population_with_fitness({ -49.5, -55.0 }, { 0, 0 }, pm, "neg_opt_surpass"));
        stats->take_statistics(r);
        if (!require(stats->is_evolve_success(r) &&
                         approx_equal(stats->evolve_error(r), 0.0),
                     "Surpassing optimal on MAX must succeed even with success_error=0.0")) {
            return false;
        }
    }

    // 2d. Error guards
    {
        auto stats = std::make_shared<adef::Statistics>();
        auto empty_repos = std::make_shared<TestRepository>();
        if (!require_throws<std::invalid_argument>(
                [&]() { (void)stats->is_evolve_success(empty_repos); },
                "is_evolve_success without problem must throw std::invalid_argument") ||
            !require_throws<std::invalid_argument>(
                [&]() { (void)stats->evolve_error(empty_repos); },
                "evolve_error without problem must throw std::invalid_argument") ||
            !require_throws<std::invalid_argument>(
                [&]() { stats->take_statistics(empty_repos); },
                "take_statistics without population must throw std::invalid_argument")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 3. SystemStatistics aggregation for MIN vs MAX
// ============================================================================
bool test_system_statistics_min_and_max()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    // 3a. Direct calculate_statistics_items checks
    {
        InspectableSystemStatistics ss;
        const std::vector<double> vals = { 10.0, 40.0, 20.0, 30.0 };
        const auto min_item = ss.calculate_statistics_items(vals);
        const auto max_item = ss.calculate_statistics_items(vals, adef::Problem::MAX);
        if (!require(approx_equal(min_item.best_, 10.0) &&
                         approx_equal(min_item.worst_, 40.0) &&
                         approx_equal(min_item.mean_, 25.0) &&
                         approx_equal(max_item.best_, 40.0) &&
                         approx_equal(max_item.worst_, 10.0) &&
                         approx_equal(max_item.mean_, 25.0) &&
                         approx_equal(min_item.stddev_, max_item.stddev_),
                     "SystemStatistics::calculate_statistics_items must invert best/worst for MAX")) {
            return false;
        }
        if (!require_throws<std::invalid_argument>(
                [&]() { (void)ss.calculate_statistics_items({}, adef::Problem::MAX); },
                "calculate_statistics_items on empty data must throw std::invalid_argument") ||
            !require_throws<std::domain_error>(
                [&]() { (void)ss.calculate_statistics_items(vals, static_cast<adef::Problem::ProblemKind>(7)); },
                "calculate_statistics_items with invalid enum must throw std::domain_error")) {
            return false;
        }
    }

    // 3b. End-to-end System run with both a MIN and a MAX scripted problem
    constexpr std::size_t kPop = 5;
    constexpr unsigned int kMaxGen = 4;
    // MIN problem (optimal = 0.0, success_error = 0.5):
    //   Run 0: G=0 -> fitness 0.0 (success, err=0, FEs=5)
    //   Run 1: G=2 -> fitness 0.2 (success, err=0, FEs=15)
    //   Run 2: full -> fitness 10.0 (fail, err=10.0, FEs=25)
    //   Run 3: full -> fitness 30.0 (fail, err=30.0, FEs=25)
    // MAX problem (optimal = 100.0, success_error = 0.5):
    //   Run 0: G=0 -> fitness 100.0 (success, err=0, FEs=5)
    //   Run 1: G=2 -> fitness 99.8 (success, err=0, FEs=15)
    //   Run 2: full -> fitness 90.0 (fail, err=10.0, FEs=25)
    //   Run 3: full -> fitness 70.0 (fail, err=30.0, FEs=25)
    auto min_run_idx = std::make_shared<unsigned int>(0);
    auto max_run_idx = std::make_shared<unsigned int>(0);
    pm.register_type("ScriptedMinProb",
                     std::make_shared<ScriptedDirectionProblem>(
                         "ScriptedMin", adef::Problem::MIN, 0.0, min_run_idx, kPop,
                         std::vector<double>{ 0.0, 0.2, 10.0, 30.0 }));
    pm.register_type("ScriptedMaxProb",
                     std::make_shared<ScriptedDirectionProblem>(
                         "ScriptedMax", adef::Problem::MAX, 100.0, max_run_idx, kPop,
                         std::vector<double>{ 100.0, 99.8, 90.0, 70.0 }));

    auto make_exp_json = [](const std::string& prob_cls,
                            std::size_t pop_size,
                            unsigned int max_gen) {
        std::ostringstream oss;
        oss << R"({
            "classname": "Experiment",
            "Random": { "classname": "Random", "seed": 77 },
            "number_of_runs": 4,
            "ExperimentalStatistics": { "classname": "ExperimentalStatistics" },
            "Repository": {
                "classname": "Repository",
                "algorithm_name": "DE",
                "Evolution": { "classname": "Evolution", "max_generation": )" << max_gen << R"( },
                "Problem": { "classname": ")" << prob_cls << R"(" },
                "Statistics": { "classname": "Statistics", "success_error": 0.5, "item": [] },
                "Parameters": { "classname": "Parameters" },
                "Initializer": { "classname": "Initializer" },
                "Evaluator": { "classname": "Evaluator" },
                "Population": {
                    "classname": "Population",
                    "population_size": )" << pop_size << R"(,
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
        })";
        return oss.str();
    };

    const std::string prefix = "test_pk_sys_out";
    TempFilesGuard cleanup;
    cleanup.track(prefix + "_FEs.csv");
    cleanup.track(prefix + "_Error.csv");
    cleanup.track(prefix + "_Fitness_so_far.csv");
    cleanup.track(prefix + "_success_performance.csv");
    for (const std::string& p : { std::string("ScriptedMin"), std::string("ScriptedMax") }) {
        cleanup.track("DE_" + p + ".csv");
        for (int r = 1; r <= 4; ++r) {
            cleanup.track("DE_" + p + "_run" + std::to_string(r) + "_best_fitness.csv");
        }
    }

    const std::string sys_json = R"({
        "classname": "System",
        "name": ")" + prefix + R"(",
        "SystemStatistics": { "classname": "SystemStatistics" },
        "Experiment": [)" + make_exp_json("ScriptedMinProb", kPop, kMaxGen) + "," +
        make_exp_json("ScriptedMaxProb", kPop, kMaxGen) + R"(]
    })";
    auto sys_cfg = load_json_config(sys_json, "test_pk_sys.json");
    auto sys = adef::make_and_setup_type<adef::System>(sys_cfg, pm);
    sys->run();

    const auto fes_map = parse_system_item_csv(prefix + "_FEs.csv");
    const auto err_map = parse_system_item_csv(prefix + "_Error.csv");
    const auto fit_map = parse_system_item_csv(prefix + "_Fitness_so_far.csv");
    const auto sp_map = parse_system_sp_csv(prefix + "_success_performance.csv");

    const auto& min_fes = fes_map.at("ScriptedMin").at("DE");
    const auto& max_fes = fes_map.at("ScriptedMax").at("DE");
    const auto& min_err = err_map.at("ScriptedMin").at("DE");
    const auto& max_err = err_map.at("ScriptedMax").at("DE");
    const auto& min_fit = fit_map.at("ScriptedMin").at("DE");
    const auto& max_fit = fit_map.at("ScriptedMax").at("DE");
    const auto& min_sp = sp_map.at("ScriptedMin").at("DE");
    const auto& max_sp = sp_map.at("ScriptedMax").at("DE");

    // FEs: [5, 15, 25, 25] -> best=5, worst=25, mean=17.5 for BOTH MIN and MAX
    if (!require(approx_printed(min_fes.best, 5.0) &&
                     approx_printed(min_fes.worst, 25.0) &&
                     approx_printed(min_fes.mean, 17.5) &&
                     approx_printed(max_fes.best, 5.0) &&
                     approx_printed(max_fes.worst, 25.0) &&
                     approx_printed(max_fes.mean, 17.5),
                 "SystemStatistics FEs aggregation must treat smaller as best for both MIN and MAX")) {
        return false;
    }

    // Error: [0, 0, 10, 30] -> best=0, worst=30, mean=10 for BOTH MIN and MAX
    if (!require(approx_printed(min_err.best, 0.0) &&
                     approx_printed(min_err.worst, 30.0) &&
                     approx_printed(min_err.mean, 10.0) &&
                     approx_printed(max_err.best, 0.0) &&
                     approx_printed(max_err.worst, 30.0) &&
                     approx_printed(max_err.mean, 10.0),
                 "SystemStatistics Error aggregation must be non-negative and smaller-is-best for both MIN and MAX")) {
        return false;
    }

    // Fitness_so_far:
    //   MIN: [0.0, 0.2, 10.0, 30.0] -> best=0.0, worst=30.0, mean=10.05
    //   MAX: [100.0, 99.8, 90.0, 70.0] -> best=100.0, worst=70.0, mean=89.95
    if (!require(approx_printed(min_fit.best, 0.0) &&
                     approx_printed(min_fit.worst, 30.0) &&
                     approx_printed(min_fit.mean, 10.05) &&
                     approx_printed(max_fit.best, 100.0) &&
                     approx_printed(max_fit.worst, 70.0) &&
                     approx_printed(max_fit.mean, 89.95) &&
                     approx_printed(min_fit.stddev, max_fit.stddev),
                 "SystemStatistics Fitness_so_far must use max as best and min as worst for MAX")) {
        return false;
    }

    // SP: SRun=2, SRate=0.5, NFE=(5+15)/4=5.0, SP=5.0/0.5=10.0 for BOTH MIN and MAX
    if (!require(min_sp.srun == 2 && max_sp.srun == 2 &&
                     approx_printed(min_sp.srate, 0.5) &&
                     approx_printed(max_sp.srate, 0.5) &&
                     min_sp.has_nfe && max_sp.has_nfe &&
                     approx_printed(min_sp.nfe, 5.0) &&
                     approx_printed(max_sp.nfe, 5.0) &&
                     min_sp.has_sp && max_sp.has_sp &&
                     approx_printed(min_sp.sp, 10.0) &&
                     approx_printed(max_sp.sp, 10.0),
                 "SystemStatistics success performance must match for MIN and MAX")) {
        return false;
    }

    return true;
}

// ============================================================================
// 4. DEEnvironmentalSelection, BetterOffspringControlSelection,
//    ScoringFunction & ScoredFunction::init() propagation
// ============================================================================
bool test_selection_and_scoring_functions()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    auto max_prob = std::make_shared<ConfigurableProblem>("MaxSel");
    max_prob->set_problem_kind_raw(adef::Problem::MAX);
    auto min_prob = std::make_shared<ConfigurableProblem>("MinSel");
    min_prob->set_problem_kind_raw(adef::Problem::MIN);

    auto make_const_cm = [&](const std::string& tag) {
        auto cfg = load_json_config(R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealSingleControlParameter" },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": { "classname": "RealConstantFunction", "object": 0.5 }
            },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": []
        })", "test_pk_const_cm_" + tag + ".json");
        return adef::make_and_setup_type<adef::ControlMechanism<double>>(cfg, pm);
    };

    // 4a. DEEnvironmentalSelection + BetterOffspringControlSelection on MAX
    //     Slots:
    //       0: parent=10, offspring=15 (better -> accept & record)
    //       1: parent=10, offspring=10 (tie    -> accept & record)
    //       2: parent=10, offspring=5  (worse  -> reject & skip)
    //       3: parent=10, offspring=NaN (NaN   -> reject & skip)
    {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        auto repos = std::make_shared<TestRepository>();
        repos->set_problem(max_prob);
        repos->set_random(std::make_shared<adef::Random>(11u));
        repos->set_population(make_population_with_fitness(
            { 10.0, 10.0, 10.0, 10.0 }, { 1.0, 1.0, 1.0, 1.0 }, pm, "es_p"));
        repos->set_offspring(make_population_with_fitness(
            { 15.0, 10.0, 5.0, nan }, { 2.0, 2.0, 2.0, 2.0 }, pm, "es_o"));

        auto f_cm = make_const_cm("f");
        auto cr_cm = make_const_cm("cr");
        f_cm->init(repos);
        cr_cm->init(repos);
        repos->parameters()->store("f", std::static_pointer_cast<adef::BaseControlMechanism>(f_cm));
        repos->parameters()->store("cr", std::static_pointer_cast<adef::BaseControlMechanism>(cr_cm));

        // Verify BetterOffspringControlSelection BEFORE environmental selection mutates population
        adef::RealBetterOffspringControlSelection better_sel;
        auto param = std::make_shared<adef::RealSingleControlParameter>();
        const std::vector<double> trial_vals = { 0.11, 0.22, 0.33, 0.44 };
        const std::vector<bool> expected_recorded = { true, true, false, false };

        for (std::size_t idx = 0; idx < 4; ++idx) {
            auto sink = std::make_shared<adef::RealVariableFunction>();
            sink->record({ -1.0 });
            param->save(trial_vals[idx], 0);
            repos->parameters()->store("target_index", idx);
            better_sel.select(repos, param, sink);
            const double expected = expected_recorded[idx] ? trial_vals[idx] : -1.0;
            if (!require(approx_equal(sink->generate(), expected),
                         "BetterOffspringControlSelection MAX mismatch at index " +
                             std::to_string(idx))) {
                return false;
            }
        }

        // Now run DEEnvironmentalSelection on MAX
        adef::DEEnvironmentalSelection env_sel;
        env_sel.select(repos);
        if (!require(approx_equal(repos->population()->at(0)->variables(0), 2.0) &&
                         approx_equal(repos->population()->at(0)->fitness(), 15.0) &&
                         approx_equal(repos->population()->at(1)->variables(0), 2.0) &&
                         approx_equal(repos->population()->at(1)->fitness(), 10.0) &&
                         approx_equal(repos->population()->at(2)->variables(0), 1.0) &&
                         approx_equal(repos->population()->at(2)->fitness(), 10.0) &&
                         approx_equal(repos->population()->at(3)->variables(0), 1.0) &&
                         approx_equal(repos->population()->at(3)->fitness(), 10.0),
                     "DEEnvironmentalSelection on MAX must accept >= and reject < or NaN")) {
            return false;
        }
    }

    // 4b. Standalone defaults without Problem (must default cleanly to MIN)
    {
        auto repos_no_prob = std::make_shared<TestRepository>();
        repos_no_prob->set_random(std::make_shared<adef::Random>(12u));
        repos_no_prob->set_population(make_population_with_fitness({ 10.0 }, { 1.0 }, pm, "np_p"));
        repos_no_prob->set_offspring(make_population_with_fitness({ 5.0 }, { 2.0 }, pm, "np_o"));
        auto f_cm = make_const_cm("np_f");
        auto cr_cm = make_const_cm("np_cr");
        f_cm->init(repos_no_prob);
        cr_cm->init(repos_no_prob);
        repos_no_prob->parameters()->store("f", std::static_pointer_cast<adef::BaseControlMechanism>(f_cm));
        repos_no_prob->parameters()->store("cr", std::static_pointer_cast<adef::BaseControlMechanism>(cr_cm));

        adef::RealBetterOffspringControlSelection better_sel;
        auto param = std::make_shared<adef::RealSingleControlParameter>();
        param->save(0.77, 0);
        auto sink = std::make_shared<adef::RealVariableFunction>();
        sink->record({ -1.0 });
        repos_no_prob->parameters()->store("target_index", std::size_t{ 0 });
        better_sel.select(repos_no_prob, param, sink);
        if (!require(approx_equal(sink->generate(), 0.77),
                     "BetterOffspringControlSelection without Problem must default to MIN")) {
            return false;
        }

        adef::DEEnvironmentalSelection env_sel;
        env_sel.select(repos_no_prob);
        if (!require(approx_equal(repos_no_prob->population()->at(0)->fitness(), 5.0),
                     "DEEnvironmentalSelection without Problem must default to MIN")) {
            return false;
        }
    }

    // 4c. ScoringFunction direct + clone + setup reset + ScoredFunction::init() propagation
    {
        auto p_ind = std::make_shared<adef::Individual>();
        auto o_higher = std::make_shared<adef::Individual>();
        auto o_tie = std::make_shared<adef::Individual>();
        auto o_lower = std::make_shared<adef::Individual>();
        p_ind->set_fitness_value(10.0);
        o_higher->set_fitness_value(14.0);
        o_tie->set_fitness_value(10.0);
        o_lower->set_fitness_value(7.0);

        auto max_repos = std::make_shared<TestRepository>();
        max_repos->set_problem(max_prob);
        max_repos->set_random(std::make_shared<adef::Random>(33u));
        auto min_repos = std::make_shared<TestRepository>();
        min_repos->set_problem(min_prob);
        min_repos->set_random(std::make_shared<adef::Random>(33u));

        // SuccessScoringFunction
        adef::SuccessScoringFunction ssf;
        if (!require(ssf.problem_kind() == adef::Problem::MIN &&
                         approx_equal(ssf.calculate_score(p_ind, o_lower), 1.0) &&
                         approx_equal(ssf.calculate_score(p_ind, o_tie), 1.0) &&
                         approx_equal(ssf.calculate_score(p_ind, o_higher), 0.0),
                     "SuccessScoringFunction must default to MIN")) {
            return false;
        }
        ssf.init(max_repos);
        auto ssf_clone = ssf.clone();
        if (!require(ssf.problem_kind() == adef::Problem::MAX &&
                         ssf_clone->problem_kind() == adef::Problem::MAX &&
                         approx_equal(ssf.calculate_score(p_ind, o_higher), 1.0) &&
                         approx_equal(ssf.calculate_score(p_ind, o_tie), 1.0) &&
                         approx_equal(ssf.calculate_score(p_ind, o_lower), 0.0),
                     "SuccessScoringFunction after init(MAX) must score >= as 1 and < as 0")) {
            return false;
        }
        auto ssf_cfg = load_json_config(R"({"classname":"SuccessScoringFunction"})", "test_pk_ssf.json");
        ssf.setup(ssf_cfg, pm);
        if (!require(ssf.problem_kind() == adef::Problem::MIN &&
                         ssf_clone->problem_kind() == adef::Problem::MAX,
                     "SuccessScoringFunction::setup() must reset to MIN without affecting clone")) {
            return false;
        }

        // ImprovedPercentageScoringFunction
        adef::ImprovedPercentageScoringFunction ipsf;
        if (!require(approx_equal(ipsf.calculate_score(p_ind, o_lower), 3.0) &&
                         approx_equal(ipsf.calculate_score(p_ind, o_higher), -4.0),
                     "ImprovedPercentageScoringFunction must default to MIN")) {
            return false;
        }
        ipsf.init(max_repos);
        if (!require(approx_equal(ipsf.calculate_score(p_ind, o_higher), 4.0) &&
                         approx_equal(ipsf.calculate_score(p_ind, o_tie), 0.0) &&
                         approx_equal(ipsf.calculate_score(p_ind, o_lower), -3.0),
                     "ImprovedPercentageScoringFunction after init(MAX) must compute offspring - parent")) {
            return false;
        }

        // WeightedAverageFunction propagates init(MAX) to ImprovedPercentageScoringFunction
        auto waf_cfg = load_json_config(R"({
            "classname": "WeightedAverageFunction",
            "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
            "object_size": 10,
            "initial_value": 0.5
        })", "test_pk_waf.json");
        auto waf = adef::make_and_setup_type<adef::WeightedAverageFunction>(waf_cfg, pm);
        waf->init(max_repos);
        // Record improving offspring (+1 -> weight 1, +3 -> weight 3) and worsening (-5 -> ignored)
        auto o_plus1 = std::make_shared<adef::Individual>();
        auto o_plus3 = std::make_shared<adef::Individual>();
        o_plus1->set_fitness_value(11.0);
        o_plus3->set_fitness_value(13.0);
        waf->record({ 0.2 }, p_ind, o_plus1);
        waf->record({ 0.8 }, p_ind, o_plus3);
        waf->record({ 0.99 }, p_ind, o_lower); // negative score on MAX -> ignored
        waf->consolidate();
        // Expected weighted average = (1*0.2 + 3*0.8) / (1+3) = 2.6 / 4 = 0.65
        if (!require(approx_equal(waf->generate(), 0.65),
                     "WeightedAverageFunction on MAX expected 0.65, got " +
                         std::to_string(waf->generate()))) {
            return false;
        }

        // RouletteWheelSelectionFunction propagates init(MAX) to SuccessScoringFunction
        auto rws_cfg = load_json_config(R"({
            "classname": "RealRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 10,
            "object": [ 0.1, 0.9 ]
        })", "test_pk_rws.json");
        auto rws = adef::make_and_setup_type<adef::RealRouletteWheelSelectionFunction>(rws_cfg, pm);
        rws->init(max_repos);
        // Candidate 0.1 always worsens (lower fitness -> score 0 on MAX)
        // Candidate 0.9 always improves (higher fitness -> score 1 on MAX)
        rws->record({ 0.1 }, p_ind, o_lower);
        rws->record({ 0.9 }, p_ind, o_higher);
        rws->consolidate();
        for (int draw = 0; draw < 50; ++draw) {
            if (!require(approx_equal(rws->generate(), 0.9),
                         "RouletteWheelSelectionFunction on MAX must exclusively pick winning candidate 0.9")) {
                return false;
            }
        }
    }

    return true;
}

// ============================================================================
// 5. BestFitnessControlUpdate, IsadeFFunction, & IsadeCrFunction
// ============================================================================
bool test_best_fitness_update_and_isade()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    auto min_prob = std::make_shared<ConfigurableProblem>("MinIsade");
    min_prob->set_problem_kind_raw(adef::Problem::MIN);
    auto max_prob = std::make_shared<ConfigurableProblem>("MaxIsade");
    max_prob->set_problem_kind_raw(adef::Problem::MAX);

    // 5a. BestFitnessControlUpdate registration, scope/phase, MIN/MAX/default, and error paths
    {
        auto upd = pm.make_type<adef::BestFitnessControlUpdate>("BestFitnessControlUpdate");
        if (!require(upd != nullptr &&
                         upd->update_phase() == adef::UpdatePhase::PreReproduction &&
                         upd->update_scope() == adef::UpdateScope::Generation,
                     "BestFitnessControlUpdate must be registered with PreReproduction + Generation scope")) {
            return false;
        }

        auto pop = make_population_with_fitness({ 12.0, -3.5, 44.25, 7.0 }, { 0, 0, 0, 0 }, pm, "bfcu");
        auto sink_fn = std::make_shared<adef::RealVariableFunction>();
        sink_fn->set_function_name("best");

        auto repos_min = std::make_shared<TestRepository>();
        repos_min->set_problem(min_prob);
        repos_min->set_population(pop);
        upd->update(repos_min, nullptr, sink_fn);
        if (!require(approx_equal(sink_fn->generate(), -3.5),
                     "BestFitnessControlUpdate on MIN must record population minimum (-3.5)")) {
            return false;
        }

        auto repos_max = std::make_shared<TestRepository>();
        repos_max->set_problem(max_prob);
        repos_max->set_population(pop);
        upd->update(repos_max, nullptr, sink_fn);
        if (!require(approx_equal(sink_fn->generate(), 44.25),
                     "BestFitnessControlUpdate on MAX must record population maximum (44.25)")) {
            return false;
        }

        auto repos_no_prob = std::make_shared<TestRepository>();
        repos_no_prob->set_population(pop);
        upd->update(repos_no_prob, nullptr, sink_fn);
        if (!require(approx_equal(sink_fn->generate(), -3.5),
                     "BestFitnessControlUpdate without Problem must default to MIN")) {
            return false;
        }

        // Empty population, null args, wrong function name
        auto empty_pop = make_population_with_fitness({}, {}, pm, "bfcu_empty");
        auto repos_empty = std::make_shared<TestRepository>();
        repos_empty->set_problem(max_prob);
        repos_empty->set_population(empty_pop);
        if (!require_throws<std::out_of_range>(
                [&]() { upd->update(repos_empty, nullptr, sink_fn); },
                "BestFitnessControlUpdate on empty population must throw std::out_of_range") ||
            !require_throws<std::invalid_argument>(
                [&]() { upd->update(nullptr, nullptr, sink_fn); },
                "BestFitnessControlUpdate with null repos must throw std::invalid_argument") ||
            !require_throws<std::invalid_argument>(
                [&]() { upd->update(repos_max, nullptr, nullptr); },
                "BestFitnessControlUpdate with null function must throw std::invalid_argument")) {
            return false;
        }

        // Function without child named "best" (composite rejecting unknown name)
        auto isade_min_cfg = load_json_config(R"({
            "classname": "IsadeFFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.5 },
            "min": { "classname": "RealVariableFunction" },
            "average": { "classname": "RealVariableFunction" },
            "current": { "classname": "RealVariableFunction" },
            "tau": { "classname": "RealConstantFunction", "object": 0.1 }
        })", "test_pk_isade_min_target.json");
        auto isade_min_fn = adef::make_and_setup_type<adef::IsadeFFunction>(isade_min_cfg, pm);
        if (!require_throws<std::runtime_error>(
                [&]() { upd->update(repos_min, nullptr, isade_min_fn); },
                "BestFitnessControlUpdate targeting Function without \"best\" child must throw std::runtime_error")) {
            return false;
        }
    }

    // 5b. IsadeFFunction & IsadeCrFunction formula verification on MAX (including overflow, ultra-small, and exact negation duality)
    {
        auto make_isade_json = [](const std::string& cls,
                                  const std::string& best_key,
                                  double init_obj,
                                  double tau) {
            std::ostringstream oss;
            oss << R"({
                "classname": ")" << cls << R"(",
                "object": { "classname": "RealVariableFunction", "object": )" << init_obj << R"( },
                ")" << best_key << R"(": { "classname": "RealVariableFunction" },
                "average": { "classname": "RealVariableFunction" },
                "current": { "classname": "RealVariableFunction" },
                "tau": { "classname": "RealConstantFunction", "object": )" << tau << R"( }
            })";
            return oss.str();
        };

        auto f_max_cfg = load_json_config(
            make_isade_json("IsadeFFunction", "best", 0.9, 1.0),
            "test_pk_isade_f_max.json");
        auto cr_max_cfg = load_json_config(
            make_isade_json("IsadeCrFunction", "best", 0.8, 1.0),
            "test_pk_isade_cr_max.json");

        auto f_fn = adef::make_and_setup_type<adef::IsadeFFunction>(f_max_cfg, pm);
        auto cr_fn = adef::make_and_setup_type<adef::IsadeCrFunction>(cr_max_cfg, pm);

        auto repos_max = std::make_shared<TestRepository>();
        repos_max->set_problem(max_prob);
        repos_max->set_random(std::make_shared<adef::Random>(55u));
        f_fn->init(repos_max);
        cr_fn->init(repos_max);

        // Normal MAX case: best=100, avg=60, cur=90 => ratio = (100-90)/(100-60) = 0.25
        //   F  = 0.1 + (0.9 - 0.1) * 0.25 = 0.3
        //   CR = 0.8 * 0.25 = 0.2
        f_fn->record({ 100.0 }, "best");
        f_fn->record({ 60.0 }, "average");
        f_fn->record({ 90.0 }, "current");
        f_fn->prepare();
        cr_fn->record({ 100.0 }, "best");
        cr_fn->record({ 60.0 }, "average");
        cr_fn->record({ 90.0 }, "current");
        cr_fn->prepare();

        if (!require(approx_equal(f_fn->generate(), 0.3) &&
                         approx_equal(cr_fn->generate(), 0.2),
                     "ISADE MAX formula expected F=0.3, CR=0.2")) {
            return false;
        }

        // Best individual itself (cur == best = 100) => ratio = 0.0 => F=0.1, CR=0.0
        f_fn->record({ 100.0 }, "current");
        f_fn->prepare();
        cr_fn->record({ 100.0 }, "current");
        cr_fn->prepare();
        if (!require(approx_equal(f_fn->generate(), 0.1) &&
                         approx_equal(cr_fn->generate(), 0.0),
                     "ISADE MAX best individual expected F=0.1, CR=0.0")) {
            return false;
        }

        // Ultra-small denominator accuracy on MAX: best=1e-308, avg=0.0, cur=0.5e-308 => ratio=0.5
        f_fn->record({ 1e-308 }, "best");
        f_fn->record({ 0.0 }, "average");
        f_fn->record({ 0.5e-308 }, "current");
        f_fn->prepare();
        cr_fn->record({ 1e-308 }, "best");
        cr_fn->record({ 0.0 }, "average");
        cr_fn->record({ 0.5e-308 }, "current");
        cr_fn->prepare();
        if (!require(approx_equal(f_fn->generate(), 0.5) &&
                         approx_equal(cr_fn->generate(), 0.4),
                     "ISADE MAX ultra-small denominator expected F=0.5, CR=0.4")) {
            return false;
        }

        // Overflow-safe scaling on MAX: best=+1e308, avg=-1e308, cur=+0.5e308 => denom=+inf, ratio=0.25
        f_fn->record({ 1e308 }, "best");
        f_fn->record({ -1e308 }, "average");
        f_fn->record({ 0.5e308 }, "current");
        f_fn->prepare();
        cr_fn->record({ 1e308 }, "best");
        cr_fn->record({ -1e308 }, "average");
        cr_fn->record({ 0.5e308 }, "current");
        cr_fn->prepare();
        if (!require(approx_equal(f_fn->generate(), 0.3) &&
                         approx_equal(cr_fn->generate(), 0.2),
                     "ISADE MAX overflow-safe half-scaling expected F=0.3, CR=0.2")) {
            return false;
        }

        // Worse or equal to average (cur == avg = 60): random draw in [0.1, 1] / [0, 1]
        auto f_min_cfg = load_json_config(
            make_isade_json("IsadeFFunction", "best", 0.9, 0.5),
            "test_pk_isade_f_dual_min.json");
        auto f_max_dual_cfg = load_json_config(
            make_isade_json("IsadeFFunction", "best", 0.9, 0.5),
            "test_pk_isade_f_dual_max.json");
        auto f_dual_min = adef::make_and_setup_type<adef::IsadeFFunction>(f_min_cfg, pm);
        auto f_dual_max = adef::make_and_setup_type<adef::IsadeFFunction>(f_max_dual_cfg, pm);

        auto r_min = std::make_shared<TestRepository>();
        r_min->set_problem(min_prob);
        r_min->set_random(std::make_shared<adef::Random>(999u));
        auto r_max = std::make_shared<TestRepository>();
        r_max->set_problem(max_prob);
        r_max->set_random(std::make_shared<adef::Random>(999u));
        f_dual_min->init(r_min);
        f_dual_max->init(r_max);

        const std::vector<double> cur_samples = { -100.0, -90.0, -60.0, -30.0 };
        for (double cur_min : cur_samples) {
            f_dual_min->record({ -100.0 }, "best");
            f_dual_min->record({ -60.0 }, "average");
            f_dual_min->record({ cur_min }, "current");
            f_dual_min->prepare();

            f_dual_max->record({ 100.0 }, "best");
            f_dual_max->record({ 60.0 }, "average");
            f_dual_max->record({ -cur_min }, "current");
            f_dual_max->prepare();

            for (int rep = 0; rep < 20; ++rep) {
                if (!require(f_dual_min->generate() == f_dual_max->generate(),
                             "ISADE F MIN/MAX negation duality must be bit-exact")) {
                    return false;
                }
            }
        }

        // "max" input mode works with MAX and fails fast on MIN; "min" fails fast on MAX
        auto f_only_max_cfg = load_json_config(
            make_isade_json("IsadeFFunction", "max", 0.9, 1.0),
            "test_pk_isade_f_only_max.json");
        auto cr_only_max_cfg = load_json_config(
            make_isade_json("IsadeCrFunction", "max", 0.8, 1.0),
            "test_pk_isade_cr_only_max.json");
        auto f_only_max = adef::make_and_setup_type<adef::IsadeFFunction>(f_only_max_cfg, pm);
        auto cr_only_max = adef::make_and_setup_type<adef::IsadeCrFunction>(cr_only_max_cfg, pm);
        f_only_max->init(r_max);
        cr_only_max->init(r_max);
        f_only_max->record({ 100.0 }, "max");
        f_only_max->record({ 60.0 }, "average");
        f_only_max->record({ 90.0 }, "current");
        f_only_max->prepare();
        if (!require(approx_equal(f_only_max->generate(), 0.3),
                     "IsadeFFunction with \"max\" child must compute MAX ratio")) {
            return false;
        }
        if (!require_throws<std::invalid_argument>(
                [&]() { f_only_max->init(r_min); },
                "IsadeFFunction(\"max\") initialized on MIN must throw std::invalid_argument") ||
            !require_throws<std::invalid_argument>(
                [&]() { cr_only_max->init(r_min); },
                "IsadeCrFunction(\"max\") initialized on MIN must throw std::invalid_argument")) {
            return false;
        }

        auto f_only_min_cfg = load_json_config(
            make_isade_json("IsadeFFunction", "min", 0.9, 1.0),
            "test_pk_isade_f_only_min.json");
        auto cr_only_min_cfg = load_json_config(
            make_isade_json("IsadeCrFunction", "min", 0.8, 1.0),
            "test_pk_isade_cr_only_min.json");
        auto f_only_min = adef::make_and_setup_type<adef::IsadeFFunction>(f_only_min_cfg, pm);
        auto cr_only_min = adef::make_and_setup_type<adef::IsadeCrFunction>(cr_only_min_cfg, pm);
        if (!require_throws<std::invalid_argument>(
                [&]() { f_only_min->init(r_max); },
                "IsadeFFunction(\"min\") initialized on MAX must throw std::invalid_argument") ||
            !require_throws<std::invalid_argument>(
                [&]() { cr_only_min->init(r_max); },
                "IsadeCrFunction(\"min\") initialized on MAX must throw std::invalid_argument")) {
            return false;
        }

        // setup() missing all of best/min/max or providing multiple must fail fast & preserve prior state
        const std::vector<std::string> bad_isade_f = {
            R"({
                "classname": "IsadeFFunction",
                "object": { "classname": "RealVariableFunction", "object": 0.5 },
                "average": { "classname": "RealVariableFunction" },
                "current": { "classname": "RealVariableFunction" },
                "tau": { "classname": "RealConstantFunction", "object": 0.1 }
            })",
            R"({
                "classname": "IsadeFFunction",
                "object": { "classname": "RealVariableFunction", "object": 0.5 },
                "best": { "classname": "RealVariableFunction" },
                "min": { "classname": "RealVariableFunction" },
                "average": { "classname": "RealVariableFunction" },
                "current": { "classname": "RealVariableFunction" },
                "tau": { "classname": "RealConstantFunction", "object": 0.1 }
            })"
        };
        for (std::size_t idx = 0; idx < bad_isade_f.size(); ++idx) {
            auto bad_cfg = load_json_config(bad_isade_f[idx], "test_pk_bad_isade_f_" + std::to_string(idx) + ".json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { f_only_max->setup(bad_cfg, pm); },
                    "Invalid IsadeFFunction best/min/max combo must throw std::invalid_argument")) {
                return false;
            }
            // Prior valid state preserved
            f_only_max->prepare();
            if (!require(approx_equal(f_only_max->generate(), 0.3),
                         "Failed IsadeFFunction::setup must preserve prior state")) {
                return false;
            }
        }

        auto bad_cr_cfg = load_json_config(R"({
            "classname": "IsadeCrFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.5 },
            "min": { "classname": "RealVariableFunction" },
            "max": { "classname": "RealVariableFunction" },
            "average": { "classname": "RealVariableFunction" },
            "current": { "classname": "RealVariableFunction" },
            "tau": { "classname": "RealConstantFunction", "object": 0.1 }
        })", "test_pk_bad_isade_cr.json");
        if (!require_throws<std::invalid_argument>(
                [&]() { cr_only_max->setup(bad_cr_cfg, pm); },
                "Invalid IsadeCrFunction min+max combo must throw std::invalid_argument")) {
            return false;
        }

        // Non-double child Function (e.g. IntegerVariableFunction) must fail fast during setup()
        auto bad_type_f_cfg = load_json_config(R"({
            "classname": "IsadeFFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.5 },
            "best": { "classname": "IntegerVariableFunction" },
            "average": { "classname": "RealVariableFunction" },
            "current": { "classname": "RealVariableFunction" },
            "tau": { "classname": "RealConstantFunction", "object": 0.1 }
        })", "test_pk_bad_type_isade_f.json");
        auto bad_type_cr_cfg = load_json_config(R"({
            "classname": "IsadeCrFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.5 },
            "best": { "classname": "RealVariableFunction" },
            "average": { "classname": "RealVariableFunction" },
            "current": { "classname": "RealVariableFunction" },
            "tau": { "classname": "IntegerConstantFunction", "object": 1 }
        })", "test_pk_bad_type_isade_cr.json");
        if (!require_throws<std::invalid_argument>(
                [&]() { f_only_max->setup(bad_type_f_cfg, pm); },
                "IsadeFFunction with non-double child must throw std::invalid_argument") ||
            !require_throws<std::invalid_argument>(
                [&]() { cr_only_max->setup(bad_type_cr_cfg, pm); },
                "IsadeCrFunction with non-double child must throw std::invalid_argument") ||
            !require_throws<std::invalid_argument>(
                [&]() { f_only_max->init(nullptr); },
                "IsadeFFunction::init(nullptr) must throw std::invalid_argument") ||
            !require_throws<std::invalid_argument>(
                [&]() { cr_only_max->init(nullptr); },
                "IsadeCrFunction::init(nullptr) must throw std::invalid_argument")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 6. End-to-end exact negation duality & MAX convergence across DE + all 7
//    adaptive DE algorithms
// ============================================================================
bool test_end_to_end_negation_duality_and_max_convergence()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);
    pm.register_type("NegatedSphere", std::make_shared<NegatedSphereProblem>());

    struct AlgSpec {
        std::string name;
        std::string example_rel_path;
        bool adapt_isade_to_best = false;
    };

    const std::vector<AlgSpec> algorithms = {
        { "DE", "example/rand1bin_F0.5CR0.5.json", false },
        { "DEPD", "example/DEPD.json", false },
        { "NSDE", "example/NSDE.json", false },
        { "SaDE_2005", "example/SaDE_2005.json", false },
        { "SaDE_2009", "example/SaDE_2009.json", false },
        { "SaNSDE", "example/SaNSDE.json", false },
        { "jDE", "example/jDE.json", false },
        { "ISADE", "example/ISADE.json", true },
        { "SDE", "example/SDE.json", false }
    };

    constexpr unsigned int kDimension = 5;
    constexpr unsigned int kMaxGen = 60;
    constexpr std::size_t kPopSize = 20;
    constexpr double kSuccessError = 1e-4;
    constexpr adef::Random::SeedType kSeed = 20261219u;

    auto adjust_population_counts = [](nlohmann::json& node, std::size_t pop_size, auto& self) -> void {
        if (node.is_object()) {
            if (node.find("population_size") != node.end()) {
                node["population_size"] = pop_size;
            }
            if (node.find("number_of_objects") != node.end()) {
                node["number_of_objects"] = pop_size;
            }
            if (node.find("number_of_functions") != node.end()) {
                node["number_of_functions"] = pop_size;
            }
            for (auto it = node.begin(); it != node.end(); ++it) {
                self(it.value(), pop_size, self);
            }
        }
        else if (node.is_array()) {
            for (auto& elem : node) {
                self(elem, pop_size, self);
            }
        }
    };

    auto adapt_isade_json = [](nlohmann::json& repo_json) {
        auto convert_cm = [](nlohmann::json& cm) {
            auto& fn = cm["ControlFunction"]["Function"];
            fn["best"] = fn["min"];
            fn.erase("min");
            for (auto& upd : cm["ControlUpdate"]) {
                if (upd["classname"] == "MinFitnessControlUpdate") {
                    upd["classname"] = "BestFitnessControlUpdate";
                }
            }
        };
        convert_cm(repo_json["Mutation"]["F"]);
        convert_cm(repo_json["Crossover"]["CR"]);
    };

    for (const auto& alg : algorithms) {
        const std::string full_path = std::string(ADEF_SOURCE_DIR) + "/" + alg.example_rel_path;
        nlohmann::json root = nlohmann::json::parse(read_file_text(full_path));
        nlohmann::json repo_base = root.at("System").at("Experiment").at(0).at("Repository");

        adjust_population_counts(repo_base, kPopSize, adjust_population_counts);
        repo_base["Evolution"]["max_generation"] = kMaxGen;
        repo_base["Statistics"]["success_error"] = kSuccessError;
        repo_base["Statistics"]["item"] = nlohmann::json::array();
        if (alg.adapt_isade_to_best) {
            adapt_isade_json(repo_base);
        }

        // MIN repo (Sphere, optimal 0.0)
        nlohmann::json repo_min_json = repo_base;
        repo_min_json["Problem"] = {
            { "classname", "Sphere" },
            { "dimension_of_decision_space", kDimension },
            { "lower_bound_of_decision_space", -10.0 },
            { "upper_bound_of_decision_space", 10.0 },
            { "optimal_solution", 0.0 }
        };

        // MAX dual repo (NegatedSphere, optimal 0.0)
        nlohmann::json repo_max_json = repo_base;
        repo_max_json["Problem"] = {
            { "classname", "NegatedSphere" },
            { "dimension_of_decision_space", kDimension },
            { "lower_bound_of_decision_space", -10.0 },
            { "upper_bound_of_decision_space", 10.0 },
            { "optimal_solution", 0.0 }
        };

        auto cfg_min = load_json_config(repo_min_json.dump(), "test_pk_dual_min_" + alg.name + ".json");
        auto cfg_max = load_json_config(repo_max_json.dump(), "test_pk_dual_max_" + alg.name + ".json");
        auto repos_min = adef::make_and_setup_type<adef::Repository>(cfg_min, pm);
        auto repos_max = adef::make_and_setup_type<adef::Repository>(cfg_max, pm);

        repos_min->init(std::make_shared<adef::Random>(kSeed));
        repos_max->init(std::make_shared<adef::Random>(kSeed));

        repos_min->evolution()->evolve(repos_min);
        repos_max->evolution()->evolve(repos_max);

        const auto& min_hist = repos_min->statistics()->best_fitness();
        const auto& max_hist = repos_max->statistics()->best_fitness();
        if (!require(min_hist.size() == max_hist.size() &&
                         repos_min->statistics()->number_of_fitness_evaluations() ==
                             repos_max->statistics()->number_of_fitness_evaluations() &&
                         repos_min->statistics()->is_evolve_success(repos_min) ==
                             repos_max->statistics()->is_evolve_success(repos_max) &&
                         repos_min->statistics()->evolve_error(repos_min) ==
                             repos_max->statistics()->evolve_error(repos_max) &&
                         repos_max->statistics()->best_fitness_so_far() ==
                             -repos_min->statistics()->best_fitness_so_far(),
                     "Negation duality summary mismatch for algorithm " + alg.name)) {
            return false;
        }
        // Verify non-trivial progress occurred (initial best strictly worse than final best)
        if (!require(max_hist.back() > max_hist.front(),
                     "MAX evolution made no progress for algorithm " + alg.name)) {
            return false;
        }
        for (std::size_t gen = 0; gen < min_hist.size(); ++gen) {
            if (!require(max_hist[gen] == -min_hist[gen],
                         "Per-generation negation duality mismatch for " + alg.name +
                             " at gen " + std::to_string(gen))) {
                return false;
            }
        }
        for (std::size_t idx = 0; idx < kPopSize; ++idx) {
            for (unsigned int dim = 0; dim < kDimension; ++dim) {
                if (!require(repos_min->population()->at(idx)->variables(dim) ==
                                 repos_max->population()->at(idx)->variables(dim),
                             "Final decision variable mismatch for " + alg.name +
                                 " at ind=" + std::to_string(idx) +
                                 " dim=" + std::to_string(dim))) {
                    return false;
                }
            }
        }
    }

    // Also verify shifted positive (+100.0) and negative (-50.0) optimal maximization convergence + early stop
    for (double shifted_opt : { 100.0, -50.0 }) {
        const std::string full_path = std::string(ADEF_SOURCE_DIR) + "/example/jDE.json";
        nlohmann::json root = nlohmann::json::parse(read_file_text(full_path));
        nlohmann::json repo_json = root.at("System").at("Experiment").at(0).at("Repository");
        adjust_population_counts(repo_json, 20, adjust_population_counts);
        repo_json["Evolution"]["max_generation"] = 400;
        repo_json["Statistics"]["success_error"] = 1e-2;
        repo_json["Statistics"]["item"] = nlohmann::json::array();
        repo_json["Problem"] = {
            { "classname", "NegatedSphere" },
            { "dimension_of_decision_space", 2 },
            { "lower_bound_of_decision_space", -10.0 },
            { "upper_bound_of_decision_space", 10.0 },
            { "optimal_solution", shifted_opt }
        };

        auto cfg = load_json_config(repo_json.dump(), "test_pk_shifted_max.json");
        auto repos = adef::make_and_setup_type<adef::Repository>(cfg, pm);
        repos->init(std::make_shared<adef::Random>(4242u));
        repos->evolution()->evolve(repos);

        const std::size_t eval_phases = repos->statistics()->best_fitness().size();
        const unsigned int expected_fes = static_cast<unsigned int>(20 * eval_phases);
        if (!require(repos->statistics()->is_evolve_success(repos) &&
                         approx_equal(repos->statistics()->evolve_error(repos), 0.0) &&
                         repos->statistics()->best_fitness_so_far() > shifted_opt - 1e-2 &&
                         repos->statistics()->best_fitness_so_far() <= shifted_opt &&
                         eval_phases < 401 &&
                         repos->statistics()->number_of_fitness_evaluations() == expected_fes,
                     "Shifted MAX convergence and early termination failed for optimal=" +
                         std::to_string(shifted_opt))) {
            return false;
        }
    }

    return true;
}

} // namespace

int main()
{
    if (!test_problem_setup_and_helpers()) {
        return 1;
    }
    if (!test_statistics_and_evolution_max()) {
        return 1;
    }
    if (!test_system_statistics_min_and_max()) {
        return 1;
    }
    if (!test_selection_and_scoring_functions()) {
        return 1;
    }
    if (!test_best_fitness_update_and_isade()) {
        return 1;
    }
    if (!test_end_to_end_negation_duality_and_max_convergence()) {
        return 1;
    }

    std::cout << "ALL PROBLEM_KIND TESTS PASSED!" << std::endl;
    return 0;
}
