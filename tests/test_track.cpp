#include "nmea/parser.hpp"
#include "nmea/track.hpp"
#include "test_framework.hpp"

#include <string>
#include <vector>

using namespace nmea;

namespace {

std::vector<TrackPoint> run(FixAssembler& a, const std::vector<std::string>& bodies, bool flush = true) {
    std::vector<TrackPoint> out;
    for (const auto& b : bodies) {
        const auto r = parse(make_sentence(b));
        REQUIRE(r.ok());
        if (auto p = a.feed(r.value())) {
            out.push_back(*p);
        }
    }
    if (flush) {
        if (auto p = a.flush()) {
            out.push_back(*p);
        }
    }
    return out;
}

}  // namespace

TEST(merges_one_epoch) {
    FixAssembler a;
    const auto pts = run(a, {
        "GPGGA,083000.00,3953.5200,N,03246.8000,E,1,09,0.8,990.0,M,36.4,M,,",
        "GPGSA,A,3,02,05,07,,,,,,,,,,1.4,0.9,1.2",
        "GPRMC,083000.00,A,3953.5200,N,03246.8000,E,10.0,90.0,140526,,,A",
        "GPVTG,90.0,T,,M,10.0,N,18.5,K,A",
        "GPGSV,1,1,01,02,41,063,44",
    });
    REQUIRE(pts.size() == 1U);
    const TrackPoint& p = pts[0];
    CHECK(p.has_date);
    CHECK_NEAR(p.time_s, to_unix_seconds({2026, 5, 14}, {8, 30, 0.0}), 1e-6);
    CHECK_NEAR(p.position.lat_deg, 39.0 + 53.52 / 60.0, 1e-9);
    CHECK_NEAR(p.altitude_m.value_or(0), 990.0, 1e-9);
    CHECK_NEAR(p.speed_mps.value_or(0), 10.0 * kKnotsToMps, 1e-9);  // RMC wins over VTG.
    CHECK_NEAR(p.course_deg.value_or(0), 90.0, 1e-9);
    CHECK_NEAR(p.hdop.value_or(0), 0.8, 1e-9);  // GGA HDOP preferred to GSA.
    CHECK_EQ(p.satellites.value_or(0), 9);
    CHECK(p.quality == FixQuality::Gps);
}

TEST(epoch_closes_on_new_timestamp_in_any_order) {
    FixAssembler a;
    const auto pts = run(a, {
        "GPRMC,083000.00,A,3953.5200,N,03246.8000,E,1.0,90.0,140526,,,A",
        "GPGGA,083000.00,3953.5200,N,03246.8000,E,1,09,0.8,990.0,M,36.4,M,,",
        "GPRMC,083001.00,A,3953.5300,N,03246.8100,E,1.0,90.0,140526,,,A",
        "GPGGA,083001.00,3953.5300,N,03246.8100,E,1,09,0.8,991.0,M,36.4,M,,",
    }, false);
    REQUIRE(pts.size() == 1U);
    CHECK_NEAR(pts[0].altitude_m.value_or(0), 990.0, 1e-9);
    const auto last = a.flush();
    REQUIRE(last.has_value());
    CHECK_NEAR(last->altitude_m.value_or(0), 991.0, 1e-9);
    CHECK(!a.flush().has_value());
}

TEST(invalid_epochs_are_dropped) {
    FixAssembler a;
    const auto pts = run(a, {
        "GPGGA,083000.00,,,,,0,00,99.9,,M,,M,,",
        "GPRMC,083000.00,V,,,,,,,140526,,,N",
        "GPGGA,083001.00,3953.5200,N,03246.8000,E,1,05,2.1,990.0,M,36.4,M,,",
    });
    REQUIRE(pts.size() == 1U);
    CHECK_NEAR(pts[0].hdop.value_or(0), 2.1, 1e-9);
}

TEST(rmc_only_stream_and_vtg_speed) {
    FixAssembler a;
    const auto pts = run(a, {
        "GNRMC,120000.00,A,3953.5200,N,03246.8000,E,,,010126,,,D",
        "GNVTG,45.0,T,,M,,N,36.0,K,D",
    });
    REQUIRE(pts.size() == 1U);
    CHECK(pts[0].quality == FixQuality::Dgps);
    CHECK_NEAR(pts[0].speed_mps.value_or(0), 10.0, 1e-9);
    CHECK_NEAR(pts[0].course_deg.value_or(0), 45.0, 1e-9);
    CHECK(!pts[0].altitude_m);
}

TEST(gga_only_stream_has_no_date) {
    FixAssembler a;
    const auto pts = run(a, {
        "GPGGA,235959.00,3953.5200,N,03246.8000,E,1,09,0.8,990.0,M,36.4,M,,",
        "GPGSA,A,3,02,,,,,,,,,,,,1.4,1.1,1.2",
    });
    REQUIRE(pts.size() == 1U);
    CHECK(!pts[0].has_date);
    CHECK_NEAR(pts[0].time_s, 86399.0, 1e-9);
}

TEST(midnight_rollover_after_last_rmc) {
    FixAssembler a;
    const auto pts = run(a, {
        "GPRMC,235959.00,A,3953.5200,N,03246.8000,E,1.0,90.0,311226,,,A",
        "GPGGA,000000.00,3953.5200,N,03246.8000,E,1,09,0.8,990.0,M,36.4,M,,",
        "GPGGA,000001.00,3953.5200,N,03246.8000,E,1,09,0.8,990.0,M,36.4,M,,",
    });
    REQUIRE(pts.size() == 3U);
    const double day = to_unix_seconds({2026, 12, 31}, {0, 0, 0.0});
    CHECK_NEAR(pts[0].time_s, day + 86399.0, 1e-6);
    CHECK_NEAR(pts[1].time_s, day + 86400.0, 1e-6);
    CHECK_NEAR(pts[2].time_s, day + 86401.0, 1e-6);
}

TEST(gsa_hdop_used_when_gga_lacks_it) {
    FixAssembler a;
    const auto pts = run(a, {
        "GPRMC,083000.00,A,3953.5200,N,03246.8000,E,1.0,90.0,140526,,,A",
        "GPGSA,A,3,02,,,,,,,,,,,,1.4,1.3,1.2",
    });
    REQUIRE(pts.size() == 1U);
    CHECK_NEAR(pts[0].hdop.value_or(0), 1.3, 1e-9);
}

TEST(gll_only_stream) {
    FixAssembler a;
    const auto pts = run(a, {
        "GNGLL,3953.5200,N,03246.8000,E,083000.00,A,A",
        "GNGLL,3953.5300,S,03246.8100,W,083001.00,A,D",
        "GNGLL,3953.5300,N,03246.8100,E,083002.00,A,E",
        "GNGLL,3953.5300,N,03246.8100,E,083003.00,A",
        "GNGLL,3953.5300,N,03246.8100,E,083004.00,V,N",
        "GNGLL,,,,,083005.00,V,N",
    });
    REQUIRE(pts.size() == 4U);
    CHECK_NEAR(pts[0].position.lat_deg, 39.892, 1e-9);
    CHECK_NEAR(pts[0].position.lon_deg, 32.78, 1e-9);
    CHECK_NEAR(pts[0].time_s, 30600.0, 1e-9);
    CHECK(!pts[0].has_date);
    CHECK(pts[0].quality == FixQuality::Gps);
    CHECK_NEAR(pts[1].position.lat_deg, -39.892166667, 1e-9);
    CHECK(pts[1].quality == FixQuality::Dgps);
    CHECK(pts[2].quality == FixQuality::Estimated);
    CHECK(pts[3].quality == FixQuality::Gps);  // No mode field before NMEA 2.3.
}

TEST(gll_mode_maps_to_quality) {
    const auto quality = [](const std::string& mode) {
        FixAssembler a;
        const auto pts = run(a, {"GNGLL,3953.5200,N,03246.8000,E,083000.00,A," + mode});
        REQUIRE(pts.size() == 1U);
        return pts[0].quality;
    };
    CHECK(quality("M") == FixQuality::Manual);
    CHECK(quality("S") == FixQuality::Simulation);
    CHECK(quality("P") == FixQuality::Pps);
    CHECK(quality("R") == FixQuality::RtkFixed);
    CHECK(quality("F") == FixQuality::RtkFloat);
}

TEST(void_gll_never_replaces_a_valid_fix) {
    const std::string gga = "GPGGA,083000.00,3953.5200,N,03246.8000,E,1,09,0.8,990.0,M,36.4,M,,";
    const std::string rmc = "GPRMC,083000.00,A,3953.5200,N,03246.8000,E,1.0,90.0,140526,,,A";
    const std::string gll = "GNGLL,3953.5200,N,03246.8000,E,083000.00,A,A";
    const std::string void_empty = "GPGLL,,,,,083000.00,V,N";
    const std::string void_stale = "GPGLL,1000.0000,N,02000.0000,E,083000.00,V,N";
    for (const auto& valid : {gga, rmc, gll}) {
        for (const auto& bad : {void_empty, void_stale}) {
            for (const bool void_first : {false, true}) {
                FixAssembler a;
                const auto pts = void_first ? run(a, {bad, valid}) : run(a, {valid, bad});
                REQUIRE(pts.size() == 1U);
                CHECK_NEAR(pts[0].position.lat_deg, 39.892, 1e-9);
                CHECK_NEAR(pts[0].position.lon_deg, 32.78, 1e-9);
                CHECK(pts[0].quality == FixQuality::Gps);
            }
        }
    }
}

TEST(gga_and_rmc_take_precedence_over_gll) {
    FixAssembler a;
    const auto pts = run(a, {
        "GNGLL,1000.0000,N,02000.0000,E,083000.00,A,A",
        "GPGGA,083000.00,3953.5200,N,03246.8000,E,2,09,0.8,990.0,M,36.4,M,,",
        "GNGLL,1000.0000,N,02000.0000,E,083000.00,A,A",
        "GNGLL,1000.0000,N,02000.0000,E,083001.00,A,A",
        "GPRMC,083001.00,A,3953.5200,N,03246.8000,E,1.0,90.0,140526,,,A",
    });
    REQUIRE(pts.size() == 2U);
    CHECK_NEAR(pts[0].position.lat_deg, 39.892, 1e-9);
    CHECK(pts[0].quality == FixQuality::Dgps);
    CHECK_NEAR(pts[1].position.lat_deg, 39.892, 1e-9);
}

TEST(zda_dates_a_stream_without_rmc) {
    FixAssembler a;
    const auto pts = run(a, {
        "GNGLL,3953.5200,N,03246.8000,E,235959.00,A,A",
        "GNZDA,235959.00,31,12,2026,00,00",
        "GNGLL,3953.5200,N,03246.8000,E,000000.00,A,A",
        "GNZDA,000000.00,01,01,2027,00,00",
        "GNGLL,3953.5200,N,03246.8000,E,000001.00,A,A",
    });
    REQUIRE(pts.size() == 3U);
    const double midnight = to_unix_seconds({2027, 1, 1}, {0, 0, 0.0});
    CHECK(pts[0].has_date);
    CHECK_NEAR(pts[0].time_s, midnight - 1.0, 1e-6);
    CHECK_NEAR(pts[1].time_s, midnight, 1e-6);
    CHECK_NEAR(pts[2].time_s, midnight + 1.0, 1e-6);
}

TEST(zda_sent_ahead_of_the_fix_keeps_the_open_epoch_on_its_day) {
    // Every burst starts with ZDA, so each date arrives while the previous epoch is open.
    FixAssembler a;
    const auto pts = run(a, {
        "GNGLL,3953.5200,N,03246.8000,E,235959.00,A,A",
        "GNZDA,000000.00,01,01,2027,00,00",
        "GNGLL,3953.5200,N,03246.8000,E,000000.00,A,A",
        "GNZDA,000001.00,01,01,2027,00,00",
        "GNGLL,3953.5200,N,03246.8000,E,000001.00,A,A",
        // A second log recorded two days later and appended.
        "GNZDA,000000.50,03,01,2027,00,00",
        "GNGLL,3953.5200,N,03246.8000,E,000000.50,A,A",
    });
    REQUIRE(pts.size() == 4U);
    const double midnight = to_unix_seconds({2027, 1, 1}, {0, 0, 0.0});
    CHECK_NEAR(pts[0].time_s, midnight - 1.0, 1e-6);
    CHECK_NEAR(pts[1].time_s, midnight, 1e-6);
    CHECK_NEAR(pts[2].time_s, midnight + 1.0, 1e-6);
    CHECK_NEAR(pts[3].time_s, midnight + 2.0 * kSecondsPerDay + 0.5, 1e-6);
}

TEST(zda_and_gst_do_not_split_epochs) {
    FixAssembler a;
    const auto pts = run(a, {
        "GPGGA,083000.00,3953.5200,N,03246.8000,E,1,09,0.8,990.0,M,36.4,M,,",
        "GPZDA,083000.50,14,05,2026,00,00",
        "GPGST,083000.50,1.8,,,,1.7,1.3,2.2",
        "GPRMC,083000.00,A,3953.5200,N,03246.8000,E,10.0,90.0,140526,,,A",
    });
    REQUIRE(pts.size() == 1U);
    CHECK_NEAR(pts[0].time_s, to_unix_seconds({2026, 5, 14}, {8, 30, 0.0}), 1e-6);
    CHECK_NEAR(pts[0].speed_mps.value_or(0), 10.0 * kKnotsToMps, 1e-9);
    CHECK(!pts[0].errors.lat_sigma_m);  // The GST belongs to another timestamp.

    FixAssembler alone;
    CHECK(run(alone, {"GPZDA,083000.00,14,05,2026,00,00", "GPGST,083000.00,1.8,,,,1.7,1.3,2.2"}).empty());
}

TEST(zda_without_date_keeps_the_known_date) {
    FixAssembler a;
    const auto pts = run(a, {
        "GPRMC,083000.00,A,3953.5200,N,03246.8000,E,10.0,90.0,140526,,,A",
        "GPZDA,083000.00,,,,,",
        "GPZDA,,,,,,",
    });
    REQUIRE(pts.size() == 1U);
    CHECK_NEAR(pts[0].time_s, to_unix_seconds({2026, 5, 14}, {8, 30, 0.0}), 1e-6);
}

TEST(leap_second_epoch_stays_in_order) {
    FixAssembler a;
    const auto pts = run(a, {
        "GPZDA,235959.00,31,12,2016,00,00",
        "GPGLL,3953.5200,N,03246.8000,E,235959.00,A,A",
        "GPZDA,235960.00,31,12,2016,00,00",
        "GPGLL,3953.5200,N,03246.8000,E,235960.00,A,A",
        "GPZDA,000000.00,01,01,2017,00,00",
        "GPGLL,3953.5200,N,03246.8000,E,000000.00,A,A",
    });
    REQUIRE(pts.size() == 3U);
    // Unix time has no leap seconds: 23:59:60 shares its value with the following midnight.
    CHECK_NEAR(pts[0].time_s, 1483228799.0, 1e-6);
    CHECK_NEAR(pts[1].time_s, 1483228800.0, 1e-6);
    CHECK_NEAR(pts[2].time_s, 1483228800.0, 1e-6);
}

TEST(gst_attaches_to_its_own_epoch) {
    FixAssembler a;
    const auto pts = run(a, {
        "GPGST,083000.00,1.8,2.0,1.1,45.0,1.7,1.3,2.2",
        "GPGGA,083000.00,3953.5200,N,03246.8000,E,1,09,0.8,990.0,M,36.4,M,,",
        "GPGST,083001.00,2.8,,,,2.7,2.3,3.2",  // Sent before the GGA of the second epoch.
        "GPGGA,083001.00,3953.5200,N,03246.8000,E,1,09,0.8,990.0,M,36.4,M,,",
        "GPGGA,083002.00,3953.5200,N,03246.8000,E,1,09,0.8,990.0,M,36.4,M,,",
        "GPGST,083002.00,3.8,,,,3.7,3.3,4.2",
        "GPGGA,083003.00,3953.5200,N,03246.8000,E,1,09,0.8,990.0,M,36.4,M,,",
        "GPGST,,4.8,,,,4.7,4.3,5.2",           // Untimed: describes the open epoch.
        "GPGGA,083004.00,3953.5200,N,03246.8000,E,1,09,0.8,990.0,M,36.4,M,,",
    });
    REQUIRE(pts.size() == 5U);
    CHECK_NEAR(pts[0].errors.range_rms_m.value_or(-1), 1.8, 1e-12);
    CHECK_NEAR(pts[0].errors.orientation_deg.value_or(-1), 45.0, 1e-12);
    CHECK_NEAR(pts[0].errors.lat_sigma_m.value_or(-1), 1.7, 1e-12);
    CHECK_NEAR(pts[1].errors.lat_sigma_m.value_or(-1), 2.7, 1e-12);
    CHECK(!pts[1].errors.semi_major_m);
    CHECK_NEAR(pts[2].errors.lon_sigma_m.value_or(-1), 3.3, 1e-12);
    CHECK_NEAR(pts[3].errors.alt_sigma_m.value_or(-1), 5.2, 1e-12);
    CHECK(!pts[4].errors.lat_sigma_m);  // Estimates never leak into the next fix.
}
