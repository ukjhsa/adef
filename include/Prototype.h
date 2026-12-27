#ifndef PROTOTYPE_H
#define PROTOTYPE_H

#include <memory>

namespace adef {

class Configuration;
class PrototypeManager;

/// Abstract base class for prototypes instantiated and configured from JSON via `"classname"`.
class Prototype
{
public:

    virtual ~Prototype() = default;

    std::shared_ptr<Prototype> clone() const
    {
        return clone_impl();
    }

    /// Configure internal state from @p config (expects `"classname": string`) using @p pm for sub-components.
    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) = 0;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const = 0;
};

}

#endif

