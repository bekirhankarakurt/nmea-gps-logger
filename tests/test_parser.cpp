#include "nmea/parser.hpp"
#include "test_framework.hpp"

using namespace nmea;

namespace {
template <typename T>
T as(const Result<Message>& r) {
    REQUIRE(r.ok());
    REQUIRE(std::holds_alternative<T>(r.value()));
    return std::get<T>(r.value());
}
}  // namespace

TEST(gga_full) {
    const auto r = parse("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47");
    const auto m = as<Gga>(r);
    CHECK_EQ(m.talker, "GP");
    REQUIRE(m.time.has_value());
    CHECK_EQ(m.time->hour, 12);
    CHECK_EQ(m.time->minute, 35);
    CHECK_NEAR(m.time->second, 19.0, 1e-9);
    REQUIRE(m.position.has_value());
    CHECK_NEAR(m.position->lat_deg, 48.0 + 7.038 / 60.0, 1e-9);
    CHECK_NEAR(m.position->lon_deg, 11.0 + 31.0 / 60.0, 1e-9);
    CHECK(m.quality == FixQuality::Gps);
    CHECK_EQ(m.satellites.value_or(-1), 8);
    CHECK_NEAR(m.hdop.value_or(0), 0.9, 1e-9);
    CHECK_NEAR(m.altitude_m.value_or(0), 545.4, 1e-9);
    CHECK_NEAR(m.geoid_separation_m.value_or(0), 46.9, 1e-9);
    CHECK(!m.dgps_age_s);
    CHECK_EQ(message_type(r.value()), "GGA");
}

TEST(gga_southern_western_and_dgps) {
    const auto r = parse(make_sentence("GNGGA,000001.50,3351.4300,S,15112.6500,W,2,12,0.6,10.0,M,20.0,M,1.2,0137"));
    const auto m = as<Gga>(r);
    CHECK_NEAR(m.position->lat_deg, -(33.0 + 51.43 / 60.0), 1e-9);
    CHECK_NEAR(m.position->lon_deg, -(151.0 + 12.65 / 60.0), 1e-9);
    CHECK(m.quality == FixQuality::Dgps);
    CHECK_NEAR(m.time->second, 1.5, 1e-9);
    CHECK_NEAR(m.dgps_age_s.value_or(0), 1.2, 1e-9);
    CHECK_EQ(m.dgps_station.value_or(0), 137);
}

TEST(gga_no_fix_has_empty_fields) {
    const auto m = as<Gga>(parse(make_sentence("GPGGA,083140.00,,,,,0,00,99.9,,M,,M,,")));
    CHECK(m.quality == FixQuality::Invalid);
    CHECK(!m.position);
    CHECK(!m.altitude_m);
}

TEST(gga_rejects_corrupt_fields) {
    CHECK(parse(make_sentence("GPGGA,123519,4807.038,X,01131.000,E,1,08,0.9,545.4,M,46.9,M,,")).error() ==
          ParseError::BadField);
    CHECK(parse(make_sentence("GPGGA,123519,4867.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,")).error() ==
          ParseError::BadField);
    CHECK(parse(make_sentence("GPGGA,123519,4807.038,N,,,1,08,0.9,545.4,M,46.9,M,,")).error() ==
          ParseError::BadField);
    CHECK(parse(make_sentence("GPGGA,256019,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,")).error() ==
          ParseError::BadField);
    CHECK(parse(make_sentence("GPGGA,123519,4807.038,N,01131.000,E,9,08,0.9,545.4,M,46.9,M,,")).error() ==
          ParseError::BadField);
    CHECK(parse(make_sentence("GPGGA,123519,4807.038,N,01131.000,E,1,08,abc,545.4,M,46.9,M,,")).error() ==
          ParseError::BadField);
    CHECK(parse(make_sentence("GPGGA,123519,4807.038,N")).error() == ParseError::MissingField);
}

TEST(non_finite_numbers_are_rejected) {
    CHECK(parse(make_sentence("GPGGA,123519,nan,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,")).error() ==
          ParseError::BadField);
    CHECK(parse(make_sentence("GPGGA,123519,4807.038,N,01131.000,E,1,08,nan,545.4,M,46.9,M,,")).error() ==
          ParseError::BadField);
    CHECK(parse(make_sentence("GPVTG,054.7,T,034.4,M,inf,N,010.2,K,A")).error() == ParseError::BadField);
}

TEST(rmc_full) {
    const auto r = parse("$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A");
    const auto m = as<Rmc>(r);
    CHECK(m.valid);
    CHECK_NEAR(m.speed_knots.value_or(0), 22.4, 1e-9);
    CHECK_NEAR(m.course_deg.value_or(0), 84.4, 1e-9);
    REQUIRE(m.date.has_value());
    CHECK_EQ(m.date->year, 1994);
    CHECK_EQ(m.date->month, 3);
    CHECK_EQ(m.date->day, 23);
    CHECK_NEAR(m.magnetic_variation_deg.value_or(0), -3.1, 1e-9);
    CHECK(!m.mode);
}

TEST(rmc_mode_and_void) {
    const auto a = as<Rmc>(parse(make_sentence("GNRMC,083000.00,A,3953.5196,N,03246.8000,E,1.0,90.0,140526,,,D")));
    CHECK(a.mode == FaaMode::Differential);
    CHECK_EQ(a.date->year, 2026);
    const auto v = as<Rmc>(parse(make_sentence("GPRMC,083000.00,V,,,,,,,140526,,,N")));
    CHECK(!v.valid);
    CHECK(!v.position);
    const auto n = as<Rmc>(parse(make_sentence("GPRMC,083000.00,A,3953.5196,N,03246.8000,E,,,140526,,,N")));
    CHECK(!n.valid);  // Mode 'N' overrides status.
    CHECK(parse(make_sentence("GPRMC,083000.00,X,,,,,,,140526,,")).error() == ParseError::BadField);
    CHECK(parse(make_sentence("GPRMC,083000.00,A,,,,,,,141326,,")).error() == ParseError::BadField);
    CHECK(parse(make_sentence("GPRMC,083000.00,A,,,,,,,140526,,,Q")).error() == ParseError::BadField);
}

TEST(gsa_full) {
    const auto r = parse(make_sentence("GNGSA,A,3,02,05,07,09,13,15,,,,,,,1.4,0.8,1.2,1"));
    const auto m = as<Gsa>(r);
    CHECK(m.automatic);
    CHECK(m.fix_type == GsaFixType::Fix3D);
    CHECK_EQ(m.satellites.size(), 6U);
    CHECK_EQ(m.satellites.front(), 2);
    CHECK_NEAR(m.pdop.value_or(0), 1.4, 1e-9);
    CHECK_NEAR(m.hdop.value_or(0), 0.8, 1e-9);
    CHECK_NEAR(m.vdop.value_or(0), 1.2, 1e-9);
    CHECK_EQ(m.system_id.value_or(0), 1);
    CHECK(parse(make_sentence("GPGSA,A,7,,,,,,,,,,,,,1,1,1")).error() == ParseError::BadField);
    CHECK(parse(make_sentence("GPGSA,Z,3,,,,,,,,,,,,,1,1,1")).error() == ParseError::BadField);
    CHECK(parse(make_sentence("GPGSA,A,3")).error() == ParseError::MissingField);
}

TEST(gsv_blocks_padding_and_signal_id) {
    const auto m = as<Gsv>(parse(make_sentence("GPGSV,3,3,10,30,21,330,36,24,04,210,")));
    CHECK_EQ(m.total_messages, 3);
    CHECK_EQ(m.message_number, 3);
    CHECK_EQ(m.satellites_in_view, 10);
    REQUIRE(m.satellites.size() == 2U);
    CHECK_EQ(m.satellites[1].prn, 24);
    CHECK(!m.satellites[1].snr_db);
    CHECK(!m.signal_id);

    const auto s = as<Gsv>(parse(make_sentence("GLGSV,1,1,01,65,40,100,35,1")));
    CHECK_EQ(s.signal_id.value_or(0), 1);
    CHECK_EQ(s.talker, "GL");

    const auto empty = as<Gsv>(parse(make_sentence("GPGSV,1,1,00")));
    CHECK(empty.satellites.empty());

    CHECK(parse(make_sentence("GPGSV,1,2,04,01,02,003,40")).error() == ParseError::BadField);
    CHECK(parse(make_sentence("GPGSV,1,1,04,01,02")).error() == ParseError::MissingField);
}

TEST(vtg_full) {
    const auto m = as<Vtg>(parse(make_sentence("GPVTG,054.7,T,034.4,M,005.5,N,010.2,K,A")));
    CHECK_NEAR(m.course_true_deg.value_or(0), 54.7, 1e-9);
    CHECK_NEAR(m.course_magnetic_deg.value_or(0), 34.4, 1e-9);
    CHECK_NEAR(m.speed_knots.value_or(0), 5.5, 1e-9);
    CHECK_NEAR(m.speed_kmh.value_or(0), 10.2, 1e-9);
    CHECK(m.mode == FaaMode::Autonomous);
    CHECK(parse(make_sentence("GPVTG,054.7,T,034.4,M,-1,N,010.2,K")).error() == ParseError::BadField);
    CHECK(parse(make_sentence("GPVTG,054.7,T")).error() == ParseError::MissingField);
}

TEST(gll_full) {
    const auto r = parse("$GPGLL,4717.11364,N,00833.91565,E,092321.00,A,A*60");
    const auto m = as<Gll>(r);
    CHECK_EQ(message_type(r.value()), "GLL");
    CHECK_EQ(m.talker, "GP");
    CHECK(m.valid);
    CHECK(m.mode == FaaMode::Autonomous);
    REQUIRE(m.position.has_value());
    CHECK_NEAR(m.position->lat_deg, 47.285227333, 1e-9);
    CHECK_NEAR(m.position->lon_deg, 8.565260833, 1e-9);
    REQUIRE(m.time.has_value());
    CHECK_NEAR(m.time->seconds_of_day(), 33801.0, 1e-9);
}

TEST(gll_without_mode_and_other_talkers) {
    const auto old = as<Gll>(parse("$GPGLL,4916.45,N,12311.12,W,225444,A*31"));
    CHECK(old.valid);
    CHECK(!old.mode);
    CHECK_NEAR(old.position->lat_deg, 49.274166667, 1e-9);
    CHECK_NEAR(old.position->lon_deg, -123.185333333, 1e-9);
    const auto empty_mode = as<Gll>(parse("$GPGLL,4916.45,N,12311.12,W,225444,A,*1D"));
    CHECK(empty_mode.valid);
    CHECK(!empty_mode.mode);
    const auto south = as<Gll>(parse(make_sentence("GAGLL,3351.4300,S,15112.6500,E,000001.50,A,D")));
    CHECK_EQ(south.talker, "GA");
    CHECK(south.mode == FaaMode::Differential);
    CHECK_NEAR(south.position->lat_deg, -33.857166667, 1e-9);
}

TEST(gll_void) {
    const auto v = as<Gll>(parse(make_sentence("GNGLL,,,,,083000.00,V,N")));
    CHECK(!v.valid);
    CHECK(!v.position);
    CHECK(v.time.has_value());
    const auto n = as<Gll>(parse(make_sentence("GNGLL,3953.5196,N,03246.8000,E,083000.00,A,N")));
    CHECK(!n.valid);  // Mode 'N' overrides status.
    const auto blank = as<Gll>(parse(make_sentence("GNGLL,,,,,,")));
    CHECK(!blank.valid);  // A missing status is never treated as valid.
    CHECK(!blank.time);
}

TEST(gll_rejects_corrupt_fields) {
    CHECK(parse("$GPGLL,4717.11364,N,00833.91565,E,092321.00,A,A*61").error() == ParseError::ChecksumMismatch);
    CHECK(parse(make_sentence("GPGLL,4916.45,N,12311.12,W")).error() == ParseError::MissingField);
    for (const char* body : {
             "GPGLL,4916.45,N,12311.12,W,225444,X",    // unknown status
             "GPGLL,4916.45,N,12311.12,W,225444,AA",   // status too long
             "GPGLL,4916.45,N,12311.12,W,225444,A,Q",  // unknown mode
             "GPGLL,4916.45,E,12311.12,W,225444,A",    // wrong hemisphere letter
             "GPGLL,4916.45,,12311.12,W,225444,A",     // missing hemisphere
             "GPGLL,4916.45,N,,,225444,A",             // half a position
             "GPGLL,9000.01,N,12311.12,W,225444,A",    // latitude beyond the pole
             "GPGLL,4916.45,N,18000.01,W,225444,A",    // longitude beyond 180
             "GPGLL,4916.45,N,12311.12,W,245444,A",    // hour 24
             "GPGLL,4916.45,N,12311.12,W,2254,A",      // truncated time
         }) {
        const auto r = parse(make_sentence(body));
        REQUIRE(!r.ok());
        CHECK_EQ(to_string(r.error()), "bad-field");
    }
}

TEST(rmc_validates_calendar_date) {
    const auto with_date = [](const std::string& ddmmyy) {
        return parse(make_sentence("GPRMC,083000.00,A,3953.5196,N,03246.8055,E,1.0,90.0," + ddmmyy + ",,,A"));
    };
    for (const char* ddmmyy : {"310126", "280226", "290224", "290200", "290280", "300426", "311299"}) {
        const auto r = with_date(ddmmyy);
        REQUIRE(r.ok());
        CHECK(as<Rmc>(r).date.has_value());
    }
    CHECK(!as<Rmc>(with_date("")).date);
    for (const char* ddmmyy : {
             "310226",   // 31 February
             "300224",   // 30 February in a leap year
             "290226",   // not a leap year
             "290281",   // 1981 is not a leap year
             "310426",   // April has 30 days
             "310626",   // June
             "310926",   // September
             "311126",   // November
             "320126",   // day 32
             "000126",   // day 0
             "010026",   // month 0
             "011326",   // month 13
             "-10126",   // negative day
             "0101-1",   // negative year
             "01x126",   // not a number
             "01012026"  // four-digit year
         }) {
        const auto r = with_date(ddmmyy);
        REQUIRE(!r.ok());
        CHECK_EQ(to_string(r.error()), "bad-field");
    }
}

TEST(zda_full) {
    const auto r = parse("$GPZDA,082710.00,16,09,2002,00,00*64");
    const auto m = as<Zda>(r);
    CHECK_EQ(message_type(r.value()), "ZDA");
    REQUIRE(m.time.has_value());
    CHECK_NEAR(m.time->seconds_of_day(), 30430.0, 1e-9);
    REQUIRE(m.date.has_value());
    CHECK_EQ(m.date->year, 2002);
    CHECK_EQ(m.date->month, 9);
    CHECK_EQ(m.date->day, 16);
    CHECK_EQ(m.zone_offset_min.value_or(-1), 0);
}

TEST(zda_zone_offset) {
    const auto zone = [](const std::string& fields) {
        return as<Zda>(parse(make_sentence("GNZDA,082710.00,16,09,2026," + fields))).zone_offset_min;
    };
    CHECK_EQ(zone("-03,00").value_or(0), -180);
    CHECK_EQ(zone("-05,30").value_or(0), -330);
    CHECK_EQ(zone("-05,-30").value_or(0), -330);
    CHECK_EQ(zone("+03,30").value_or(0), 210);
    CHECK_EQ(zone("-00,30").value_or(0), -30);
    CHECK_EQ(zone("05,").value_or(0), 300);
    CHECK(!zone(","));
}

TEST(zda_empty_fields_and_leap_second) {
    const auto empty = as<Zda>(parse(make_sentence("GPZDA,,,,,,")));
    CHECK(!empty.time);
    CHECK(!empty.date);
    CHECK(!empty.zone_offset_min);

    const auto time_only = as<Zda>(parse(make_sentence("GPZDA,082710.00,,,,,")));
    CHECK(time_only.time.has_value());
    CHECK(!time_only.date);

    const auto leap = as<Zda>(parse("$GPZDA,235960.00,31,12,2016,00,00*69"));
    REQUIRE(leap.time.has_value());
    CHECK_NEAR(leap.time->second, 60.0, 1e-9);
    CHECK_NEAR(leap.time->seconds_of_day(), 86400.0, 1e-9);
    CHECK(as<Zda>(parse(make_sentence("GPZDA,000000.00,29,02,2024,00,00"))).date.has_value());
}

TEST(zda_rejects_corrupt_fields) {
    CHECK(parse(make_sentence("GPZDA,082710.00,16,09,2002")).error() == ParseError::MissingField);
    for (const char* body : {
             "GPZDA,235961.00,31,12,2016,00,00",   // second 61
             "GPZDA,120060.00,31,12,2016,00,00",   // leap second in the middle of a day
             "GPZDA,082710.00,29,02,2026,00,00",   // not a leap year
             "GPZDA,082710.00,31,04,2026,00,00",   // April has 30 days
             "GPZDA,082710.00,00,09,2026,00,00",   // day 0
             "GPZDA,082710.00,16,13,2026,00,00",   // month 13
             "GPZDA,082710.00,16,09,26,00,00",     // two-digit year
             "GPZDA,082710.00,16,,2026,00,00",     // incomplete date
             "GPZDA,082710.00,1x,09,2026,00,00",   // not a number
             "GPZDA,082710.00,16,09,2026,15,00",   // zone beyond any real offset
             "GPZDA,082710.00,16,09,2026,00,60",   // zone minutes
             "GPZDA,082710.00,16,09,2026,05,-30",  // contradicting signs
             "GPZDA,082710.00,16,09,2026,,30",     // minutes without hours
         }) {
        const auto r = parse(make_sentence(body));
        REQUIRE(!r.ok());
        CHECK_EQ(to_string(r.error()), "bad-field");
    }
}

TEST(gst_full) {
    const auto r = parse("$GPGST,172814.0,0.006,0.023,0.020,273.6,0.023,0.020,0.031*6A");
    const auto m = as<Gst>(r);
    CHECK_EQ(message_type(r.value()), "GST");
    REQUIRE(m.time.has_value());
    CHECK_NEAR(m.time->seconds_of_day(), 62894.0, 1e-9);
    CHECK_NEAR(m.errors.range_rms_m.value_or(-1), 0.006, 1e-12);
    CHECK_NEAR(m.errors.semi_major_m.value_or(-1), 0.023, 1e-12);
    CHECK_NEAR(m.errors.semi_minor_m.value_or(-1), 0.020, 1e-12);
    CHECK_NEAR(m.errors.orientation_deg.value_or(-1), 273.6, 1e-12);
    CHECK_NEAR(m.errors.lat_sigma_m.value_or(-1), 0.023, 1e-12);
    CHECK_NEAR(m.errors.lon_sigma_m.value_or(-1), 0.020, 1e-12);
    CHECK_NEAR(m.errors.alt_sigma_m.value_or(-1), 0.031, 1e-12);
}

TEST(gst_empty_fields) {
    // Receivers without an ellipse solution leave those three fields blank.
    const auto m = as<Gst>(parse("$GPGST,082356.00,1.8,,,,1.7,1.3,2.2*7E"));
    CHECK_NEAR(m.errors.range_rms_m.value_or(-1), 1.8, 1e-12);
    CHECK(!m.errors.semi_major_m);
    CHECK(!m.errors.semi_minor_m);
    CHECK(!m.errors.orientation_deg);
    CHECK_NEAR(m.errors.lat_sigma_m.value_or(-1), 1.7, 1e-12);
    CHECK_NEAR(m.errors.lon_sigma_m.value_or(-1), 1.3, 1e-12);
    CHECK_NEAR(m.errors.alt_sigma_m.value_or(-1), 2.2, 1e-12);

    const auto blank = as<Gst>(parse(make_sentence("GLGST,,,,,,,,")));
    CHECK_EQ(blank.talker, "GL");
    CHECK(!blank.time);
    CHECK(!blank.errors.range_rms_m);
    CHECK(!blank.errors.alt_sigma_m);
}

TEST(gst_rejects_corrupt_fields) {
    CHECK(parse(make_sentence("GPGST,082356.00,1.8,,,,1.7,1.3")).error() == ParseError::MissingField);
    for (const char* body : {
             "GPGST,082356.00,-1.8,,,,1.7,1.3,2.2",          // negative RMS
             "GPGST,082356.00,1.8,-2.0,1.0,45,1.7,1.3,2.2",  // negative axis
             "GPGST,082356.00,1.8,2.0,1.0,361,1.7,1.3,2.2",  // orientation out of range
             "GPGST,082356.00,1.8,,,,1.7,-1.3,2.2",          // negative sigma
             "GPGST,082356.00,1.8,,,,1.7,1.3,abc",           // not a number
             "GPGST,082356.00,nan,,,,1.7,1.3,2.2",           // not finite
             "GPGST,086056.00,1.8,,,,1.7,1.3,2.2",           // minute 60
         }) {
        const auto r = parse(make_sentence(body));
        REQUIRE(!r.ok());
        CHECK_EQ(to_string(r.error()), "bad-field");
    }
}

TEST(unsupported_and_checksum_options) {
    CHECK(parse(make_sentence("GPXTE,A,A,0.67,L,N")).error() == ParseError::UnsupportedType);
    CHECK(parse(make_sentence("PGRMZ,3250,f,3")).error() == ParseError::UnsupportedType);
    CHECK(parse("$GPVTG,054.7,T,034.4,M,005.5,N,010.2,K").error() == ParseError::MissingChecksum);
    ParseOptions lenient;
    lenient.require_checksum = false;
    CHECK(parse("$GPVTG,054.7,T,034.4,M,005.5,N,010.2,K", lenient).ok());
}

TEST(fix_quality_names) {
    CHECK_EQ(to_string(FixQuality::RtkFixed), "RTK");
    CHECK_EQ(to_string(FixQuality::Invalid), "NOFIX");
    CHECK_EQ(to_string(FixQuality::Gps), "GPS");
}
