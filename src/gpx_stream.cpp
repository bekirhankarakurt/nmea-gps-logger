#include "nmea/gpx_stream.hpp"

#include "nmea/export.hpp"

#include <cerrno>
#include <fcntl.h>
#include <system_error>
#include <unistd.h>

namespace nmea {

namespace {

/// Writes all bytes at the offset; returns 0 or an errno value.
[[nodiscard]] int write_at(int fd, std::string_view bytes, off_t offset) {
    while (!bytes.empty()) {
        const ssize_t n = ::pwrite(fd, bytes.data(), bytes.size(), offset);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return errno;
        }
        if (n == 0) {
            return EIO;
        }
        bytes.remove_prefix(static_cast<std::size_t>(n));
        offset += static_cast<off_t>(n);
    }
    return 0;
}

}  // namespace

GpxStreamWriter::GpxStreamWriter(const std::string& path, std::string_view name)
    : fd_(::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644)), path_(path) {
    if (!fd_.valid()) {
        throw std::system_error(errno, std::generic_category(), "cannot create GPX stream " + path_);
    }
    const std::string header = gpx_header(name);
    if (const int error = write_at(fd_.get(), header + gpx_footer(), 0); error != 0) {
        ::unlink(path_.c_str());
        throw std::system_error(error, std::generic_category(), "cannot write GPX stream " + path_);
    }
    footer_offset_ = static_cast<off_t>(header.size());
}

void GpxStreamWriter::add(const TrackPoint& point) {
    const std::string footer = gpx_footer();
    const std::string element = gpx_point(point);
    if (const int error = write_at(fd_.get(), element + footer, footer_offset_); error != 0) {
        // A full disk can cut the write short: put the previous ending back.
        const bool restored = write_at(fd_.get(), footer, footer_offset_) == 0 &&
                              ::ftruncate(fd_.get(), footer_offset_ + static_cast<off_t>(footer.size())) == 0;
        throw std::system_error(error, std::generic_category(),
                                (restored ? "cannot extend GPX stream " : "GPX stream left incomplete: ") + path_);
    }
    footer_offset_ += static_cast<off_t>(element.size());
}

}  // namespace nmea
