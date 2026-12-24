// Input and output files with errors that name the file and the reason.
#ifndef PSNAPPY_FILE_IO_H_
#define PSNAPPY_FILE_IO_H_

#include <sys/stat.h>
#include <sys/types.h>

#include <cstddef>
#include <cstdint>
#include <string>

namespace psnappy {

// All functions return what went wrong, or an empty string.
class InputFile {
 public:
  InputFile() = default;
  ~InputFile();
  InputFile(const InputFile&) = delete;
  InputFile& operator=(const InputFile&) = delete;

  std::string Open(const std::string& path);
  const std::string& path() const { return path_; }
  uint64_t size() const { return size_; }
  bool IsSameFile(const struct stat& other) const;

  // Reads exactly `size` bytes at `offset`. Repeats the error of a failed Open.
  std::string ReadAt(uint64_t offset, size_t size, char* out) const;

 private:
  std::string path_;
  std::string open_error_ = "file is not open";
  int fd_ = -1;
  uint64_t size_ = 0;
  dev_t device_ = 0;
  ino_t inode_ = 0;
};

// Writes to a temporary file that gets its final name only when it is complete.
class OutputFile {
 public:
  OutputFile() = default;
  // Deletes the temporary file unless Finish succeeded.
  ~OutputFile();
  OutputFile(const OutputFile&) = delete;
  OutputFile& operator=(const OutputFile&) = delete;

  // Fails if `path` is the input file, or exists and `replace` is false. A
  // replaced file hands on its permissions.
  std::string Open(const std::string& path, const InputFile& input,
                   bool replace);
  std::string Write(const char* data, size_t size);
  std::string Close();
  std::string Finish();

 private:
  std::string CreateTemporary();

  std::string path_;
  std::string temporary_;
  bool replace_ = false;
  int fd_ = -1;
};

}  // namespace psnappy

#endif  // PSNAPPY_FILE_IO_H_
