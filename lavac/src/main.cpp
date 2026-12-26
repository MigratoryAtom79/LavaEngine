
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

#include "Project.hpp"
#include "BuildSystem.hpp"
#include "EmbeddedGame.hpp"
#include "lavac.h"
#include "../inspector/src/Inspector.h"

namespace fs = std::filesystem;

void init(const fs::path& directory)
{
    fs::path root = fs::absolute(directory).lexically_normal();

    if (fs::exists(root) && !fs::is_directory(root))
        throw std::runtime_error("Project path is not a directory.");

    std::string name = root.filename().string();

    if (name.empty())
        name = root.parent_path().filename().string();

    if (name.empty())
        throw std::runtime_error("Could not determine project name.");

    // Make the name safe for CMake target names.
    for (char& c : name)
    {
        const unsigned char value = static_cast<unsigned char>(c);

        if (!std::isalnum(value) && c != '_' && c != '-')
            c = '_';
    }

    if (!std::isalpha(static_cast<unsigned char>(name.front())) &&
        name.front() != '_')
    {
        name.insert(name.begin(), '_');
    }

    fs::create_directories(root);

    const std::vector<fs::path> directories = {
        root / "src",
        root / "assets",
        root / "assets/textures",
        root / "assets/models",
        root / "assets/shaders",
        root / "assets/audio",
        root / "config"
    };

    for (const auto& path : directories)
        fs::create_directories(path);

    struct TemplateFile
    {
        fs::path path;
        std::string content;
    };

    const std::vector<TemplateFile> files = {
        {
            root / "lavac.toml",
            "[project]\n"
            "name = \"" + name + "\"\n"
            "version = \"1.0.0\"\n"
            "\n"
            "[cmake]\n"
            "source = \".\"\n"
            "build = \"build\"\n"
            "generator = \"Ninja\"\n"
            "build_type = \"Release\"\n"
            "\n"
            "[cmake.options]\n"
            "BUILD_TESTING = false\n"
            "\n"
            "[build]\n"
            "target = \"" + name + "\"\n"
            "jobs = 0\n"
            "\n"
            "[runtime]\n"
            "library = \"build/lib" + name + ".so\"\n"
            "executable = \"build/" + name + "\"\n"
            "entry = \"lavaEngineMain\"\n"
        },
        {
            root / "CMakeLists.txt",
            "cmake_minimum_required(VERSION 3.25)\n"
            "\n"
            "project(" + name + " VERSION 1.0.0 LANGUAGES CXX)\n"
            "\n"
            "set(CMAKE_CXX_STANDARD 20)\n"
            "set(CMAKE_CXX_STANDARD_REQUIRED ON)\n"
            "set(CMAKE_CXX_EXTENSIONS OFF)\n"
            "\n"
            "find_package(LavaEngine CONFIG REQUIRED)\n"
            "\n"
            "add_library(${PROJECT_NAME} SHARED\n"
            "    src/main.cpp\n"
            ")\n"
            "\n"
            "target_link_libraries(${PROJECT_NAME} PRIVATE\n"
            "    LavaEngine::LavaEngine\n"
            ")\n"
            "\n"
            "set_target_properties(${PROJECT_NAME} PROPERTIES\n"
            "    LIBRARY_OUTPUT_DIRECTORY \"${CMAKE_BINARY_DIR}\"\n"
            ")\n"
        },
        {
            root / "src/main.cpp",
            "#include <LavaEngine/Application.hpp>\n"
            "\n"
            "void lavaEngineMain(LavaEngine::Application& app)\n"
            "{\n"
            "    // Initialize your game here.\n"
            "}\n"
        },
        {
            root / ".gitignore",
            "/build/\n"
            "*.so\n"
            "*.o\n"
        },
        {
            root / "README.md",
            "# " + name + "\n"
            "\n"
            "A game built with LavaEngine.\n"
            "\n"
            "## Build and run\n"
            "\n"
            "```bash\n"
            "lavac compile .\n"
            "lavac run .\n"
            "```\n"
        }
    };

    // Check all files before writing anything.
    for (const auto& file : files)
    {
        if (fs::exists(file.path))
        {
            throw std::runtime_error(
                "File already exists: " + file.path.string()
            );
        }
    }

    for (const auto& file : files)
    {
        std::ofstream output(file.path);

        if (!output)
        {
            throw std::runtime_error(
                "Could not create file: " + file.path.string()
            );
        }

        output << file.content;
    }

    std::cout
        << "[LAVAC] Created project " << name << '\n'
        << "[LAVAC] Location: " << root << '\n'
        << "\n"
        << "Next steps:\n"
        << "  cd " << root.string() << '\n'
        << "  lavac run .\n";
}

int main(int argc, char* argv[])
{
    try
    {
        if (
            const auto payload =
                lavac::embedded::readOwnPayload()
        )
        {
            return lavac::embedded::run(*payload);
        }

        if (argc < 2)
        {
            std::cerr
                << "Usage: lavac <compile|build|run|inspect|init> [project-directory/name]\n";
            return 1;
        }

        const std::string action = argv[1];

        if (action != "compile" &&
            action != "build" &&
            action != "run" &&
            action != "init" &&
            action != "inspect")
        {
            throw std::runtime_error(
                "Unknown command: " + action
            );
        }

        const std::filesystem::path projectDirectory =
                argc >= 3 ? argv[2] : ".";

        if (action == "init")
        {
            init(projectDirectory);
            return 0;
        }


        Project project(projectDirectory);

        std::cout
            << "[LAVAC] Project: "
            << project.name()
            << " v" << project.version()
            << '\n';

        BuildSystem buildSystem(project);
        buildSystem.compile();

        if (action == "compile")
            return 0;

        if (action == "build")
        {
            buildSystem.buildExecutable();
            return 0;
        }

        std::filesystem::current_path(project.root());

        UserGame game(
            project.libraryPath(),
            project.entryPoint()
        );

        game.load();

        if (action == "run")
        {
            std::cout << "[LAVAC] Starting game...\n";
            game.run();
        }
        else if (action == "inspect")
        {
            std::cout << "[LAVAC] Starting inspector...\n";

            LavaEngine::Inspector inspector(game);
            inspector.inspect();
        }

        game.unload();

        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << "[LAVAC] Error: " << e.what() << '\n';
        return 1;
    }
}
