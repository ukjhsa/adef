#ifndef RANDOM_SELECTION_FUNCTION_H
#define RANDOM_SELECTION_FUNCTION_H

#include <memory>
#include <vector>
#include <string>
#include <any>
#include <cstddef>
#include <stdexcept>
#include <utility>
#include "Function.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Random.h"
#include "Individual.h"

namespace adef {

/**
@brief Uniformly selects one candidate object from a non-empty list on each generate() call.

JSON keys:
- `"object"` (required): non-empty array of scalar values or Prototype objects matching @c Object.
*/
template<typename T>
class RandomSelectionFunction : public Function<T>
{
public:

    using Object = typename Function<T>::Object;

    RandomSelectionFunction() :
        objects_()
    {
    }

    /**
    @brief Initializes with a non-empty candidate list; @c std::shared_ptr<Prototype> elements are cloned.
    @exception std::invalid_argument if @p objects is empty or contains a null or uncloneable pointer.
    */
    explicit RandomSelectionFunction(std::vector<Object> objects) :
        objects_()
    {
        set_objects(std::move(objects));
    }

    RandomSelectionFunction(const RandomSelectionFunction& rhs) :
        Function<T>(rhs),
        objects_(rhs.objects_)
    {
    }

    std::shared_ptr<RandomSelectionFunction> clone() const
    {
        return std::dynamic_pointer_cast<RandomSelectionFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        auto object_config = config.get_config("object");
        const auto candidate_count =
            object_config.is_array() ? object_config.get_array_size() : 0u;
        if (candidate_count == 0) {
            throw std::invalid_argument(
                "RandomSelectionFunction requires a non-empty \"object\" array.");
        }

        std::vector<CO> parsed_objects;
        parsed_objects.reserve(candidate_count);
        for (unsigned int index = 0; index < candidate_count; ++index) {
            parsed_objects.push_back(Function<T>::parse_controlled_object(
                object_config.get_config(index),
                pm,
                "RandomSelectionFunction",
                "\"object\" element"));
        }

        objects_ = std::move(parsed_objects);
    }

    /**
    @brief Atomically replaces the candidate list (strong exception guarantee); @c std::shared_ptr<Prototype> elements are cloned.
    @exception std::invalid_argument if @p objects is empty or contains a null or uncloneable pointer.
    */
    void set_objects(std::vector<Object> objects)
    {
        if (objects.empty()) {
            throw std::invalid_argument(
                "RandomSelectionFunction requires a non-empty \"object\" list.");
        }

        std::vector<CO> parsed_objects;
        parsed_objects.reserve(objects.size());
        for (const auto& candidate : objects) {
            parsed_objects.push_back(clone_candidate_object(candidate));
        }
        objects_ = std::move(parsed_objects);
    }

    std::vector<Object> objects() const
    {
        std::vector<Object> candidates;
        candidates.reserve(objects_.size());
        for (const auto& candidate : objects_) {
            candidates.push_back(candidate.object);
        }
        return candidates;
    }

    void init(std::shared_ptr<Repository> repos) override
    {
        BaseFunction::init(repos);
        for_each_controlled_candidate([&repos](const auto& controlled) {
            controlled->init(repos);
        });
    }

    /// @exception std::logic_error if no candidates are configured or RNG is uninitialized.
    Object generate() override
    {
        if (objects_.empty()) {
            throw std::logic_error("RandomSelectionFunction has no objects.");
        }
        if (!BaseFunction::random_) {
            throw std::logic_error(
                "RandomSelectionFunction random generator is not initialized.");
        }
        const auto selected_index = BaseFunction::random_->uniform_index(objects_.size());
        return objects_.at(selected_index).object;
    }

    bool record(const std::vector<std::any>&,
                const std::string& = "") override
    {
        return true;
    }

    bool record(const std::vector<std::any>&,
                std::shared_ptr<const Individual>,
                std::shared_ptr<const Individual>,
                const std::string& = "") override
    {
        return true;
    }

    void for_each_controlled_function(
        const std::function<void(BaseFunction::BaseFunctionPtr)>& func) const override
    {
        BaseFunction::for_each_controlled_function(func);
        for_each_controlled_candidate(func);
    }

    unsigned int number_of_parameters() const override
    {
        return 0;
    }

private:

    using CO = ControlledObject<Object>;

    std::vector<CO> objects_;

    static CO clone_candidate_object(const Object& candidate)
    {
        if constexpr (is_shared_ptr<Object>::value) {
            if (!candidate) {
                throw std::invalid_argument(
                    "RandomSelectionFunction does not allow null \"object\" elements.");
            }
            CO cloned = CO::create(candidate);
            if (!cloned.object) {
                throw std::invalid_argument(
                    "RandomSelectionFunction failed to clone \"object\" element.");
            }
            return cloned;
        }
        else {
            return CO::create(candidate);
        }
    }

    template<typename Action>
    void for_each_controlled_candidate(Action&& action) const
    {
        if constexpr (is_shared_ptr<Object>::value) {
            if constexpr (std::is_convertible_v<typename Object::element_type*, BaseFunction*>) {
                for (const auto& candidate : objects_) {
                    if (candidate.object) {
                        action(candidate.object);
                    }
                }
            }
        }
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<RandomSelectionFunction>(*this);
    }
};

using IntegerRandomSelectionFunction = RandomSelectionFunction<int>;
using RealRandomSelectionFunction = RandomSelectionFunction<double>;
using IntegerControlRandomSelectionFunction = RandomSelectionFunction<std::shared_ptr<IntegerFunction>>;
using RealControlRandomSelectionFunction = RandomSelectionFunction<std::shared_ptr<RealFunction>>;

}

#endif
