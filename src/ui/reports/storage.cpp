#include "storage.hpp"

#include <cerrno>
#if PROTOMATE_REPORT_FILEX
#include "runtime/filesystem.hpp"
#include "ui/file_io.hpp"
#endif

namespace ui::reports::storage
{
#if PROTOMATE_REPORT_FILEX
    namespace fs = std::filesystem;

    int ensure_directory()
    {
        std::error_code error{};
        fs::create_directory(DIRECTORY, error);
        return error == std::errc::file_exists ? ENOTDIR : error.value();
    }

    auto read(const char* path, std::size_t limit) -> std::expected<std::string, int>
    {
        return read_text_file(path, limit);
    }

    int write(const char* path, std::string_view text, bool exclusive)
    {
        return write_text_file(path, text, exclusive);
    }

    int publish(const char* from, const char* to, bool replace)
    {
        if (!replace) {
            return runtime::filesystem::rename_if_absent(from, to);
        }
        std::error_code error{};
        fs::rename(from, to, error);
        return error.value();
    }

    int remove(const char* path) { return runtime::filesystem::remove_file(path); }

    auto free_space(std::uint64_t& allocation_unit) -> std::expected<std::uint64_t, int>
    {
        // Rotation accounts for actual allocated clusters. space_info omits the cluster size.
        std::uint64_t bytes{};
        const int error{ runtime::filesystem::available_space(DIRECTORY, bytes, &allocation_unit) };
        if (error != 0) {
            return std::unexpected{ error };
        }
        return bytes;
    }

    int visit(Visitor callback)
    {
        // Scan one entry at a time during crash recovery. A FileX directory_iterator
        // snapshots every filename and can exhaust the embedded heap on a full volume.
        return runtime::filesystem::visit_directory(DIRECTORY, callback);
    }
#else
    int ensure_directory() { return ENODEV; }
    auto read(const char* /*path*/, std::size_t /*limit*/) -> std::expected<std::string, int>
    {
        return std::unexpected{ ENODEV };
    }
    int write(const char* /*path*/, std::string_view /*text*/, bool /*exclusive*/) { return ENODEV; }
    int publish(const char* /*from*/, const char* /*to*/, bool /*replace*/) { return ENODEV; }
    int remove(const char* /*path*/) { return ENODEV; }
    auto free_space(std::uint64_t& /*allocation_unit*/) -> std::expected<std::uint64_t, int>
    {
        return std::unexpected{ ENODEV };
    }
    int visit(Visitor /*callback*/) { return ENODEV; }
#endif
}
