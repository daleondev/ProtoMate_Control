#include "common/diagnostics/Memory.hpp"
#include "libc/filesystem.hpp"
#include "ui/cli/Parser.hpp"
#include "ui/cli/filesystem.hpp"
#include "ui/cli/utilities.hpp"

#include <gtest/gtest.h>
#include <pneumo/messaging.hpp>

#include <cerrno>
#include <chrono>
#include <filesystem>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <utime.h>

extern "C" int _stat(const char* path, struct stat* value);
extern "C" int _utime(const char* path, const struct utimbuf* times);

namespace
{
    namespace fs = std::filesystem;

    [[nodiscard]] auto file_type(const fs::path& path) -> fs::file_type
    {
        struct stat metadata{};
        if (_stat(path.c_str(), &metadata) != 0) {
            return errno == ENOENT ? fs::file_type::not_found : fs::file_type::unknown;
        }
        return S_ISDIR(metadata.st_mode) ? fs::file_type::directory : fs::file_type::regular;
    }

    [[nodiscard]] auto execute(ui::cli::Parser& parser, std::string_view command, std::ostringstream& output)
      -> ui::cli::ExecutionResult
    {
        output.str({});
        output.clear();
        return parser.execute(command, output);
    }

    class CliFilesystem : public ::testing::Test
    {
      protected:
        static void SetUpTestSuite()
        {
            runtime_filex_initialize();
            ASSERT_TRUE(runtime::filex::initialized());
        }

        void SetUp() override { ui::cli::filesystem::setup(parser); }
        void TearDown() override { EXPECT_EQ(runtime::filex::set_current_path("/flash"), 0); }

        ui::cli::Parser parser;
        std::ostringstream output;
    };
}

TEST_F(CliFilesystem, SupportsCommonFileAndDirectoryOperations)
{
    pnm::msg::Bus bus;
    ui::cli::utilities::setup(parser, bus);
    ASSERT_NO_THROW(ui::cli::filesystem::setup(parser));
    ASSERT_NO_THROW(ui::cli::utilities::setup(parser, bus));

    ui::cli::Parser independent_parser;
    ui::cli::utilities::setup(independent_parser, bus);
    ui::cli::filesystem::setup(independent_parser);
    ASSERT_NO_THROW(ui::cli::utilities::setup(independent_parser, bus));
    ASSERT_NO_THROW(ui::cli::filesystem::setup(independent_parser));
    EXPECT_TRUE(independent_parser.contains("pwd"));
    EXPECT_TRUE(independent_parser.contains("echo"));

    ASSERT_TRUE(execute(parser, "pwd", output));
    ASSERT_EQ(output.str(), "/flash\n");
    const fs::path test_directory{ "/flash/cli-filesystem" };
    ASSERT_TRUE(execute(parser, "mkdir cli-filesystem", output));
    ASSERT_TRUE(execute(parser, "cd ./cli-filesystem", output));

    auto result{ execute(parser, "mkdir -p nested/child", output) };
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(file_type(test_directory / "nested/child"), fs::file_type::directory);

    ASSERT_TRUE(execute(parser, "echo hello from the CLI > nested/child/source.txt", output));
    ASSERT_TRUE(execute(parser, "echo nothing to see >> nested/child/source.txt", output));
    ASSERT_TRUE(execute(parser, "echo HELLO again >> nested/child/source.txt", output));

    result = execute(parser, "cat nested/child/source.txt", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(output.str(), "hello from the CLI\nnothing to see\nHELLO again\n");

    result = execute(parser, "cp -f nested/child/source.txt NESTED/child/SOURCE.TXT", output);
    EXPECT_EQ(result.error, ui::cli::ExecutionError::CallbackFailed);
    result = execute(parser, "cp -r nested NESTED/copy", output);
    EXPECT_EQ(result.error, ui::cli::ExecutionError::CallbackFailed);
    EXPECT_EQ(file_type(test_directory / "nested/copy"), fs::file_type::not_found);

    ASSERT_TRUE(execute(parser, "echo matching alpha > wild-a.txt", output));
    ASSERT_TRUE(execute(parser, "echo matching beta > wild-b.txt", output));
    ASSERT_TRUE(execute(parser, "echo hidden > .wild-hidden.txt", output));

    result = execute(parser, "echo wild-*.txt", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(output.str(), "wild-a.txt wild-b.txt\n");

    result = execute(parser, R"(echo "wild-*.txt" wild-\*.txt)", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(output.str(), "wild-*.txt wild-*.txt\n");

    result = execute(parser, "echo missing-*.txt", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(output.str(), "missing-*.txt\n");

    result = execute(parser, "echo .wild-*.txt", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(output.str(), ".wild-hidden.txt\n");

    result = execute(parser, "ls wild-*.txt", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(output.str(), "wild-a.txt\nwild-b.txt\n");

    result = execute(parser, "cat wild-*.txt", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(output.str(), "matching alpha\nmatching beta\n");

    result = execute(parser, "grep -n matching wild-*.txt", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(output.str(), "wild-a.txt:1:matching alpha\nwild-b.txt:1:matching beta\n");

    result = execute(parser, "mkdir wild-copies wild-moved", output);
    EXPECT_TRUE(result) << result.message;
    result = execute(parser, "cp wild-*.txt wild-copies", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(file_type(test_directory / "wild-copies/wild-a.txt"), fs::file_type::regular);
    EXPECT_EQ(file_type(test_directory / "wild-copies/wild-b.txt"), fs::file_type::regular);
    result = execute(parser, "mv wild-copies/wild-*.txt wild-moved", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(file_type(test_directory / "wild-copies/wild-a.txt"), fs::file_type::not_found);
    EXPECT_EQ(file_type(test_directory / "wild-copies/wild-b.txt"), fs::file_type::not_found);
    EXPECT_EQ(file_type(test_directory / "wild-moved/wild-a.txt"), fs::file_type::regular);
    EXPECT_EQ(file_type(test_directory / "wild-moved/wild-b.txt"), fs::file_type::regular);

    ASSERT_TRUE(execute(parser, "mkdir wild-dir-a wild-dir-b", output));
    result = execute(parser, "rmdir wild-dir-*", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(file_type(test_directory / "wild-dir-a"), fs::file_type::not_found);
    EXPECT_EQ(file_type(test_directory / "wild-dir-b"), fs::file_type::not_found);

    result = execute(parser, "rm wild-*.txt", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(file_type(test_directory / "wild-a.txt"), fs::file_type::not_found);
    EXPECT_EQ(file_type(test_directory / "wild-b.txt"), fs::file_type::not_found);
    EXPECT_EQ(file_type(test_directory / ".wild-hidden.txt"), fs::file_type::regular);
    ASSERT_TRUE(execute(parser, "rm .wild-hidden.txt", output));
    result = execute(parser, "rm wild-moved/wild-*.txt", output);
    EXPECT_TRUE(result) << result.message;
    result = execute(parser, "rmdir wild-copies wild-moved", output);
    EXPECT_TRUE(result) << result.message;

    result = execute(parser, "cat nested/child/source.txt | grep -in hello", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(output.str(), "1:hello from the CLI\n3:HELLO again\n");

    result = execute(parser, "echo hello embedded world | grep embedded", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(result.exit_code, 0);
    EXPECT_EQ(output.str(), "hello embedded world\n");

    result = execute(parser, "grep absent nested/child/source.txt", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(result.exit_code, 1);
    EXPECT_TRUE(output.str().empty());

    result = execute(parser, "echo first > generated.txt", output);
    EXPECT_TRUE(result) << result.message;
    result = execute(parser, "echo second >> generated.txt", output);
    EXPECT_TRUE(result) << result.message;
    result = execute(parser, "cat generated.txt", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(output.str(), "first\nsecond\n");

    result = execute(parser, "cp nested/child/source.txt nested/child/copy.txt", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(file_type(test_directory / "nested/child/copy.txt"), fs::file_type::regular);

    result = execute(parser, "mv nested/child/copy.txt nested/child/moved.txt", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(file_type(test_directory / "nested/child/copy.txt"), fs::file_type::not_found);
    EXPECT_EQ(file_type(test_directory / "nested/child/moved.txt"), fs::file_type::regular);

    result = execute(parser, "touch nested/child/empty.txt", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_EQ(file_type(test_directory / "nested/child/empty.txt"), fs::file_type::regular);

    const auto empty_file{ test_directory / "nested/child/empty.txt" };
    constexpr auto previous_day{ std::chrono::sys_days{ std::chrono::year{ 2000 } / 1 / 1 } };
    const utimbuf old_timestamp{ .actime = 0, .modtime = std::chrono::system_clock::to_time_t(previous_day) };
    ASSERT_EQ(_utime(empty_file.c_str(), &old_timestamp), 0);
    result = execute(parser, "touch nested/child/empty.txt", output);
    EXPECT_TRUE(result) << result.message;
    struct stat updated{};
    ASSERT_EQ(_stat(empty_file.c_str(), &updated), 0);
    EXPECT_GT(updated.st_mtime, old_timestamp.modtime);

    result = execute(parser, "ls -al nested/child", output);
    EXPECT_TRUE(result) << result.message;
    EXPECT_NE(output.str().find("source.txt"), std::string::npos);
    EXPECT_NE(output.str().find("moved.txt"), std::string::npos);
    EXPECT_NE(output.str().find("empty.txt"), std::string::npos);

    result = execute(parser, "rm nested/child/moved.txt", output);
    EXPECT_TRUE(result) << result.message;
    result = execute(parser, "rm nested/child/source.txt", output);
    EXPECT_TRUE(result) << result.message;
    result = execute(parser, "rm nested/child/empty.txt", output);
    EXPECT_TRUE(result) << result.message;
    result = execute(parser, "rm generated.txt", output);
    EXPECT_TRUE(result) << result.message;
    result = execute(parser, "rmdir nested/child", output);
    EXPECT_TRUE(result) << result.message;
    result = execute(parser, "rmdir nested", output);
    EXPECT_TRUE(result) << result.message;

    result = execute(parser, "rm -f missing", output);
    EXPECT_TRUE(result) << result.message;

    result = execute(parser, "mkdir \"\"", output);
    EXPECT_EQ(result.error, ui::cli::ExecutionError::CallbackFailed);
    EXPECT_EQ(result.exit_code, 2);

    result = execute(parser, "rm -r .", output);
    EXPECT_EQ(result.error, ui::cli::ExecutionError::CallbackFailed);
    EXPECT_EQ(file_type(test_directory), fs::file_type::directory);
    result = execute(parser, "rm -r /flash/CLI-FILESYSTEM", output);
    EXPECT_EQ(result.error, ui::cli::ExecutionError::CallbackFailed);
    EXPECT_EQ(file_type(test_directory), fs::file_type::directory);

    ASSERT_TRUE(execute(parser, "cd /flash", output));
    ASSERT_TRUE(execute(parser, "rmdir cli-filesystem", output));
    EXPECT_EQ(file_type(test_directory), fs::file_type::not_found);
}

TEST_F(CliFilesystem, PreservesMountedVolumesDuringRecursiveRemoval)
{
    ASSERT_TRUE(execute(parser, "pwd", output));
    ASSERT_EQ(output.str(), "/flash\n");

    ASSERT_TRUE(execute(parser, "touch /sd/keep.txt", output));
    ASSERT_EQ(file_type("/sd/keep.txt"), fs::file_type::regular);
    const auto result{ execute(parser, "rm -r /sd", output) };
    EXPECT_EQ(result.error, ui::cli::ExecutionError::CallbackFailed);
    EXPECT_EQ(file_type("/sd/keep.txt"), fs::file_type::regular);
    EXPECT_TRUE(execute(parser, "rm /sd/keep.txt", output));
}

TEST_F(CliFilesystem, CopiesAndMovesDirectoryTreesAcrossVolumes)
{
    ASSERT_TRUE(execute(parser, "mkdir -p /flash/cli-tree/first/second", output));
    ASSERT_TRUE(execute(parser, "touch /flash/cli-tree/first/second/sample", output));
    ASSERT_TRUE(execute(parser, "mkdir /flash/cli-tree/empty", output));

    auto result{ execute(parser, "cp -r /flash/cli-tree /sd/cli-copy", output) };
    ASSERT_TRUE(result) << result.message;
    EXPECT_EQ(file_type("/sd/cli-copy/first/second/sample"), fs::file_type::regular);
    EXPECT_EQ(file_type("/sd/cli-copy/empty"), fs::file_type::directory);
    result = execute(parser, "mv /sd/cli-copy /flash/cli-moved", output);
    ASSERT_TRUE(result) << result.message;
    EXPECT_EQ(file_type("/sd/cli-copy"), fs::file_type::not_found);
    EXPECT_EQ(file_type("/flash/cli-moved/first/second/sample"), fs::file_type::regular);
    EXPECT_EQ(file_type("/flash/cli-moved/empty"), fs::file_type::directory);
    EXPECT_EQ(file_type("/flash/cli-tree/first/second/sample"), fs::file_type::regular);
    EXPECT_TRUE(execute(parser, "rm -r /flash/cli-tree /flash/cli-moved", output));
}

TEST(CliUtilities, PrintsHeapInformation)
{
    pnm::msg::Bus bus;
    ui::cli::Parser parser;
    ui::cli::utilities::setup(parser, bus);

    std::ostringstream output;
    const auto result{ execute(parser, "heap ui", output) };

    ASSERT_TRUE(result) << result.message;
    EXPECT_NE(output.str().find("Allocator"), std::string::npos);
    EXPECT_NE(output.str().find(diagnostics::allocator_name(diagnostics::LOCAL_ALLOCATOR)),
              std::string::npos);
    EXPECT_NE(output.str().find("Capacity [bytes]"), std::string::npos);
    EXPECT_NE(output.str().find("Reserved [bytes]"), std::string::npos);
    EXPECT_NE(output.str().find("Used [bytes]"), std::string::npos);
    EXPECT_NE(output.str().find("Available [bytes]"), std::string::npos);
    EXPECT_NE(output.str().find("Heap-Usage Bar"), std::string::npos);
}
