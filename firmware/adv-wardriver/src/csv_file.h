#pragma once
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32
#include <io.h>
#endif

namespace verifiedCsv {
// Use the same mounted filesystem and checked POSIX calls as node_journal.
// Paths passed to this adapter include the mount point.
class FileIO {
    int fd = -1;
#ifdef _WIN32
    static constexpr int binary = O_BINARY;
#else
    static constexpr int binary = 0;
#endif
    bool sizeIs(size_t n) const {
        struct stat st{};
        return ::fstat(fd, &st) == 0 && st.st_size == static_cast<off_t>(n);
    }
public:
    bool openWrite(const char *path, bool create) {
        fd = ::open(path, O_WRONLY | binary | (create ? O_CREAT | O_EXCL : 0), 0666);
        return fd >= 0;
    }
    bool openRead(const char *path) {
        fd = ::open(path, O_RDONLY | binary);
        return fd >= 0;
    }
    bool position(size_t offset) {
        return sizeIs(offset) && ::lseek(fd, 0, SEEK_END) == static_cast<off_t>(offset);
    }
    bool tail(size_t offset, size_t size) {
        return sizeIs(size) && ::lseek(fd, offset, SEEK_SET) == static_cast<off_t>(offset);
    }
    bool write(const char *data, size_t n) {
        return ::write(fd, data, n) == static_cast<ssize_t>(n);
    }
    bool read(uint8_t *data, size_t n) {
        return ::read(fd, data, n) == static_cast<ssize_t>(n);
    }
    bool sync() {
#ifdef _WIN32
        return ::_commit(fd) == 0;
#else
        return ::fsync(fd) == 0;
#endif
    }
    bool close() {
        int current = fd;
        fd = -1;
        return ::close(current) == 0;
    }
};
} // namespace verifiedCsv
