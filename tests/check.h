#pragma once
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
struct TestCase {
    const char* name;
    std::function<void()> fn;
};
inline std::vector<TestCase>& tests() {
    static std::vector<TestCase> t;
    return t;
}
inline int& failures() {
    static int f = 0;
    return f;
}
struct Reg {
    Reg(const char* n, std::function<void()> f) { tests().push_back({n, std::move(f)}); }
};
#define CAT2(a, b) a##b
#define CAT(a, b) CAT2(a, b)
#define TEST(name)                                         \
    static void CAT(t_, __LINE__)();                       \
    static Reg CAT(r_, __LINE__)(name, CAT(t_, __LINE__)); \
    static void CAT(t_, __LINE__)()
#define CHECK(x)                                                          \
    do {                                                                  \
        if (!(x)) {                                                       \
            ++failures();                                                 \
            std::printf("    FALLA %s:%d  %s\n", __FILE__, __LINE__, #x); \
        }                                                                 \
    } while (0)
#define CHECK_EQ(a, b)                                                                                   \
    do {                                                                                                 \
        auto va = (a);                                                                                   \
        auto vb = (b);                                                                                   \
        if (!(va == vb)) {                                                                               \
            ++failures();                                                                                \
            std::printf("    FALLA %s:%d  %s == %s  (%g, %g)\n", __FILE__, __LINE__, #a, #b, double(va), \
                        double(vb));                                                                     \
        }                                                                                                \
    } while (0)
#define CHECK_NEAR(a, b, e)                                                                          \
    do {                                                                                             \
        double va = double(a), vb = double(b);                                                       \
        if (!(std::abs(va - vb) <= (e))) {                                                           \
            ++failures();                                                                            \
            std::printf("    FALLA %s:%d  %s ~ %s  (%g, %g)\n", __FILE__, __LINE__, #a, #b, va, vb); \
        }                                                                                            \
    } while (0)
