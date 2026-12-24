#include "file_io.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>

namespace psnappy {
namespace {

const char kExists[] = "it already exists, use --force to replace it";

std::string Problem(const std::string& action, const std::string& path,
                    const std::string& reason) {
  return "cannot " + action + " '" + path + "': " + reason;
}

std::string SystemProblem(const std::string& action, const std::string& path) {
  return Problem(action, path, std::strerror(errno));
}

bool IsTaken(const std::string& path) {
  struct stat info;
  return lstat(path.c_str(), &info) == 0;
}

// Like rename, but fails with EEXIST instead of replacing a file.
int RenameToNewName(const std::string& from, const std::string& to) {
  const int result =
      renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE);
  if (result == 0 || (errno != EINVAL && errno != ENOSYS)) return result;
  // Some file systems, such as Windows drives in WSL, cannot do it in one step.
  if (IsTaken(to)) {
    errno = EEXIST;
    return -1;
  }
  return rename(from.c_str(), to.c_str());
}

}  // namespace

InputFile::~InputFile() {
  if (fd_ >= 0) close(fd_);
}

std::string InputFile::Open(const std::string& path) {
  path_ = path;
  // Without O_NONBLOCK, a pipe would block here until somebody writes to it.
  fd_ = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  struct stat info;
  if (fd_ < 0 || fstat(fd_, &info) != 0) {
    open_error_ = SystemProblem("open", path);
  } else if (!S_ISREG(info.st_mode)) {
    open_error_ = Problem("open", path, "not a file");
  } else {
    size_ = static_cast<uint64_t>(info.st_size);
    device_ = info.st_dev;
    inode_ = info.st_ino;
    open_error_.clear();
    // Files in /proc claim to be empty although they have contents.
    char byte;
    if (size_ == 0 && pread(fd_, &byte, 1, 0) > 0) {
      open_error_ = Problem("open", path, "its size is not known");
    }
  }
  return open_error_;
}

std::string InputFile::ReadAt(uint64_t offset, size_t size, char* out) const {
  if (!open_error_.empty()) return open_error_;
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

bool InputFile::IsSameFile(const struct stat& other) const {
  return other.st_dev == device_ && other.st_ino == inode_;
}

OutputFile::~OutputFile() {
  if (fd_ >= 0) close(fd_);
  if (!temporary_.empty()) unlink(temporary_.c_str());
}

std::string OutputFile::Open(const std::string& path, const InputFile& input,
                             bool replace) {
  path_ = path;
  replace_ = replace;
  struct stat info;
  const bool exists = stat(path.c_str(), &info) == 0;
  if (exists) {
    if (input.IsSameFile(info)) {
      return Problem("create", path, "input and output are the same file");
    }
    if (!S_ISREG(info.st_mode)) return Problem("create", path, "not a file");
    if (!replace) return Problem("create", path, kExists);
  } else if (!replace && IsTaken(path)) {
    return Problem("create", path, kExists);  // A link to a missing file.
  }
  std::string error = CreateTemporary();
  if (error.empty() && exists && fchmod(fd_, info.st_mode & 0777) != 0) {
    error = SystemProblem("create", path);
  }
  return error;
}

std::string OutputFile::CreateTemporary() {
  const std::string start = path_ + "." + std::to_string(getpid());
  // The name is taken if a process with the same number was killed here, or if
  // it runs in another container.
  for (int i = 0; i < 100; ++i) {
    const std::string name =
        start + (i == 0 ? "" : "." + std::to_string(i)) + ".part";
    fd_ = open(name.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
    if (fd_ >= 0) {
      temporary_ = name;
      return "";
    }
    if (errno != EEXIST) break;
  }
  return SystemProblem("create", path_);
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

std::string OutputFile::Finish() {
  const int result = replace_ ? rename(temporary_.c_str(), path_.c_str())
                              : RenameToNewName(temporary_, path_);
  // The file may have appeared while this program was working.
  if (result != 0 && !replace_ && errno == EEXIST) {
    return Problem("create", path_, kExists);
  }
  if (result != 0) return SystemProblem("create", path_);
  temporary_.clear();
  return "";
}

}  // namespace psnappy
