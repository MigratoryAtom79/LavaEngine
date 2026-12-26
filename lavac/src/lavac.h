
#pragma once

#include <chrono>
#include <cstdint>
#include <dlfcn.h>
#include <filesystem>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

#include "LavaEngine/Application.hpp"
#include "../external/toml.hpp"

using EngineFunction = void (*)(LavaEngine::Application&);

class UserGame
{
public:
    explicit UserGame(
        const std::filesystem::path& gameLibPath,
        std::string entryPoint = "lavaEngineMain"
    )
        : m_libraryPath(std::filesystem::absolute(gameLibPath).lexically_normal()),
          m_buildPath(m_libraryPath.parent_path()),
          m_entryPoint(std::move(entryPoint))
        {
            loadLibrary();
        }

    ~UserGame()
    {
        unload();
    }

    void setReloadHooks(
        std::function<void()> before,
        std::function<void()> after
    )
    {
        m_beforeReload = std::move(before);
        m_afterReload = std::move(after);
    }

    void clearReloadHooks()
    {
        m_beforeReload = nullptr;
        m_afterReload = nullptr;
    }

    void loadLibrary()
    {
        namespace fs = std::filesystem;

        if (!fs::exists(m_libraryPath))
        {
            throw std::runtime_error(
                "Game library does not exist: " + m_libraryPath.string()
            );
        }

        if (!waitForStableFile(m_libraryPath))
        {
            throw std::runtime_error(
                "Timed out waiting for game library: " + m_libraryPath.string()
            );
        }

        fs::create_directories(m_buildPath);

        m_runtimePath = m_buildPath /
            (".lavac_game_" + std::to_string(m_generation++) + ".so");

        fs::copy_file(
            m_libraryPath,
            m_runtimePath,
            fs::copy_options::overwrite_existing
        );

        m_library = dlopen(
            m_runtimePath.c_str(),
            RTLD_NOW | RTLD_LOCAL
        );

        if (!m_library)
        {
            const char* error = dlerror();
            removeRuntimeLibrary();

            throw std::runtime_error(
                error ? error : "Failed to load game library"
            );
        }

        dlerror();

        m_main = reinterpret_cast<EngineFunction>(
            dlsym(m_library, m_entryPoint.c_str())
        );

        const char* error = dlerror();

        if (error || !m_main)
        {
            dlclose(m_library);
            m_library = nullptr;
            m_main = nullptr;

            removeRuntimeLibrary();

            throw std::runtime_error(
                error ? error : "Failed to find lavaEngineMain"
            );
        }

        m_lastWriteTime = fs::last_write_time(m_libraryPath);
    }

    void load()
    {
        if (!m_main)
            throw std::runtime_error("Game library is not loaded");

        m_main(m_engine);
    }

    void reload()
    {
        std::cerr << "[LAVAC] Reloading...\n";

        if (m_beforeReload)
            m_beforeReload();

        m_engine.unloadGame();
        closeLibrary();

        loadLibrary();
        load();

        if (m_afterReload)
            m_afterReload();

        std::cerr << "[LAVAC] Reload complete.\n";
    }

    static bool waitForStableFile(
        const std::filesystem::path& path,
        std::chrono::milliseconds timeout = std::chrono::seconds(3)
    )
    {
        namespace fs = std::filesystem;

        const auto deadline = std::chrono::steady_clock::now() + timeout;

        while (std::chrono::steady_clock::now() < deadline)
        {
            std::error_code ec;

            if (!fs::exists(path, ec))
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }

            const auto firstSize = fs::file_size(path, ec);

            if (ec || firstSize == 0)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(100));

            const auto secondSize = fs::file_size(path, ec);

            if (!ec && firstSize == secondSize && secondSize > 0)
                return true;
        }

        return false;
    }

    bool changed() const
    {
        std::error_code ec;

        const auto current = std::filesystem::last_write_time(
            m_libraryPath,
            ec
        );

        return !ec && current != m_lastWriteTime;
    }

    void run()
    {
        while (true)
        {
            const auto frameStart = std::chrono::steady_clock::now();

            if (step())
                break;

            m_engine.waitForNextFrame(frameStart);
        }
    }

    int step()
    {
        if (changed())
        {
            std::cerr << "[LAVAC] Changes detected.\n";

            if (waitForStableFile(m_libraryPath))
            {
                try
                {
                    reload();
                }
                catch (const std::exception& e)
                {
                    std::cerr << "[LAVAC] Reload failed: "
                              << e.what() << '\n';
                }
            }
        }

        return m_engine.step();
    }

    void unload()
    {
        if (m_library && m_beforeReload)
            m_beforeReload();

        if (m_library)
            m_engine.unloadGame();

        closeLibrary();
    }

    [[nodiscard]] LavaEngine::Application& application()
    {
        return m_engine;
    }

private:
    void closeLibrary()
    {
        if (m_library)
        {
            dlclose(m_library);
            m_library = nullptr;
        }

        m_main = nullptr;
        removeRuntimeLibrary();
    }

    void removeRuntimeLibrary()
    {
        if (m_runtimePath.empty())
            return;

        std::error_code ec;
        std::filesystem::remove(m_runtimePath, ec);

        if (ec)
        {
            std::cerr << "[LAVAC] Failed to remove runtime library: "
                      << m_runtimePath << ": " << ec.message() << '\n';
        }

        m_runtimePath.clear();
    }

    LavaEngine::Application m_engine;

    std::function<void()> m_beforeReload;
    std::function<void()> m_afterReload;

    void* m_library = nullptr;
    EngineFunction m_main = nullptr;

    std::filesystem::path m_libraryPath;
    std::filesystem::path m_runtimePath;
    std::filesystem::path m_buildPath;
    std::filesystem::path m_entryPoint;

    std::filesystem::file_time_type m_lastWriteTime{};

    uint64_t m_generation = 0;
};
