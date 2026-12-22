// The reverb pool sized for the largest algorithm: each region holds the largest of the eight algorithms' footprints
// (plate.h, rmx.h, hall.h, canyon.h, flange.h, massive.h, bloom.h, abyss.h), so adding a larger one grows the
// pool. The engine owns and clears it (NOLOAD on the Seed: the fast region in D2 SRAM, the slow one in SDRAM).
// Host-portable.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "../memory.h"
#include "abyss.h"
#include "bloom.h"
#include "canyon.h"
#include "hall.h"
#include "massive.h"
#include "plate.h"
#include "reverb.h"
#include "rmx.h"
#include "flange.h"

namespace btdsp {

constexpr size_t kReverbFastFloats =
    std::max({kPlateFastFloats, kRmxFastFloats, kHallFastFloats, kCanyonFastFloats, kFlangeFastFloats,
              kMassiveFastFloats, kBloomFastFloats, kAbyssFastFloats});
constexpr size_t kReverbSlowFloats =
    std::max({kPlateSlowFloats, kRmxSlowFloats, kHallSlowFloats, kCanyonSlowFloats, kFlangeSlowFloats,
              kMassiveSlowFloats, kBloomSlowFloats, kAbyssSlowFloats});
constexpr size_t kReverbPoolFloats = kReverbFastFloats + kReverbSlowFloats;

// Zeroes pool floats [from, from + n): indices below kReverbFastFloats are in p.fast, the rest in p.slow.
BT_ITCM inline void ClearPool(const ReverbPool& p, size_t from, size_t n) {
    const size_t to = from + n;
    if (from < kReverbFastFloats) {
        const size_t e = std::min(to, kReverbFastFloats);
        std::memset(p.fast + from, 0, (e - from) * sizeof(float));
        from = e;
    }
    if (from < to) std::memset(p.slow + (from - kReverbFastFloats), 0, (to - from) * sizeof(float));
}

}  // namespace btdsp
