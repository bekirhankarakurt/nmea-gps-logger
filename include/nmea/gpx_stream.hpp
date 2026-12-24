#pragma once

#include "nmea/io.hpp"
#include "nmea/track.hpp"

#include <string>
#include <string_view>
#include <sys/types.h>

namespace nmea {

/// Writes a GPX 1.1 track point by point without keeping it in memory.
///
/// Every point overwrites the closing tags and appends them again in the same
/// write, so the file on disk is a complete document after each add() and
/// survives a killed process. The content equals write_gpx() for the same points.
class GpxStreamWriter {
public:
    /// Creates the file with an empty track. An existing file is never
    /// overwritten: throws std::system_error if it exists or cannot be written.
    GpxStreamWriter(const std::string& path, std::string_view name);

    /// Appends one point. On failure the file is restored to the previous
    /// complete document where possible and std::system_error is thrown.
    void add(const TrackPoint& point);

private:
    UniqueFd fd_;
    std::string path_;
    off_t footer_offset_{};
};

}  // namespace nmea
