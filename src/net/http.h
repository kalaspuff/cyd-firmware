// The head of an HTTP answer, one byte at a time, without keeping it.
#pragma once
#include <cstddef>
#include <cstdint>

namespace net {

class HttpHead {
 public:
  // Takes the next byte. Returns true when the head is complete or wrong: see error().
  bool feed(char c);

  const char* error() const { return error_; }
  int status() const { return status_; }
  int32_t length() const { return length_; }  // of the body
  int64_t date() const { return date_; }      // Unix time by the server's clock, or 0

 private:
  static constexpr size_t LINE = 96, MOST = 8192;
  bool line();

  char line_[LINE + 1];  // longer lines are cut: none that matters is
  size_t length_of_line_ = 0, total_ = 0;
  const char* error_ = nullptr;
  int status_ = 0;
  int32_t length_ = -1;
  int64_t date_ = 0;
};

int64_t unix_time(int year, int month, int day, int hour, int minute, int second);  // of a time in UTC

// "Fri, 25 Dec 2026 21:52:19 GMT" as Unix time, or 0.
int64_t http_date(const char* text);

}  // namespace net
