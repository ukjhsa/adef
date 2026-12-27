#ifndef CONTROLLED_OBJECT_H
#define CONTROLLED_OBJECT_H

#include <memory>
#include <type_traits>
#include "Prototype.h"
#include "PrototypeManager.h"
#include "Configuration.h"

namespace adef {

template<typename T>
struct is_shared_ptr_helper : std::false_type {};
template<typename T>
struct is_shared_ptr_helper<std::shared_ptr<T>> : std::true_type {};
template<typename T>
struct is_shared_ptr : is_shared_ptr_helper<typename std::decay<T>::type> {};

template<typename T>
struct unsupported_type : std::false_type {};

/**
@brief Wrapper providing uniform creation and deep-copy semantics for controlled objects.

Supports non-pointer/non-@c std::shared_ptr value types (excluding abstract
Prototype derivatives) and @c std::shared_ptr to Prototype derivatives. Raw
pointers and @c std::shared_ptr to non-Prototype types fail @c static_assert.
Copying or creating Prototype-backed specializations deep-copies via @c clone().
*/
template<typename T, typename Enable = void>
struct ControlledObject;

template<typename T>
struct ControlledObject<T,
                typename std::enable_if<
                            !std::is_pointer<T>::value &&
                            !is_shared_ptr<T>::value &&
                            !std::is_convertible<T*, Prototype*>::value
                                        >::type
                        >
{
    using Object = T;
    Object object;

    static ControlledObject<Object> create(const Configuration& config,
                                           const PrototypeManager&)
    {
        ControlledObject<Object> result;
        result.object = config.get_value<Object>();
        return result;
    }

    static ControlledObject<Object> create(const Object& object)
    {
        ControlledObject<Object> result;
        result.object = object;
        return result;
    }
};

template<typename T>
struct ControlledObject<T*,
                typename std::enable_if<
                            !std::is_convertible<T*, Prototype*>::value
                                        >::type
                        >
{
    static_assert(unsupported_type<T>::value,
                  "The template specialization is unsupported.");
};

template<typename T>
struct ControlledObject<std::shared_ptr<T>,
                typename std::enable_if<
                            !std::is_convertible<T*, Prototype*>::value
                                        >::type
                        >
{
    static_assert(unsupported_type<T>::value,
                  "The template specialization is unsupported.");
};

template<typename T>
struct ControlledObject<T,
                typename std::enable_if<
                            std::is_abstract<T>::value &&
                            std::is_convertible<T*, Prototype*>::value
                                        >::type
                        >
{
    static_assert(unsupported_type<T>::value,
                  "The template specialization is unsupported.");
};

template<typename T>
struct ControlledObject<T*,
                typename std::enable_if<
                            std::is_abstract<T>::value &&
                            std::is_convertible<T*, Prototype*>::value
                                        >::type
                        >
{
    static_assert(unsupported_type<T>::value,
                  "The template specialization is unsupported.");
};

template<typename T>
struct ControlledObject<std::shared_ptr<T>,
                typename std::enable_if<
                            std::is_convertible<T*, Prototype*>::value
                                        >::type
                        >
{
    using Type = T;
    using Object = std::shared_ptr<T>;
    Object object;

    ControlledObject() = default;

    ControlledObject(const ControlledObject& rhs)
    {
        if (rhs.object) { object = rhs.object->clone(); }
    }

    ControlledObject& operator=(const ControlledObject& rhs)
    {
        ControlledObject copy(rhs);
        std::swap(object, copy.object);
        return *this;
    }
    ControlledObject(ControlledObject&&) noexcept = default;
    ControlledObject& operator=(ControlledObject&&) noexcept = default;

    static ControlledObject<Object> create(const Configuration& config,
                                           const PrototypeManager& pm)
    {
        ControlledObject<Object> result;
        result.object = make_and_setup_type<Type>(config, pm);
        return result;
    }

    static ControlledObject<Object> create(const Object& object)
    {
        ControlledObject<Object> result;
        if (object) { result.object = object->clone(); }
        return result;
    }

    static ControlledObject<Object> create(const Type& object)
    {
        ControlledObject<Object> result;
        result.object = object.clone();
        return result;
    }
};

template<typename T>
struct ControlledObject<T,
                typename std::enable_if<
                            !std::is_abstract<T>::value &&
                            std::is_convertible<T*, Prototype*>::value
                                        >::type
                        >
{
    using Object = T;
    Object object;

    ControlledObject() = default;

    ControlledObject(const ControlledObject& rhs) :
        object(*(rhs.object.clone()))
    {
    }

    ControlledObject& operator=(const ControlledObject& rhs)
    {
        ControlledObject copy(rhs);
        std::swap(object, copy.object);
        return *this;
    }

    static ControlledObject<Object> create(const Configuration& config,
                                           const PrototypeManager& pm)
    {
        ControlledObject<Object> result;
        result.object = make_and_setup_type<Object>(config, pm);
        return result;
    }

    static ControlledObject<Object> create(const Object& object)
    {
        ControlledObject<Object> result;
        result.object = *(object.clone());
        return result;
    }
};

template<typename T>
struct ControlledObject<T*,
                typename std::enable_if<
                            !std::is_abstract<T>::value &&
                            std::is_convertible<T*, Prototype*>::value
                                        >::type
                        >
{
    static_assert(unsupported_type<T>::value,
                  "The template specialization is unsupported.");
};

}

#endif
