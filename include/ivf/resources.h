#pragma once
/**
 * @file resources.h
 * @brief Where runtime files (fonts, shaders) are found: the resource path.
 *
 * Fonts and shader files are named relative to the working directory, e.g.
 * "fonts/Gidole-Regular.ttf". A program started from another directory, or a library inside a
 * package, sets the directory that contains them:
 *
 * @code
 * ivf::setResourcePath("/usr/share/myapp");   // holds fonts/, shaders/
 * @endcode
 *
 * Files in the working directory are still preferred.
 */

#include <string>

namespace ivf {

/**
 * @brief Set the directory searched for runtime files that are not found as given.
 *
 * Used by FontManager::loadFace() (also for the default font) and
 * ShaderManager::compileProgramFromFiles(). Set it before windows are created.
 * @param path Directory, or "" for none (the default).
 */
void setResourcePath(const std::string &path);

/** @brief The directory set with setResourcePath(), "" if none. */
[[nodiscard]] std::string resourcePath();

/**
 * @brief Find a runtime file.
 * @return @p filename if it exists or is absolute, else the file below resourcePath() if it
 *         exists there, else @p filename unchanged (for error messages).
 */
[[nodiscard]] std::string findResource(const std::string &filename);

} // namespace ivf
