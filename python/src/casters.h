#pragma once
// Conversions between ivf2's value types and Python: glm vectors, quaternions and matrices,
// colours, ivf::Result.

#include <nanobind/nanobind.h>
#include <nanobind/ndarray.h>

#include <ivf/result.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <type_traits>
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

// An argument that takes three or four numbers; alpha is 1 without the fourth
struct Color : glm::vec4 {
    Color() : glm::vec4(1.0f) {}
    Color(const glm::vec4 &v) : glm::vec4(v) {}
};

// Read count numbers from a Python sequence; false (and no Python error) if it is something else
template <typename T> bool readNumbers(nb::handle src, T *values, Py_ssize_t count) noexcept
{
    if (!PySequence_Check(src.ptr()) || PyUnicode_Check(src.ptr()))
        return false;
    if (PySequence_Size(src.ptr()) != count)
    {
        PyErr_Clear();
        return false;
    }
    for (Py_ssize_t i = 0; i < count; ++i)
    {
        PyObject *item = PySequence_GetItem(src.ptr(), i);
        const double number = item ? PyFloat_AsDouble(item) : -1.0;
        Py_XDECREF(item);
        if (PyErr_Occurred())
        {
            PyErr_Clear();
            return false;
        }
        if constexpr (std::is_unsigned_v<T>)
        {
            if (!(number >= 0.0 && number <= 4294967295.0))
                return false;
        }
        values[i] = static_cast<T>(number);
    }
    return true;
}

// A read-only NumPy array with its own copy of the values, so that "node.position[0] = 1" is an
// error instead of changing a copy
template <typename T, typename... Size> nb::handle numbersToNumpy(const T *values, nb::detail::cleanup_list *cleanup, Size... size)
{
    const size_t count = (static_cast<size_t>(size) * ...);
    auto *copy = new T[count];
    std::copy(values, values + count, copy);
    nb::capsule owner(copy, [](void *p) noexcept { delete[] static_cast<T *>(p); });
    using Array = nb::ndarray<nb::numpy, const T>;
    return nb::detail::make_caster<Array>::from_cpp(Array(copy, {static_cast<size_t>(size)...}, owner),
                                                    nb::rv_policy::reference, cleanup);
}

} // namespace ivfpy

namespace nanobind::detail {

template <glm::length_t N, typename T> struct type_caster<glm::vec<N, T>> {
    using Vec = glm::vec<N, T>;
    NB_TYPE_CASTER(Vec, io_name("collections.abc.Sequence[float] | numpy.typing.NDArray", "numpy.typing.NDArray"))

    bool from_python(handle src, uint32_t, cleanup_list *) noexcept { return ivfpy::readNumbers(src, &value[0], N); }

    static handle from_cpp(const Vec &src, rv_policy, cleanup_list *cleanup)
    {
        return ivfpy::numbersToNumpy(&src[0], cleanup, N);
    }
};

template <> struct type_caster<ivfpy::Color> {
    NB_TYPE_CASTER(ivfpy::Color, io_name("collections.abc.Sequence[float] | numpy.typing.NDArray", "numpy.typing.NDArray"))

    bool from_python(handle src, uint32_t, cleanup_list *) noexcept
    {
        value.a = 1.0f;
        return ivfpy::readNumbers(src, &value[0], 4) || ivfpy::readNumbers(src, &value[0], 3);
    }

    static handle from_cpp(const ivfpy::Color &src, rv_policy, cleanup_list *cleanup)
    {
        return ivfpy::numbersToNumpy(&src[0], cleanup, 4);
    }
};

// (x, y, z, w), as in SciPy
template <> struct type_caster<glm::quat> {
    NB_TYPE_CASTER(glm::quat, io_name("collections.abc.Sequence[float] | numpy.typing.NDArray", "numpy.typing.NDArray"))

    bool from_python(handle src, uint32_t, cleanup_list *) noexcept
    {
        float v[4];
        if (!ivfpy::readNumbers(src, v, 4))
            return false;
        value = glm::quat(v[3], v[0], v[1], v[2]);
        return true;
    }

    static handle from_cpp(const glm::quat &src, rv_policy, cleanup_list *cleanup)
    {
        const float v[4] = {src.x, src.y, src.z, src.w};
        return ivfpy::numbersToNumpy(v, cleanup, 4);
    }
};

// Square matrices as N rows of N numbers (glm keeps columns)
template <glm::length_t N> struct type_caster<glm::mat<N, N, float>> {
    using Mat = glm::mat<N, N, float>;
    NB_TYPE_CASTER(Mat, io_name("collections.abc.Sequence[collections.abc.Sequence[float]] | numpy.typing.NDArray",
                                "numpy.typing.NDArray"))

    bool from_python(handle src, uint32_t, cleanup_list *) noexcept
    {
        if (!PySequence_Check(src.ptr()) || PyUnicode_Check(src.ptr()) || PySequence_Size(src.ptr()) != N)
        {
            PyErr_Clear();
            return false;
        }
        for (glm::length_t row = 0; row < N; ++row)
        {
            float numbers[N];
            PyObject *item = PySequence_GetItem(src.ptr(), row);
            const bool ok = item && ivfpy::readNumbers(item, numbers, N);
            Py_XDECREF(item);
            PyErr_Clear();
            if (!ok)
                return false;
            for (glm::length_t column = 0; column < N; ++column)
                value[column][row] = numbers[column];
        }
        return true;
    }

    static handle from_cpp(const Mat &src, rv_policy, cleanup_list *cleanup)
    {
        const Mat rows = glm::transpose(src);
        return ivfpy::numbersToNumpy(&rows[0][0], cleanup, N, N);
    }
};

} // namespace nanobind::detail
