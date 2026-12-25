#include "net/http.h"

#include <cstdio>
#include <cstring>
#include <strings.h>

namespace net {
namespace {

// What follows a header's name, or nullptr if it's another header.
const char* value(const char* line, const char* name) {
  const size_t n = strlen(name);
  if (strncasecmp(line, name, n) || line[n] != ':') return nullptr;
  line += n + 1;
  while (*line == ' ' || *line == '\t') line++;
  return line;
}

}  // namespace

bool HttpHead::feed(char c) {
  if (error_) return true;
  if (++total_ > MOST) return error_ = "an endless HTTP head", true;
  if (c != '\n') {
    if (length_of_line_ < LINE) line_[length_of_line_++] = c;
    return false;
  }
  if (length_of_line_ && line_[length_of_line_ - 1] == '\r') length_of_line_--;
  line_[length_of_line_] = 0;
  const bool last = line();
  length_of_line_ = 0;
  return last || error_;
}

// Returns true for the empty line at the end.
bool HttpHead::line() {
  if (!status_) {
    int minor, status, used = 0;
    if (sscanf(line_, "HTTP/1.%1d %3d%n", &minor, &status, &used) != 2 || status < 100 || (line_[used] && line_[used] != ' ')) {
      error_ = "not an HTTP answer";
      return true;
    }
    status_ = status;
    return false;
  }
  if (!*line_) {
    if (status_ == 200 && length_ < 0) error_ = "HTTP without a length";
    return true;
  }
  if (const char* v = value(line_, "Content-Length")) {
    int32_t n = 0;
    const char* p = v;
    while (*p >= '0' && *p <= '9' && n < 100000000) n = n * 10 + (*p++ - '0');
    while (*p == ' ') p++;
    if (p == v || *p || (length_ >= 0 && length_ != n)) error_ = "a strange HTTP length";
    length_ = n;
  } else if (value(line_, "Transfer-Encoding") || value(line_, "Content-Encoding")) {
    if (status_ == 200) error_ = "a strange HTTP encoding";
  } else if (const char* d = value(line_, "Date")) {
    date_ = http_date(d);
  }
  return false;
}

int64_t unix_time(int year, int month, int day, int hour, int minute, int second) {
  // Days since 1970, counting years from March.
  const int64_t y = month <= 2 ? year - 1 : year, of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const int64_t days = y * 365 + y / 4 - y / 100 + y / 400 + of_year - 719468;
  return days * 86400 + hour * 3600 + minute * 60 + second;
}

int64_t http_date(const char* text) {
  static const char MONTHS[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  int day, year, hour, minute, second, used = 0;
  char month[4];
  if (sscanf(text, "%*3[A-Za-z], %2d %3[A-Za-z] %4d %2d:%2d:%2d GMT%n", &day, month, &year, &hour, &minute, &second, &used) != 6 || !used) return 0;
  const char* found = strstr(MONTHS, month);
  if (strlen(month) != 3 || !found || (found - MONTHS) % 3) return 0;
  const int m = int(found - MONTHS) / 3 + 1;
  if (year < 1970 || year > 2099 || day < 1 || day > 31 || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60) return 0;
  return unix_time(year, m, day, hour, minute, second);
}

}  // namespace net
