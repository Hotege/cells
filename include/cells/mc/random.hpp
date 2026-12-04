// Monte Carlo layer: portable pseudo random numbers.
//
// The standard distributions (std::uniform_int_distribution and friends) are
// implementation defined, so the same seed gives different sequences on
// libstdc++, libc++ and MSVC. Everything the simulation draws goes through the
// functions below instead.
#pragma once

#include <cstdint>
#include <limits>

namespace cells::mc {

// SplitMix64 step: advances `state` and returns a well mixed 64-bit value.
inline std::uint64_t splitMix64(std::uint64_t& state) {
    state += 0x9e3779b97f4a7c15ULL;
    std::uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

// Derives the seed of sub-stream `stream` from `seed`. The engine gives every
// trial its own stream, so a trial draws the same numbers no matter which
// thread runs it or in which order.
inline std::uint64_t streamSeed(std::uint64_t seed, std::uint64_t stream) {
    std::uint64_t state = seed;
    state = splitMix64(state) ^ stream;
    return splitMix64(state);
}

// xoshiro256** 1.0 by David Blackman and Sebastiano Vigna (public domain
// reference algorithm). Satisfies UniformRandomBitGenerator.
class Rng {
public:
    using result_type = std::uint64_t;

    explicit Rng(std::uint64_t seed) {
        for (std::uint64_t& word : state_) {
            word = splitMix64(seed);
        }
    }

    static constexpr result_type min() { return 0; }
    static constexpr result_type max() { return std::numeric_limits<result_type>::max(); }

    result_type operator()() {
        const std::uint64_t result = rotateLeft(state_[1] * 5, 7) * 9;
        const std::uint64_t t = state_[1] << 17;
        state_[2] ^= state_[0];
        state_[3] ^= state_[1];
        state_[1] ^= state_[2];
        state_[0] ^= state_[3];
        state_[2] ^= t;
        state_[3] = rotateLeft(state_[3], 45);
        return result;
    }

    // Uniform integer in [0, bound) without modulo bias (Lemire's method).
    // `bound` must be positive.
    std::uint32_t below(std::uint32_t bound) {
        std::uint64_t product = static_cast<std::uint64_t>(next32()) * bound;
        std::uint32_t low = static_cast<std::uint32_t>(product);
        if (low < bound) {
            const std::uint32_t threshold = (0U - bound) % bound;
            while (low < threshold) {
                product = static_cast<std::uint64_t>(next32()) * bound;
                low = static_cast<std::uint32_t>(product);
            }
        }
        return static_cast<std::uint32_t>(product >> 32);
    }

    // Uniform double in [0, 1) with 53 random bits.
    double uniform() { return static_cast<double>((*this)() >> 11) * 0x1.0p-53; }

private:
    std::uint64_t state_[4] = {0, 0, 0, 0};

    std::uint32_t next32() { return static_cast<std::uint32_t>((*this)() >> 32); }

    static std::uint64_t rotateLeft(std::uint64_t value, int shift) {
        return (value << shift) | (value >> (64 - shift));
    }
};

} // namespace cells::mc
