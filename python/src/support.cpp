// Shared by the bindings: errors, enum names, NumPy arguments, inspector properties.

#include "bindings.h"

#include <ivf/render_context.h>

#include <algorithm>
#include <cmath>

using namespace ivfpy;

namespace {

const char *errorCodeName(ivf::ErrorCode code)
{
    switch (code)
    {
    case ivf::ErrorCode::FileNotFound:
        return "FILE_NOT_FOUND";
    case ivf::ErrorCode::ReadFailed:
        return "READ_FAILED";
    case ivf::ErrorCode::WriteFailed:
        return "WRITE_FAILED";
    case ivf::ErrorCode::UnsupportedFormat:
        return "UNSUPPORTED_FORMAT";
    case ivf::ErrorCode::InvalidData:
        return "INVALID_DATA";
    case ivf::ErrorCode::CompileFailed:
        return "COMPILE_FAILED";
    case ivf::ErrorCode::LinkFailed:
        return "LINK_FAILED";
    case ivf::ErrorCode::InvalidArgument:
        return "INVALID_ARGUMENT";
    case ivf::ErrorCode::NotSupported:
        return "NOT_SUPPORTED";
    case ivf::ErrorCode::Unknown:
        break;
    }
    return "UNKNOWN";
}

// Borrowed from the module, which outlives every call
PyObject *g_error = nullptr;
PyObject *g_fileNotFound = nullptr;

nb::object asarray(nb::handle values, const char *dtype)
{
    return nb::module_::import_("numpy").attr("asarray")(values, "dtype"_a = dtype, "order"_a = "C");
}

const ivf::Property &findProperty(ivf::PropertyInspectable &object, const std::string &name)
{
    const auto &properties = object.properties();
    const auto found = std::find_if(properties.begin(), properties.end(),
                                    [&name](const ivf::Property &property) { return property.name == name; });
    if (found == properties.end())
        throw nb::key_error(name.c_str());
    return *found;
}

nb::object valueOf(const ivf::Property &property)
{
    return std::visit([](const auto *value) { return nb::cast(*value); }, property.value);
}

} // namespace

void bindErrors(nb::module_ &m)
{
    // FileNotFoundError catches a missing file, too; the second class is needed for that only
    nb::object type = nb::module_::import_("builtins").attr("type");
    nb::dict contents;
    contents["__module__"] = "ivf2";
    contents["__doc__"] = "A failure reported by ivf2; code names its kind, such as 'FILE_NOT_FOUND'.";
    contents["code"] = "UNKNOWN";
    nb::object error = type("Error", nb::make_tuple(nb::handle(PyExc_RuntimeError)), contents);
    nb::dict fileContents;
    fileContents["__module__"] = "ivf2";
    nb::object fileError =
        type("MissingFileError", nb::make_tuple(error, nb::handle(PyExc_FileNotFoundError)), fileContents);
    m.attr("Error") = error;
    m.attr("MissingFileError") = fileError;
    g_error = error.ptr();
    g_fileNotFound = fileError.ptr();

    nb::register_exception_translator([](const std::exception_ptr &p, void *) {
        try
        {
            std::rethrow_exception(p);
        }
        catch (const IvfError &e)
        {
            nb::handle cls = e.code == ivf::ErrorCode::FileNotFound ? g_fileNotFound : g_error;
            nb::object instance = cls(e.what());
            instance.attr("code") = errorCodeName(e.code);
            PyErr_SetObject(cls.ptr(), instance.ptr());
        }
    });
}

namespace ivfpy {

void requireOpenGL(const char *what)
{
    if (ivf::RenderContext::current() == nullptr)
        throw std::runtime_error(std::string(what) + " needs OpenGL: create a SceneWindow first");
}

std::int64_t enumByName(nb::handle type, const std::string &name)
{
    nb::object members = type.attr("__members__");
    std::string upper(name);
    std::transform(upper.begin(), upper.end(), upper.begin(), [](char c) {
        return c == '-' || c == ' ' ? '_' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    });
    if (nb::cast<bool>(members.attr("__contains__")(upper)))
        return nb::cast<std::int64_t>(members[upper.c_str()].attr("value"));

    std::string options;
    for (nb::handle key : members)
    {
        std::string option = nb::cast<std::string>(key);
        std::transform(option.begin(), option.end(), option.begin(),
                       [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        options += (options.empty() ? "'" : ", '") + option + "'";
    }
    throw nb::value_error(("'" + name + "' is not one of " + options).c_str());
}

Rows toRows(nb::handle values, const char *name, size_t minColumns, size_t maxColumns)
{
    Rows rows{nb::cast<decltype(Rows::array)>(asarray(values, "float32"))};
    if (rows.array.ndim() == 2 && rows.array.shape(1) >= minColumns && rows.array.shape(1) <= maxColumns)
    {
        rows.count = rows.array.shape(0);
        rows.columns = rows.array.shape(1);
        return rows;
    }
    std::string shape;
    for (size_t i = 0; i < rows.array.ndim(); ++i)
        shape += (i > 0 ? ", " : "") + std::to_string(rows.array.shape(i));
    throw nb::value_error((std::string(name) + " must have the shape (n, " + std::to_string(minColumns) +
                           (maxColumns > minColumns ? " or " + std::to_string(maxColumns) : "") + "), not (" + shape +
                           ")")
                              .c_str());
}

std::vector<glm::vec4> toColors(nb::handle values, const char *name)
{
    const Rows rows = toRows(values, name, 3, 4);
    std::vector<glm::vec4> colors(rows.count, glm::vec4(1.0f));
    for (size_t i = 0; i < rows.count; ++i)
        for (size_t k = 0; k < rows.columns; ++k)
            colors[i][static_cast<glm::length_t>(k)] = rows.row(i)[k];
    return colors;
}

std::vector<glm::uvec3> toTriangles(nb::handle values, size_t vertexCount)
{
    auto array = nb::cast<nb::ndarray<nb::numpy, const std::int64_t, nb::c_contig, nb::device::cpu>>(
        asarray(values, "int64"));
    if (array.ndim() != 2 || array.shape(1) != 3)
        throw nb::value_error("indices must have the shape (n, 3): three vertices per triangle");
    std::vector<glm::uvec3> triangles(array.shape(0));
    const std::int64_t *index = array.data();
    for (auto &triangle : triangles)
        for (glm::length_t k = 0; k < 3; ++k, ++index)
        {
            if (*index < 0 || *index >= static_cast<std::int64_t>(vertexCount))
                throw nb::index_error(("index " + std::to_string(*index) + " is outside the " +
                                       std::to_string(vertexCount) + " vertices")
                                          .c_str());
            triangle[k] = static_cast<glm::uint>(*index);
        }
    return triangles;
}

nb::dict propertiesToDict(ivf::PropertyInspectable &object)
{
    nb::dict values;
    for (const auto &property : object.properties())
        values[property.name.c_str()] = valueOf(property);
    return values;
}

nb::object getProperty(ivf::PropertyInspectable &object, const std::string &name)
{
    return valueOf(findProperty(object, name));
}

void setProperty(ivf::PropertyInspectable &object, const std::string &name, nb::handle value)
{
    const auto &property = findProperty(object, name);
    if (property.readOnly)
        throw nb::attribute_error(("'" + name + "' is read-only").c_str());
    std::visit(
        [&](auto *target) {
            using T = std::remove_pointer_t<decltype(target)>;
            T converted;
            if (!nb::try_cast<T>(value, converted))
                throw nb::type_error(("'" + name + "' cannot be set to this type").c_str());
            *target = converted;
        },
        property.value);
    object.notifyPropertyChanged(name);
}

} // namespace ivfpy
