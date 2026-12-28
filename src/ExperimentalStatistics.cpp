#include <algorithm>
#include <cstddef>
#include <fstream>
#include <memory>
#include <string>
#include <vector>
#include "ExperimentalStatistics.h"
#include "Repository.h"
#include "Statistics.h"

namespace adef {

void ExperimentalStatistics::setup(const Configuration&,
                                   const PrototypeManager&)
{
}

void ExperimentalStatistics::take_statistics(
    std::shared_ptr<const Repository> repos)
{
    fes_.push_back(repos->statistics()->number_of_fitness_evaluations());
    error_.push_back(repos->statistics()->evolve_error(repos));
    best_fitness_.push_back(repos->statistics()->best_fitness_so_far());
}

void ExperimentalStatistics::output_statistics_on_run(
    std::shared_ptr<const Repository> repos,
    const std::string& prefix) const
{
    repos->statistics()->output_statistics(prefix);
}

void ExperimentalStatistics::output_statistics(const std::string& file_name)
{
    std::ofstream output(file_name);
    output << "FEs,Error,best_fitness" << std::endl;

    const std::size_t run_count =
        std::min({fes_.size(), error_.size(), best_fitness_.size()});
    for (std::size_t run_index = 0; run_index < run_count; ++run_index) {
        output << fes_[run_index] << ","
               << error_[run_index] << ","
               << best_fitness_[run_index] << std::endl;
    }
}

}
