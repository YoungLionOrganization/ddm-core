// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "ddm/numeric.hpp"

namespace ddm::detail {
FloatResult add_float(FloatBits, FloatBits, FloatMode);
FloatResult subtract_float(FloatBits, FloatBits, FloatMode);
FloatResult multiply_float(FloatBits, FloatBits, FloatMode);
FloatResult divide_float(FloatBits, FloatBits, FloatMode);
}  // namespace ddm::detail
