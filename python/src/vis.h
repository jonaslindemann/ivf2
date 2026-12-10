#pragma once
// Shared by vis_data.cpp and vis_views.cpp: arguments that take a data set or an array, and
// colormaps that take a name.

#include "bindings.h"

#include <ivfvis/colormap.h>
#include <ivfvis/point_set.h>
#include <ivfvis/uniform_grid.h>

#include <nanobind/stl/pair.h>

#include <span>

namespace ivfpy {

namespace vis = ivfvis;

using Box = std::pair<glm::vec3, glm::vec3>; // (minimum, maximum)
using Range = std::pair<float, float>;

void bindVisViews(nb::module_ &m);

// --- Data ----------------------------------------------------------------------------------------

// An array of any type and order with its shape; masked values are NaN
struct Values {
    explicit Values(nb::handle values);
    nb::object array;
    std::vector<size_t> shape;
    std::string shapeText() const;
    bool isVectors(size_t dimensions) const { return shape.size() == dimensions + 1 && shape.back() == 3; }
    // Converts the type. reversed: the target has the dimensions in the other order
    void copyTo(float *target, const std::vector<size_t> &targetShape, bool reversed = false) const;
};

using GridArg = std::variant<vis::UniformGridPtr, ArrayLike>;

vis::UniformGridPtr toGrid(const GridArg &data, bool vectors); // an array becomes "values" or "vectors"
// Function values (n, 3) on a new grid; the resolution of the longest side, or (nx, ny, nz)
using Resolution = std::variant<int, glm::ivec3>;
vis::UniformGridPtr sampleFunction(nb::handle function, const Box &bounds, const Resolution &resolution);
void setArray(vis::DataSet &data, const std::string &name, nb::handle values);

// The named array, or the only one; KeyError or ValueError listing what there is
std::string scalarsOf(const vis::DataSet &data, const std::optional<std::string> &name);
std::string vectorsOf(const vis::DataSet &data, const std::optional<std::string> &name);

nb::object rowsToNumpy(std::span<const glm::vec3> rows);
nb::object boxOrNone(const ivf::BoundingBox &box);
std::optional<Range> rangeOrNone(const vis::ValueRange &range);

// --- Fields --------------------------------------------------------------------------------------

// Fields whose setters do nothing for the value they have: "view.value = ui.slider(..., view.value)"
// in each frame must not compute the view each time
template <typename... F> auto onChange(const std::tuple<F...> &fields)
{
    const auto one = []<typename Fd>(const Fd &f) {
        using Class = typename Fd::Class;
        using Value = typename Fd::Value;
        return field<Class, Value>(
            f.name, f.get,
            [get = f.get, set = f.set](Class &self, const Value &value) {
                const auto now = get(self);
                if constexpr (std::is_enum_v<std::decay_t<decltype(now)>>)
                {
                    if (enumValue(value) == now)
                        return;
                }
                else if (now == value)
                    return;
                set(self, value);
            },
            f.doc);
    };
    return std::apply([&one](const auto &...f) { return std::make_tuple(one(f)...); }, fields);
}

// --- Colormaps -----------------------------------------------------------------------------------

// A Colormap, the name of one, or something to make one of: colours, (position, colour) pairs, a
// colormap of Matplotlib
using ColormapArg = std::variant<vis::ColormapPtr, std::string, nb::object>;

vis::ColormapPtr makeColormap(const ColormapArg &colors);

// A Colormap is used as it is; all else gives a new one over the range of the data
vis::ColormapPtr colormapFor(const ColormapArg &colors, const vis::ValueRange &range);
inline vis::ColormapPtr colormapFor(const std::optional<ColormapArg> &colors, const vis::ValueRange &range)
{
    return colormapFor(colors ? *colors : ColormapArg(std::string("viridis")), range);
}

} // namespace ivfpy
