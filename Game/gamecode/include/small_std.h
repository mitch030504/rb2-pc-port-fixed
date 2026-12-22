#pragma once
// The few parts of the C++ standard library that the game's translated code uses, written for clang. With these the
// code is compiled without any headers of the system, so a player needs no developer tools.
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

extern "C" {
void* memcpy(void*, const void*, size_t);
void* memset(void*, int, size_t);
void* memmove(void*, const void*, size_t);
double fma(double, double, double);
double sqrt(double);
float sqrtf(float);
void* malloc(size_t);  // named by a header of clang, not used
void free(void*);
}

namespace std {
using ::size_t;
using ::memcpy;
using nullptr_t = decltype(nullptr);
using ::fma;
inline float fma(float a, float b, float c) { return __builtin_fmaf(a, b, c); }
inline bool isnan(double v) { return __builtin_isnan(v); }
inline bool isnan(float v) { return __builtin_isnan(v); }

template <class T, T V> struct integral_constant { static constexpr T value = V; constexpr operator T() const { return V; } };
using true_type = integral_constant<bool, true>;
using false_type = integral_constant<bool, false>;
template <class A, class B> inline constexpr bool is_same_v = __is_same(A, B);
template <class A, class B> struct is_same : integral_constant<bool, __is_same(A, B)> {};
template <class T> using remove_cv_t = __remove_cv(T);
template <class T> inline constexpr bool is_floating_point_v = __is_floating_point(T);
template <class T> inline constexpr bool is_integral_v = __is_integral(T);
template <class T> inline constexpr bool is_enum_v = __is_enum(T);
template <class T> inline constexpr bool is_signed_v = __is_signed(T);
template <class T> inline constexpr bool is_trivially_copyable_v = __is_trivially_copyable(T);
template <bool C, class A, class B> struct conditional { using type = A; };
template <class A, class B> struct conditional<false, A, B> { using type = B; };
template <bool C, class A, class B> using conditional_t = typename conditional<C, A, B>::type;
template <class A, class B> concept same_as = __is_same(A, B);
template <class T> concept integral = __is_integral(T);
template <class T> concept floating_point = __is_floating_point(T);

enum class endian { little = __ORDER_LITTLE_ENDIAN__, big = __ORDER_BIG_ENDIAN__, native = __BYTE_ORDER__ };
template <class To, class From> constexpr To bit_cast(const From& v) noexcept { return __builtin_bit_cast(To, v); }
template <class T> constexpr T byteswap(T v) noexcept {
    if constexpr (sizeof(T) == 1) return v;
    else if constexpr (sizeof(T) == 2) return T(__builtin_bswap16(uint16_t(v)));
    else if constexpr (sizeof(T) == 4) return T(__builtin_bswap32(uint32_t(v)));
    else return T(__builtin_bswap64(uint64_t(v)));
}
template <class T> constexpr int countl_zero(T v) noexcept { return __builtin_clzg(v, int(sizeof(T) * 8)); }
template <class T> constexpr T bit_width(T v) noexcept { return T(sizeof(T) * 8 - countl_zero(v)); }

template <class T> struct initializer_list {
    const T* first = nullptr;
    size_t count = 0;
    constexpr const T* begin() const { return first; }
    constexpr const T* end() const { return first + count; }
    constexpr size_t size() const { return count; }
};

template <class T, size_t N> struct array {
    T items[N];
    constexpr T& operator[](size_t i) { return items[i]; }
    constexpr const T& operator[](size_t i) const { return items[i]; }
    constexpr T* data() { return items; }
    constexpr const T* data() const { return items; }
    constexpr size_t size() const { return N; }
    constexpr T* begin() { return items; }
    constexpr T* end() { return items + N; }
    constexpr const T* begin() const { return items; }
    constexpr const T* end() const { return items + N; }
};

template <class T> struct span {
    T* first = nullptr;
    size_t count = 0;
    constexpr span() = default;
    constexpr span(T* begin, T* end) : first(begin), count(size_t(end - begin)) {}
    constexpr T* data() const { return first; }
    constexpr size_t size() const { return count; }
};

struct nullopt_t {};
inline constexpr nullopt_t nullopt;
template <class T> struct optional {
    T item{};
    bool filled = false;
    constexpr optional(nullopt_t) {}
    constexpr optional(T v) : item(v), filled(true) {}
    constexpr bool has_value() const { return filled; }
};

enum class memory_order : int { relaxed = __ATOMIC_RELAXED, consume = __ATOMIC_CONSUME, acquire = __ATOMIC_ACQUIRE, release = __ATOMIC_RELEASE, acq_rel = __ATOMIC_ACQ_REL, seq_cst = __ATOMIC_SEQ_CST };
inline constexpr memory_order memory_order_relaxed = memory_order::relaxed, memory_order_acquire = memory_order::acquire, memory_order_release = memory_order::release,
                              memory_order_acq_rel = memory_order::acq_rel, memory_order_seq_cst = memory_order::seq_cst;
inline void atomic_thread_fence(memory_order order) { __atomic_thread_fence(int(order)); }
template <class T> struct atomic {
    T item;
    T load(memory_order order = memory_order_seq_cst) const { return __atomic_load_n(&item, int(order)); }
    void store(T v, memory_order order = memory_order_seq_cst) { __atomic_store_n(&item, v, int(order)); }
    bool compare_exchange_strong(T& expected, T wanted, memory_order done, memory_order failed) {
        return __atomic_compare_exchange_n(&item, &expected, wanted, false, int(done), int(failed));
    }
};
template <class T> struct atomic_ref {
    T& item;
    explicit atomic_ref(T& v) : item(v) {}
    T load(memory_order order = memory_order_seq_cst) const { return __atomic_load_n(&item, int(order)); }
    void store(T v, memory_order order = memory_order_seq_cst) const { __atomic_store_n(&item, v, int(order)); }
    T exchange(T v, memory_order order = memory_order_seq_cst) const { return __atomic_exchange_n(&item, v, int(order)); }
    bool compare_exchange_strong(T& expected, T wanted, memory_order done, memory_order failed) const {
        return __atomic_compare_exchange_n(&item, &expected, wanted, false, int(done), int(failed));
    }
};
using jmp_buf = void*[64];  // only named, never made here
}  // namespace std
