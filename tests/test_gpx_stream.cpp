#include "nmea/export.hpp"
#include "nmea/gpx_stream.hpp"
#include "test_framework.hpp"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <sys/resource.h>
#include <system_error>
#include <unistd.h>

using namespace nmea;

namespace {

/// Unique directory removed together with the track file.
class TempTrack {
public:
    TempTrack() {
        char name[] = "/tmp/nmea_gpx_XXXXXX";
        if (::mkdtemp(name) == nullptr) {
            throw std::system_error(errno, std::generic_category(), "mkdtemp");
        }
        dir_ = name;
    }
    ~TempTrack() {
        ::unlink(path().c_str());
        ::rmdir(dir_.c_str());
    }
    TempTrack(const TempTrack&) = delete;
    TempTrack& operator=(const TempTrack&) = delete;

    [[nodiscard]] std::string path() const { return dir_ + "/track.gpx"; }
    [[nodiscard]] std::string read() const {
        std::ifstream in(path(), std::ios::binary);
        std::ostringstream content;
        content << in.rdbuf();
        return content.str();
    }

private:
    std::string dir_;
};

std::vector<TrackPoint> sample(int n) {
    std::vector<TrackPoint> pts;
    for (int i = 0; i < n; ++i) {
        TrackPoint p;
        p.time_s = 1778747400.0 + i;
        p.has_date = i != 0;
        p.position = {39.892 + 0.0001 * i, 32.78};
        if (i % 2 == 0) {
            p.altitude_m = 990.0 + i;
        }
        p.quality = FixQuality::Gps;
        pts.push_back(p);
    }
    return pts;
}

std::string document(const std::vector<TrackPoint>& points, std::string_view name) {
    std::ostringstream os;
    write_gpx(os, points, name);
    return os.str();
}

}  // namespace

TEST(file_is_a_complete_document_after_every_point) {
    const TempTrack file;
    GpxStreamWriter writer(file.path(), "Ride <1>");
    CHECK_EQ(file.read(), document({}, "Ride <1>"));
    std::vector<TrackPoint> written;
    for (const auto& p : sample(5)) {
        writer.add(p);
        written.push_back(p);
        CHECK_EQ(file.read(), document(written, "Ride <1>"));
    }
}

TEST(existing_file_is_not_overwritten) {
    const TempTrack file;
    { std::ofstream(file.path()) << "earlier track"; }
    CHECK_THROWS(GpxStreamWriter(file.path(), "t"), std::system_error);
    CHECK_EQ(file.read(), "earlier track");
}

TEST(missing_directory_is_reported) {
    const TempTrack file;
    CHECK_THROWS(GpxStreamWriter(file.path() + "/none/t.gpx", "t"), std::system_error);
}

TEST(short_write_restores_the_previous_document) {
    const TempTrack file;
    const auto points = sample(2);
    GpxStreamWriter writer(file.path(), "t");
    writer.add(points[0]);
    const std::string before = file.read();

    // A file size limit cuts the write short, like a disk that fills up.
    rlimit original{};
    REQUIRE(::getrlimit(RLIMIT_FSIZE, &original) == 0);
    const auto previous_handler = std::signal(SIGXFSZ, SIG_IGN);
    rlimit limited = original;
    limited.rlim_cur = static_cast<rlim_t>(before.size() + 10);
    REQUIRE(::setrlimit(RLIMIT_FSIZE, &limited) == 0);
    bool thrown = false;
    try {
        writer.add(points[1]);
    } catch (const std::system_error&) {
        thrown = true;
    }
    REQUIRE(::setrlimit(RLIMIT_FSIZE, &original) == 0);
    std::signal(SIGXFSZ, previous_handler);

    CHECK(thrown);
    CHECK_EQ(file.read(), before);
    writer.add(points[1]);
    CHECK_EQ(file.read(), document(points, "t"));
}
