
#include "Project.hpp"

#include <algorithm>
#include <stdexcept>

#include "../external/toml.hpp"

namespace
{
    std::string getString(
        const toml::table& table,
        const std::string& key,
        const std::string& fallback
    )
    {
        const auto value = table[key].value<std::string>();
        return value.value_or(fallback);
    }

    int getInteger(
        const toml::table& table,
        const std::string& key,
        int fallback
    )
    {
        const auto value = table[key].value<int64_t>();

        if (!value)
            return fallback;

        if (*value < 0 || *value > 1024)
            throw std::runtime_error(
                "Invalid integer value for '" + key + "'"
            );

        return static_cast<int>(*value);
    }

    std::string optionValue(const toml::node& node)
    {
        if (const auto value = node.value<std::string>())
            return *value;

        if (const auto value = node.value<bool>())
            return *value ? "ON" : "OFF";

        if (const auto value = node.value<int64_t>())
            return std::to_string(*value);

        if (const auto value = node.value<double>())
            return std::to_string(*value);

        throw std::runtime_error(
            "Unsupported value in [cmake.options]"
        );
    }

    std::vector<std::string> getStringArray(
        const toml::table& table,
        const std::string& key
    )
    {
        const auto* array = table[key].as_array();

        if (!array)
            return {};

        std::vector<std::string> result;
        result.reserve(array->size());

        for (const auto& node : *array)
        {
            const auto value = node.value<std::string>();

            if (!value)
                throw std::runtime_error(
                    "Invalid value in [runtime] " + key
                );

            result.push_back(*value);
        }

        return result;
    }

    std::filesystem::path resolvePath(
        const std::filesystem::path& root,
        const std::string& path
    )
    {
        std::filesystem::path result(path);

        if (result.is_relative())
            result = root / result;

        return result.lexically_normal();
    }
}

Project::Project(const std::filesystem::path& directory)
{
    namespace fs = std::filesystem;

    m_root = fs::absolute(directory).lexically_normal();

    if (!fs::is_directory(m_root))
        throw std::runtime_error(
            "Project directory does not exist: " + m_root.string()
        );

    const fs::path configPath = m_root / "lavac.toml";

    if (!fs::exists(configPath))
        throw std::runtime_error(
            "Missing lavac.toml: " + configPath.string()
        );

    const toml::table config = toml::parse_file(configPath.string());

    const auto* project = config["project"].as_table();
    const auto* cmake = config["cmake"].as_table();
    const auto* build = config["build"].as_table();
    const auto* runtime = config["runtime"].as_table();

    if (!project || !cmake || !build || !runtime)
        throw std::runtime_error(
            "lavac.toml requires [project], [cmake], [build], and [runtime]"
        );

    m_name = getString(*project, "name", "");
    m_version = getString(*project, "version", "0.1.0");

    m_generator = getString(*cmake, "generator", "");
    m_buildType = getString(*cmake, "build_type", "Release");

    m_target = getString(*build, "target", "");
    m_jobs = getInteger(*build, "jobs", 0);

    m_entryPoint = getString(
        *runtime,
        "entry",
        "lavaEngineMain"
    );

    const std::string source = getString(*cmake, "source", ".");
    const std::string buildPath = getString(*cmake, "build", "build");
    const std::string library = getString(*runtime, "library", "");
    const std::string executable = getString(*runtime, "executable", "");

    if (m_name.empty())
        throw std::runtime_error("Missing project.name");

    if (m_target.empty())
        throw std::runtime_error("Missing build.target");

    if (library.empty())
        throw std::runtime_error("Missing runtime.library");

    if (m_entryPoint.empty())
        throw std::runtime_error("runtime.entry cannot be empty");

    if (m_buildType != "Debug" &&
        m_buildType != "Release" &&
        m_buildType != "RelWithDebInfo" &&
        m_buildType != "MinSizeRel")
    {
        throw std::runtime_error(
            "Invalid CMake build type: " + m_buildType
        );
    }

    m_sourceDirectory = resolvePath(m_root, source);
    m_buildDirectory = resolvePath(m_root, buildPath);
    m_libraryPath = resolvePath(m_root, library);

    if (!executable.empty())
        m_executablePath = resolvePath(m_root, executable);

    m_embedDirectories = getStringArray(*runtime, "embed_directories");

    if (!fs::is_directory(m_sourceDirectory))
        throw std::runtime_error(
            "CMake source directory does not exist: " +
            m_sourceDirectory.string()
        );

    if (const auto* options = config["cmake"]["options"].as_table())
    {
        for (const auto& [key, value] : *options)
        {
            m_cmakeOptions.push_back(
                "-D" + std::string(key.str()) + "=" + optionValue(value)
            );
        }
    }
}

const std::string& Project::name() const
{
    return m_name;
}

const std::string& Project::version() const
{
    return m_version;
}

const std::filesystem::path& Project::root() const
{
    return m_root;
}

const std::filesystem::path& Project::sourceDirectory() const
{
    return m_sourceDirectory;
}

const std::filesystem::path& Project::buildDirectory() const
{
    return m_buildDirectory;
}

const std::filesystem::path& Project::libraryPath() const
{
    return m_libraryPath;
}

const std::filesystem::path& Project::executablePath() const
{
    return m_executablePath;
}

const std::string& Project::generator() const
{
    return m_generator;
}

const std::string& Project::buildType() const
{
    return m_buildType;
}

const std::string& Project::target() const
{
    return m_target;
}

const std::string& Project::entryPoint() const
{
    return m_entryPoint;
}

int Project::jobs() const
{
    return m_jobs;
}

const std::vector<std::string>& Project::cmakeOptions() const
{
    return m_cmakeOptions;
}

const std::vector<std::string>& Project::embedDirectories() const
{
    return m_embedDirectories;
}
