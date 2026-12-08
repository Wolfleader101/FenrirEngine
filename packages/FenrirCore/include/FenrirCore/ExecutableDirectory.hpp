#pragma once

#include <filesystem>

namespace Fenrir
{
    /**
     * @brief The directory the running executable is in, or the working directory when the platform cannot say. The
     * default asset root, the scripting bridge and a demo's script assembly are found beside it.
     */
    [[nodiscard]] std::filesystem::path ExecutableDirectory();
} // namespace Fenrir
