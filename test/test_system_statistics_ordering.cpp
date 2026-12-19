#include <cmath>
#include <cstddef>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "adef.h"
#include "Configuration.h"
#include "Experiment.h"
#include "ExperimentalStatistics.h"
#include "Problem.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "System.h"
#include "SystemStatistics.h"

namespace {

bool require(bool condition, const std::string& message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << std::endl;
        return false;
    }
    return true;
}

bool contains(const std::string& haystack, const std::string& needle)
{
    return haystack.find(needle) != std::string::npos;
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
    std::string content((std::istreambuf_iterator<char>(ifs)),
                        std::istreambuf_iterator<char>());
    return content;
}

void write_file_text(const std::string& filename, const std::string& content)
{
    std::ofstream ofs(filename, std::ios::binary);
    if (!ofs.is_open()) {
        throw std::runtime_error("Failed to write file: " + filename);
    }
    ofs << content;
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
    write_file_text(filename, json_text);

    adef::Configuration config;
    if (!config.load_config(filename)) {
        throw std::runtime_error("Failed to load test JSON: " + filename);
    }
    return config;
}

std::vector<std::string> split_lines(const std::string& text)
{
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t nl = text.find('\n', start);
        if (nl == std::string::npos) {
            std::string tail = text.substr(start);
            if (!tail.empty() && tail.back() == '\r') {
                tail.pop_back();
            }
            if (!tail.empty()) {
                lines.push_back(std::move(tail));
            }
            break;
        }
        std::string line = text.substr(start, nl - start);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(std::move(line));
        start = nl + 1;
    }
    return lines;
}

std::vector<std::string> split_csv_row(const std::string& line)
{
    std::vector<std::string> cols;
    std::size_t start = 0;
    while (true) {
        const std::size_t comma = line.find(',', start);
        if (comma == std::string::npos) {
            cols.push_back(line.substr(start));
            break;
        }
        cols.push_back(line.substr(start, comma - start));
        start = comma + 1;
    }
    return cols;
}

struct ParsedOrderedItemCsv
{
    std::vector<std::string> algorithms;
    std::vector<std::string> problems;
    std::vector<std::vector<bool>> present;
    std::vector<std::vector<double>> best;
};

ParsedOrderedItemCsv parse_ordered_item_csv(const std::string& filename)
{
    const std::string text = read_file_text(filename);
    const std::size_t first_nl = text.find('\n');
    if (first_nl == std::string::npos) {
        throw std::runtime_error("Missing header line in " + filename);
    }
    std::string header = text.substr(0, first_nl);
    if (!header.empty() && header.back() == '\r') {
        header.pop_back();
    }
    const auto header_cols = split_csv_row(header);
    if (header_cols.empty() || header_cols[0] != "Problem/Algorithm") {
        throw std::runtime_error("Unexpected header in " + filename + ": " + header);
    }
    if (header_cols.size() < 2 || !header_cols.back().empty()) {
        throw std::runtime_error("Missing trailing comma in header of " + filename);
    }

    ParsedOrderedItemCsv parsed;
    for (std::size_t idx = 1; idx + 1 < header_cols.size(); ++idx) {
        parsed.algorithms.push_back(header_cols[idx]);
    }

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
        parsed.problems.push_back(text.substr(pos, comma - pos));
        pos = comma + 1;

        std::vector<bool> row_present(parsed.algorithms.size(), false);
        std::vector<double> row_best(parsed.algorithms.size(), 0.0);
        for (std::size_t col = 0; col < parsed.algorithms.size(); ++col) {
            if (pos >= text.size()) {
                throw std::runtime_error("Unexpected EOF in " + filename);
            }
            if (text[pos] == '"') {
                ++pos;
                const std::size_t close_quote = text.find('"', pos);
                if (close_quote == std::string::npos) {
                    throw std::runtime_error("Unterminated quote in " + filename);
                }
                const auto vals = split_lines(text.substr(pos, close_quote - pos));
                if (vals.size() != 4) {
                    throw std::runtime_error("Expected 4 stat lines in " + filename);
                }
                row_present[col] = true;
                row_best[col] = std::stod(vals[0]);
                pos = close_quote + 1;
                if (pos >= text.size() || text[pos] != ',') {
                    throw std::runtime_error("Expected comma after quote in " + filename);
                }
                ++pos;
            }
            else if (text[pos] == ',') {
                ++pos;
            }
            else {
                throw std::runtime_error("Unexpected cell token in " + filename);
            }
        }
        parsed.present.push_back(std::move(row_present));
        parsed.best.push_back(std::move(row_best));
    }
    return parsed;
}

struct ParsedOrderedSpCsv
{
    std::vector<std::string> algorithms;
    std::vector<std::string> problems;
    std::vector<std::vector<bool>> present;
    std::vector<std::vector<double>> nfe;
};

ParsedOrderedSpCsv parse_ordered_sp_csv(const std::string& filename)
{
    const auto lines = split_lines(read_file_text(filename));
    if (lines.size() < 2) {
        throw std::runtime_error("Too few header lines in " + filename);
    }
    const auto alg_cols = split_csv_row(lines[0]);
    if (alg_cols.empty() || alg_cols[0] != "Problem/Algorithm") {
        throw std::runtime_error("Unexpected SP header in " + filename);
    }

    ParsedOrderedSpCsv parsed;
    for (std::size_t idx = 1; idx < alg_cols.size(); idx += 4) {
        if (idx + 4 <= alg_cols.size()) {
            parsed.algorithms.push_back(alg_cols[idx]);
            if (!alg_cols[idx + 1].empty() || !alg_cols[idx + 2].empty() ||
                !alg_cols[idx + 3].empty()) {
                throw std::runtime_error("Malformed SP group header in " + filename);
            }
        }
        else if (!alg_cols[idx].empty()) {
            throw std::runtime_error("Unexpected trailing SP header cell in " + filename);
        }
    }

    for (std::size_t row_idx = 2; row_idx < lines.size(); ++row_idx) {
        const auto cols = split_csv_row(lines[row_idx]);
        if (cols.size() != 1 + 4 * parsed.algorithms.size() + 1) {
            throw std::runtime_error("Unexpected SP column count in " + filename +
                                     " row " + std::to_string(row_idx));
        }
        parsed.problems.push_back(cols[0]);
        std::vector<bool> row_present(parsed.algorithms.size(), false);
        std::vector<double> row_nfe(parsed.algorithms.size(), 0.0);
        for (std::size_t col = 0; col < parsed.algorithms.size(); ++col) {
            const std::size_t base = 1 + 4 * col;
            if (cols[base].empty() && cols[base + 1].empty() &&
                cols[base + 2].empty() && cols[base + 3].empty()) {
                continue;
            }
            row_present[col] = true;
            if (!cols[base].empty()) {
                row_nfe[col] = std::stod(cols[base]);
            }
        }
        parsed.present.push_back(std::move(row_present));
        parsed.nfe.push_back(std::move(row_nfe));
    }
    return parsed;
}

class NamedStubProblem : public adef::Problem
{
public:
    explicit NamedStubProblem(const std::string& display_name) :
        adef::Problem(display_name)
    {
    }
    NamedStubProblem(const NamedStubProblem&) = default;

    void setup(const adef::Configuration&, const adef::PrototypeManager&) override {}
    void evaluation_function(std::shared_ptr<adef::Individual>) const override {}

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<NamedStubProblem>(*this);
    }
};

class ScriptedExperimentalStatistics : public adef::ExperimentalStatistics
{
public:
    ScriptedExperimentalStatistics() = default;
    ScriptedExperimentalStatistics(std::vector<double> fes,
                                   std::vector<double> error,
                                   std::vector<double> best_fitness)
    {
        fes_ = std::move(fes);
        error_ = std::move(error);
        best_fitness_ = std::move(best_fitness);
    }
    ScriptedExperimentalStatistics(const ScriptedExperimentalStatistics&) = default;

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<ScriptedExperimentalStatistics>(*this);
    }
};

class StubRepository : public adef::Repository
{
public:
    StubRepository(std::string algorithm_name, std::string problem_display_name)
    {
        algorithm_name_ = std::move(algorithm_name);
        problem_ = std::make_shared<NamedStubProblem>(problem_display_name);
    }
    StubRepository(const StubRepository&) = default;

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<StubRepository>(*this);
    }
};

class StubExperiment : public adef::Experiment
{
public:
    explicit StubExperiment(std::shared_ptr<int> run_counter = nullptr) :
        run_counter_(std::move(run_counter))
    {
    }
    StubExperiment(std::string algorithm_name,
                   std::string problem_display_name,
                   double fes,
                   double error,
                   double best_fitness,
                   std::shared_ptr<int> run_counter = nullptr) :
        run_counter_(std::move(run_counter))
    {
        repository_ = std::make_shared<StubRepository>(
            std::move(algorithm_name), std::move(problem_display_name));
        statistics_ = std::make_shared<ScriptedExperimentalStatistics>(
            std::vector<double>{fes},
            std::vector<double>{error},
            std::vector<double>{best_fitness});
    }
    StubExperiment(const StubExperiment&) = default;

    void setup(const adef::Configuration& config,
               const adef::PrototypeManager&) override
    {
        const std::string alg = config.get_string_value("algorithm_name");
        const std::string prob = config.get_string_value("problem_name");
        const double fes = config.get_double_value("fes");
        const double err = config.get_double_value("error");
        const double bf = config.get_double_value("best_fitness");
        repository_ = std::make_shared<StubRepository>(alg, prob);
        statistics_ = std::make_shared<ScriptedExperimentalStatistics>(
            std::vector<double>{fes},
            std::vector<double>{err},
            std::vector<double>{bf});
    }

    void run() override
    {
        if (run_counter_) {
            ++(*run_counter_);
        }
    }

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<StubExperiment>(*this);
    }

    std::shared_ptr<int> run_counter_;
};

class ExposedSystemStatistics : public adef::SystemStatistics
{
public:
    using adef::SystemStatistics::SystemStatistics;

    void call_output_fes(const std::string& file_name) const
    {
        output_statistics_item(file_name, map_fes_);
    }

    void call_output_sp(const std::string& file_name) const
    {
        output_success_performance(file_name);
    }

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<ExposedSystemStatistics>(*this);
    }
};

class ExposedSystem : public adef::System
{
public:
    using adef::System::System;

    std::shared_ptr<adef::SystemStatistics> stats() { return statistics_; }

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<ExposedSystem>(*this);
    }
};

template<typename Fn>
bool expect_invalid_argument(Fn&& fn,
                             const std::string& label,
                             const std::vector<std::string>& required_substrings)
{
    try {
        fn();
    }
    catch (const std::invalid_argument& e) {
        const std::string msg = e.what();
        for (const auto& sub : required_substrings) {
            if (!require(contains(msg, sub),
                         label + ": expected \"" + sub +
                             "\" in error message, got: " + msg)) {
                return false;
            }
        }
        return true;
    }
    catch (const std::exception& e) {
        std::cerr << "FAIL: " << label
                  << ": expected std::invalid_argument, got different exception: "
                  << e.what() << std::endl;
        return false;
    }
    std::cerr << "FAIL: " << label
              << ": expected std::invalid_argument, but no exception was thrown"
              << std::endl;
    return false;
}

void record_sparse_fixture(adef::SystemStatistics& stats)
{
    // Intentionally unsorted mixed-case names and sparse matrix:
    // Missing pairs: (Bent Cigar, SaDE) and (Ackley, DEPD).
    stats.take_statistics(std::make_shared<StubExperiment>("jDE", "Sphere", 10.0, 0.0, 1.0));
    stats.take_statistics(std::make_shared<StubExperiment>("SaDE", "Sphere", 20.0, 0.0, 2.0));
    stats.take_statistics(std::make_shared<StubExperiment>("DEPD", "Sphere", 30.0, 5.0, 3.0));
    stats.take_statistics(std::make_shared<StubExperiment>("jDE", "Bent Cigar", 40.0, 0.0, 4.0));
    stats.take_statistics(std::make_shared<StubExperiment>("DEPD", "Bent Cigar", 50.0, 0.0, 5.0));
    stats.take_statistics(std::make_shared<StubExperiment>("SaDE", "Ackley", 60.0, 0.0, 6.0));
    stats.take_statistics(std::make_shared<StubExperiment>("jDE", "Ackley", 70.0, 2.0, 7.0));
}

bool verify_sparse_fixture_layout(const std::string& prefix,
                                  const std::vector<std::string>& expected_problems,
                                  const std::vector<std::string>& expected_algorithms)
{
    struct ExpectedCell
    {
        double fes;
        double err;
        double bf;
        bool has_nfe;
        double nfe;
    };
    const std::map<std::pair<std::string, std::string>, ExpectedCell> table = {
        {{"Sphere", "jDE"}, {10.0, 0.0, 1.0, true, 10.0}},
        {{"Sphere", "SaDE"}, {20.0, 0.0, 2.0, true, 20.0}},
        {{"Sphere", "DEPD"}, {30.0, 5.0, 3.0, false, 0.0}},
        {{"Bent Cigar", "jDE"}, {40.0, 0.0, 4.0, true, 40.0}},
        {{"Bent Cigar", "DEPD"}, {50.0, 0.0, 5.0, true, 50.0}},
        {{"Ackley", "SaDE"}, {60.0, 0.0, 6.0, true, 60.0}},
        {{"Ackley", "jDE"}, {70.0, 2.0, 7.0, false, 0.0}},
    };

    const auto fes_csv = parse_ordered_item_csv(prefix + "_FEs.csv");
    const auto err_csv = parse_ordered_item_csv(prefix + "_Error.csv");
    const auto bf_csv = parse_ordered_item_csv(prefix + "_Fitness_so_far.csv");
    const auto sp_csv = parse_ordered_sp_csv(prefix + "_success_performance.csv");

    if (!require(fes_csv.problems == expected_problems &&
                     fes_csv.algorithms == expected_algorithms &&
                     err_csv.problems == expected_problems &&
                     err_csv.algorithms == expected_algorithms &&
                     bf_csv.problems == expected_problems &&
                     bf_csv.algorithms == expected_algorithms &&
                     sp_csv.problems == expected_problems &&
                     sp_csv.algorithms == expected_algorithms,
                 prefix + ": all four CSVs must match expected problem and algorithm order")) {
        return false;
    }

    for (std::size_t r = 0; r < expected_problems.size(); ++r) {
        for (std::size_t c = 0; c < expected_algorithms.size(); ++c) {
            const auto key = std::make_pair(expected_problems[r], expected_algorithms[c]);
            const auto it = table.find(key);
            const bool should_exist = (it != table.end());
            if (!require(fes_csv.present[r][c] == should_exist &&
                             err_csv.present[r][c] == should_exist &&
                             bf_csv.present[r][c] == should_exist &&
                             sp_csv.present[r][c] == should_exist,
                         prefix + ": presence mismatch at (" + key.first + ", " +
                             key.second + ")")) {
                return false;
            }
            if (should_exist) {
                const auto& cell = it->second;
                if (!require(std::abs(fes_csv.best[r][c] - cell.fes) < 1e-9 &&
                                 std::abs(err_csv.best[r][c] - cell.err) < 1e-9 &&
                                 std::abs(bf_csv.best[r][c] - cell.bf) < 1e-9 &&
                                 (!cell.has_nfe ||
                                  std::abs(sp_csv.nfe[r][c] - cell.nfe) < 1e-9),
                             prefix + ": value mismatch at (" + key.first + ", " +
                                 key.second + ")")) {
                    return false;
                }
            }
        }
    }
    return true;
}

bool test_default_null_and_name_byte_identical()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);
    TempFilesGuard guard;

    const std::string base_prefix = "test_ord_default_ctor";
    guard.track_system_csvs(base_prefix);
    adef::SystemStatistics baseline;
    record_sparse_fixture(baseline);
    baseline.output_statistics(base_prefix);

    const std::vector<std::string> expected_problems = {"Ackley", "Bent Cigar", "Sphere"};
    const std::vector<std::string> expected_algorithms = {"DEPD", "SaDE", "jDE"};
    if (!verify_sparse_fixture_layout(base_prefix, expected_problems, expected_algorithms)) {
        return false;
    }

    const std::vector<std::string> suffixes = {
        "_FEs.csv", "_Error.csv", "_Fitness_so_far.csv", "_success_performance.csv"
    };
    std::vector<std::string> baseline_bytes;
    for (const auto& s : suffixes) {
        baseline_bytes.push_back(read_file_text(base_prefix + s));
    }

    const std::vector<std::pair<std::string, std::string>> configs = {
        {"omitted", R"({"classname": "SystemStatistics"})"},
        {"nulls", R"({"classname": "SystemStatistics", "problem_order": null, "algorithm_order": null})"},
        {"names", R"({"classname": "SystemStatistics", "problem_order": "name", "algorithm_order": "name"})"},
        {"mixed", R"({"classname": "SystemStatistics", "problem_order": null, "algorithm_order": "name"})"},
    };

    for (const auto& entry : configs) {
        const std::string prefix = "test_ord_" + entry.first;
        guard.track_system_csvs(prefix);
        auto cfg = load_json_config(entry.second, prefix + "_cfg.json");
        auto stats = adef::make_and_setup_type<adef::SystemStatistics>(cfg, pm);
        if (!require(stats->problem_order_mode() == adef::SystemStatistics::OrderMode::Name &&
                         stats->algorithm_order_mode() == adef::SystemStatistics::OrderMode::Name &&
                         stats->problem_order().empty() &&
                         stats->algorithm_order().empty(),
                     entry.first + ": expected Name mode and empty custom lists")) {
            return false;
        }
        record_sparse_fixture(*stats);
        stats->output_statistics(prefix);
        for (std::size_t i = 0; i < suffixes.size(); ++i) {
            if (!require(read_file_text(prefix + suffixes[i]) == baseline_bytes[i],
                         entry.first + suffixes[i] + " must be byte-identical to default")) {
                return false;
            }
        }
    }
    return true;
}

bool test_input_order_and_duplicate_records()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);
    TempFilesGuard guard;

    const std::string prefix = "test_ord_input";
    guard.track_system_csvs(prefix);
    auto cfg = load_json_config(
        R"({"classname": "SystemStatistics", "problem_order": "input", "algorithm_order": "input"})",
        prefix + "_cfg.json");
    auto stats = adef::make_and_setup_type<adef::SystemStatistics>(cfg, pm);
    if (!require(stats->problem_order_mode() == adef::SystemStatistics::OrderMode::Input &&
                     stats->algorithm_order_mode() == adef::SystemStatistics::OrderMode::Input,
                 "expected Input mode on both axes")) {
        return false;
    }

    stats->take_statistics(std::make_shared<StubExperiment>("jDE", "Sphere", 10.0, 0.0, 1.0));
    stats->take_statistics(std::make_shared<StubExperiment>("DEPD", "Ackley", 20.0, 0.0, 2.0));
    stats->take_statistics(std::make_shared<StubExperiment>("SaDE", "Bent Cigar", 30.0, 0.0, 3.0));
    // Re-record (Sphere, jDE) with new values: must overwrite values and keep original position.
    stats->take_statistics(std::make_shared<StubExperiment>("jDE", "Sphere", 99.0, 0.0, 0.5));
    stats->output_statistics(prefix);

    const std::vector<std::string> exp_p = {"Sphere", "Ackley", "Bent Cigar"};
    const std::vector<std::string> exp_a = {"jDE", "DEPD", "SaDE"};
    const auto fes = parse_ordered_item_csv(prefix + "_FEs.csv");
    const auto err = parse_ordered_item_csv(prefix + "_Error.csv");
    const auto bf = parse_ordered_item_csv(prefix + "_Fitness_so_far.csv");
    const auto sp = parse_ordered_sp_csv(prefix + "_success_performance.csv");
    if (!require(fes.problems == exp_p && fes.algorithms == exp_a &&
                     err.problems == exp_p && err.algorithms == exp_a &&
                     bf.problems == exp_p && bf.algorithms == exp_a &&
                     sp.problems == exp_p && sp.algorithms == exp_a,
                 "input order must preserve first appearance without duplication")) {
        return false;
    }
    if (!require(std::abs(fes.best[0][0] - 99.0) < 1e-9 &&
                     std::abs(bf.best[0][0] - 0.5) < 1e-9 &&
                     std::abs(sp.nfe[0][0] - 99.0) < 1e-9,
                 "re-recorded (Sphere, jDE) must overwrite aggregated values")) {
        return false;
    }

    // Zero experiments: name, input, and [] produce identical header-only CSVs.
    const std::vector<std::pair<std::string, std::string>> empty_cases = {
        {"empty_name", R"({"classname": "SystemStatistics", "problem_order": "name", "algorithm_order": "name"})"},
        {"empty_input", R"({"classname": "SystemStatistics", "problem_order": "input", "algorithm_order": "input"})"},
        {"empty_custom", R"({"classname": "SystemStatistics", "problem_order": [], "algorithm_order": []})"},
    };
    const std::vector<std::string> suffixes = {
        "_FEs.csv", "_Error.csv", "_Fitness_so_far.csv", "_success_performance.csv"
    };
    std::vector<std::string> ref;
    for (const auto& ec : empty_cases) {
        const std::string p = "test_ord_" + ec.first;
        guard.track_system_csvs(p);
        auto c = load_json_config(ec.second, p + "_cfg.json");
        auto s = adef::make_and_setup_type<adef::SystemStatistics>(c, pm);
        s->output_statistics(p);
        if (ref.empty()) {
            for (const auto& suf : suffixes) {
                ref.push_back(read_file_text(p + suf));
            }
        }
        else {
            for (std::size_t i = 0; i < suffixes.size(); ++i) {
                if (!require(read_file_text(p + suffixes[i]) == ref[i],
                             ec.first + suffixes[i] + " must match empty default")) {
                    return false;
                }
            }
        }
    }
    return true;
}

bool test_custom_and_independent_axes()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);
    TempFilesGuard guard;

    // Both custom on sparse matrix
    {
        const std::string prefix = "test_ord_custom_both";
        guard.track_system_csvs(prefix);
        auto cfg = load_json_config(
            R"({
                "classname": "SystemStatistics",
                "problem_order": ["Bent Cigar", "Sphere", "Ackley"],
                "algorithm_order": ["SaDE", "jDE", "DEPD"]
            })",
            prefix + "_cfg.json");
        auto stats = adef::make_and_setup_type<adef::SystemStatistics>(cfg, pm);
        record_sparse_fixture(*stats);
        // Also verify duplicate pair recording still passes exact-distinct-set check.
        stats->take_statistics(std::make_shared<StubExperiment>("jDE", "Sphere", 10.0, 0.0, 1.0));
        stats->output_statistics(prefix);
        if (!verify_sparse_fixture_layout(prefix,
                                          {"Bent Cigar", "Sphere", "Ackley"},
                                          {"SaDE", "jDE", "DEPD"})) {
            return false;
        }
    }

    // Independent: problem input, algorithm custom
    {
        const std::string prefix = "test_ord_mixed_in_cust";
        guard.track_system_csvs(prefix);
        auto cfg = load_json_config(
            R"({
                "classname": "SystemStatistics",
                "problem_order": "input",
                "algorithm_order": ["DEPD", "jDE", "SaDE"]
            })",
            prefix + "_cfg.json");
        auto stats = adef::make_and_setup_type<adef::SystemStatistics>(cfg, pm);
        record_sparse_fixture(*stats);
        stats->output_statistics(prefix);
        if (!verify_sparse_fixture_layout(prefix,
                                          {"Sphere", "Bent Cigar", "Ackley"},
                                          {"DEPD", "jDE", "SaDE"})) {
            return false;
        }
    }

    // Independent: problem custom, algorithm omitted (name)
    {
        const std::string prefix = "test_ord_mixed_cust_def";
        guard.track_system_csvs(prefix);
        auto cfg = load_json_config(
            R"({
                "classname": "SystemStatistics",
                "problem_order": ["Sphere", "Ackley", "Bent Cigar"]
            })",
            prefix + "_cfg.json");
        auto stats = adef::make_and_setup_type<adef::SystemStatistics>(cfg, pm);
        record_sparse_fixture(*stats);
        stats->output_statistics(prefix);
        if (!verify_sparse_fixture_layout(prefix,
                                          {"Sphere", "Ackley", "Bent Cigar"},
                                          {"DEPD", "SaDE", "jDE"})) {
            return false;
        }
    }
    return true;
}

bool test_syntax_duplicates_and_strong_guarantee()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    const std::vector<std::string> bad_values = {
        "123",
        "true",
        "{}",
        R"("invalid")",
        R"("NAME")",
        R"("Input")",
        R"([123])",
        R"(["Sphere", null])",
        R"(["Sphere", true])",
        R"(["Sphere", {}])",
        R"(["Sphere", []])",
    };
    const std::vector<std::string> fields = {"problem_order", "algorithm_order"};

    int idx = 0;
    for (const auto& field : fields) {
        for (const auto& val : bad_values) {
            const std::string json =
                R"({"classname": "SystemStatistics", ")" + field + R"(": )" + val + "}";
            auto cfg = load_json_config(json, "test_ord_bad_" + std::to_string(idx++) + ".json");
            if (!expect_invalid_argument(
                    [&]() { adef::make_and_setup_type<adef::SystemStatistics>(cfg, pm); },
                    field + "=" + val,
                    {field})) {
                return false;
            }
        }
    }

    // Duplicate detection (multiple distinct duplicates reported)
    {
        auto cfg = load_json_config(
            R"({"classname": "SystemStatistics", "algorithm_order": ["jDE", "DEPD", "jDE", "DEPD", "jDE"]})",
            "test_ord_dup_cfg.json");
        if (!expect_invalid_argument(
                [&]() { adef::make_and_setup_type<adef::SystemStatistics>(cfg, pm); },
                "duplicate algorithm_order",
                {"algorithm_order", "duplicate", "\"jDE\"", "\"DEPD\""})) {
            return false;
        }
    }

    // Strong exception safety on failed setup()
    {
        TempFilesGuard guard;
        const std::string prefix = "test_ord_strong_setup";
        guard.track_system_csvs(prefix);

        auto good_cfg = load_json_config(
            R"({"classname": "SystemStatistics", "problem_order": ["Sphere", "Ackley"], "algorithm_order": "input"})",
            "test_ord_strong_good.json");
        auto stats = adef::make_and_setup_type<adef::SystemStatistics>(good_cfg, pm);
        stats->take_statistics(std::make_shared<StubExperiment>("jDE", "Ackley", 12.0, 0.0, 1.0));
        stats->take_statistics(std::make_shared<StubExperiment>("DEPD", "Sphere", 34.0, 0.0, 2.0));

        auto bad_cfg = load_json_config(
            R"({"classname": "SystemStatistics", "problem_order": "name", "algorithm_order": ["X", "X"]})",
            "test_ord_strong_bad.json");
        if (!expect_invalid_argument(
                [&]() { stats->setup(bad_cfg, pm); },
                "failed setup preserves prior state",
                {"algorithm_order", "\"X\""})) {
            return false;
        }

        const std::vector<std::string> exp_custom = {"Sphere", "Ackley"};
        if (!require(stats->problem_order_mode() == adef::SystemStatistics::OrderMode::Custom &&
                         stats->problem_order() == exp_custom &&
                         stats->algorithm_order_mode() == adef::SystemStatistics::OrderMode::Input,
                     "failed setup must not mutate ordering settings")) {
            return false;
        }
        stats->output_statistics(prefix);
        const auto fes = parse_ordered_item_csv(prefix + "_FEs.csv");
        if (!require(fes.problems == exp_custom &&
                         fes.algorithms == std::vector<std::string>{"jDE", "DEPD"},
                     "failed setup must preserve recorded data and observed order")) {
            return false;
        }
    }

    // Programmatic setter/getter validation and strong exception safety
    {
        adef::SystemStatistics stats;
        stats.set_problem_order({"Sphere", "Ackley"});
        stats.set_algorithm_order_mode(adef::SystemStatistics::OrderMode::Input);

        // Self-assignment works cleanly
        stats.set_problem_order(stats.problem_order());

        if (!expect_invalid_argument(
                [&]() { stats.set_problem_order({"A", "A"}); },
                "set_problem_order duplicate",
                {"problem_order", "\"A\""})) {
            return false;
        }
        if (!expect_invalid_argument(
                [&]() { stats.set_problem_order_mode(adef::SystemStatistics::OrderMode::Custom); },
                "set_problem_order_mode(Custom)",
                {"problem_order", "set_problem_order"})) {
            return false;
        }
        if (!expect_invalid_argument(
                [&]() {
                    stats.set_algorithm_order_mode(
                        static_cast<adef::SystemStatistics::OrderMode>(99));
                },
                "set_algorithm_order_mode(99)",
                {"algorithm_order"})) {
            return false;
        }
        if (!require(stats.problem_order_mode() == adef::SystemStatistics::OrderMode::Custom &&
                         stats.problem_order() == std::vector<std::string>{"Sphere", "Ackley"} &&
                         stats.algorithm_order_mode() == adef::SystemStatistics::OrderMode::Input,
                     "failed setters must preserve prior state")) {
            return false;
        }

        stats.set_problem_order_mode(adef::SystemStatistics::OrderMode::Name);
        if (!require(stats.problem_order_mode() == adef::SystemStatistics::OrderMode::Name &&
                         stats.problem_order().empty(),
                     "switching back to Name mode must clear custom list")) {
            return false;
        }

        // Empty brace-init {} is unambiguous and selects Custom empty list
        stats.set_algorithm_order({});
        if (!require(stats.algorithm_order_mode() == adef::SystemStatistics::OrderMode::Custom &&
                         stats.algorithm_order().empty(),
                     "set_algorithm_order({}) must select empty Custom list")) {
            return false;
        }
    }
    return true;
}

bool test_exact_match_and_atomic_output()
{
    TempFilesGuard guard;

    auto make_populated = []() {
        ExposedSystemStatistics s;
        s.take_statistics(std::make_shared<StubExperiment>("jDE", "Sphere", 10.0, 0.0, 1.0));
        s.take_statistics(std::make_shared<StubExperiment>("DEPD", "Bent Cigar", 20.0, 0.0, 2.0));
        return s;
    };

    // Missing problem
    {
        auto s = make_populated();
        s.set_problem_order({"Sphere"});
        const std::string p = "test_ord_err_missing_p";
        guard.track_system_csvs(p);
        if (!expect_invalid_argument(
                [&]() { s.output_statistics(p); },
                "missing problem",
                {"problem_order", "missing", "\"Bent Cigar\""})) {
            return false;
        }
    }

    // Unexpected problem
    {
        auto s = make_populated();
        s.set_problem_order({"Sphere", "Bent Cigar", "Rastrigin"});
        const std::string p = "test_ord_err_extra_p";
        guard.track_system_csvs(p);
        if (!expect_invalid_argument(
                [&]() { s.output_statistics(p); },
                "unexpected problem",
                {"problem_order", "unexpected", "\"Rastrigin\""})) {
            return false;
        }
    }

    // Both missing and unexpected (classname vs Problem::name())
    {
        auto s = make_populated();
        s.set_problem_order({"Sphere", "BentCigar"});
        const std::string p = "test_ord_err_both_p";
        guard.track_system_csvs(p);
        if (!expect_invalid_argument(
                [&]() { s.output_statistics(p); },
                "BentCigar vs Bent Cigar",
                {"problem_order", "missing", "\"Bent Cigar\"", "unexpected", "\"BentCigar\""})) {
            return false;
        }
    }

    // Case sensitivity and no whitespace trimming
    {
        auto s = make_populated();
        s.set_problem_order({"sphere", "Bent Cigar"});
        const std::string p = "test_ord_err_case";
        guard.track_system_csvs(p);
        if (!expect_invalid_argument(
                [&]() { s.output_statistics(p); },
                "case mismatch",
                {"problem_order", "\"Sphere\"", "\"sphere\""})) {
            return false;
        }
        s.set_problem_order({" Sphere ", "Bent Cigar"});
        if (!expect_invalid_argument(
                [&]() { s.output_statistics(p); },
                "whitespace not trimmed",
                {"problem_order", "\"Sphere\"", "\" Sphere \""})) {
            return false;
        }
    }

    // Empty custom list when data exist, and non-empty custom list when empty
    {
        auto s = make_populated();
        s.set_problem_order({});
        const std::string p_empty = "test_ord_err_empty_nonempty";
        guard.track_system_csvs(p_empty);
        if (!expect_invalid_argument(
                [&]() { s.output_statistics(p_empty); },
                "empty custom list with recorded problems",
                {"problem_order", "missing", "\"Bent Cigar\"", "\"Sphere\""})) {
            return false;
        }
        if (!require(!file_exists(p_empty + "_FEs.csv") &&
                         !file_exists(p_empty + "_Error.csv") &&
                         !file_exists(p_empty + "_Fitness_so_far.csv") &&
                         !file_exists(p_empty + "_success_performance.csv"),
                     "empty custom list failure must not create any CSV file")) {
            return false;
        }

        ExposedSystemStatistics empty_s;
        empty_s.set_algorithm_order({"jDE"});
        const std::string p = "test_ord_err_nonempty_empty";
        guard.track_system_csvs(p);
        if (!expect_invalid_argument(
                [&]() { empty_s.output_statistics(p); },
                "non-empty custom list with 0 experiments",
                {"algorithm_order", "unexpected", "\"jDE\""})) {
            return false;
        }
        if (!require(!file_exists(p + "_FEs.csv") && !file_exists(p + "_Error.csv") &&
                         !file_exists(p + "_Fitness_so_far.csv") &&
                         !file_exists(p + "_success_performance.csv"),
                     "failed output_statistics must not create any CSV file")) {
            return false;
        }
    }

    // Atomic output: valid problem_order, invalid algorithm_order leaves sentinel untouched
    {
        auto s = make_populated();
        s.set_problem_order({"Sphere", "Bent Cigar"});
        s.set_algorithm_order({"jDE", "jde"});
        const std::string p = "test_ord_err_atomic";
        guard.track_system_csvs(p);
        write_file_text(p + "_FEs.csv", "SENTINEL\n");
        std::remove((p + "_Error.csv").c_str());
        std::remove((p + "_Fitness_so_far.csv").c_str());
        std::remove((p + "_success_performance.csv").c_str());

        if (!expect_invalid_argument(
                [&]() { s.output_statistics(p); },
                "atomic output on algorithm mismatch",
                {"algorithm_order", "missing", "\"DEPD\"", "unexpected", "\"jde\""})) {
            return false;
        }
        if (!require(read_file_text(p + "_FEs.csv") == "SENTINEL\n" &&
                         !file_exists(p + "_Error.csv") &&
                         !file_exists(p + "_Fitness_so_far.csv") &&
                         !file_exists(p + "_success_performance.csv"),
                     "output_statistics must validate before touching any of the 4 CSVs")) {
            return false;
        }

        // Protected single-file helpers also validate before opening file
        const std::string sp_file = "test_ord_err_atomic_sp.csv";
        guard.track(sp_file);
        write_file_text(sp_file, "SP_SENTINEL\n");
        if (!expect_invalid_argument(
                [&]() { s.call_output_fes(p + "_FEs.csv"); },
                "protected output_statistics_item atomic",
                {"algorithm_order"})) {
            return false;
        }
        if (!expect_invalid_argument(
                [&]() { s.call_output_sp(sp_file); },
                "protected output_success_performance atomic",
                {"algorithm_order"})) {
            return false;
        }
        if (!require(read_file_text(p + "_FEs.csv") == "SENTINEL\n" &&
                         read_file_text(sp_file) == "SP_SENTINEL\n",
                     "protected output helpers must not truncate existing files on error")) {
            return false;
        }
    }
    return true;
}

std::string build_real_experiment_json(const std::string& alg_name,
                                       const std::string& problem_classname,
                                       unsigned int seed)
{
    return R"({
        "classname": "Experiment",
        "number_of_runs": 1,
        "Random": { "classname": "Mt19937Random", "seed": )" + std::to_string(seed) + R"( },
        "ExperimentalStatistics": { "classname": "ExperimentalStatistics" },
        "Repository": {
            "classname": "Repository",
            "algorithm_name": ")" + alg_name + R"(",
            "Evolution": { "classname": "Evolution", "max_generation": 0 },
            "Problem": { "classname": ")" + problem_classname + R"(", "dimension_of_decision_space": 2 },
            "Statistics": { "classname": "Statistics", "item": [] },
            "Parameters": { "classname": "Parameters" },
            "Initializer": { "classname": "Initializer" },
            "Evaluator": { "classname": "Evaluator" },
            "Population": {
                "classname": "Population",
                "population_size": 2,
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
}

bool test_system_fail_fast_and_end_to_end()
{
    auto run_counter = std::make_shared<int>(0);
    adef::PrototypeManager pm;
    adef::register_type(pm);
    pm.register_type("StubExperiment", std::make_shared<StubExperiment>(run_counter));
    pm.register_type("ExposedSystem", std::make_shared<ExposedSystem>());
    TempFilesGuard guard;

    // 1. Fail fast during System::setup() on classname typo
    {
        *run_counter = 0;
        const std::string p = "test_ord_sys_bad_p";
        guard.track_system_csvs(p);
        auto cfg = load_json_config(
            R"({
                "classname": "System",
                "name": ")" + p + R"(",
                "SystemStatistics": {
                    "classname": "SystemStatistics",
                    "problem_order": ["BentCigar", "Sphere"]
                },
                "Experiment": [
                    {"classname": "StubExperiment", "algorithm_name": "jDE", "problem_name": "Sphere", "fes": 10, "error": 0, "best_fitness": 1},
                    {"classname": "StubExperiment", "algorithm_name": "DEPD", "problem_name": "Bent Cigar", "fes": 20, "error": 0, "best_fitness": 2}
                ]
            })",
            p + "_cfg.json");
        if (!expect_invalid_argument(
                [&]() { adef::make_and_setup_type<adef::System>(cfg, pm); },
                "System::setup fail-fast on problem_order",
                {"problem_order", "\"Bent Cigar\"", "\"BentCigar\""})) {
            return false;
        }
        if (!require(*run_counter == 0 && !file_exists(p + "_FEs.csv"),
                     "no experiment may run when System::setup rejects order")) {
            return false;
        }
    }

    // 2. Fail fast during System::setup() on algorithm_order missing
    {
        *run_counter = 0;
        auto cfg = load_json_config(
            R"({
                "classname": "System",
                "name": "test_ord_sys_bad_a",
                "SystemStatistics": {
                    "classname": "SystemStatistics",
                    "algorithm_order": ["jDE"]
                },
                "Experiment": [
                    {"classname": "StubExperiment", "algorithm_name": "jDE", "problem_name": "Sphere", "fes": 10, "error": 0, "best_fitness": 1},
                    {"classname": "StubExperiment", "algorithm_name": "DEPD", "problem_name": "Sphere", "fes": 20, "error": 0, "best_fitness": 2}
                ]
            })",
            "test_ord_sys_bad_a_cfg.json");
        if (!expect_invalid_argument(
                [&]() { adef::make_and_setup_type<adef::System>(cfg, pm); },
                "System::setup fail-fast on algorithm_order",
                {"algorithm_order", "missing", "\"DEPD\""})) {
            return false;
        }
    }

    // 3. Empty Experiment array with [] succeeds, with ["Sphere"] fails
    {
        auto empty_ok = load_json_config(
            R"({
                "classname": "System",
                "name": "test_ord_sys_empty_ok",
                "SystemStatistics": {
                    "classname": "SystemStatistics",
                    "problem_order": [],
                    "algorithm_order": []
                },
                "Experiment": []
            })",
            "test_ord_sys_empty_ok_cfg.json");
        guard.track_system_csvs("test_ord_sys_empty_ok");
        auto sys = adef::make_and_setup_type<adef::System>(empty_ok, pm);
        sys->run();

        auto empty_bad = load_json_config(
            R"({
                "classname": "System",
                "name": "test_ord_sys_empty_bad",
                "SystemStatistics": {
                    "classname": "SystemStatistics",
                    "problem_order": ["Sphere"]
                },
                "Experiment": []
            })",
            "test_ord_sys_empty_bad_cfg.json");
        if (!expect_invalid_argument(
                [&]() { adef::make_and_setup_type<adef::System>(empty_bad, pm); },
                "System::setup empty Experiment with non-empty custom list",
                {"problem_order", "unexpected", "\"Sphere\""})) {
            return false;
        }
    }

    // 4. Post-setup programmatic mutation fails fast in System::run() before any experiment runs
    {
        *run_counter = 0;
        const std::string p = "test_ord_sys_run_fail";
        guard.track_system_csvs(p);
        auto cfg = load_json_config(
            R"({
                "classname": "ExposedSystem",
                "name": ")" + p + R"(",
                "SystemStatistics": { "classname": "SystemStatistics" },
                "Experiment": [
                    {"classname": "StubExperiment", "algorithm_name": "jDE", "problem_name": "Sphere", "fes": 10, "error": 0, "best_fitness": 1}
                ]
            })",
            p + "_cfg.json");
        auto sys = adef::make_and_setup_type<ExposedSystem>(cfg, pm);
        sys->stats()->set_problem_order({"Wrong"});
        if (!expect_invalid_argument(
                [&]() { sys->run(); },
                "System::run fail-fast after post-setup setter mutation",
                {"problem_order", "\"Sphere\"", "\"Wrong\""})) {
            return false;
        }
        if (!require(*run_counter == 0 && !file_exists(p + "_FEs.csv"),
                     "System::run must fail before executing any experiment")) {
            return false;
        }

        // Repeated System::setup() replaces previous experiments and validates against new set only
        auto second_cfg = load_json_config(
            R"({
                "classname": "ExposedSystem",
                "name": ")" + p + R"(",
                "SystemStatistics": {
                    "classname": "SystemStatistics",
                    "problem_order": ["Ackley"],
                    "algorithm_order": ["DEPD"]
                },
                "Experiment": [
                    {"classname": "StubExperiment", "algorithm_name": "DEPD", "problem_name": "Ackley", "fes": 15, "error": 0, "best_fitness": 1}
                ]
            })",
            p + "_cfg2.json");
        sys->setup(second_cfg, pm);
        sys->run();
        if (!require(*run_counter == 1, "repeated System::setup must replace experiments")) {
            return false;
        }
    }

    // 5. Real built-in Experiment + BentCigar (display name "Bent Cigar") end-to-end
    {
        const std::string p = "test_ord_real_e2e";
        guard.track_system_csvs(p);
        guard.track("OrdJde_Sphere.csv");
        guard.track("OrdJde_Sphere_run1_best_fitness.csv");
        guard.track("OrdDepd_Bent Cigar.csv");
        guard.track("OrdDepd_Bent Cigar_run1_best_fitness.csv");

        const std::string bad_json = R"({
            "classname": "System",
            "name": ")" + p + R"(",
            "SystemStatistics": {
                "classname": "SystemStatistics",
                "problem_order": ["Sphere", "BentCigar"]
            },
            "Experiment": [
                )" + build_real_experiment_json("OrdJde", "Sphere", 11u) + R"(,
                )" + build_real_experiment_json("OrdDepd", "BentCigar", 22u) + R"(
            ]
        })";
        auto bad_cfg = load_json_config(bad_json, p + "_bad.json");
        if (!expect_invalid_argument(
                [&]() { adef::make_and_setup_type<adef::System>(bad_cfg, pm); },
                "real BentCigar classname rejected in problem_order",
                {"problem_order", "\"Bent Cigar\"", "\"BentCigar\""})) {
            return false;
        }

        const std::string good_json = R"({
            "classname": "System",
            "name": ")" + p + R"(",
            "SystemStatistics": {
                "classname": "SystemStatistics",
                "problem_order": ["Sphere", "Bent Cigar"],
                "algorithm_order": ["OrdJde", "OrdDepd"]
            },
            "Experiment": [
                )" + build_real_experiment_json("OrdJde", "Sphere", 11u) + R"(,
                )" + build_real_experiment_json("OrdDepd", "BentCigar", 22u) + R"(
            ]
        })";
        auto good_cfg = load_json_config(good_json, p + "_good.json");
        auto sys = adef::make_and_setup_type<adef::System>(good_cfg, pm);
        sys->run();

        const auto fes = parse_ordered_item_csv(p + "_FEs.csv");
        const auto sp = parse_ordered_sp_csv(p + "_success_performance.csv");
        const std::vector<std::string> exp_p = {"Sphere", "Bent Cigar"};
        const std::vector<std::string> exp_a = {"OrdJde", "OrdDepd"};
        if (!require(fes.problems == exp_p && fes.algorithms == exp_a &&
                         sp.problems == exp_p && sp.algorithms == exp_a,
                     "real end-to-end BentCigar display-name ordering mismatch")) {
            return false;
        }
    }
    return true;
}

bool test_reinit_and_clone_isolation()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);
    TempFilesGuard guard;

    auto cfg_custom = load_json_config(
        R"({"classname": "SystemStatistics", "problem_order": ["Sphere", "Ackley"], "algorithm_order": ["jDE"]})",
        "test_ord_reinit_1.json");
    auto stats = adef::make_and_setup_type<adef::SystemStatistics>(cfg_custom, pm);
    stats->take_statistics(std::make_shared<StubExperiment>("jDE", "Sphere", 10.0, 0.0, 1.0));
    stats->take_statistics(std::make_shared<StubExperiment>("jDE", "Ackley", 20.0, 0.0, 2.0));

    // Re-setup to Input mode clears previous config, recorded data, and observed order
    auto cfg_input = load_json_config(
        R"({"classname": "SystemStatistics", "problem_order": "input", "algorithm_order": "input"})",
        "test_ord_reinit_2.json");
    stats->setup(cfg_input, pm);
    if (!require(stats->problem_order_mode() == adef::SystemStatistics::OrderMode::Input &&
                     stats->problem_order().empty() &&
                     stats->algorithm_order_mode() == adef::SystemStatistics::OrderMode::Input &&
                     stats->algorithm_order().empty(),
                 "repeated setup must reset ordering settings")) {
        return false;
    }

    stats->take_statistics(std::make_shared<StubExperiment>("DEPD", "Ackley", 30.0, 0.0, 3.0));
    auto cloned = stats->clone();

    // Mutate original and clone independently
    stats->take_statistics(std::make_shared<StubExperiment>("jDE", "Sphere", 40.0, 0.0, 4.0));
    cloned->take_statistics(std::make_shared<StubExperiment>("SaDE", "Bent Cigar", 50.0, 0.0, 5.0));
    cloned->set_problem_order({"Bent Cigar", "Ackley"});

    const std::string p_orig = "test_ord_clone_orig";
    const std::string p_copy = "test_ord_clone_copy";
    guard.track_system_csvs(p_orig);
    guard.track_system_csvs(p_copy);
    stats->output_statistics(p_orig);
    cloned->output_statistics(p_copy);

    const auto orig_fes = parse_ordered_item_csv(p_orig + "_FEs.csv");
    const auto copy_fes = parse_ordered_item_csv(p_copy + "_FEs.csv");
    if (!require(orig_fes.problems == std::vector<std::string>{"Ackley", "Sphere"} &&
                     orig_fes.algorithms == std::vector<std::string>{"DEPD", "jDE"} &&
                     copy_fes.problems == std::vector<std::string>{"Bent Cigar", "Ackley"} &&
                     copy_fes.algorithms == std::vector<std::string>{"DEPD", "SaDE"},
                 "clone() must isolate ordering config, data, and first-appearance tracking")) {
        return false;
    }

    // Re-setup replaces custom list rather than appending
    auto cfg_custom2 = load_json_config(
        R"({"classname": "SystemStatistics", "problem_order": ["OnlyOne"]})",
        "test_ord_reinit_3.json");
    cloned->setup(cfg_custom2, pm);
    if (!require(cloned->problem_order() == std::vector<std::string>{"OnlyOne"} &&
                     cloned->algorithm_order_mode() == adef::SystemStatistics::OrderMode::Name,
                 "repeated setup must replace custom list and reset omitted axis to Name")) {
        return false;
    }
    return true;
}

} // namespace

int main()
{
    if (!test_default_null_and_name_byte_identical()) {
        return 1;
    }
    if (!test_input_order_and_duplicate_records()) {
        return 1;
    }
    if (!test_custom_and_independent_axes()) {
        return 1;
    }
    if (!test_syntax_duplicates_and_strong_guarantee()) {
        return 1;
    }
    if (!test_exact_match_and_atomic_output()) {
        return 1;
    }
    if (!test_system_fail_fast_and_end_to_end()) {
        return 1;
    }
    if (!test_reinit_and_clone_isolation()) {
        return 1;
    }

    std::cout << "All SystemStatistics ordering tests passed." << std::endl;
    return 0;
}
