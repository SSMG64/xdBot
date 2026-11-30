#pragma once

#include <cstdint>
#include <limits>
#include <random>

// RomuTrio with the exact seeding of geode::utils::random::Generator before Geode 5.8.0.
// Newer Geode versions seed differently, which would change what a macro seed maps to.
class SeedGenerator {
  public:
    using result_type = uint64_t;

    SeedGenerator() {
        std::random_device rd;
        uint32_t a = rd();
        uint32_t b = rd();
        seed((static_cast<uint64_t>(a) << 32) | b);
    }

    void seed(uint64_t value) { m_x = m_y = m_z = value; }

    result_type next() {
        uint64_t xp = m_x, yp = m_y, zp = m_z;
        m_x = 15241094284759029579u * zp;
        m_y = rotl(yp - xp, 12);
        m_z = rotl(zp - yp, 44);
        return xp;
    }

    int generate(int lo, int hi) {
        if (hi <= lo)
            return lo;
        std::uniform_int_distribution<int> dist(lo, hi - 1);
        return dist(*this);
    }

    result_type operator()() { return next(); }

    static constexpr result_type min() { return 0; }

    static constexpr result_type max() { return std::numeric_limits<result_type>::max(); }

  private:
    static constexpr uint64_t rotl(uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }

    uint64_t m_x;
    uint64_t m_y;
    uint64_t m_z;
};
