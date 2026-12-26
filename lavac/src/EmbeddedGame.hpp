#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

class Project;

namespace lavac::embedded
{
    void createPayload(
        const Project& project,
        const std::filesystem::path& outputPath
    );

    std::optional<std::vector<std::uint8_t>> readOwnPayload();

    int run(const std::vector<std::uint8_t>& payload);
}
