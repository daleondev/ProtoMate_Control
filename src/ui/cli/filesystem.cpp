#include "filesystem.hpp"

#include "FileStream.hpp"
#include "Parser.hpp"
#include "runtime/libc/filesystem.hpp"

#include "pneumo/meta.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <filesystem>
#include <new>
#include <ostream>
#include <ranges>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <system_error>
#include <utility>
#include <utime.h>
#include <vector>

// These Newlib ABI functions operate on FileX descriptors and paths on both targets.
// NOLINTBEGIN(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _mkdir(const char*, mode_t);
extern "C" int _rmdir(const char*);
extern "C" int _unlink(const char*);
extern "C" int _rename(const char*, const char*);
extern "C" int _utime(const char*, const struct utimbuf*);
// NOLINTEND(bugprone-reserved-identifier,readability-identifier-naming)

namespace ui::cli::filesystem
{
    namespace commands
    {
        namespace
        {
            constexpr std::size_t COPY_BUFFER_SIZE{ 256U };
            using namespace pnm::meta::string::literals;
            namespace fs = std::filesystem;

            constexpr std::size_t MAXIMUM_WILDCARD_MATCHES{ 256U };

            namespace filex = runtime::filex;

            struct PatternComponent
            {
                std::string text;
                std::vector<std::uint8_t> wildcard_mask;
            };

            [[nodiscard]] auto filesystem_failure(std::string_view action, const fs::path& path, int error)
              -> std::unexpected<CallbackError>
            {
                return std::unexpected(CallbackError{
                  .message = std::string{ action } + " '" + path.generic_string() +
                             "': " + std::error_code{ error, std::generic_category() }.message(),
                  .exit_code = 1,
                });
            }

            [[nodiscard]] auto canonical_path(const fs::path& path) -> PathResult
            {
                std::array<char, filex::MAXIMUM_PATH> resolved{};
                if (const int error{ filex::weakly_canonical_path(path.c_str(), resolved) }; error != 0) {
                    return filesystem_failure("cannot resolve", path, error);
                }
                return fs::path{ resolved.data() };
            }

            [[nodiscard]] auto current_directory(bool physical = false) -> PathResult
            {
                std::array<char, filex::MAXIMUM_PATH> text{};
                if (const int error{ filex::current_path(text) }; error != 0) {
                    return filesystem_failure("cannot read working directory", ".", error);
                }
                fs::path directory{ text.data() };
                if (physical) {
                    return canonical_path(directory);
                }
                return directory;
            }

            // The argument name is used in diagnostics.
            // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
            [[nodiscard]] auto resolve_path(std::string_view value, std::string_view argument_name)
              -> PathResult
            {
                if (value.empty() || value.contains('\0')) {
                    return std::unexpected(CallbackError{
                      .message = std::string{ argument_name } + " must be a nonempty path without NUL bytes",
                      .exit_code = 2,
                    });
                }
                if (value == ".") {
                    return current_directory();
                }
                std::array<char, filex::MAXIMUM_PATH> normalized{};
                const fs::path path{ value };
                if (const int error{ filex::normalize_path(path.c_str(), normalized) }; error != 0) {
                    return filesystem_failure("cannot resolve", path, error);
                }
                return fs::path{ normalized.data() };
            }

            [[nodiscard]] auto is_directory(const filex::EntryInformation& entry) noexcept -> bool
            {
                constexpr std::uint32_t fat_directory{ 0x10U };
                return (entry.attributes & fat_directory) != 0U;
            }

            template<class Visitor>
            int visit_entries(const fs::path& path, Visitor visitor)
            {
                return filex::visit_directory(
                  path.c_str(),
                  [](void* context, std::string_view name, std::uint64_t size, bool directory) noexcept {
                    try {
                        return (*static_cast<Visitor*>(context))(name, size, directory);
                    } catch (const std::bad_alloc&) {
                        return ENOMEM;
                    }
                },
                  &visitor);
            }

            [[nodiscard]] auto wildcard_match(std::string_view value,
                                              const PatternComponent& pattern) noexcept -> bool
            {
                std::size_t value_index{};
                std::size_t pattern_index{};
                std::size_t star_index{ std::string_view::npos };
                std::size_t star_value_index{};

                while (value_index < value.size()) {
                    if (pattern_index < pattern.text.size() && pattern.wildcard_mask[pattern_index] == 0U &&
                        pattern.text[pattern_index] == value[value_index]) {
                        ++value_index;
                        ++pattern_index;
                        continue;
                    }
                    if (pattern_index < pattern.text.size() && pattern.wildcard_mask[pattern_index] != 0U) {
                        star_index = pattern_index++;
                        star_value_index = value_index;
                        continue;
                    }
                    if (star_index != std::string_view::npos) {
                        pattern_index = star_index + 1U;
                        value_index = ++star_value_index;
                        continue;
                    }
                    return false;
                }

                while (pattern_index < pattern.text.size() && pattern.wildcard_mask[pattern_index] != 0U) {
                    ++pattern_index;
                }
                return pattern_index == pattern.text.size();
            }

            auto split_pattern(std::string_view pattern, std::span<const std::uint8_t> wildcard_mask)
              -> std::vector<PatternComponent>
            {
                std::vector<PatternComponent> components{};
                for (std::size_t begin{}; begin < pattern.size();) {
                    while (begin < pattern.size() && (pattern[begin] == '/' || pattern[begin] == '\\')) {
                        ++begin;
                    }
                    if (begin == pattern.size()) {
                        break;
                    }

                    const std::size_t end{ pattern.find_first_of("/\\", begin) };
                    const std::size_t component_end{ end == std::string_view::npos ? pattern.size() : end };
                    components.push_back({
                      .text = std::string{ pattern.substr(begin, component_end - begin) },
                      .wildcard_mask =
                        std::vector<std::uint8_t>{ wildcard_mask.begin() + static_cast<std::ptrdiff_t>(begin),
                                                   wildcard_mask.begin() +
                                                     static_cast<std::ptrdiff_t>(component_end) },
                    });
                    begin = component_end;
                }

                return components;
            }
            auto match_component(const std::vector<fs::path>& candidates,
                                 const PatternComponent& component,
                                 std::string_view pattern)
              -> std::expected<std::vector<fs::path>, CallbackError>
            {
                std::vector<fs::path> matches{};
                for (const auto& candidate : candidates) {
                    int error{ visit_entries(candidate, [&](std::string_view name, std::uint64_t, bool) {
                        if ((!name.starts_with('.') || component.text.starts_with('.')) &&
                            wildcard_match(name, component)) {
                            if (matches.size() == MAXIMUM_WILDCARD_MATCHES) {
                                return E2BIG;
                            }
                            matches.push_back(candidate / name);
                        }
                        return 0;
                    }) };
                    if (error == EINVAL) {
                        // FileX reports FX_INVALID_PATH when the candidate is missing or is a file.
                        filex::EntryInformation info{};
                        const int lookup{ filex::information(candidate.c_str(), info) };
                        if (lookup != 0 || !is_directory(info)) {
                            error = lookup != 0 ? lookup : ENOTDIR;
                        }
                    }
                    if (error == E2BIG) {
                        return std::unexpected(CallbackError{
                          .message = "pattern '" + std::string{ pattern } + "' matched more than " +
                                     std::to_string(MAXIMUM_WILDCARD_MATCHES) + " paths",
                          .exit_code = 2,
                        });
                    }
                    if (error != 0 && error != ENOENT && error != ENOTDIR) {
                        return filesystem_failure("cannot expand wildcard in", candidate, error);
                    }
                }
                return matches;
            }
            auto display_matches(const std::vector<fs::path>& candidates,
                                 const fs::path& base,
                                 std::string_view pattern,
                                 bool absolute,
                                 bool require_directory) -> WildcardResult
            {
                std::vector<std::string> result{};
                for (const auto& candidate : candidates) {
                    auto resolved{ resolve_path(candidate.native(), "wildcard match") };
                    if (!resolved) {
                        return std::unexpected(resolved.error());
                    }
                    filex::EntryInformation entry{};
                    const int error{ filex::information(resolved->c_str(), entry) };
                    if (error == ENOENT || error == ENOTDIR) {
                        continue;
                    }
                    if (error != 0) {
                        return filesystem_failure("cannot inspect wildcard match", candidate, error);
                    }
                    if (!require_directory || is_directory(entry)) {
                        result.push_back(
                          (absolute ? *resolved : resolved->lexically_relative(base)).generic_string());
                    }
                }

                std::ranges::sort(result);
                const auto duplicates{ std::ranges::unique(result) };
                result.erase(duplicates.begin(), duplicates.end());
                if (result.empty()) {
                    result.emplace_back(pattern);
                }
                return result;
            }
            [[nodiscard]] auto expand_wildcards(std::string_view pattern,
                                                std::span<const std::uint8_t> wildcard_mask) -> WildcardResult
            {
                if (pattern.size() != wildcard_mask.size()) {
                    return std::unexpected(CallbackError{
                      .message = "invalid wildcard metadata",
                      .exit_code = 2,
                    });
                }

                const bool has_wildcard{ std::ranges::any_of(
                  wildcard_mask, [](std::uint8_t value) { return value != 0U; }) };
                if (!has_wildcard) {
                    return std::vector<std::string>{ std::string{ pattern } };
                }
                for (std::size_t index{}; index < pattern.size(); ++index) {
                    if (wildcard_mask[index] != 0U && pattern[index] != '*') {
                        return std::unexpected(CallbackError{
                          .message = "invalid wildcard metadata",
                          .exit_code = 2,
                        });
                    }
                }

                const bool absolute{ pattern.starts_with('/') || pattern.starts_with('\\') };
                const bool require_directory{ pattern.size() > 1U &&
                                              (pattern.ends_with('/') || pattern.ends_with('\\')) };
                const auto components{ split_pattern(pattern, wildcard_mask) };
                auto base{ resolve_path(absolute ? "/" : ".", "wildcard directory") };
                if (!base) {
                    return std::unexpected(base.error());
                }
                std::vector<fs::path> candidates{ *base };
                for (const auto& component : components) {
                    const bool component_has_wildcard{ std::ranges::any_of(
                      component.wildcard_mask, [](std::uint8_t value) { return value != 0U; }) };
                    if (!component_has_wildcard) {
                        for (auto& candidate : candidates) {
                            candidate /= component.text;
                        }
                        continue;
                    }

                    auto matches{ match_component(candidates, component, pattern) };
                    if (!matches) {
                        return std::unexpected(matches.error());
                    }
                    candidates = std::move(*matches);
                    if (candidates.empty()) {
                        break;
                    }
                }

                return display_matches(candidates, *base, pattern, absolute, require_directory);
            }

            struct DirectoryEntry
            {
                std::string name;
                std::uint64_t size{};
                bool directory{};
            };

            void print_entry(const DirectoryEntry& entry, bool long_format, std::ostream& output)
            {
                if (long_format) {
                    output << (entry.directory ? 'd' : '-') << ' ' << (entry.directory ? 0U : entry.size)
                           << '\t';
                }
                output << entry.name;
            }

            [[nodiscard]] auto list_path(const fs::path& path,
                                         bool include_hidden,
                                         bool long_format,
                                         bool one_per_line,
                                         bool print_heading,
                                         std::ostream& output) -> CallbackResult
            {
                filex::EntryInformation info{};
                if (const int error{ filex::information(path.c_str(), info) }; error != 0) {
                    return filesystem_failure("cannot access", path, error);
                }
                if (!is_directory(info)) {
                    print_entry({ .name = path.filename().string(), .size = info.size, .directory = false },
                                long_format,
                                output);
                    output << '\n';
                    return 0;
                }
                if (print_heading) {
                    output << path.generic_string() << ":\n";
                }
                std::vector<DirectoryEntry> entries{};
                const int error{ visit_entries(
                  path, [&](std::string_view name, std::uint64_t size, bool directory) {
                    if (include_hidden || !name.starts_with('.')) {
                        entries.push_back(
                          { .name = std::string{ name }, .size = size, .directory = directory });
                    }
                    return 0;
                }) };
                if (error != 0) {
                    return filesystem_failure("cannot list", path, error);
                }
                std::ranges::sort(entries, {}, &DirectoryEntry::name);
                for (std::size_t index{}; index < entries.size(); ++index) {
                    print_entry(entries[index], long_format, output);
                    output << (one_per_line || index + 1U == entries.size() ? '\n' : ' ');
                }
                return 0;
            }

            [[nodiscard]] auto touch_path(const fs::path& path, bool no_create) -> CallbackResult
            {
                filex::EntryInformation info{};
                const int error{ filex::information(path.c_str(), info) };
                if (error == 0) {
                    if (is_directory(info)) {
                        return filesystem_failure("cannot touch", path, EISDIR);
                    }
                    if (_utime(path.c_str(), nullptr) < 0) {
                        return filesystem_failure("cannot update", path, errno);
                    }
                    return 0;
                }
                if (error != ENOENT) {
                    return filesystem_failure("cannot inspect", path, error);
                }
                if (no_create) {
                    return 0;
                }
                OutputFile file{ path, true };
                if (!file.isOpen()) {
                    return filesystem_failure("cannot create", path, errno);
                }
                file.close();
                if (!file) {
                    return filesystem_failure("cannot close", path, errno);
                }
                return 0;
            }

            [[nodiscard]] auto ensure_directory(const fs::path& path, bool allow_existing) -> CallbackResult
            {
                if (_mkdir(path.c_str(), S_IRWXU) == 0) {
                    return 0;
                }
                int error{ errno };
                if (allow_existing && error == EEXIST) {
                    filex::EntryInformation info{};
                    error = filex::information(path.c_str(), info);
                    if (error == 0) {
                        if (is_directory(info)) {
                            return 0;
                        }
                        error = ENOTDIR;
                    }
                }
                return filesystem_failure("cannot create directory", path, error);
            }

            [[nodiscard]] auto create_directory_path(const fs::path& path, bool parents) -> CallbackResult
            {
                if (!parents) {
                    return ensure_directory(path, false);
                }
                fs::path prefix{ path.root_path() };
                for (const auto& part : path.relative_path()) {
                    prefix /= part;
                    auto result{ ensure_directory(prefix, true) };
                    if (!result) {
                        return result;
                    }
                }
                return 0;
            }

            [[nodiscard]] auto remove_empty_directory(const fs::path& path) -> CallbackResult
            {
                if (_rmdir(path.c_str()) < 0) {
                    return filesystem_failure("cannot remove directory", path, errno);
                }
                return 0;
            }

            [[nodiscard]] auto copy_contents(InputFile& file, const fs::path& source, std::ostream& output)
              -> CallbackResult
            {
                std::array<char, COPY_BUFFER_SIZE> buffer{};
                while (file.read(buffer.data(), static_cast<std::streamsize>(buffer.size())) ||
                       file.gcount() > 0) {
                    output.write(buffer.data(), file.gcount());
                    if (!output) {
                        return callback_failure("cannot write file contents to command output");
                    }
                }
                if (file.bad()) {
                    return filesystem_failure("cannot read", source, errno);
                }
                return 0;
            }

            [[nodiscard]] auto print_file(const fs::path& path, std::ostream& output) -> CallbackResult
            {
                InputFile file{ path };
                if (!file.isOpen()) {
                    return filesystem_failure("cannot open", path, errno);
                }
                return copy_contents(file, path, output);
            }

            [[nodiscard]] auto copy_file(const fs::path& source, const fs::path& destination, bool overwrite)
              -> CallbackResult
            {
                InputFile input{ source };
                if (!input.isOpen()) {
                    return filesystem_failure("cannot open", source, errno);
                }
                OutputFile output{ destination, false, !overwrite };
                if (!output.isOpen()) {
                    return filesystem_failure("cannot open", destination, errno);
                }
                auto result{ copy_contents(input, source, output) };
                output.close();
                if (result && !output) {
                    return filesystem_failure("cannot finish copy to", destination, errno);
                }
                return result;
            }

            enum class TreeEntry : std::uint8_t
            {
                File,
                EnterDirectory,
                LeaveDirectory
            };

            // FileX owns one enumeration cursor per volume. Collect the children and release it
            // before performing any other filesystem operation or descending into a child.
            template<class Visitor>
            auto walk_tree(const fs::path& root, Visitor visit) -> CallbackResult
            {
                struct Item
                {
                    fs::path path;
                    TreeEntry type{};
                };
                std::vector<Item> pending{ { root, TreeEntry::EnterDirectory } };
                while (!pending.empty()) {
                    auto item{ std::move(pending.back()) };
                    pending.pop_back();
                    auto result{ visit(item.path, item.type) };
                    if (!result) {
                        return result;
                    }
                    if (item.type == TreeEntry::EnterDirectory) {
                        pending.push_back({ item.path, TreeEntry::LeaveDirectory });
                        const int error{ visit_entries(
                          item.path, [&](std::string_view name, std::uint64_t, bool child_directory) {
                            pending.push_back(
                              { item.path / name,
                                child_directory ? TreeEntry::EnterDirectory : TreeEntry::File });
                            return 0;
                        }) };
                        if (error != 0) {
                            return filesystem_failure("cannot list", item.path, error);
                        }
                    }
                }
                return 0;
            }

            // The virtual root and each immediate child are mount points.
            [[nodiscard]] bool is_mount(const fs::path& path)
            {
                return path.parent_path() == path.root_path();
            }

            [[nodiscard]] auto is_same_or_parent(const fs::path& parent, const fs::path& child) -> bool
            {
                return std::ranges::mismatch(parent, child).in1 == parent.end();
            }

            [[nodiscard]] auto check_removable_tree(const fs::path& path) -> CallbackResult
            {
                if (is_mount(path)) {
                    return filesystem_failure("cannot remove mounted volume", path, EBUSY);
                }
                auto cwd{ current_directory(true) };
                if (!cwd) {
                    return std::unexpected(cwd.error());
                }
                if (is_same_or_parent(path, *cwd)) {
                    return callback_failure("cannot remove the current working directory or its parent");
                }
                return 0;
            }

            [[nodiscard]] auto remove_path(const fs::path& path, bool recursive, bool force) -> CallbackResult
            {
                filex::EntryInformation info{};
                const int error{ filex::information(path.c_str(), info) };
                if (force && error == ENOENT) {
                    return 0;
                }
                if (error != 0) {
                    return filesystem_failure("cannot access", path, error);
                }
                if (!is_directory(info)) {
                    if (_unlink(path.c_str()) < 0) {
                        return filesystem_failure("cannot remove", path, errno);
                    }
                    return 0;
                }
                if (!recursive) {
                    return callback_failure("'" + path.generic_string() +
                                            "' is a directory; use --recursive");
                }
                auto actual{ canonical_path(path) };
                if (!actual) {
                    return std::unexpected(actual.error());
                }
                auto allowed{ check_removable_tree(*actual) };
                if (!allowed) {
                    return allowed;
                }
                return walk_tree(*actual, [](const fs::path& entry, TreeEntry type) -> CallbackResult {
                    if (type == TreeEntry::LeaveDirectory) {
                        return remove_empty_directory(entry);
                    }
                    if (type == TreeEntry::File && _unlink(entry.c_str()) < 0) {
                        return filesystem_failure("cannot remove", entry, errno);
                    }
                    return 0;
                });
            }
        }

        [[
            = "Print the current working directory."_fs,
            = Flag{ .name = "logical"_fs, .short_name = 'L', .description = "print the logical path"_fs },
            = Flag{ .name = "physical"_fs, .short_name = 'P', .description = "resolve symbolic links"_fs }
        ]] static auto pwd(const Arguments& args, std::ostream& output) -> CallbackResult
        {
            if (args.hasFlag("logical") && args.hasFlag("physical")) {
                return callback_failure("--logical and --physical are mutually exclusive", 2);
            }

            auto path{ current_directory(args.hasFlag("physical")) };
            if (!path) {
                return std::unexpected(path.error());
            }
            output << path->generic_string() << '\n';
            return 0;
        }

        [[
            = "Change the current working directory."_fs,
            = Arg{ .name = "directory"_fs, .description = "the new working directory"_fs }
        ]] static auto cd(const Arguments& args, std::ostream& /*unused*/) -> CallbackResult
        {
            auto path{ resolve_path(args.require("directory"), "directory") };
            if (!path) {
                return std::unexpected(path.error());
            }

            auto actual{ canonical_path(*path) };
            if (!actual) {
                return std::unexpected(actual.error());
            }
            if (const int error{ filex::set_current_path(actual->c_str()) }; error != 0) {
                return filesystem_failure("cannot change directory to", *path, error);
            }
            return 0;
        }

        [[
            = "List a file or directory (the current directory by default)."_fs,
            = Arg{ .name = "path"_fs,
                   .description = "files or directories to list"_fs,
                   .optional = true,
                   .variadic = true },
            = Flag{ .name = "all"_fs, .short_name = 'a', .description = "include hidden entries"_fs },
            = Flag{ .name = "long"_fs, .short_name = 'l', .description = "use a long listing format"_fs },
            = Flag{ .name = "one"_fs, .short_name = '1', .description = "print one entry per line"_fs }
        ]] static auto ls(const Arguments& args, std::ostream& output) -> CallbackResult
        {
            const bool long_format{ args.hasFlag("long") };
            const bool one_per_line{ long_format || args.hasFlag("one") };
            if (args.empty()) {
                auto directory{ current_directory() };
                if (!directory) {
                    return std::unexpected(directory.error());
                }
                return list_path(*directory, args.hasFlag("all"), long_format, one_per_line, false, output);
            }

            for (std::size_t index{}; index < args.size(); ++index) {
                auto resolved{ resolve_path(args.at(index), "path") };
                if (!resolved) {
                    return std::unexpected(resolved.error());
                }
                auto result{ list_path(
                  *resolved, args.hasFlag("all"), long_format, one_per_line, args.size() > 1U, output) };
                if (!result) {
                    return result;
                }
            }
            return 0;
        }

        [[
            = "Create a file or update its modification time."_fs,
            = Arg{ .name = "file"_fs, .description = "files to create or update"_fs, .variadic = true },
            = Flag{ .name = "no-create"_fs,
                    .short_name = 'c',
                    .description = "do not create a missing file"_fs }
        ]] static auto touch(const Arguments& args, std::ostream& /*unused*/) -> CallbackResult
        {
            for (std::size_t index{}; index < args.size(); ++index) {
                auto path{ resolve_path(args.at(index), "file") };
                if (!path) {
                    return std::unexpected(path.error());
                }
                auto result{ touch_path(*path, args.hasFlag("no-create")) };
                if (!result) {
                    return result;
                }
            }
            return 0;
        }

        [[
            = "Create a directory."_fs,
            = Arg{ .name = "directory"_fs, .description = "directories to create"_fs, .variadic = true },
            = Flag{ .name = "parents"_fs,
                    .short_name = 'p',
                    .description = "create missing parent directories"_fs }
        ]] static auto mkdir(const Arguments& args, std::ostream& /*unused*/) -> CallbackResult
        {
            for (std::size_t index{}; index < args.size(); ++index) {
                auto path{ resolve_path(args.at(index), "directory") };
                if (!path) {
                    return std::unexpected(path.error());
                }
                auto result{ create_directory_path(*path, args.hasFlag("parents")) };
                if (!result) {
                    return result;
                }
            }
            return 0;
        }

        [[
            = "Remove an empty directory."_fs,
            = Arg{ .name = "directory"_fs, .description = "empty directories to remove"_fs, .variadic = true }
        ]] static auto rmdir(const Arguments& args, std::ostream& /*unused*/) -> CallbackResult
        {
            for (std::size_t index{}; index < args.size(); ++index) {
                auto path{ resolve_path(args.at(index), "directory") };
                if (!path) {
                    return std::unexpected(path.error());
                }
                auto actual{ canonical_path(*path) };
                if (!actual) {
                    return std::unexpected(actual.error());
                }
                auto result{ remove_empty_directory(*actual) };
                if (!result) {
                    return result;
                }
            }
            return 0;
        }

        [[
            = "Remove a file or directory."_fs,
            = Arg{ .name = "path"_fs, .description = "files or directories to remove"_fs, .variadic = true },
            = Flag{ .name = "recursive"_fs,
                    .short_name = 'r',
                    .description = "remove directories recursively"_fs },
            = Flag{ .name = "force"_fs, .short_name = 'f', .description = "ignore a missing path"_fs }
        ]] static auto rm(const Arguments& args, std::ostream& /*unused*/) -> CallbackResult
        {
            for (std::size_t index{}; index < args.size(); ++index) {
                auto path{ resolve_path(args.at(index), "path") };
                if (!path) {
                    return std::unexpected(path.error());
                }
                auto result{ remove_path(*path, args.hasFlag("recursive"), args.hasFlag("force")) };
                if (!result) {
                    return result;
                }
            }
            return 0;
        }

        namespace
        {
            enum class Transfer : std::uint8_t
            {
                Copy,
                Move
            };

            auto copy_tree(const fs::path& source,
                           const fs::path& destination,
                           const filex::EntryInformation& info,
                           bool overwrite) -> CallbackResult
            {
                if (!is_directory(info)) {
                    return copy_file(source, destination, overwrite);
                }
                return walk_tree(source, [&](const fs::path& path, TreeEntry type) -> CallbackResult {
                    if (type == TreeEntry::LeaveDirectory) {
                        return 0;
                    }
                    const fs::path target{ path == source ? destination
                                                          : destination / path.lexically_relative(source) };
                    return type == TreeEntry::EnterDirectory ? ensure_directory(target, overwrite)
                                                             : copy_file(path, target, overwrite);
                });
            }

            auto move_path(const fs::path& source,
                           const fs::path& destination,
                           const filex::EntryInformation& info,
                           bool overwrite) -> CallbackResult
            {
                int error{};
                if (overwrite) {
                    if (_rename(source.c_str(), destination.c_str()) < 0) {
                        error = errno;
                    }
                }
                else {
                    error = filex::rename_if_absent(source.c_str(), destination.c_str());
                }
                if (error == 0) {
                    return 0;
                }
                if (error != EXDEV) {
                    return filesystem_failure("cannot move to", destination, error);
                }
                if (is_directory(info)) {
                    auto allowed{ check_removable_tree(source) };
                    if (!allowed) {
                        return allowed;
                    }
                }
                auto copied{ copy_tree(source, destination, info, overwrite) };
                if (!copied) {
                    return copied;
                }
                return remove_path(source, true, false);
            }

            auto transfer_source(const fs::path& source,
                                 const fs::path& destination,
                                 const Arguments& args,
                                 Transfer operation) -> CallbackResult
            {
                filex::EntryInformation source_info{};
                if (const int error{ filex::information(source.c_str(), source_info) }; error != 0) {
                    return filesystem_failure("cannot access", source, error);
                }
                const bool directory{ is_directory(source_info) };
                const bool moving{ operation == Transfer::Move };
                if (moving && is_mount(source)) {
                    return filesystem_failure("cannot move mounted volume", source, EBUSY);
                }
                if (source == destination) {
                    return moving ? CallbackResult{ 0 }
                                  : callback_failure("source and destination are the same path");
                }
                if (directory && is_same_or_parent(source, destination)) {
                    return callback_failure("destination is inside the source directory");
                }
                if (directory && !moving && is_same_or_parent(destination, source)) {
                    return callback_failure("cannot copy a directory over its parent");
                }
                filex::EntryInformation destination_info{};
                const int destination_error{ filex::information(destination.c_str(), destination_info) };
                if (destination_error != 0 && destination_error != ENOENT) {
                    return filesystem_failure("cannot inspect", destination, destination_error);
                }
                const bool overwrite{ args.hasFlag("force") };
                if (destination_error == 0 && !overwrite) {
                    return filesystem_failure("destination already exists", destination, EEXIST);
                }
                if (is_mount(destination)) {
                    return filesystem_failure("cannot overwrite a mounted volume", destination, EBUSY);
                }
                if (moving) {
                    return move_path(source, destination, source_info, overwrite);
                }
                if (directory && !args.hasFlag("recursive")) {
                    return callback_failure("'" + source.generic_string() +
                                            "' is a directory; use --recursive");
                }
                return copy_tree(source, destination, source_info, overwrite);
            }

            auto transfer_paths(const Arguments& args, Transfer operation) -> CallbackResult
            {
                auto destination{ resolve_path(args.require("destination"), "destination") };
                if (!destination) {
                    return std::unexpected(destination.error());
                }
                filex::EntryInformation info{};
                const int error{ filex::information(destination->c_str(), info) };
                if (error != 0 && error != ENOENT) {
                    return filesystem_failure("cannot inspect", *destination, error);
                }
                const bool into_directory{ error == 0 && is_directory(info) };
                const auto source_count{ args.size() - 1U };
                if (source_count > 1U && !into_directory) {
                    return filesystem_failure("invalid multi-source destination", *destination, ENOTDIR);
                }
                for (std::size_t index{}; index < source_count; ++index) {
                    auto source{ resolve_path(args.at(index), "source") };
                    if (!source) {
                        return std::unexpected(source.error());
                    }
                    auto actual{ canonical_path(*source) };
                    if (!actual) {
                        return std::unexpected(actual.error());
                    }
                    auto target{ canonical_path(into_directory ? *destination / actual->filename()
                                                               : *destination) };
                    if (!target) {
                        return std::unexpected(target.error());
                    }
                    auto result{ transfer_source(*actual, *target, args, operation) };
                    if (!result) {
                        return result;
                    }
                }
                return 0;
            }
        }

        [[
            = "Copy a file or directory."_fs,
            = Arg{ .name = "source"_fs, .description = "source paths"_fs, .variadic = true },
            = Arg{ .name = "destination"_fs, .description = "the destination path"_fs },
            = Flag{ .name = "recursive"_fs,
                    .short_name = 'r',
                    .description = "copy directories recursively"_fs },
            = Flag{ .name = "force"_fs, .short_name = 'f', .description = "overwrite existing files"_fs }
        ]] static auto cp(const Arguments& args, std::ostream& /*unused*/) -> CallbackResult
        {
            return transfer_paths(args, Transfer::Copy);
        }

        [[
            = "Move or rename a file or directory."_fs,
            = Arg{ .name = "source"_fs, .description = "source paths"_fs, .variadic = true },
            = Arg{ .name = "destination"_fs, .description = "the destination path"_fs },
            = Flag{ .name = "force"_fs,
                    .short_name = 'f',
                    .description = "replace an existing destination"_fs }
        ]] static auto mv(const Arguments& args, std::ostream& /*unused*/) -> CallbackResult
        {
            return transfer_paths(args, Transfer::Move);
        }

        [[
            = "Print a file's contents."_fs,
            = Arg{ .name = "file"_fs, .description = "files to print"_fs, .variadic = true }
        ]] static auto cat(const Arguments& args, std::ostream& output) -> CallbackResult
        {
            for (std::size_t index{}; index < args.size(); ++index) {
                auto path{ resolve_path(args.at(index), "file") };
                if (!path) {
                    return std::unexpected(path.error());
                }
                auto result{ print_file(*path, output) };
                if (!result) {
                    return result;
                }
            }
            return 0;
        }
    }

    auto resolve_path(std::string_view value, std::string_view argument_name) -> PathResult
    {
        return commands::resolve_path(value, argument_name);
    }

    auto expand_wildcards(std::string_view pattern, std::span<const std::uint8_t> wildcard_mask)
      -> WildcardResult
    {
        return commands::expand_wildcards(pattern, wildcard_mask);
    }

    void setup(Parser& parser)
    {
        parser.registerModule(Parser::Module::Filesystem,
                              [&parser] { register_commands<^^commands>(parser); });
    }
}
