#ifndef ZIRAN_HTTP_DATE_H
#define ZIRAN_HTTP_DATE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#ifndef ZIRAN_GREGORIAN_H
#include "../time/gregorian.h"
#endif

static inline int http_date_digits(const char *p, int n) {
  int value = 0;
  for (int i = 0; i < n; ++i) {
    if (p[i] < '0' || p[i] > '9') {
      return -1;
    }
    value = value * 10 + (p[i] - '0');
  }
  return value;
}

/* Parse an unpadded field value, RFC 9110 section 5.6.7. The caller supplies
 * the last year of the 100-year window for obsolete two-digit dates. Return
 * seconds since 1970 or -1 for a malformed or out-of-range date. */
static inline int64_t zx_http_date_seconds(const char *p, size_t n, int last_year) {
  static const char *const weekdays[] = {"Monday", "Tuesday",  "Wednesday", "Thursday",
                                         "Friday", "Saturday", "Sunday"};
  static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  if (!p || n < 24 || n > 33 || last_year < 1970 || last_year > 9999) {
    return -1;
  }
  const char *clock, *month;
  int year, day;
  size_t weekday_len = 3;
  if (n == 24) {
    if (p[3] != ' ' || p[7] != ' ' || p[10] != ' ' || p[19] != ' ') {
      return -1;
    }
    month = p + 4;
    day = p[8] == ' ' ? http_date_digits(p + 9, 1) : http_date_digits(p + 8, 2);
    clock = p + 11;
    year = http_date_digits(p + 20, 4);
  } else {
    if (memcmp(p + n - 4, " GMT", 4)) {
      return -1;
    }
    clock = p + n - 12;
    if (clock[-1] != ' ') {
      return -1;
    }
    if (n == 29 && p[3] == ',') {
      if (p[4] != ' ' || p[7] != ' ' || p[11] != ' ') {
        return -1;
      }
      day = http_date_digits(p + 5, 2);
      month = p + 8;
      year = http_date_digits(p + 12, 4);
    } else {
      weekday_len = n - 24;
      const char *date = p + weekday_len + 2;
      if (weekday_len < 6 || date[-2] != ',' || date[-1] != ' ' || date[2] != '-' ||
          date[6] != '-') {
        return -1;
      }
      day = http_date_digits(date, 2);
      month = date + 3;
      int short_year = http_date_digits(date + 7, 2);
      if (short_year < 0) {
        return -1;
      }
      year = last_year - (last_year - short_year) % 100;
    }
  }
  if (clock[2] != ':' || clock[5] != ':') {
    return -1;
  }
  int h = http_date_digits(clock, 2), m = http_date_digits(clock + 3, 2),
      s = http_date_digits(clock + 6, 2);
  if (h < 0 || h > 23 || m < 0 || m > 59 || s < 0 || s > 59 || year < 1970 || day < 1) {
    return -1;
  }
  int mon = 1;
  while (mon <= 12 && memcmp(month, months + 3 * (mon - 1), 3)) {
    ++mon;
  }
  if (mon > 12 || day > ziran_days_in_month(year, mon)) {
    return -1;
  }
  const char *weekday = weekdays[ziran_weekday_of(year, mon, day)];
  if ((weekday_len != 3 && weekday_len != strlen(weekday)) ||
      memcmp(p, weekday, weekday_len)) {
    return -1;
  }
  int64_t days = ziran_ymd_to_ord(year, mon, day) - ziran_ymd_to_ord(1970, 1, 1);
  return days * 86400 + h * 3600 + m * 60 + s;
}
#endif
