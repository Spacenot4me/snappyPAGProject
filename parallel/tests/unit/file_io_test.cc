#include "file_io.h"

#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace psnappy {
namespace {

namespace fs = std::filesystem;

void Save(const fs::path& path, const std::string& data) {
  std::ofstream(path, std::ios::binary) << data;
}

std::string Load(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(file), {});
}

class FileIoTest : public testing::Test {
 protected:
  void SetUp() override {
    std::string name = (fs::temp_directory_path() / "psnappy-XXXXXX").string();
    ASSERT_NE(mkdtemp(&name[0]), nullptr);
    folder_ = name;
    Save(folder_ / "input", "0123456789");
    ASSERT_EQ(input_.Open((folder_ / "input").string()), "");
    output_ = folder_ / "output";
  }
  void TearDown() override { fs::remove_all(folder_); }

  // Writes "new" to the output and gives it the final name.
  std::string WriteOutput(bool replace) {
    OutputFile file;
    std::string error = file.Open(output_.string(), input_, replace);
    if (error.empty()) error = file.Write("new", 3);
    if (error.empty()) error = file.Close();
    if (error.empty()) error = file.Finish();
    return error;
  }

  size_t FileCount() const {
    return static_cast<size_t>(
        std::distance(fs::directory_iterator(folder_), {}));
  }

  fs::path folder_;
  fs::path output_;
  InputFile input_;
};

TEST_F(FileIoTest, ReadsAnyPart) {
  char part[4];
  EXPECT_EQ(input_.size(), 10u);
  ASSERT_EQ(input_.ReadAt(6, 4, part), "");
  EXPECT_EQ(std::string(part, 4), "6789");
}

TEST_F(FileIoTest, ReportsAFileThatBecameShorter) {
  fs::resize_file(folder_ / "input", 5);
  char part[4];
  EXPECT_NE(input_.ReadAt(3, 4, part).find("became shorter"),
            std::string::npos);
}

TEST_F(FileIoTest, OutputHasNoNameBeforeItIsComplete) {
  {
    OutputFile file;
    ASSERT_EQ(file.Open(output_.string(), input_, false), "");
    ASSERT_EQ(file.Write("new", 3), "");
    ASSERT_EQ(file.Close(), "");
    EXPECT_FALSE(fs::exists(output_));
  }
  EXPECT_EQ(FileCount(), 1u) << "the temporary file must be deleted";
  EXPECT_EQ(WriteOutput(false), "");
  EXPECT_EQ(Load(output_), "new");
  EXPECT_EQ(FileCount(), 2u);
}

TEST_F(FileIoTest, KeepsAFileThatAppearedDuringTheWork) {
  {
    OutputFile file;
    ASSERT_EQ(file.Open(output_.string(), input_, false), "");
    ASSERT_EQ(file.Write("new", 3), "");
    ASSERT_EQ(file.Close(), "");
    Save(output_, "precious");
    EXPECT_NE(file.Finish().find("already exists"), std::string::npos);
  }
  EXPECT_EQ(Load(output_), "precious");
  EXPECT_EQ(FileCount(), 2u);
}

TEST_F(FileIoTest, KeepsALinkToAMissingFile) {
  fs::create_symlink(folder_ / "missing", output_);
  EXPECT_NE(WriteOutput(false).find("already exists"), std::string::npos);
  EXPECT_TRUE(fs::is_symlink(output_));
  EXPECT_EQ(FileCount(), 2u);
}

TEST_F(FileIoTest, ReplacingKeepsThePermissions) {
  for (const mode_t mode : {0600, 0644, 0755}) {
    Save(output_, "old");
    ASSERT_EQ(chmod(output_.c_str(), mode), 0);
    ASSERT_EQ(WriteOutput(true), "");
    EXPECT_EQ(Load(output_), "new");
    struct stat info;
    ASSERT_EQ(stat(output_.c_str(), &info), 0);
    EXPECT_EQ(info.st_mode & 0777, mode);
  }
}

// Another container can have the same process number on the same folder.
TEST_F(FileIoTest, NeverWritesToATemporaryFileOfSomeoneElse) {
  const fs::path taken =
      output_.string() + "." + std::to_string(getpid()) + ".part";
  Save(folder_ / "victim", "precious");
  fs::create_symlink(folder_ / "victim", taken);
  EXPECT_EQ(WriteOutput(false), "");
  EXPECT_EQ(Load(output_), "new");
  EXPECT_EQ(Load(folder_ / "victim"), "precious");
  EXPECT_TRUE(fs::is_symlink(taken));
}

}  // namespace
}  // namespace psnappy
