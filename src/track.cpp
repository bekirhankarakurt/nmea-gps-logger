#include "nmea/track.hpp"

#include <cmath>
#include <type_traits>

namespace nmea {

namespace {
constexpr double kSameEpochTolerance = 1e-3;
constexpr double kHalfDay = kSecondsPerDay / 2.0;

[[nodiscard]] bool same_epoch(double a, double b) noexcept { return std::fabs(a - b) <= kSameEpochTolerance; }

/// GGA-style quality for a valid GLL, which only carries the FAA mode.
[[nodiscard]] FixQuality quality_from_mode(FaaMode mode) noexcept {
    switch (mode) {
        case FaaMode::Autonomous: return FixQuality::Gps;
        case FaaMode::Differential: return FixQuality::Dgps;
        case FaaMode::Estimated: return FixQuality::Estimated;
        case FaaMode::Manual: return FixQuality::Manual;
        case FaaMode::Simulated: return FixQuality::Simulation;
        case FaaMode::NotValid: return FixQuality::Invalid;
        case FaaMode::Precise: return FixQuality::Pps;
        case FaaMode::RtkFixed: return FixQuality::RtkFixed;
        case FaaMode::RtkFloat: return FixQuality::RtkFloat;
    }
    return FixQuality::Gps;
}
}  // namespace

std::optional<TrackPoint> FixAssembler::begin_epoch(double tod) {
    if (epoch_.tod && same_epoch(*epoch_.tod, tod)) {
        return std::nullopt;
    }
    auto closed = flush();
    epoch_.tod = tod;
    if (pending_errors_ && same_epoch(pending_errors_->tod, tod)) {
        epoch_.errors = pending_errors_->errors;
    }
    pending_errors_.reset();
    return closed;
}

void FixAssembler::apply_date(const Date& date, double tod) {
    if (epoch_.any && epoch_.tod && !same_epoch(*epoch_.tod, tod)) {
        if (date_) {
            // The open epoch keeps the date it already has.
            pending_date_ = DateAnchor{date, tod};
            return;
        }
        if (*epoch_.tod - tod > kHalfDay) {
            // First date of the stream, sent just after midnight: the open epoch is still on the day before.
            const auto day_before = days_from_civil(date.year, date.month, date.day) - 1;
            date_ = DateAnchor{civil_from_days(day_before), *epoch_.tod};
            return;
        }
    }
    date_ = DateAnchor{date, tod};
}

void FixAssembler::apply_errors(const Gst& gst) {
    if (!gst.time) {
        epoch_.errors = gst.errors;
        return;
    }
    const double tod = gst.time->seconds_of_day();
    if (epoch_.tod && same_epoch(*epoch_.tod, tod)) {
        epoch_.errors = gst.errors;
    } else {
        pending_errors_ = PendingErrors{tod, gst.errors};
    }
}

std::optional<TrackPoint> FixAssembler::feed(const Message& message) {
    std::optional<TrackPoint> closed;
    std::visit(
        [&](const auto& m) {
            using T = std::decay_t<decltype(m)>;
            if constexpr (std::is_same_v<T, Gga>) {
                if (m.time) {
                    closed = begin_epoch(m.time->seconds_of_day());
                }
                epoch_.has_gga = true;
                epoch_.gga_quality = m.quality;
                epoch_.gga_position = m.position;
                epoch_.altitude_m = m.altitude_m;
                epoch_.gga_hdop = m.hdop;
                epoch_.satellites = m.satellites;
            } else if constexpr (std::is_same_v<T, Rmc>) {
                if (m.time) {
                    closed = begin_epoch(m.time->seconds_of_day());
                    if (m.date) {
                        date_ = DateAnchor{*m.date, m.time->seconds_of_day()};
                    }
                }
                epoch_.rmc_valid = m.valid;
                epoch_.rmc_mode = m.mode;
                epoch_.rmc_position = m.position;
                if (m.speed_knots) {
                    epoch_.speed_mps = *m.speed_knots * kKnotsToMps;
                }
                if (m.course_deg) {
                    epoch_.course_deg = m.course_deg;
                }
            } else if constexpr (std::is_same_v<T, Gsa>) {
                if (m.hdop) {
                    epoch_.gsa_hdop = m.hdop;
                }
            } else if constexpr (std::is_same_v<T, Vtg>) {
                if (!epoch_.speed_mps) {
                    if (m.speed_kmh) {
                        epoch_.speed_mps = *m.speed_kmh * kKmhToMps;
                    } else if (m.speed_knots) {
                        epoch_.speed_mps = *m.speed_knots * kKnotsToMps;
                    }
                }
                if (!epoch_.course_deg && m.course_true_deg) {
                    epoch_.course_deg = m.course_true_deg;
                }
            } else if constexpr (std::is_same_v<T, Gll>) {
                if (m.time) {
                    closed = begin_epoch(m.time->seconds_of_day());
                }
                if (m.valid && m.position) {
                    epoch_.gll_position = m.position;
                    epoch_.gll_mode = m.mode;
                }
            } else if constexpr (std::is_same_v<T, Zda>) {
                if (m.time && m.date) {
                    apply_date(*m.date, m.time->seconds_of_day());
                }
            } else if constexpr (std::is_same_v<T, Gst>) {
                apply_errors(m);
            }
            // GSV carries no fix information; ZDA and GST only annotate a fix.
            if constexpr (!std::is_same_v<T, Gsv> && !std::is_same_v<T, Zda> && !std::is_same_v<T, Gst>) {
                epoch_.any = true;
            }
        },
        message);
    return closed;
}

std::optional<TrackPoint> FixAssembler::flush() {
    std::optional<TrackPoint> closed;
    if (epoch_.any) {
        closed = close_epoch();
    }
    epoch_ = Epoch{};
    if (pending_date_) {
        date_ = pending_date_;
        pending_date_.reset();
    }
    return closed;
}

std::optional<TrackPoint> FixAssembler::close_epoch() {
    const Epoch e = epoch_;
    epoch_.any = false;
    if (!e.tod) {
        return std::nullopt;
    }
    const bool gga_ok = e.has_gga && e.gga_quality != FixQuality::Invalid && e.gga_position;
    const bool rmc_ok = e.rmc_valid && e.rmc_position;

    TrackPoint p;
    if (gga_ok) {
        p.position = *e.gga_position;
        p.quality = e.gga_quality;
    } else if (rmc_ok) {
        p.position = *e.rmc_position;
        p.quality = e.rmc_mode == FaaMode::Differential ? FixQuality::Dgps : FixQuality::Gps;
    } else if (e.gll_position) {
        p.position = *e.gll_position;
        p.quality = quality_from_mode(e.gll_mode.value_or(FaaMode::Autonomous));
    } else {
        return std::nullopt;
    }
    p.altitude_m = e.altitude_m;
    p.speed_mps = e.speed_mps;
    p.course_deg = e.course_deg;
    p.hdop = e.gga_hdop ? e.gga_hdop : e.gsa_hdop;
    p.satellites = e.satellites;
    p.errors = e.errors;

    if (date_) {
        const Date& d = date_->date;
        double unix = static_cast<double>(days_from_civil(d.year, d.month, d.day)) * kSecondsPerDay + *e.tod;
        // The stream may cross midnight after the last RMC or ZDA set the date.
        if (*e.tod + kHalfDay < date_->tod) {
            unix += kSecondsPerDay;
        }
        if (last_unix_ && unix + kHalfDay < *last_unix_) {
            unix += kSecondsPerDay;
        }
        p.time_s = unix;
        p.has_date = true;
        last_unix_ = unix;
    } else {
        p.time_s = *e.tod;
        p.has_date = false;
    }
    return p;
}

}  // namespace nmea
