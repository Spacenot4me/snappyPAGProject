#include "file_io.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

namespace psnappy {
namespace {

std::string Problem(const std::string& action, const std::string& path,
                    const std::string& reason) {
  return "cannot " + action + " '" + path + "': " + reason;
}

std::string SystemProblem(const std::string& action, const std::string& path) {
  return Problem(action, path, std::strerror(errno));
}

}  // namespace

InputFile::~InputFile() {
  if (fd_ >= 0) close(fd_);
}

std::string InputFile::Open(const std::string& path) {
  path_ = path;
  fd_ = open(path.c_str(), O_RDONLY | O_CLOEXEC);
  struct stat info;
  if (fd_ < 0 || fstat(fd_, &info) != 0) return SystemProblem("open", path);
  if (!S_ISREG(info.st_mode)) return Problem("open", path, "not a file");
  size_ = static_cast<uint64_t>(info.st_size);
  return "";
}

std::string InputFile::ReadAt(uint64_t offset, size_t size, char* out) const {
  while (size > 0) {
    const ssize_t count = pread(fd_, out, size, static_cast<off_t>(offset));
    if (count < 0 && errno == EINTR) continue;
    if (count < 0) return SystemProblem("read", path_);
    if (count == 0) return Problem("read", path_, "the file became shorter");
    out += count;
    offset += static_cast<uint64_t>(count);
    size -= static_cast<size_t>(count);
  }
  return "";
}

OutputFile::~OutputFile() {
  if (fd_ >= 0) close(fd_);
}

std::string OutputFile::Open(const std::string& path) {
  path_ = path;
  fd_ = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
  return fd_ < 0 ? SystemProblem("create", path) : "";
}

std::string OutputFile::Write(const char* data, size_t size) {
  while (size > 0) {
    const ssize_t count = write(fd_, data, size);
    if (count < 0 && errno == EINTR) continue;
    if (count < 0) return SystemProblem("write", path_);
    data += count;
    size -= static_cast<size_t>(count);
  }
  return "";
}

std::string OutputFile::Close() {
  const int result = close(fd_);
  fd_ = -1;
  return result != 0 ? SystemProblem("write", path_) : "";
}

}  // namespace psnappy
