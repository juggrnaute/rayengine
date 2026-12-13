// RayEngine - preprocessor helpers for RAY_COMPONENT: calls a macro once per listed field (up to 16;
// none is fine). Needs a standard preprocessor (__VA_OPT__): on Visual Studio, /Zc:preprocessor,
// which the project's CMake file sets.
#pragma once

#define RAY_DETAIL_EXPAND(x) x
#define RAY_DETAIL_FE_0(M, T)
#define RAY_DETAIL_FE_1(M, T, a) M(T, a)
#define RAY_DETAIL_FE_2(M, T, a, ...) M(T, a) RAY_DETAIL_FE_1(M, T, __VA_ARGS__)
#define RAY_DETAIL_FE_3(M, T, a, ...) M(T, a) RAY_DETAIL_FE_2(M, T, __VA_ARGS__)
#define RAY_DETAIL_FE_4(M, T, a, ...) M(T, a) RAY_DETAIL_FE_3(M, T, __VA_ARGS__)
#define RAY_DETAIL_FE_5(M, T, a, ...) M(T, a) RAY_DETAIL_FE_4(M, T, __VA_ARGS__)
#define RAY_DETAIL_FE_6(M, T, a, ...) M(T, a) RAY_DETAIL_FE_5(M, T, __VA_ARGS__)
#define RAY_DETAIL_FE_7(M, T, a, ...) M(T, a) RAY_DETAIL_FE_6(M, T, __VA_ARGS__)
#define RAY_DETAIL_FE_8(M, T, a, ...) M(T, a) RAY_DETAIL_FE_7(M, T, __VA_ARGS__)
#define RAY_DETAIL_FE_9(M, T, a, ...) M(T, a) RAY_DETAIL_FE_8(M, T, __VA_ARGS__)
#define RAY_DETAIL_FE_10(M, T, a, ...) M(T, a) RAY_DETAIL_FE_9(M, T, __VA_ARGS__)
#define RAY_DETAIL_FE_11(M, T, a, ...) M(T, a) RAY_DETAIL_FE_10(M, T, __VA_ARGS__)
#define RAY_DETAIL_FE_12(M, T, a, ...) M(T, a) RAY_DETAIL_FE_11(M, T, __VA_ARGS__)
#define RAY_DETAIL_FE_13(M, T, a, ...) M(T, a) RAY_DETAIL_FE_12(M, T, __VA_ARGS__)
#define RAY_DETAIL_FE_14(M, T, a, ...) M(T, a) RAY_DETAIL_FE_13(M, T, __VA_ARGS__)
#define RAY_DETAIL_FE_15(M, T, a, ...) M(T, a) RAY_DETAIL_FE_14(M, T, __VA_ARGS__)
#define RAY_DETAIL_FE_16(M, T, a, ...) M(T, a) RAY_DETAIL_FE_15(M, T, __VA_ARGS__)
#define RAY_DETAIL_FE_PICK(_0, _1, _2, _3, _4, _5, _6, _7, _8, _9, _10, _11, _12, _13, _14, _15, _16, NAME, ...) NAME
// RAY_DETAIL_FOR_EACH(M, T, a, b, c) is M(T, a) M(T, b) M(T, c).
#define RAY_DETAIL_FOR_EACH(M, T, ...)                                                                                        \
    RAY_DETAIL_EXPAND(RAY_DETAIL_FE_PICK(_0 __VA_OPT__(, ) __VA_ARGS__, RAY_DETAIL_FE_16, RAY_DETAIL_FE_15, RAY_DETAIL_FE_14,  \
        RAY_DETAIL_FE_13, RAY_DETAIL_FE_12, RAY_DETAIL_FE_11, RAY_DETAIL_FE_10, RAY_DETAIL_FE_9, RAY_DETAIL_FE_8,              \
        RAY_DETAIL_FE_7, RAY_DETAIL_FE_6, RAY_DETAIL_FE_5, RAY_DETAIL_FE_4, RAY_DETAIL_FE_3, RAY_DETAIL_FE_2, RAY_DETAIL_FE_1,  \
        RAY_DETAIL_FE_0)(M, T __VA_OPT__(, ) __VA_ARGS__))
