// Monte Carlo layer: mergeable estimators.
//
// Every estimator can be filled independently and combined with merge(), which
// is what lets the engine split a run into chunks.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace cells::mc {

// Two-sided 95% quantile of the standard normal distribution.
constexpr double kZ95 = 1.959963984540054;

struct Interval {
    double low = 0.0;
    double high = 0.0;

    double halfWidth() const { return (high - low) * 0.5; }
};

// Streaming mean and variance (Welford; merge after Chan, Golub and LeVeque).
class RunningStat {
public:
    void add(double value) {
        ++count_;
        const double delta = value - mean_;
        mean_ += delta / static_cast<double>(count_);
        m2_ += delta * (value - mean_);
        min_ = std::min(min_, value);
        max_ = std::max(max_, value);
    }

    void merge(const RunningStat& other) {
        if (other.count_ == 0) {
            return;
        }
        if (count_ == 0) {
            *this = other;
            return;
        }
        const double na = static_cast<double>(count_);
        const double nb = static_cast<double>(other.count_);
        const double delta = other.mean_ - mean_;
        mean_ += delta * nb / (na + nb);
        m2_ += other.m2_ + delta * delta * na * nb / (na + nb);
        count_ += other.count_;
        min_ = std::min(min_, other.min_);
        max_ = std::max(max_, other.max_);
    }

    std::uint64_t count() const { return count_; }
    double mean() const { return mean_; }
    double min() const { return count_ ? min_ : 0.0; }
    double max() const { return count_ ? max_ : 0.0; }

    // Unbiased sample variance; 0 with fewer than two samples.
    double variance() const {
        return count_ > 1 ? m2_ / static_cast<double>(count_ - 1) : 0.0;
    }
    double stddev() const { return std::sqrt(variance()); }
    double standardError() const {
        return count_ ? std::sqrt(variance() / static_cast<double>(count_)) : 0.0;
    }

    // Normal approximation interval for the mean.
    Interval confidence(double z = kZ95) const {
        const double half = z * standardError();
        return {mean_ - half, mean_ + half};
    }

private:
    std::uint64_t count_ = 0;
    double mean_ = 0.0;
    double m2_ = 0.0;
    double min_ = std::numeric_limits<double>::infinity();
    double max_ = -std::numeric_limits<double>::infinity();
};

// Success counter for a probability estimate.
class Proportion {
public:
    void add(bool success) {
        ++trials_;
        successes_ += success ? 1U : 0U;
    }

    void merge(const Proportion& other) {
        trials_ += other.trials_;
        successes_ += other.successes_;
    }

    std::uint64_t successes() const { return successes_; }
    std::uint64_t trials() const { return trials_; }
    double estimate() const {
        return trials_ ? static_cast<double>(successes_) / static_cast<double>(trials_) : 0.0;
    }

    // Wilson score interval. Unlike the plain normal interval it stays inside
    // [0, 1] and does not collapse to zero width when every trial agrees.
    Interval wilson(double z = kZ95) const {
        if (trials_ == 0) {
            return {0.0, 1.0};
        }
        const double n = static_cast<double>(trials_);
        const double p = estimate();
        const double z2 = z * z;
        const double denominator = 1.0 + z2 / n;
        const double center = (p + z2 / (2.0 * n)) / denominator;
        const double half = z * std::sqrt(p * (1.0 - p) / n + z2 / (4.0 * n * n)) / denominator;
        return {std::max(0.0, center - half), std::min(1.0, center + half)};
    }

private:
    std::uint64_t successes_ = 0;
    std::uint64_t trials_ = 0;
};

} // namespace cells::mc
