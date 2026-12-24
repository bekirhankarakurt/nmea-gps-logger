#pragma once

#include "nmea/geo.hpp"
#include "nmea/messages.hpp"

#include <optional>

namespace nmea {

/// One position fix assembled from all sentences sharing a timestamp.
struct TrackPoint {
    double time_s{};      ///< Unix seconds when has_date, otherwise seconds of day.
    bool has_date{false};
    GeoPoint position;
    FixQuality quality{FixQuality::Invalid};
    std::optional<double> altitude_m;
    std::optional<double> speed_mps;
    std::optional<double> course_deg;
    std::optional<double> hdop;
    std::optional<int> satellites;
    ErrorEstimate errors;  ///< From GST; members are empty when the receiver sends none.
};

/// Merges GGA/RMC/GLL/GSA/VTG/GST/ZDA sentences of the same epoch into TrackPoints.
///
/// Receivers emit a burst of sentences per fix in no guaranteed order. The
/// assembler keys epochs by UTC time of day and closes an epoch when a timed
/// sentence (GGA/RMC/GLL) with a different time arrives, or on flush(). Untimed
/// sentences (GSA/VTG) enrich the currently open epoch. The position is taken
/// from GGA, then RMC, then GLL; void sentences never replace a valid one.
///
/// GST and ZDA describe an epoch but do not open or close one, because some
/// receivers send them ahead of the fix or with their own timing: a GST is
/// matched to the fix with the same timestamp. The date comes from the most
/// recent RMC or ZDA and is rolled over at midnight when neither follows.
class FixAssembler {
public:
    /// Feeds one message; returns a point when it closes a valid epoch.
    [[nodiscard]] std::optional<TrackPoint> feed(const Message& message);

    /// Closes the open epoch (call at end of input).
    [[nodiscard]] std::optional<TrackPoint> flush();

private:
    struct Epoch {
        std::optional<double> tod;
        std::optional<GeoPoint> gga_position;
        std::optional<GeoPoint> rmc_position;
        std::optional<GeoPoint> gll_position;  ///< Only set by a valid GLL.
        FixQuality gga_quality{FixQuality::Invalid};
        bool has_gga{false};
        bool rmc_valid{false};
        std::optional<FaaMode> rmc_mode;
        std::optional<FaaMode> gll_mode;
        std::optional<double> altitude_m;
        std::optional<double> speed_mps;
        std::optional<double> course_deg;
        std::optional<double> gga_hdop;
        std::optional<double> gsa_hdop;
        std::optional<int> satellites;
        ErrorEstimate errors;
        bool any{false};
    };

    /// Date known to apply at a given time of day.
    struct DateAnchor {
        Date date;
        double tod{};
    };

    /// GST received before the first timed sentence of its epoch.
    struct PendingErrors {
        double tod{};
        ErrorEstimate errors;
    };

    [[nodiscard]] std::optional<TrackPoint> begin_epoch(double tod);
    [[nodiscard]] std::optional<TrackPoint> close_epoch();
    void apply_date(const Date& date, double tod);
    void apply_errors(const Gst& gst);

    Epoch epoch_;
    std::optional<DateAnchor> date_;
    std::optional<DateAnchor> pending_date_;  ///< ZDA of a later epoch than the open one.
    std::optional<PendingErrors> pending_errors_;
    std::optional<double> last_unix_;
};

}  // namespace nmea
