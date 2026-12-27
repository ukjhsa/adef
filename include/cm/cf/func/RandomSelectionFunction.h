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
@brief RandomSelectionFunction generate the object
that is randomly selected from storage.

RandomSelectionFunction contains a variety of objects.
When calling generate(), it randomly selects one from them.

RandomSelectionFunction has the following feature:
- generate(): return the randomly selected object.
- record(): do nothing.
- prepare(): do nothing.
- consolidate(): do nothing.

Now ADEF support many kinds of RandomSelectionFunction:
- ::IntegerRandomSelectionFunction.
- ::RealRandomSelectionFunction.
- ::IntegerControlRandomSelectionFunction.
- ::RealControlRandomSelectionFunction.

@par The configuration
RandomSelectionFunction has extra configurations:
- member:
    - name: "object"
    - value: non-empty array configurations
        - element: number configurations or object configurations
                   depends on RandomSelectionFunction::Object
.
See setup() for the details.
*/
template<typename T>
class RandomSelectionFunction : public Function<T>
{
public:

/// @copydoc Function::Object
    using Object = typename Function<T>::Object;

/**
@brief The default constructor.
*/
    RandomSelectionFunction() :
        objects_()
    {
    }
/**
@brief Construct a RandomSelectionFunction with a non-empty list of candidate objects.
@param objects Non-empty vector of candidates. For @c std::shared_ptr<Prototype>
       types, every element must be non-null and is cloned via ControlledObject::create().
@exception std::invalid_argument if @p objects is empty or contains a null/uncloneable
           @c std::shared_ptr element.
*/
    explicit RandomSelectionFunction(std::vector<Object> objects) :
        objects_()
    {
        set_objects(std::move(objects));
    }

/**
@brief The copy constructor.
*/
    RandomSelectionFunction(const RandomSelectionFunction& rhs) :
        Function<T>(rhs),
        objects_(rhs.objects_)
    {
    }

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<RandomSelectionFunction> clone() const
    {
        return std::dynamic_pointer_cast<RandomSelectionFunction>(clone_impl());
    }
/**
@brief Set up the internal states.

If @em SomeThing is the ::RealRandomSelectionFunction and
has the following configuration:
- object: 0.3, 0.5
.
its configuration should be
- JSON configuration
@code
"SomeThing" : {
    "classname" : "RealRandomSelectionFunction",
    "object" : [
        0.3,
        0.5
    ]
}
@endcode
.
If @em SomeThing is the ::RealControlRandomSelectionFunction and
has the following configuration:
- object: ::RealConstantFunction of object 0.3,
          ::RealConstantFunction of object 0.5
.
its configuration should be
- JSON configuration
@code
"SomeThing" : {
    "classname" : "RealControlRandomSelectionFunction",
    "object" : [
        {
            "classname" : "RealConstantFunction",
            "object" : 0.3
        },
        {
            "classname" : "RealConstantFunction",
            "object" : 0.5
        }
    ]
}
@endcode
.
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        auto object_config = config.get_config("object");
        auto object_size = object_config.is_array() ? object_config.get_array_size() : 0u;
        if (object_size == 0) {
            throw std::invalid_argument(
                "RandomSelectionFunction requires a non-empty \"object\" array.");
        }

        std::vector<CO> parsed_objects;
        parsed_objects.reserve(object_size);
        for (decltype(object_size) idx = 0; idx < object_size; ++idx) {
            parsed_objects.push_back(Function<T>::parse_controlled_object(
                object_config.get_config(idx),
                pm,
                "RandomSelectionFunction",
                "\"object\" element"));
        }

        objects_ = std::move(parsed_objects);
    }

/**
@brief Atomically replace the candidate objects list.
@param objects Non-empty vector of candidates. For @c std::shared_ptr<Prototype>
       types, every element must be non-null and is cloned via ControlledObject::create().
@exception std::invalid_argument if @p objects is empty or contains a null/uncloneable
           @c std::shared_ptr element (preserving prior state).
*/
    void set_objects(std::vector<Object> objects)
    {
        if (objects.empty()) {
            throw std::invalid_argument(
                "RandomSelectionFunction requires a non-empty \"object\" list.");
        }

        std::vector<CO> parsed_objects;
        parsed_objects.reserve(objects.size());
        for (const auto& elem : objects) {
            if constexpr (is_shared_ptr<Object>::value) {
                if (!elem) {
                    throw std::invalid_argument(
                        "RandomSelectionFunction does not allow null \"object\" elements.");
                }
                CO cloned = CO::create(elem);
                if (!cloned.object) {
                    throw std::invalid_argument(
                        "RandomSelectionFunction failed to clone \"object\" element.");
                }
                parsed_objects.push_back(std::move(cloned));
            }
            else {
                parsed_objects.push_back(CO::create(elem));
            }
        }
        objects_ = std::move(parsed_objects);
    }
/**
@brief Return the configured candidate objects in slot order.
*/
    std::vector<Object> objects() const
    {
        std::vector<Object> result;
        result.reserve(objects_.size());
        for (const auto& elem : objects_) {
            result.push_back(elem.object);
        }
        return result;
    }

    void init(std::shared_ptr<Repository> repos) override
    {
        BaseFunction::init(repos);
        if constexpr (is_shared_ptr<Object>::value) {
            if constexpr (std::is_convertible_v<typename Object::element_type*, BaseFunction*>) {
                for (auto& element : objects_) {
                    if (element.object) {
                        element.object->init(repos);
                    }
                }
            }
        }
    }

    Object generate() override
    {
        if (objects_.empty()) {
            throw std::logic_error("RandomSelectionFunction has no objects.");
        }
        if (!BaseFunction::random_) {
            throw std::logic_error(
                "RandomSelectionFunction random generator is not initialized.");
        }
        auto index = BaseFunction::random_->uniform_index(objects_.size());

        return objects_.at(index).object;
    }

    bool record(const std::vector<std::any>& params,
                const std::string& name = "") override
    {
        return true;
    }

    bool record(const std::vector<std::any>& params,
                std::shared_ptr<const Individual> parent,
                std::shared_ptr<const Individual> offspring,
                const std::string& name = "") override
    {
        return true;
    }

    void for_each_controlled_function(
        const std::function<void(BaseFunction::BaseFunctionPtr)>& func) const override
    {
        BaseFunction::for_each_controlled_function(func);
        if constexpr (is_shared_ptr<Object>::value) {
            if constexpr (std::is_convertible_v<typename Object::element_type*, BaseFunction*>) {
                for (const auto& element : objects_) {
                    if (element.object) {
                        func(element.object);
                    }
                }
            }
        }
    }

    unsigned int number_of_parameters() const override
    {
        return 0;
    }

private:

/// The type of the encapsulated object.
    using CO = ControlledObject<Object>;
/// The list of objects.
    std::vector<CO> objects_;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<RandomSelectionFunction>(*this);
    }
};

/**
@brief IntegerRandomSelectionFunction is the
RandomSelectionFunction that controls the integer number.
*/
using IntegerRandomSelectionFunction = RandomSelectionFunction<int>;
/**
@brief RealRandomSelectionFunction is the
RandomSelectionFunction that controls the real number.
*/
using RealRandomSelectionFunction = RandomSelectionFunction<double>;
/**
@brief IntegerControlRandomSelectionFunction is the
RandomSelectionFunction that controls the ::IntegerFunction.
*/
using IntegerControlRandomSelectionFunction = RandomSelectionFunction<std::shared_ptr<IntegerFunction>>;
/**
@brief RealControlRandomSelectionFunction is the
RandomSelectionFunction that controls the ::RealFunction.
*/
using RealControlRandomSelectionFunction = RandomSelectionFunction<std::shared_ptr<RealFunction>>;

}

#endif // RANDOM_SELECTION_FUNCTION_H
