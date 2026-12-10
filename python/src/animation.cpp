// Easing curves. The timers and tweens that use them are in python/ivf2/_animation.py.

#include "bindings.h"

#include <ivf/tween.h>

#include <algorithm>
#include <cctype>

using namespace ivfpy;

void bindAnimation(nb::module_ &m)
{
    nb::enum_<ivf::Easing> easing(m, "Easing", "How a change speeds up and slows down.");
    for (int i = 0; i < ivf::EasingCount; ++i)
    {
        const auto value = static_cast<ivf::Easing>(i);
        std::string name; // CubicInOut -> CUBIC_IN_OUT
        for (const char c : std::string_view(ivf::easingName(value)))
        {
            if (std::isupper(static_cast<unsigned char>(c)) && !name.empty())
                name += '_';
            name += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        easing.value(name.c_str(), value);
    }
    m.def(
        "ease",
        [](const EnumArg<ivf::Easing> &curve, float t) {
            return ivf::detail::applyEasing(enumValue<ivf::Easing>(curve), std::clamp(t, 0.0f, 1.0f));
        },
        "easing"_a, "t"_a, "The height of an easing curve at t from 0 to 1.");
}
