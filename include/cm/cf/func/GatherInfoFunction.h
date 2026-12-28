#ifndef GATHER_INFO_FUNCTION_H
#define GATHER_INFO_FUNCTION_H

#include <memory>
#include <vector>
#include <string>
#include "Function.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "cm/ControlledObject.h"
#include "Individual.h"

namespace adef {

/**
@brief Abstract base class for functions that buffer recorded samples and consolidate them.

JSON keys:
- `"storage_size"` (required): unsigned int buffer capacity.
*/
template<typename T>
class GatherInfoFunction : public Function<T>
{
public:

    using Object = typename Function<T>::Object;

    virtual ~GatherInfoFunction() = default;

    std::shared_ptr<GatherInfoFunction> clone() const
    {
        return std::static_pointer_cast<GatherInfoFunction>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager&) override
    {
        storage_size_ = Function<T>::parse_required_uint(
            config, "storage_size", "GatherInfoFunction");
    }

protected:

    unsigned int storage_size_ = 0;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
