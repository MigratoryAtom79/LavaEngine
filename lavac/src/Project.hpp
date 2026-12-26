
#pragma once

#include <filesystem>
#include <string>
#include <vector>

class Project
{
public:
    explicit Project(const std::filesystem::path& directory);

    [[nodiscard]] const std::string& name() const;
    [[nodiscard]] const std::string& version() const;

    [[nodiscard]] const std::filesystem::path& root() const;
    [[nodiscard]] const std::filesystem::path& sourceDirectory() const;
    [[nodiscard]] const std::filesystem::path& buildDirectory() const;
    [[nodiscard]] const std::filesystem::path& libraryPath() const;
    [[nodiscard]] const std::filesystem::path& executablePath() const;

    [[nodiscard]] const std::string& generator() const;
    [[nodiscard]] const std::string& buildType() const;
    [[nodiscard]] const std::string& target() const;
    [[nodiscard]] const std::string& entryPoint() const;

    [[nodiscard]] int jobs() const;

    [[nodiscard]] const std::vector<std::string>& cmakeOptions() const;
    [[nodiscard]] const std::vector<std::string>& embedDirectories() const;

private:
    std::filesystem::path m_root;
    std::filesystem::path m_sourceDirectory;
    std::filesystem::path m_buildDirectory;
    std::filesystem::path m_libraryPath;
    std::filesystem::path m_executablePath;

    std::string m_name;
    std::string m_version;

    std::string m_generator;
    std::string m_buildType;
    std::string m_target;
    std::string m_entryPoint;

    int m_jobs = 0;

    std::vector<std::string> m_cmakeOptions;
    std::vector<std::string> m_embedDirectories;
};
