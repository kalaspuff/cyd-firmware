#include "core/sine.h"

namespace {

// The compiler computes the tables, and const keeps them in flash.
constexpr double sine(double turn) {
  if (turn >= 0.5) return -sine(turn - 0.5);
  if (turn > 0.25) turn = 0.5 - turn;
  const double x = turn * 6.283185307179586, x2 = x * x;
  double term = x, sum = x;
  for (int n = 3; n < 20; n += 2) {
    term *= -x2 / (n * (n - 1));
    sum += term;
  }
  return sum;
}

template <typename T, int N>
struct Table {
  T v[N];
};

template <typename T, int N>
constexpr Table<T, N> make(int amplitude) {
  Table<T, N> t{};
  for (int i = 0; i < N; i++) {
    const double s = sine(double(i) / N) * amplitude;
    t.v[i] = T(s < 0 ? s - 0.5 : s + 0.5);
  }
  return t;
}

}  // namespace

// Array members can't be returned as arrays, so the tables are unpacked by index.
#define ROW4(t, i) t.v[i], t.v[(i) + 1], t.v[(i) + 2], t.v[(i) + 3]
#define ROW16(t, i) ROW4(t, i), ROW4(t, (i) + 4), ROW4(t, (i) + 8), ROW4(t, (i) + 12)
#define ROW64(t, i) ROW16(t, i), ROW16(t, (i) + 16), ROW16(t, (i) + 32), ROW16(t, (i) + 48)
#define ROW256(t, i) ROW64(t, i), ROW64(t, (i) + 64), ROW64(t, (i) + 128), ROW64(t, (i) + 192)

static constexpr auto S16 = make<int16_t, 1024>(32767);
static constexpr auto S8 = make<int8_t, 256>(127);
extern const int16_t SIN_TABLE[1024] = {ROW256(S16, 0), ROW256(S16, 256), ROW256(S16, 512), ROW256(S16, 768)};
extern const int8_t SIN8_TABLE[256] = {ROW256(S8, 0)};

uint32_t isqrt(uint32_t v) {
  uint32_t root = 0;
  for (uint32_t bit = 1u << 30; bit; bit >>= 2) {
    if (v >= root + bit) {
      v -= root + bit;
      root = root / 2 + bit;
    } else {
      root /= 2;
    }
  }
  return root;
}
