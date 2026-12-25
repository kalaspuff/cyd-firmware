// CHECK(condition) prints what failed and goes on; end main() with `return check_result();`.
#pragma once
#include <cstdio>

inline int check_failures = 0;

#define CHECK(condition)                                                    \
  do {                                                                      \
    if (!(condition)) {                                                     \
      printf("%s:%d: %s\n", __FILE__, __LINE__, #condition);                \
      check_failures++;                                                     \
    }                                                                       \
  } while (0)

inline int check_result() { return check_failures ? 1 : 0; }
