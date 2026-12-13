#pragma once
// The parts of the module, in the order module.cpp registers them (a class after its base), and
// what they share.

#include "casters.h"

#include <nanobind/stl/optional.h>
#include <nanobind/stl/shared_ptr.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/variant.h>

#include <ivf/property_inspectable.h>

#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

void bindErrors(nb::module_ &m);
void bindMaterials(nb::module_ &m);
void bindNodes(nb::module_ &m);
void bindPrimitives(nb::module_ &m);
void bindModels(nb::module_ &m);
void bindLights(nb::module_ &m);
void bindEffects(nb::module_ &m);
void bindAnimation(nb::module_ &m);
void bindWindow(nb::module_ &m);

namespace ivfpy {

using namespace nb::literals;

// Classes that create OpenGL objects when constructed need a window's context
void requireOpenGL(const char *what);

void bindParticles(nb::module_ &m);
void bindVis(nb::module_ &m);
void bindPhysics(nb::module_ &m);
void bindProc(nb::module_ &m);

// --- Enums -------------------------------------------------------------------------------------

// Arguments take the enum or the name of a value ("aces", in any case)
template <typename E> using EnumArg = std::variant<E, std::string>;

std::int64_t enumByName(nb::handle type, const std::string &name); // ValueError for other names

template <typename E> E enumValue(const EnumArg<E> &value)
{
    if (const auto *name = std::get_if<std::string>(&value))
        return static_cast<E>(enumByName(nb::type<E>(), *name));
    return std::get<E>(value);
}

// An argument for numpy.asarray(); the name is for the type hints
class ArrayLike : public nb::object {
public:
    static bool check(nb::handle) { return true; }
    NB_OBJECT_DEFAULT(ArrayLike, nb::object, "numpy.typing.ArrayLike", check)
};

// --- Arrays ------------------------------------------------------------------------------------

// Rows of numbers from anything NumPy understands; ValueError naming the argument otherwise
struct Rows {
    nb::ndarray<nb::numpy, const float, nb::c_contig, nb::device::cpu> array;
    size_t count{0};
    size_t columns{0};
    const float *row(size_t i) const { return array.data() + i * columns; }
};

// numpy.asarray(values, dtype, order="C")
nb::object asarray(nb::handle values, const char *dtype);

Rows toRows(nb::handle values, const char *name, size_t minColumns, size_t maxColumns);
template <typename Vec> std::vector<Vec> toVectors(nb::handle values, const char *name)
{
    const Rows rows = toRows(values, name, Vec::length(), Vec::length());
    std::vector<Vec> result(rows.count);
    for (size_t i = 0; i < rows.count; ++i)
        for (glm::length_t k = 0; k < Vec::length(); ++k)
            result[i][k] = rows.row(i)[k];
    return result;
}
std::vector<glm::vec4> toColors(nb::handle values, const char *name); // (n, 3) or (n, 4)
std::vector<glm::uvec3> toTriangles(nb::handle values, size_t vertexCount);

// --- Fields: properties that are also keywords of the constructor --------------------------------

template <typename C, typename Arg, typename Get, typename Set> struct Field {
    using Class = C;
    using Value = Arg;
    const char *name;
    Get get; // value (C &)
    Set set; // void (C &, const Arg &)
    const char *doc;

    // Material(diffuse=...) sets diffuse_color
    const char *keyword() const
    {
        const std::string_view text(name);
        if (text == "diffuse_color")
            return "diffuse";
        if (text == "specular_color")
            return "specular";
        if (text == "ambient_color")
            return "ambient";
        return name;
    }
};

template <typename C, typename Arg, typename Get, typename Set>
Field<C, Arg, Get, Set> field(const char *name, Get get, Set set, const char *doc = nullptr)
{
    return {name, get, set, doc};
}

// A getter and setter of the C++ class; the _AS form takes another argument type
#define IVFPY_FIELD_AS(Class, Arg, name, getter, setter)                                                               \
    ::ivfpy::field<Class, Arg>(                                                                                        \
        name, [](Class &self) { return self.getter(); }, [](Class &self, const Arg &value) { self.setter(value); })
#define IVFPY_FIELD(Class, name, getter, setter)                                                                       \
    IVFPY_FIELD_AS(Class, std::decay_t<decltype(std::declval<Class &>().getter())>, name, getter, setter)
#define IVFPY_FIELD_ENUM(Class, Enum, name, getter, setter)                                                            \
    ::ivfpy::field<Class, ::ivfpy::EnumArg<Enum>>(                                                                     \
        name, [](Class &self) { return self.getter(); },                                                               \
        [](Class &self, const ::ivfpy::EnumArg<Enum> &value) { self.setter(::ivfpy::enumValue<Enum>(value)); })

template <typename T> struct IsOptional : std::false_type {};
template <typename T> struct IsOptional<std::optional<T>> : std::true_type {};
// The type of a keyword: None means "not given"
template <typename T> using Keyword = std::conditional_t<IsOptional<T>::value, T, std::optional<T>>;

template <typename T> struct IsSharedPtr : std::false_type {};
template <typename T> struct IsSharedPtr<std::shared_ptr<T>> : std::true_type {};

// The fields as properties; shared pointers can be None
template <typename Cls, typename... F> void defProperties(Cls &cls, const std::tuple<F...> &fields)
{
    const auto one = [&cls]<typename Fd>(const Fd &f) {
        const char *doc = f.doc ? f.doc : "";
        if constexpr (IsSharedPtr<typename Fd::Value>::value)
            cls.def_prop_rw(
                f.name, f.get,
                [set = f.set](typename Fd::Class &self, std::optional<typename Fd::Value> value) {
                    set(self, value.value_or(nullptr));
                },
                "value"_a.none(), doc);
        else if constexpr (IsOptional<typename Fd::Value>::value)
            cls.def_prop_rw(f.name, f.get, f.set, "value"_a.none(), doc);
        else
            cls.def_prop_rw(f.name, f.get, f.set, doc);
    };
    std::apply([&one](const auto &...f) { (one(f), ...); }, fields);
}

template <typename C, typename F> void applyField(C &object, const F &f, const Keyword<typename F::Value> &value)
{
    if (!value)
        return;
    if constexpr (IsOptional<typename F::Value>::value)
        f.set(object, value);
    else
        f.set(object, *value);
}

// A constructor taking the fields as keywords. make() returns a shared pointer.
template <typename Cls, typename Make, typename... F>
void defConstructor(Cls &cls, Make make, const std::tuple<F...> &fields)
{
    if constexpr (sizeof...(F) == 0)
        cls.def(nb::new_(make));
    else
        std::apply(
            [&](const F &...f) {
                cls.def(nb::new_([make, f...](Keyword<typename F::Value>... values) {
                            auto object = make();
                            (applyField(*object, f, values), ...);
                            return object;
                        }),
                        nb::kw_only(), (nb::arg(f.keyword()) = nb::none())...);
            },
            fields);
}

// --- Inspector properties ------------------------------------------------------------------------

nb::dict propertiesToDict(ivf::PropertyInspectable &object);
nb::object getProperty(ivf::PropertyInspectable &object, const std::string &name);
void setProperty(ivf::PropertyInspectable &object, const std::string &name, nb::handle value);

// ivf::PropertyInspectable is a second base, which nanobind does not know: its functions go into
// each class that has it
template <typename Cls> void defInspectable(Cls &cls)
{
    using C = typename Cls::Type;
    cls.def("properties", [](C &self) { return propertiesToDict(self); },
            "Values shown in the scene inspector, by name.")
        .def("get_property", [](C &self, const std::string &name) { return getProperty(self, name); }, "name"_a)
        .def("set_property",
             [](C &self, const std::string &name, nb::handle value) { setProperty(self, name, value); }, "name"_a,
             "value"_a, "Set a value of properties(); the object updates itself.");
}

// An inspector property as a Python property, for classes without C++ accessors
template <typename T, typename Cls> void defInspected(Cls &cls, const char *name, const char *property)
{
    using C = typename Cls::Type;
    cls.def_prop_rw(
        name, [property](C &self) { return nb::cast<T>(getProperty(self, property)); },
        [property](C &self, const T &value) { setProperty(self, property, nb::cast(value)); });
}

} // namespace ivfpy
