#ifndef EXPERIMENTAL_STATISTICS_H
#define EXPERIMENTAL_STATISTICS_H

#include <memory>
#include <vector>
#include <string>
#include "Prototype.h"

namespace adef {

class Repository;

/// Collects per-run FE counts, errors, and best fitness values across an experiment.
class ExperimentalStatistics : public Prototype
{
public:

    template<typename T>
    using RunList = std::vector<T>;

    virtual ~ExperimentalStatistics() = default;

    std::shared_ptr<ExperimentalStatistics> clone() const
    {
        return std::dynamic_pointer_cast<ExperimentalStatistics>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

    virtual void take_statistics(std::shared_ptr<const Repository> repos);

    virtual void output_statistics_on_run(
        std::shared_ptr<const Repository> repos,
        const std::string& prefix) const;

    virtual void output_statistics(const std::string& file_name);

    const RunList<double>& fes() const { return fes_; }
    const RunList<double>& error() const { return error_; }
    const RunList<double>& best_fitness() const { return best_fitness_; }

protected:

    RunList<double> fes_;
    RunList<double> error_;
    RunList<double> best_fitness_;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<ExperimentalStatistics>(*this);
    }
};

}

#endif
