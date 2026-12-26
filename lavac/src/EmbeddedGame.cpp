#include "EmbeddedGame.hpp"

#include "Project.hpp"
#include "lavac.h"

#include <elf.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace lavac::embedded
{
    namespace
    {
        namespace fs = std::filesystem;

        constexpr std::array<char, 8> kPayloadMagic = {
            'L', 'A', 'V', 'A', 'P', 'A', 'Y', '1'
        };

        constexpr std::string_view kPayloadSection = ".lava_payload";

        struct AssetFile
        {
            fs::path source;
            std::string archivedPath;
        };

        struct PayloadAsset
        {
            std::string path;
            std::span<const std::uint8_t> data;
        };

        struct ParsedPayload
        {
            std::string entryPoint;
            std::span<const std::uint8_t> library;
            std::vector<PayloadAsset> assets;
        };

        bool isSafeRelativePath(const fs::path& path)
        {
            if (path.empty() || path.is_absolute())
                return false;

            for (const auto& part : path)
            {
                if (part.empty() || part == "." || part == "..")
                    return false;
            }

            return true;
        }

        void writePod(std::ostream& stream, const auto& value)
        {
            stream.write(
                reinterpret_cast<const char*>(&value),
                static_cast<std::streamsize>(sizeof(value))
            );

            if (!stream)
                throw std::runtime_error("Failed to write embedded payload");
        }

        void writeString(std::ostream& stream, std::string_view value)
        {
            if (value.size() > UINT32_MAX)
                throw std::runtime_error("Embedded payload string is too large");

            writePod(stream, static_cast<std::uint32_t>(value.size()));

            if (!value.empty())
                stream.write(
                    value.data(),
                    static_cast<std::streamsize>(value.size())
                );

            if (!stream)
                throw std::runtime_error("Failed to write embedded payload");
        }

        std::vector<AssetFile> collectAssetFiles(const Project& project)
        {
            std::vector<AssetFile> result;

            for (const std::string& configured : project.embedDirectories())
            {
                if (configured.empty())
                    throw std::runtime_error(
                        "runtime.embed_directories contains an empty path"
                    );

                fs::path directory(configured);

                if (directory.is_relative())
                    directory = project.root() / directory;

                directory = directory.lexically_normal();

                if (!fs::exists(directory))
                    throw std::runtime_error(
                        "Embed directory does not exist: " +
                        directory.string()
                    );

                if (!fs::is_directory(directory))
                    throw std::runtime_error(
                        "Embed path is not a directory: " +
                        directory.string()
                    );

                std::error_code ec;
                fs::path base = fs::relative(directory, project.root(), ec);

                if (ec)
                    throw std::runtime_error(
                        "Failed to resolve embed directory " +
                        directory.string() + ": " + ec.message()
                    );

                for (const auto& part : base)
                {
                    if (part == "..")
                        throw std::runtime_error(
                            "Embed directory must be inside the project root: " +
                            directory.string()
                        );
                }

                for (const auto& entry :
                     fs::recursive_directory_iterator(
                         directory,
                         fs::directory_options::skip_permission_denied
                     ))
                {
                    if (!entry.is_regular_file())
                        continue;

                    fs::path relative = fs::relative(
                        entry.path(),
                        directory,
                        ec
                    );

                    if (ec || !isSafeRelativePath(relative))
                        throw std::runtime_error(
                            "Invalid embedded file path: " +
                            entry.path().string()
                        );

                    fs::path archived =
                        base.empty() || base == "."
                            ? relative
                            : base / relative;

                    if (!isSafeRelativePath(archived))
                        throw std::runtime_error(
                            "Invalid embedded archive path: " +
                            archived.string()
                        );

                    result.push_back({
                        entry.path(),
                        archived.generic_string()
                    });
                }
            }

            std::sort(
                result.begin(),
                result.end(),
                [](const AssetFile& lhs, const AssetFile& rhs)
                {
                    return lhs.archivedPath < rhs.archivedPath;
                }
            );

            return result;
        }

        std::optional<std::vector<std::uint8_t>> readSectionFromSelf(
            std::string_view name
        )
        {
#if defined(__linux__)
            std::ifstream file("/proc/self/exe", std::ios::binary);

            if (!file)
                return std::nullopt;

            Elf64_Ehdr header{};
            file.read(
                reinterpret_cast<char*>(&header),
                sizeof(header)
            );

            if (!file)
                return std::nullopt;

            if (
                std::memcmp(header.e_ident, ELFMAG, SELFMAG) != 0 ||
                header.e_ident[EI_CLASS] != ELFCLASS64
            )
            {
                return std::nullopt;
            }

            if (
                header.e_shoff == 0 ||
                header.e_shnum == 0 ||
                header.e_shstrndx >= header.e_shnum
            )
            {
                return std::nullopt;
            }

            std::vector<Elf64_Shdr> sections(header.e_shnum);
            file.seekg(static_cast<std::streamoff>(header.e_shoff));
            file.read(
                reinterpret_cast<char*>(sections.data()),
                static_cast<std::streamsize>(
                    sections.size() * sizeof(Elf64_Shdr)
                )
            );

            if (!file)
                throw std::runtime_error(
                    "Failed to read executable section headers"
                );

            const Elf64_Shdr& namesHeader =
                sections[header.e_shstrndx];

            std::vector<char> names(
                static_cast<std::size_t>(namesHeader.sh_size)
            );

            file.seekg(static_cast<std::streamoff>(namesHeader.sh_offset));
            file.read(
                names.data(),
                static_cast<std::streamsize>(names.size())
            );

            if (!file)
                throw std::runtime_error(
                    "Failed to read executable section names"
                );

            for (const Elf64_Shdr& section : sections)
            {
                if (section.sh_name >= names.size())
                    continue;

                const char* sectionName =
                    names.data() + section.sh_name;

                if (std::string_view(sectionName) != name)
                    continue;

                std::vector<std::uint8_t> data(
                    static_cast<std::size_t>(section.sh_size)
                );

                file.seekg(static_cast<std::streamoff>(section.sh_offset));

                if (!data.empty())
                    file.read(
                        reinterpret_cast<char*>(data.data()),
                        static_cast<std::streamsize>(data.size())
                    );

                if (!file)
                    throw std::runtime_error(
                        "Failed to read embedded payload section"
                    );

                return data;
            }
#else
            (void)name;
#endif
            return std::nullopt;
        }

        class Reader
        {
        public:
            explicit Reader(std::span<const std::uint8_t> data)
                : m_data(data)
            {
            }

            template<typename T>
            T readPod()
            {
                const auto bytes = readSpan(sizeof(T));
                T value{};
                std::memcpy(&value, bytes.data(), sizeof(T));
                return value;
            }

            std::span<const std::uint8_t> readSpan(std::size_t size)
            {
                if (size > m_data.size() - m_offset)
                    throw std::runtime_error(
                        "Embedded payload is truncated"
                    );

                const auto result = m_data.subspan(m_offset, size);
                m_offset += size;
                return result;
            }

            std::string_view readString()
            {
                const std::uint32_t size = readPod<std::uint32_t>();
                const auto bytes = readSpan(size);
                return {
                    reinterpret_cast<const char*>(bytes.data()),
                    bytes.size()
                };
            }

            [[nodiscard]] bool empty() const
            {
                return m_offset == m_data.size();
            }

        private:
            std::span<const std::uint8_t> m_data;
            std::size_t m_offset = 0;
        };

        ParsedPayload parsePayload(
            std::span<const std::uint8_t> bytes
        )
        {
            Reader reader(bytes);

            const auto magic = reader.readSpan(kPayloadMagic.size());

            if (
                !std::equal(
                    magic.begin(),
                    magic.end(),
                    reinterpret_cast<const std::uint8_t*>(
                        kPayloadMagic.data()
                    )
                )
            )
            {
                throw std::runtime_error(
                    "Embedded payload has an invalid header"
                );
            }

            ParsedPayload payload;
            payload.entryPoint = std::string(reader.readString());

            if (payload.entryPoint.empty())
                throw std::runtime_error(
                    "Embedded payload has no entry point"
                );

            const std::uint64_t librarySize =
                reader.readPod<std::uint64_t>();

            payload.library = reader.readSpan(
                static_cast<std::size_t>(librarySize)
            );

            if (payload.library.empty())
                throw std::runtime_error(
                    "Embedded payload has no game library"
                );

            const std::uint32_t assetCount =
                reader.readPod<std::uint32_t>();

            payload.assets.reserve(
                std::min<std::size_t>(
                    assetCount,
                    bytes.size() / 12
                )
            );

            for (std::uint32_t i = 0; i < assetCount; ++i)
            {
                std::string path(reader.readString());

                if (!isSafeRelativePath(fs::path(path)))
                    throw std::runtime_error(
                        "Embedded payload contains an unsafe path: " +
                        path
                    );

                const std::uint64_t size =
                    reader.readPod<std::uint64_t>();

                payload.assets.push_back({
                    std::move(path),
                    reader.readSpan(static_cast<std::size_t>(size))
                });
            }

            if (!reader.empty())
                throw std::runtime_error(
                    "Embedded payload has trailing data"
                );

            return payload;
        }

        class TemporaryDirectory
        {
        public:
            TemporaryDirectory()
        {
                std::error_code ec;
                m_previous = fs::current_path(ec);

                std::vector<fs::path> bases;

                if (const char* runtime = std::getenv("XDG_RUNTIME_DIR"))
                {
                    if (*runtime)
                        bases.emplace_back(runtime);
                }

                try
                {
                    const fs::path self = fs::read_symlink("/proc/self/exe");
                    bases.push_back(self.parent_path());
                }
                catch (const std::exception&)
                {
                }

                try
                {
                    bases.push_back(fs::temp_directory_path());
                }
                catch (const std::exception&)
                {
                }

                for (const fs::path& base : bases)
                {
                    if (!fs::is_directory(base, ec))
                        continue;

                    std::string pattern =
                        (base / "lavac-run-XXXXXX").string();

                    std::vector<char> buffer(
                        pattern.begin(),
                        pattern.end()
                    );
                    buffer.push_back('\0');

                    if (mkdtemp(buffer.data()))
                    {
                        m_path = buffer.data();
                        return;
                    }
                }

                throw std::runtime_error(
                    "Failed to create temporary runtime directory"
                );
            }

            ~TemporaryDirectory()
            {
                std::error_code ec;

                if (!m_previous.empty())
                    fs::current_path(m_previous, ec);

                fs::remove_all(m_path, ec);
            }

            TemporaryDirectory(const TemporaryDirectory&) = delete;
            TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

            [[nodiscard]] const fs::path& path() const
            {
                return m_path;
            }

        private:
            fs::path m_path;
            fs::path m_previous;
        };

        void writeFile(
            const fs::path& path,
            std::span<const std::uint8_t> data
        )
        {
            fs::create_directories(path.parent_path());

            std::ofstream file(
                path,
                std::ios::binary | std::ios::trunc
            );

            if (!file)
                throw std::runtime_error(
                    "Failed to create runtime file: " + path.string()
                );

            if (!data.empty())
                file.write(
                    reinterpret_cast<const char*>(data.data()),
                    static_cast<std::streamsize>(data.size())
                );

            if (!file)
                throw std::runtime_error(
                    "Failed to write runtime file: " + path.string()
                );
        }
    }

    void createPayload(
        const Project& project,
        const fs::path& outputPath
    )
    {
        const fs::path libraryPath = project.libraryPath();

        if (!fs::is_regular_file(libraryPath))
            throw std::runtime_error(
                "Game library does not exist: " + libraryPath.string()
            );

        const std::vector<AssetFile> assets = collectAssetFiles(project);

        if (assets.size() > UINT32_MAX)
            throw std::runtime_error("Too many embedded asset files");

        if (!outputPath.parent_path().empty())
            fs::create_directories(outputPath.parent_path());

        std::ofstream output(
            outputPath,
            std::ios::binary | std::ios::trunc
        );

        if (!output)
            throw std::runtime_error(
                "Failed to create payload file: " + outputPath.string()
            );

        output.write(
            kPayloadMagic.data(),
            static_cast<std::streamsize>(kPayloadMagic.size())
        );

        writeString(output, project.entryPoint());

        const std::uint64_t librarySize = fs::file_size(libraryPath);
        writePod(output, librarySize);

        {
            std::ifstream library(libraryPath, std::ios::binary);

            if (!library)
                throw std::runtime_error(
                    "Failed to open game library: " + libraryPath.string()
                );

            std::array<char, 64 * 1024> buffer{};

            while (library)
            {
                library.read(
                    buffer.data(),
                    static_cast<std::streamsize>(buffer.size())
                );

                const std::streamsize count = library.gcount();

                if (count > 0)
                    output.write(buffer.data(), count);
            }

            if (!library.eof())
                throw std::runtime_error(
                    "Failed to read game library: " + libraryPath.string()
                );
        }

        if (!output)
            throw std::runtime_error("Failed to write embedded game library");

        writePod(output, static_cast<std::uint32_t>(assets.size()));

        for (const AssetFile& asset : assets)
        {
            writeString(output, asset.archivedPath);

            const std::uint64_t size = fs::file_size(asset.source);
            writePod(output, size);

            std::ifstream file(asset.source, std::ios::binary);

            if (!file)
                throw std::runtime_error(
                    "Failed to open embedded asset: " +
                    asset.source.string()
                );

            std::array<char, 64 * 1024> buffer{};

            while (file)
            {
                file.read(
                    buffer.data(),
                    static_cast<std::streamsize>(buffer.size())
                );

                const std::streamsize count = file.gcount();

                if (count > 0)
                    output.write(buffer.data(), count);
            }

            if (!file.eof())
                throw std::runtime_error(
                    "Failed to read embedded asset: " +
                    asset.source.string()
                );
        }

        if (!output)
            throw std::runtime_error("Failed to write embedded payload");
    }

    std::optional<std::vector<std::uint8_t>> readOwnPayload()
    {
        return readSectionFromSelf(kPayloadSection);
    }

    int run(const std::vector<std::uint8_t>& payloadBytes)
    {
        const ParsedPayload payload = parsePayload(payloadBytes);
        TemporaryDirectory directory;

        const fs::path libraryPath = directory.path() / "game.so";
        writeFile(libraryPath, payload.library);
        fs::permissions(
            libraryPath,
            fs::perms::owner_all,
            fs::perm_options::replace
        );

        for (const PayloadAsset& asset : payload.assets)
        {
            writeFile(
                directory.path() / fs::path(asset.path),
                asset.data
            );
        }

        fs::current_path(directory.path());

        {
            UserGame game(libraryPath, payload.entryPoint);
            game.load();
            game.run();
            game.unload();
        }

        return 0;
    }
}
