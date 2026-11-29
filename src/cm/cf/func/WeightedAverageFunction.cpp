#include <memory>
#include <vector>
#include <string>
#include <any>
#include <cmath>
#include "cm/cf/func/WeightedAverageFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"

namespace adef {

void WeightedAverageFunction::setup(const Configuration & config, const PrototypeManager & pm)
{
    ScoredFunction<T>::setup(config, pm);

    object_size_ = config.get_uint_value("object_size");
    valued_objects_.clear();
    valued_objects_.reserve(object_size_);

    valued_object_counter_ = 0;
    weighted_average_ = config.get_double_value("initial_value");
}

WeightedAverageFunction::Object WeightedAverageFunction::generate()
{
    return weighted_average_;
}

bool WeightedAverageFunction::record(const std::vector<std::any>& /*params*/, const std::string& /*name*/)
{
    return true;
}

bool WeightedAverageFunction::record(const std::vector<std::any>& params, std::shared_ptr<const Individual> parent, std::shared_ptr<const Individual> offspring, const std::string& /*name*/)
{
    if (object_size_ == 0) {
        return true;
    }

    ValuedObject entry;
    // only one param
    entry.object_ = CO::create(std::any_cast<Object>(params.front()));
    entry.score_ = scoring_function_->calculate_score(parent, offspring);

    if (valued_objects_.size() < object_size_) {
        valued_objects_.push_back(entry);
    }
    else {
        valued_objects_[valued_object_counter_] = entry;
    }

    valued_object_counter_ = (valued_object_counter_ + 1) % object_size_;
    return true;
}

void WeightedAverageFunction::update()
{
    Score max_score = 0;
    for (const auto& valued_object : valued_objects_) {
        if (valued_object.score_ > max_score) {
            max_score = valued_object.score_;
        }
    }

    if (max_score > Score{0}) {
        const bool has_infinite_score = std::isinf(max_score);
        auto normalized_weight = [max_score, has_infinite_score](Score score) -> Score {
            if (has_infinite_score) {
                return (std::isinf(score) && score > Score{0}) ? Score{1} : Score{0};
            }
            return score > Score{0} ? score / max_score : Score{0};
        };

        Score sum_weight = 0;
        Object weighted_sum = 0;
        for (const auto& valued_object : valued_objects_) {
            const Score weight = normalized_weight(valued_object.score_);
            if (weight > Score{0}) {
                sum_weight += weight;
                weighted_sum += weight * valued_object.object_.object;
            }
        }

        if (sum_weight > Score{0}) {
            if (std::isfinite(weighted_sum)) {
                weighted_average_ = weighted_sum / sum_weight;
            }
            else {
                Object safe_average = 0;
                for (const auto& valued_object : valued_objects_) {
                    const Score weight = normalized_weight(valued_object.score_);
                    if (weight > Score{0}) {
                        safe_average += (weight / sum_weight) *
                            valued_object.object_.object;
                    }
                }
                weighted_average_ = safe_average;
            }
        }
    }

    valued_objects_.clear();
    valued_object_counter_ = 0;
}

unsigned int WeightedAverageFunction::number_of_parameters() const
{
    return 1;
}

}
