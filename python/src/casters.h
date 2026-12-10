#pragma once
// Conversions between ivf2's value types and Python: glm vectors, ivf::Result.

#include <nanobind/nanobind.h>
#include <nanobind/ndarray.h>

#include <ivf/result.h>

#include <glm/glm.hpp>

#include <memory>
#include <stdexcept>
#include <utility>

namespace nb = nanobind;

namespace ivfpy {

// Raised as ivf2.Error (registered in module.cpp)
class IvfError : public std::runtime_error {
public:
    explicit IvfError(const ivf::Error &error) : std::runtime_error(error.message), code(error.code) {}
    ivf::ErrorCode code;
};

// The value of a result, or the error as a Python exception
template <typename T> T unwrap(ivf::Result<T> &&result)
{
    if (!result)
        throw IvfError(result.error());
    if constexpr (!std::is_void_v<T>)
        return std::move(*result);
}

} // namespace ivfpy

namespace nanobind::detail {

// glm::vecN from any sequence of N numbers (tuple, list, NumPy array); to a read-only NumPy array,
// so "node.position[0] = 1" is an error instead of changing a copy.
template <glm::length_t N> struct type_caster<glm::vec<N, float>> {
    using Vec = glm::vec<N, float>;
    NB_TYPE_CASTER(Vec, const_name("collections.abc.Sequence[float]"))

    bool from_python(handle src, uint32_t, cleanup_list *) noexcept
    {
        if (!PySequence_Check(src.ptr()) || PyUnicode_Check(src.ptr()))
            return false;
        if (PySequence_Size(src.ptr()) != N)
        {
            PyErr_Clear();
            return false;
        }
        for (glm::length_t i = 0; i < N; ++i)
        {
            PyObject *item = PySequence_GetItem(src.ptr(), i);
            const double number = item ? PyFloat_AsDouble(item) : -1.0;
            Py_XDECREF(item);
            if (PyErr_Occurred())
            {
                PyErr_Clear();
                return false;
            }
            value[i] = static_cast<float>(number);
        }
        return true;
    }

    static handle from_cpp(const Vec &src, rv_policy, cleanup_list *cleanup)
    {
        using Array = ndarray<numpy, const float, shape<N>>;
        auto *data = new Vec(src);
        capsule owner(data, [](void *p) noexcept { delete static_cast<Vec *>(p); });
        return make_caster<Array>::from_cpp(Array(&data->x, {static_cast<size_t>(N)}, owner), rv_policy::reference,
                                            cleanup);
    }
};

} // namespace nanobind::detail
