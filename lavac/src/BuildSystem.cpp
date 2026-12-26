
#include "BuildSystem.hpp"

#include "EmbeddedGame.hpp"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include <cerrno>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

BuildSystem::BuildSystem(const Project& project)
    : m_project(project)
{
}

bool BuildSystem::runProcess(
    const std::vector<std::string>& arguments
) const
{
    if (arguments.empty())
        return false;

    std::cout << "[LAVAC] Running:";

    for (const auto& argument : arguments)
        std::cout << " " << argument;

    std::cout << '\n';

    const pid_t pid = fork();

    if (pid < 0)
        throw std::runtime_error("Failed to create build process");

    if (pid == 0)
    {
        std::vector<char*> argv;
        argv.reserve(arguments.size() + 1);

        for (const auto& argument : arguments)
            argv.push_back(const_cast<char*>(argument.c_str()));

        argv.push_back(nullptr);

        execvp(argv[0], argv.data());
        _exit(127);
    }

    int status = 0;

    while (waitpid(pid, &status, 0) < 0)
    {
        if (errno == EINTR)
            continue;

        throw std::runtime_error("Failed to wait for build process");
    }

    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return false;

    return true;
}

void BuildSystem::configure()
{
    namespace fs = std::filesystem;

    fs::create_directories(m_project.buildDirectory());

    std::vector<std::string> arguments = {
        "cmake",
        "-S", m_project.sourceDirectory().string(),
        "-B", m_project.buildDirectory().string()
    };

    if (!m_project.generator().empty())
    {
        arguments.push_back("-G");
        arguments.push_back(m_project.generator());
    }

    arguments.push_back(
        "-DCMAKE_BUILD_TYPE=" + m_project.buildType()
    );

    const auto& options = m_project.cmakeOptions();

    arguments.insert(
        arguments.end(),
        options.begin(),
        options.end()
    );

    bool hasEngineLocation = false;

    for (const auto& option : options)
    {
        if (option.rfind("-DCMAKE_PREFIX_PATH=", 0) == 0 ||
            option.rfind("-DLavaEngine_DIR=", 0) == 0)
        {
            hasEngineLocation = true;
            break;
        }
    }

    if (!hasEngineLocation)
    {
        std::error_code ec;
        const fs::path selfPath = fs::read_symlink("/proc/self/exe", ec);

        if (!ec && !selfPath.empty())
        {
            const fs::path prefix = selfPath.parent_path().parent_path();

            if (fs::is_regular_file(
                    prefix / "lib" / "cmake" / "LavaEngine" /
                    "LavaEngineConfig.cmake"
                ))
            {
                arguments.push_back(
                    "-DCMAKE_PREFIX_PATH=" + prefix.string()
                );
            }
        }
    }

    std::cout << "[LAVAC] Configuring " << m_project.name() << "...\n";

    if (!runProcess(arguments))
        throw std::runtime_error("CMake configuration failed");
}

void BuildSystem::build()
{
    std::vector<std::string> arguments = {
        "cmake",
        "--build",
        m_project.buildDirectory().string(),
        "--target",
        m_project.target()
    };

    if (m_project.jobs() > 0)
    {
        arguments.push_back("--parallel");
        arguments.push_back(std::to_string(m_project.jobs()));
    }

    arguments.push_back("--config");
    arguments.push_back(m_project.buildType());

    std::cout << "[LAVAC] Building " << m_project.name() << "...\n";

    if (!runProcess(arguments))
        throw std::runtime_error("CMake build failed");
}

void BuildSystem::compile()
{
    configure();
    build();

    if (!std::filesystem::is_regular_file(m_project.libraryPath()))
    {
        throw std::runtime_error(
            "Build succeeded, but the configured game library was not found: " +
            m_project.libraryPath().string()
        );
    }

    std::cout << "[LAVAC] Compilation complete.\n";
}

void BuildSystem::buildExecutable()
{
    namespace fs = std::filesystem;

    const fs::path outputPath = m_project.executablePath();

    if (outputPath.empty())
        throw std::runtime_error("Missing runtime.executable");

    std::error_code ec;
    const fs::path selfPath = fs::read_symlink("/proc/self/exe", ec);

    if (ec || selfPath.empty())
        throw std::runtime_error(
            "Failed to locate the lavac executable: " + ec.message()
        );

    if (
        fs::weakly_canonical(selfPath, ec) ==
        fs::weakly_canonical(outputPath, ec)
    )
    {
        throw std::runtime_error(
            "runtime.executable must not overwrite lavac itself"
        );
    }

    if (!outputPath.parent_path().empty())
        fs::create_directories(outputPath.parent_path());

    const std::string suffix =
        ".lavac-" + std::to_string(static_cast<long long>(getpid()));

    const fs::path payloadPath =
        fs::temp_directory_path() / ("lavac_payload" + suffix + ".bin");

    fs::path temporaryOutput = outputPath;
    temporaryOutput += suffix;

    auto cleanup = [&]()
    {
        std::error_code cleanupError;
        fs::remove(temporaryOutput, cleanupError);
        fs::remove(payloadPath, cleanupError);
    };

    try
    {
        fs::remove(temporaryOutput, ec);
        lavac::embedded::createPayload(m_project, payloadPath);

        const std::vector<std::string> arguments = {
            "objcopy",
            "--add-section",
            ".lava_payload=" + payloadPath.string(),
            "--set-section-flags",
            ".lava_payload=contents,readonly,data",
            selfPath.string(),
            temporaryOutput.string()
        };

        std::cout << "[LAVAC] Packaging " << outputPath << "...\n";

        if (!runProcess(arguments))
            throw std::runtime_error(
                "objcopy failed while embedding the game payload"
            );

        fs::rename(temporaryOutput, outputPath);
        fs::permissions(
            outputPath,
            fs::status(selfPath).permissions(),
            fs::perm_options::replace
        );
    }
    catch (...)
    {
        cleanup();
        throw;
    }

    cleanup();

    std::cout
        << "[LAVAC] Standalone executable created: "
        << outputPath << '\n';
}
