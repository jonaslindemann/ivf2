#pragma once
// Internal: text of the last GLFW error, for error messages.

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <string>

namespace ivfui::detail {

// ": <description>", or "" if GLFW has none (Emscripten's GLFW has no glfwGetError())
inline std::string glfwErrorSuffix()
{
#ifndef __EMSCRIPTEN__
    const char *description = nullptr;
    glfwGetError(&description);
    if (description != nullptr)
        return std::string(": ") + description;
#endif
    return {};
}

} // namespace ivfui::detail
