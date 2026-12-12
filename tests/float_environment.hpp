// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cfenv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#if defined(__SSE2__) && defined(__FXSR__)
#include <immintrin.h>
#endif

namespace float_test {

template<class Function>
auto preserved(Function call) {
    const auto rounding = std::fegetround();
    const auto flags = std::fetestexcept(FE_ALL_EXCEPT);
#if defined(__SSE2__) && defined(__FXSR__)
    const auto csr = _mm_getcsr();
#endif
    auto result = call();
#if defined(__SSE2__) && defined(__FXSR__)
    if (_mm_getcsr() != csr) {
        std::fputs("FLOAT call changed MXCSR\n", stderr);
        std::abort();
    }
#endif
    if (std::fegetround() != rounding || std::fetestexcept(FE_ALL_EXCEPT) != flags) {
        std::fputs("FLOAT call changed rounding or exception flags\n", stderr);
        std::abort();
    }
    return result;
}

template<class Function>
void each_environment(Function test) {
    std::fenv_t saved{};
    if (std::feholdexcept(&saved) != 0) std::abort();
#if defined(__SSE2__) && defined(__FXSR__)
    // FXSAVE offset 28 holds MXCSR_MASK. A zero mask specifies the
    // architectural default, which excludes DAZ (bit 6).
    alignas(16) unsigned char image[512]{};
    _fxsave(image);
    unsigned mask{};
    std::memcpy(&mask, image + 28, sizeof(mask));
    if (!mask) mask = 0xffbfu;
#else
    std::fputs("Skipping MXCSR tests without SSE2 and FXSAVE\n", stderr);
#endif
    const auto exercise = [&] {
        if (std::feclearexcept(FE_ALL_EXCEPT) != 0) std::abort();
        test();
        if (std::feraiseexcept(FE_INEXACT) != 0) std::abort();
        test();
    };
    for (int mode : {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO}) {
        if (std::fesetround(mode) != 0) {
            std::fprintf(stderr, "Unsupported rounding mode %d\n", mode);
            continue;
        }
#if defined(__SSE2__) && defined(__FXSR__)
        const auto base = _mm_getcsr() & ~0x8040u;
        for (unsigned bits : {0u, 0x40u, 0x8000u, 0x8040u}) {
            if (bits & ~mask) {
                std::fprintf(stderr, "Unsupported MXCSR mode %#x\n", bits);
                continue;
            }
            _mm_setcsr(base | bits);
            exercise();
        }
#else
        exercise();
#endif
    }
    if (std::fesetenv(&saved) != 0) std::abort();
}

}  // namespace float_test
