#pragma once

#include <cmath>

struct WorldTime {
    double seconds = 450.0;
    double dayLength = 1200.0;
    double rate = 1.0;

    double phase() const { return std::fmod(seconds, dayLength) / dayLength; }
};

class WorldClock {
public:
    explicit WorldClock(WorldTime time = {}) : time_(isValid(time) ? time : WorldTime{}) {}
    const WorldTime& time() const { return time_; }

    static bool isValid(const WorldTime& time) {
        return std::isfinite(time.seconds) && time.seconds >= 0.0 &&
               std::isfinite(time.dayLength) && time.dayLength >= 1.0 &&
               std::isfinite(time.rate) && time.rate >= 0.0 && time.rate <= 1000.0;
    }

    void update(double elapsedSeconds) {
        if (!std::isfinite(elapsedSeconds) || elapsedSeconds <= 0.0) return;
        const double next = time_.seconds + elapsedSeconds * time_.rate;
        if (std::isfinite(next)) time_.seconds = next;
    }

    bool setHour(double hour) {
        if (!std::isfinite(hour) || hour < 0.0 || hour >= 24.0) return false;
        time_.seconds = std::floor(time_.seconds / time_.dayLength) * time_.dayLength + hour / 24.0 * time_.dayLength;
        return true;
    }

    bool setRate(double rate) {
        if (!std::isfinite(rate) || rate < 0.0 || rate > 1000.0) return false;
        time_.rate = rate;
        return true;
    }

private:
    WorldTime time_;
};
