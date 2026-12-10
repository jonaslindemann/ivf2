// ivf2.ui: the widgets of a panel, used in on_ui(). Dear ImGui underneath, but a widget returns
// the new value, and what is opened is closed by "with".

#include "scene_window.h"

#include <nanobind/stl/vector.h>

#include <imgui.h>
#include <imgui_stdlib.h>

#include <ivfui/panel_layout.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace ivfpy {

using ivfui::PanelPlacement;

// --- The frame being built -----------------------------------------------------------------------

struct UiFrame {
    PySceneWindow *window{nullptr};
    ImGuiContext *context{nullptr};
    struct Open {
        int id;
        void (*end)();
        bool isWindow;
    };
    std::vector<Open> open; // what must be closed
    int windows{0};         // of these, panels
    int nextId{1};
    bool changed{false};                 // the last widget
    std::array<float, 6> edges{};        // where the next panel goes, by placement
    std::array<bool, 6> occupied{};

    void closeTo(size_t count)
    {
        while (open.size() > count)
        {
            const auto last = open.back();
            open.pop_back();
            windows -= last.isWindow ? 1 : 0;
            last.end();
        }
    }
};

namespace {

UiFrame *g_frame = nullptr;

// The frame of the window whose on_ui() runs, with its ImGui context current
UiFrame &uiFrame()
{
    if (!g_frame)
        throw std::runtime_error("ivf2.ui works only in on_ui() of a window");
    if (ImGui::GetCurrentContext() != g_frame->context)
        g_frame->window->makeCurrent(); // on_ui() drew another window
    return *g_frame;
}

// For widgets: outside a panel ImGui would put them into one called "Debug"
UiFrame &panel()
{
    auto &frame = uiFrame();
    if (frame.windows == 0)
        throw std::runtime_error("Widgets go into a panel: with ivf2.ui.window(\"Title\"): ...");
    frame.changed = false;
    return frame;
}

} // namespace

void PySceneWindow::onDrawUi()
{
    UiFrame frame;
    frame.window = this;
    frame.context = ImGui::GetCurrentContext();
    auto *outer = std::exchange(g_frame, &frame); // this window may be drawn in another one's on_ui()
    emit(Event::Ui);
    if (!frame.open.empty())
    {
        makeCurrent();
        frame.closeTo(0); // entered without "with"
    }
    g_frame = outer;
}

namespace {

// --- Blocks --------------------------------------------------------------------------------------

// What "with ui.window(...)" gets
struct Block {
    std::function<void(UiFrame &, Block &)> begin;
    void (*end)();
    bool isWindow{false};
    bool open{true};
    bool closed{false};
    int id{0};
    size_t depth{0};
};

void enter(Block &block)
{
    auto &frame = block.isWindow ? uiFrame() : panel();
    if (block.id != 0)
        throw std::runtime_error("This block was used already");
    block.depth = frame.open.size();
    block.id = frame.nextId++;
    frame.open.push_back({block.id, block.end, block.isWindow});
    frame.windows += block.isWindow ? 1 : 0;
    block.begin(frame, block);
}

// What was opened inside and not closed is closed, too
void leave(Block &block)
{
    if (!g_frame || block.depth >= g_frame->open.size() || g_frame->open[block.depth].id != block.id)
        return;
    uiFrame().closeTo(block.depth);
}

// Panels of one placement go below each other, or above at the bottom. A panel knows its size
// only after a few frames; from then on it stays where the user puts it.
constexpr int settlingFrames = 3;

void placePanel(UiFrame &frame, const std::string &title, PanelPlacement placement)
{
    if (placement == PanelPlacement::Free)
        return;
    int &shown = frame.window->panels[title];
    const bool settled = shown >= settlingFrames;
    if (settled)
        return;
    ++shown;
    const auto index = static_cast<size_t>(placement);
    ivfui::placeNextWindow(placement, 0, ImGuiCond_Always);
    if (!frame.occupied[index])
        return;
    const ImGuiViewport *view = ImGui::GetMainViewport();
    const float margin = ivfui::panelMargin();
    const bool right = placement == PanelPlacement::TopRight || placement == PanelPlacement::BottomRight;
    const bool bottom = placement == PanelPlacement::BottomLeft || placement == PanelPlacement::BottomRight;
    const bool center = placement == PanelPlacement::Center;
    const float x = center ? view->WorkPos.x + 0.5f * view->WorkSize.x
                           : (right ? view->WorkPos.x + view->WorkSize.x - margin : view->WorkPos.x + margin);
    ImGui::SetNextWindowPos(ImVec2(x, frame.edges[index]), ImGuiCond_Always,
                            ImVec2(center ? 0.5f : (right ? 1.0f : 0.0f), bottom ? 1.0f : 0.0f));
}

void rememberPanel(UiFrame &frame, PanelPlacement placement)
{
    const auto index = static_cast<size_t>(placement);
    const bool bottom = placement == PanelPlacement::BottomLeft || placement == PanelPlacement::BottomRight;
    const float gap = 0.5f * ivfui::panelMargin();
    const float y = ImGui::GetWindowPos().y;
    const float edge = bottom ? y - gap : y + ImGui::GetWindowSize().y + gap;
    if (!frame.occupied[index])
        frame.edges[index] = edge;
    else
        frame.edges[index] = bottom ? std::min(frame.edges[index], edge) : std::max(frame.edges[index], edge);
    frame.occupied[index] = true;
}

Block window(const std::string &title, const EnumArg<PanelPlacement> &where, std::optional<glm::vec2> size, bool closable,
             bool titleBar)
{
    if (title.empty())
        throw nb::value_error("A panel needs a title; what follows ## in it is not shown");
    const auto placement = enumValue<PanelPlacement>(where);
    Block block;
    block.isWindow = true;
    block.begin = [=](UiFrame &frame, Block &self) {
        placePanel(frame, title, placement);
        if (size)
            ImGui::SetNextWindowSize(ImVec2(size->x, size->y), ImGuiCond_FirstUseEver);
        bool keep = true;
        ImGuiWindowFlags flags = size ? ImGuiWindowFlags_None : ImGuiWindowFlags_AlwaysAutoResize;
        if (!titleBar)
            flags |= ImGuiWindowFlags_NoTitleBar;
        self.open = ImGui::Begin(title.c_str(), closable ? &keep : nullptr, flags);
        self.closed = !keep;
        rememberPanel(frame, placement);
    };
    block.end = &ImGui::End;
    return block;
}

// --- Numbers -------------------------------------------------------------------------------------

// The value of a slider: one number, or up to four in a row
struct Numbers {
    std::vector<double> floats;
    std::vector<ImS64> integers; // used if all are integers
    bool row{false};

    int count() const { return static_cast<int>(row ? std::max(floats.size(), integers.size()) : 1); }
    bool whole() const { return !integers.empty(); }
    nb::object python() const
    {
        const auto item = [this](size_t i) -> nb::object {
            return whole() ? nb::cast(static_cast<std::int64_t>(integers[i])) : nb::cast(floats[i]);
        };
        if (!row)
            return item(0);
        nb::list items;
        for (size_t i = 0; i < static_cast<size_t>(count()); ++i)
            items.append(item(i));
        return nb::tuple(items);
    }
};

bool isWhole(nb::handle value)
{
    return PyIndex_Check(value.ptr()) && !PyFloat_Check(value.ptr());
}

Numbers numbers(nb::handle value, bool wholeAllowed, const char *what)
{
    const auto wrong = [what] {
        return nb::type_error((std::string(what) + " needs a number or a sequence of up to four").c_str());
    };
    Numbers result;
    result.row = PySequence_Check(value.ptr()) && !PyUnicode_Check(value.ptr());
    std::vector<nb::object> items;
    if (result.row)
    {
        const auto size = nb::len(value);
        if (size < 1 || size > 4)
            throw wrong();
        for (size_t i = 0; i < size; ++i)
            items.push_back(nb::steal(PySequence_GetItem(value.ptr(), static_cast<Py_ssize_t>(i))));
    }
    else
        items.push_back(nb::borrow(value));
    const bool whole = wholeAllowed && std::all_of(items.begin(), items.end(), &isWhole);
    for (const auto &item : items)
    {
        const double number = item.is_valid() && !PyUnicode_Check(item.ptr()) ? PyFloat_AsDouble(item.ptr()) : -1.0;
        if (!item.is_valid() || PyUnicode_Check(item.ptr()) || PyErr_Occurred())
        {
            PyErr_Clear();
            throw wrong();
        }
        if (whole)
            result.integers.push_back(static_cast<ImS64>(std::clamp(number, -9e15, 9e15)));
        else
            result.floats.push_back(number);
    }
    return result;
}

// Three significant digits of the range
std::string numberFormat(std::optional<int> digits, double range)
{
    int decimals = 3;
    if (digits)
        decimals = *digits;
    else if (range > 0.0 && std::isfinite(range))
        decimals = 2 - static_cast<int>(std::floor(std::log10(range)));
    return "%." + std::to_string(std::clamp(decimals, 0, 9)) + "f";
}

nb::object edited(UiFrame &frame, bool changed, nb::handle before, const Numbers &after)
{
    frame.changed = changed;
    return changed ? after.python() : nb::borrow(before);
}

nb::object slider(const std::string &label, nb::handle value, nb::handle minimum, nb::handle maximum,
                  std::optional<int> digits, bool logarithmic)
{
    const bool whole = isWhole(minimum) && isWhole(maximum) && !digits;
    auto current = numbers(value, whole, "slider()");
    const double low = nb::cast<double>(minimum), high = nb::cast<double>(maximum);
    auto &frame = panel();
    const ImGuiSliderFlags flags =
        ImGuiSliderFlags_AlwaysClamp | (logarithmic ? ImGuiSliderFlags_Logarithmic : ImGuiSliderFlags_None);
    bool changed = false;
    if (current.whole())
    {
        const auto from = static_cast<ImS64>(low), to = static_cast<ImS64>(high);
        changed = ImGui::SliderScalarN(label.c_str(), ImGuiDataType_S64, current.integers.data(), current.count(), &from,
                                       &to, "%lld", flags);
    }
    else
        changed = ImGui::SliderScalarN(label.c_str(), ImGuiDataType_Double, current.floats.data(), current.count(), &low,
                                       &high, numberFormat(digits, std::abs(high - low)).c_str(), flags);
    return edited(frame, changed, value, current);
}

nb::object number(const std::string &label, nb::handle value, std::optional<double> step, std::optional<double> minimum,
                  std::optional<double> maximum, std::optional<int> digits)
{
    auto current = numbers(value, !digits && (!step || *step == std::floor(*step)), "number()");
    auto &frame = panel();
    const bool bounded = minimum || maximum;
    const ImGuiSliderFlags flags = bounded ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None;
    bool changed = false;
    if (current.whole())
    {
        const auto from = static_cast<ImS64>(minimum.value_or(-9e15)), to = static_cast<ImS64>(maximum.value_or(9e15));
        changed = ImGui::DragScalarN(label.c_str(), ImGuiDataType_S64, current.integers.data(), current.count(),
                                     static_cast<float>(step.value_or(0.1)), bounded ? &from : nullptr,
                                     bounded ? &to : nullptr, "%lld", flags);
    }
    else
    {
        double size = 0.0;
        for (const double each : current.floats)
            size = std::max(size, std::abs(each));
        const double from = minimum.value_or(-1e300), to = maximum.value_or(1e300);
        changed = ImGui::DragScalarN(label.c_str(), ImGuiDataType_Double, current.floats.data(), current.count(),
                                     static_cast<float>(step.value_or(std::max(0.01, 0.005 * size))),
                                     bounded ? &from : nullptr, bounded ? &to : nullptr,
                                     numberFormat(digits, 0.0).c_str(), flags);
    }
    return edited(frame, changed, value, current);
}

nb::object color(const std::string &label, nb::handle value)
{
    const auto current = numbers(value, false, "color()");
    if (!current.row || current.count() < 3)
        throw nb::type_error("color() needs three or four numbers from 0 to 1");
    auto &frame = panel();
    std::array<float, 4> channels{0.0f, 0.0f, 0.0f, 1.0f};
    std::transform(current.floats.begin(), current.floats.end(), channels.begin(),
                   [](double each) { return static_cast<float>(each); });
    frame.changed = current.count() == 4 ? ImGui::ColorEdit4(label.c_str(), channels.data())
                                         : ImGui::ColorEdit3(label.c_str(), channels.data());
    if (!frame.changed)
        return nb::borrow(value);
    if (current.count() == 3)
        return nb::make_tuple(channels[0], channels[1], channels[2]);
    return nb::make_tuple(channels[0], channels[1], channels[2], channels[3]);
}

// --- Choices -------------------------------------------------------------------------------------

struct Choices {
    std::vector<nb::object> options;
    std::vector<std::string> names;
    int current{-1};
    std::string shown;
};

// An enum member as words: CUBIC_IN -> "Cubic in"
std::string choiceName(nb::handle option)
{
    if (!nb::isinstance(option, nb::module_::import_("enum").attr("Enum")))
        return nb::cast<std::string>(nb::str(option));
    const nb::object words = option.attr("name").attr("replace")("_", " ").attr("capitalize")();
    return nb::cast<std::string>(words);
}

// Everything that can run Python code, before ImGui is in the middle of something
Choices choices(nb::handle value, nb::handle options)
{
    Choices result;
    for (nb::handle option : nb::iter(options))
    {
        const int same = PyObject_RichCompareBool(option.ptr(), value.ptr(), Py_EQ);
        if (same < 0)
            throw nb::python_error();
        if (same > 0 && result.current < 0)
            result.current = static_cast<int>(result.options.size());
        result.options.push_back(nb::borrow(option));
        result.names.push_back(choiceName(option));
    }
    if (result.options.empty())
        throw nb::value_error("There is nothing to choose from");
    result.shown = result.current >= 0 ? result.names[static_cast<size_t>(result.current)] : choiceName(value);
    return result;
}

nb::object combo(const std::string &label, nb::handle value, nb::handle options)
{
    const auto all = choices(value, options);
    auto &frame = panel();
    int chosen = all.current;
    if (ImGui::BeginCombo(label.c_str(), all.shown.c_str()))
    {
        for (int i = 0; i < static_cast<int>(all.names.size()); ++i)
        {
            ImGui::PushID(i);
            if (ImGui::Selectable(all.names[static_cast<size_t>(i)].c_str(), i == chosen))
                chosen = i;
            if (i == all.current)
                ImGui::SetItemDefaultFocus();
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    frame.changed = chosen != all.current;
    return frame.changed ? all.options[static_cast<size_t>(chosen)] : nb::borrow(value);
}

nb::object radio(const std::string &label, nb::handle value, nb::handle options)
{
    const auto all = choices(value, options);
    auto &frame = panel();
    int chosen = all.current;
    ImGui::PushID(label.c_str());
    for (int i = 0; i < static_cast<int>(all.names.size()); ++i)
    {
        if (i > 0)
            ImGui::SameLine();
        ImGui::PushID(i);
        if (ImGui::RadioButton(all.names[static_cast<size_t>(i)].c_str(), i == all.current))
            chosen = i;
        ImGui::PopID();
    }
    if (!label.empty() && !label.starts_with("##"))
    {
        ImGui::SameLine();
        ImGui::TextUnformatted(label.c_str(), label.c_str() + std::min(label.find("##"), label.size()));
    }
    ImGui::PopID();
    frame.changed = chosen != all.current;
    return frame.changed ? all.options[static_cast<size_t>(chosen)] : nb::borrow(value);
}

// --- The rest ------------------------------------------------------------------------------------

void text(nb::handle value, const std::optional<Color> &tint, bool wrap)
{
    const auto content = nb::cast<std::string>(nb::str(value));
    panel();
    if (tint)
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(tint->r, tint->g, tint->b, tint->a));
    if (wrap)
        ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(content.data(), content.data() + content.size());
    if (wrap)
        ImGui::PopTextWrapPos();
    if (tint)
        ImGui::PopStyleColor();
}

std::string textInput(const std::string &label, std::string value, const std::string &hint, int lines)
{
    auto &frame = panel();
    if (lines > 1)
        frame.changed = ImGui::InputTextMultiline(
            label.c_str(), &value, ImVec2(0.0f, static_cast<float>(lines) * ImGui::GetTextLineHeightWithSpacing()));
    else
        frame.changed = ImGui::InputTextWithHint(label.c_str(), hint.c_str(), &value);
    return value;
}

void plotLines(const std::string &label, const ArrayLike &values, std::optional<float> minimum,
               std::optional<float> maximum, float height, const std::string &overlay)
{
    const nb::object flat = nb::module_::import_("numpy").attr("asarray")(values).attr("reshape")(-1, 1);
    const Rows rows = toRows(flat, "values", 1, 1);
    panel();
    ImGui::PlotLines(label.c_str(), rows.array.data(), static_cast<int>(rows.count), 0,
                     overlay.empty() ? nullptr : overlay.c_str(), minimum.value_or(FLT_MAX), maximum.value_or(FLT_MAX),
                     ImVec2(0.0f, height));
}

void bindBlocks(nb::module_ &ui)
{
    nb::enum_<PanelPlacement>(ui, "Placement", "Where a panel appears first.")
        .value("FREE", PanelPlacement::Free)
        .value("TOP_LEFT", PanelPlacement::TopLeft)
        .value("TOP_RIGHT", PanelPlacement::TopRight)
        .value("BOTTOM_LEFT", PanelPlacement::BottomLeft)
        .value("BOTTOM_RIGHT", PanelPlacement::BottomRight)
        .value("CENTER", PanelPlacement::Center);

    nb::class_<Block>(ui, "Block", "Part of a panel, for the with statement.")
        .def_prop_ro(
            "open", [](const Block &self) { return self.open; }, "False while the panel is collapsed.")
        .def_prop_ro(
            "closed", [](const Block &self) { return self.closed; },
            "True in the frame in which the close button of a closable panel was pressed.")
        .def("__enter__",
             [](nb::handle_t<Block> self) {
                 enter(nb::cast<Block &>(self));
                 return nb::borrow<nb::object>(self);
             }, nb::sig("def __enter__(self) -> Block"))
        .def("__exit__", [](Block &self, const nb::args &) { leave(self); },
             nb::sig("def __exit__(self, *args: object) -> None"));

    ui.def("window", &window, "title"_a, nb::kw_only(), "placement"_a = "top_left", "size"_a = nb::none(),
           "closable"_a = false, "title_bar"_a = true,
           "A panel; widgets go into one:\n\n"
           "    with ui.window(\"Settings\"):\n"
           "        speed = ui.slider(\"Speed\", speed, 0.0, 5.0)\n\n"
           "It is as large as its contents unless it has a size (width, height). Panels with the same\n"
           "placement are stacked; the user can move them. A panel exists as long as it is called in each\n"
           "frame: stop doing so when block.closed says that the user closed it.");
    ui.def(
        "disabled",
        [](bool when) {
            Block block;
            block.begin = [when](UiFrame &, Block &) { ImGui::BeginDisabled(when); };
            block.end = &ImGui::EndDisabled;
            return block;
        },
        "when"_a = true, "Widgets in this block are gray and do nothing if when is True.");
    ui.def(
        "group",
        [](nb::handle key) {
            Block block;
            block.begin = [name = nb::cast<std::string>(nb::str(key))](UiFrame &, Block &) {
                ImGui::PushID(name.c_str());
                ImGui::BeginGroup();
            };
            block.end = +[] {
                ImGui::EndGroup();
                ImGui::PopID();
            };
            return block;
        },
        "key"_a,
        "Widgets in this block belong together: same_line() moves them as one, and their labels may be\n"
        "used again in a group with another key.");
}

void bindValues(nb::module_ &ui)
{
    ui.def("slider", &slider, "label"_a, "value"_a, "minimum"_a, "maximum"_a, nb::kw_only(), "digits"_a = nb::none(),
           "logarithmic"_a = false,
           nb::sig("def slider(label: str, value: T, minimum: float, maximum: float, *, digits: int | None = None, "
                   "logarithmic: bool = False) -> T"),
           "A number, or up to four in a row. Whole numbers if the value and both limits are. Ctrl+click to\n"
           "type one.");
    ui.def("number", &number, "label"_a, "value"_a, nb::kw_only(), "step"_a = nb::none(), "minimum"_a = nb::none(),
           "maximum"_a = nb::none(), "digits"_a = nb::none(),
           nb::sig("def number(label: str, value: T, *, step: float | None = None, minimum: float | None = None, "
                   "maximum: float | None = None, digits: int | None = None) -> T"),
           "A number without a range, or up to four in a row: drag it, or double-click to type one. step is\n"
           "the change for one pixel.");
    ui.def(
        "checkbox",
        [](const std::string &label, bool value) {
            auto &frame = panel();
            frame.changed = ImGui::Checkbox(label.c_str(), &value);
            return value;
        },
        "label"_a, "value"_a);
    ui.def("combo", &combo, "label"_a, "value"_a, "options"_a,
           nb::sig("def combo(label: str, value: T, options: collections.abc.Iterable[T]) -> T"),
           "One of several options in a list that opens. The options are any objects, shown as str(), or an\n"
           "enum class.");
    ui.def("radio", &radio, "label"_a, "value"_a, "options"_a,
           nb::sig("def radio(label: str, value: T, options: collections.abc.Iterable[T]) -> T"),
           "One of several options, all visible in a row.");
    ui.def("color", &color, "label"_a, "value"_a,
           nb::sig("def color(label: str, value: collections.abc.Sequence[float] | numpy.typing.NDArray) -> "
                   "tuple[float, ...] | numpy.typing.NDArray"),
           "A color of three or four numbers from 0 to 1.");
    ui.def("text_input", &textInput, "label"_a, "value"_a, nb::kw_only(), "hint"_a = "", "lines"_a = 1,
           "Text to edit; hint is shown while it is empty.");
}

void bindOthers(nb::module_ &ui)
{
    ui.def("text", &text, "value"_a, nb::kw_only(), "color"_a = nb::none(), "wrap"_a = false,
           "Show str(value). With wrap, lines end at the edge of a panel that has a size.");
    ui.def(
        "button",
        [](const std::string &label) {
            auto &frame = panel();
            return frame.changed = ImGui::Button(label.c_str());
        },
        "label"_a, "True in the frame in which the button was pressed.");
    ui.def(
        "section",
        [](const std::string &label, bool open) {
            panel();
            return ImGui::CollapsingHeader(label.c_str(), open ? ImGuiTreeNodeFlags_DefaultOpen : 0);
        },
        "label"_a, nb::kw_only(), "open"_a = false,
        "A heading that opens and closes: if ui.section(\"Light\"): ...\n\nopen is the state it starts with.");
    ui.def(
        "separator",
        [](const std::string &title) {
            panel();
            if (title.empty())
                ImGui::Separator();
            else
                ImGui::SeparatorText(title.c_str());
        },
        "title"_a = "", "A line, with a title in it if there is one.");
    ui.def("same_line", [] { panel(); ImGui::SameLine(); }, "Put the next widget beside the last one.");
    ui.def(
        "progress",
        [](float fraction, const std::optional<std::string> &label) {
            panel();
            ImGui::ProgressBar(fraction, ImVec2(-FLT_MIN, 0.0f), label ? label->c_str() : nullptr);
        },
        "fraction"_a, "text"_a = nb::none(), "A bar filled from 0 to 1, with the percentage or a text in it.");
    ui.def("plot_lines", &plotLines, "label"_a, "values"_a, nb::kw_only(), "minimum"_a = nb::none(),
           "maximum"_a = nb::none(), "height"_a = 80.0f, "text"_a = "",
           "A small curve of an array, scaled to its values unless there are limits.");
    ui.def(
        "tooltip",
        [](const std::string &content) {
            const bool changed = uiFrame().changed;
            panel().changed = changed; // of the widget it explains
            ImGui::SetItemTooltip("%s", content.c_str());
        },
        "text"_a, "Text shown while the mouse rests on the last widget.");
    ui.def("changed", [] { return uiFrame().changed; },
           "Whether the last widget was changed or pressed in this frame, for values that are expensive to set.");
    ui.def(
        "hovered",
        [] {
            uiFrame();
            return ImGui::IsItemHovered();
        },
        "Whether the mouse is on the last widget.");
    ui.def(
        "frame_rate",
        [] {
            uiFrame();
            return ImGui::GetIO().Framerate;
        },
        "Frames per second, the mean of the last 60.");

    // For tests: the last widget (left, top, right, bottom) in the window
    ui.def("_item_box", [] {
        uiFrame();
        const ImVec2 origin = ImGui::GetMainViewport()->Pos, low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
        return nb::make_tuple(low.x - origin.x, low.y - origin.y, high.x - origin.x, high.y - origin.y);
    });
}

} // namespace

// Input for the interface of a hidden window
void PySceneWindow::testUiMouse(double x, double y, bool pressed)
{
    auto &io = ImGui::GetIO();
    io.ConfigFlags &= ~ImGuiConfigFlags_ViewportsEnable; // with them, GLFW says which window the mouse is on
    const ImVec2 origin = ImGui::GetMainViewport()->Pos;
    io.AddMousePosEvent(origin.x + static_cast<float>(x), origin.y + static_cast<float>(y));
    io.AddMouseButtonEvent(0, pressed);
}

void bindUi(nb::module_ &m)
{
    nb::module_ ui = m.def_submodule("ui", "Panels with widgets, for on_ui() of a window.\n\n"
                                           "A widget gets the current value and returns the new one, the same if the "
                                           "user did not change it:\n\n"
                                           "    @window.on_ui\n"
                                           "    def panel():\n"
                                           "        with ui.window(\"Cube\"):\n"
                                           "            cube.visible = ui.checkbox(\"Visible\", cube.visible)\n\n"
                                           "What follows ## in a label is not shown: two widgets of a panel need "
                                           "different labels.");
    ui.attr("T") = nb::module_::import_("typing").attr("TypeVar")("T");
    bindBlocks(ui);
    bindValues(ui);
    bindOthers(ui);
}

} // namespace ivfpy
