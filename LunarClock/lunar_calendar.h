// lunar_calendar.h — portable calendar core (no Arduino dependencies)
//
// Scheme: the "True New Moon" calendar
//   * Day:   the Sun governs the day. A day runs from high noon (local apparent solar noon:
//            the Sun's transit of the meridian at Config::longitudeDeg) to the next high noon.
//            Days are identified by their day number (see below).
//   * Month: the full moon is the True New Moon. Day 1 of a month is the day that contains
//            the instant of full moon, and the month runs until the next such day, so it has
//            29 or 30 days:
//              Day 1        New Moon day. Set apart: not part of any week.
//              Days 2-7     the six work days of week 1; Day 8 is its Sabbath.
//              Days 9-29    weeks 2-4 in the same pattern: Sabbaths on Days 15, 22 and 29.
//              Day 30       only in 30-day months: the free day. It follows the fourth Sabbath,
//                           is not part of any week, and is not a holy day (work is allowed).
//                           No scripture names a 30th day; "free day" follows full-moon-start
//                           keepers (thecreatorscalendar.com), who call it a "translation day".
//            The weeks restart at every New Moon day, so they never drift from the moon.
//   * Year:  Month 1 is the first True New Moon on or after the March (spring) equinox, by
//            day (YearStart::FirstOnOrAfterEquinox, the default), or the one nearest to it
//            (YearStart::NearestEquinox). A year has 12 or 13 months. The year number is
//            the civil year in which its Month 1 began.
//   * Age:   the stars govern the ages. The astrological age is the constellation that holds
//            the March equinox point, by the IAU constellation boundaries. Precession moves the
//            point west through the zodiac, one constellation every ~2,000 years: Aries from
//            1864 BC, Pisces from 67 BC, Aquarius from AD 2597.
//
// Day numbers: day N is the day that begins at high noon of the civil date whose 12:00 UT
// has Julian Date N, so astroDayOfCivil(y, m, d) is the day that begins at noon on y-m-d.
// At longitude 0 it is the astronomical day floor(JD_UT), shifted by the equation of time.
//
// Astronomy: Meeus, Astronomical Algorithms 2nd ed.: moon phases ch. 49, March equinox
// ch. 27, equation of time ch. 28. Requires 64-bit double (true on ESP32/ESP32-S3/RP2040;
// NOT on AVR boards, where double == float).

#pragma once
#include <stdint.h>

namespace lunar {

constexpr double SYNODIC_MONTH = 29.530588861;  // mean, days
constexpr int32_t JD_UNIX_EPOCH_NOON = 2440588; // JD of 1970-01-01 12:00 UT
constexpr uint8_t SABBATH_DAYS[4] = {8, 15, 22, 29};

enum class YearStart : uint8_t { FirstOnOrAfterEquinox, NearestEquinox };
enum class DayKind : uint8_t {
  NewMoon,    // Day 1
  Work,       // the six work days of a week
  Sabbath,    // Days 8, 15, 22, 29
  FreeDay,    // Day 30 of a 30-day month
};

struct Config {
  // Where "high noon" is observed, in degrees, east positive. The default is Denver, the
  // example location; the sketch sets its own from LONGITUDE_DEG in secrets.h.
  double longitudeDeg = -104.98;
  YearStart yearStart = YearStart::FirstOnOrAfterEquinox;
  double deltaTSeconds = 69.0;  // TT - UT; ~69 s in the 2020s
};

struct LunarDate {
  int32_t year;          // civil year in which Month 1 of this year began
  uint8_t month;         // 1..13
  uint8_t monthsInYear;  // 12 or 13
  uint8_t day;           // 1..30
  uint8_t daysInMonth;   // 29 or 30
  DayKind kind;
  uint8_t week;          // 1..4 on Days 2-29, 0 on Day 1 and Day 30
  uint8_t weekday;       // 1..6 on work days, 7 on a Sabbath, 0 outside the week
  int32_t dayNumber;     // see "Day numbers" above
  int32_t fullMoonK;     // this month's full moon: Meeus k + 0.5 (k = 0: 2000-01-21)
  double  fullMoonJD;      // UT, the True New Moon that began this month
  double  nextFullMoonJD;  // UT, the one that begins the next month
};

// Civil-date helpers (proleptic Gregorian, H. Hinnant's algorithms)
int64_t daysFromCivil(int64_t y, unsigned m, unsigned d);              // days since 1970-01-01
void    civilFromDays(int64_t z, int64_t& y, unsigned& m, unsigned& d);

double  jdFromUnix(int64_t unixSeconds);       // UT Julian Date
int64_t unixFromJD(double jdUT);               // rounded to the nearest second
int32_t astroDayOfCivil(int64_t y, unsigned m, unsigned d);  // JD of 12:00 UT on y-m-d

// Astronomy. JDE results are Terrestrial Time; subtract Delta T for UT.
double newMoonJDE(int32_t k);       // conjunction, Meeus k (k = 0: 2000-01-06)
double fullMoonJDE(int32_t k);      // the full moon after new moon k (Meeus k + 0.5)
double marchEquinoxJDE(int year);   // valid for years 1000-3000
double equationOfTimeDays(double jd);  // apparent minus mean solar time, in days
const char* astrologicalAge(double jdUT);  // e.g. "Pisces"; see "Age" above

class Calendar {
 public:
  explicit Calendar(const Config& cfg = Config()) : cfg_(cfg) {}

  LunarDate fromDay(int32_t dayNumber);
  LunarDate fromUnix(int64_t unixSeconds) { return fromDay(dayOf(jdFromUnix(unixSeconds))); }

  // High noon that begins day N (UT Julian Date), and the day containing an instant.
  double  dayStartJD(int32_t dayNumber) const;
  int32_t dayOf(double jdUT) const;
  int64_t dayStartUnix(int32_t dayNumber) const { return unixFromJD(dayStartJD(dayNumber)); }

  double  fullMoonUT(int32_t k) const;
  double  newMoonUT(int32_t k) const;
  double  marchEquinoxUT(int year) const;
  int32_t fullMoonDay(int32_t k) const { return dayOf(fullMoonUT(k)); }
  int32_t monthContaining(int32_t dayNumber) const;  // full moon k that began its month
  int32_t yearStartMonth(int64_t civilYear);         // full moon k that begins Month 1

  // Fraction of the moon's cycle elapsed at jdUT, 0..1: 0 = conjunction (dark),
  // ~0.5 = full. For drawing the phase.
  double phaseFraction(double jdUT) const;

  const Config& config() const { return cfg_; }

 private:
  Config cfg_;
  struct YearCache { int64_t year; int32_t k; };
  YearCache cache_[3] = {{INT32_MIN, 0}, {INT32_MIN, 0}, {INT32_MIN, 0}};
  uint8_t cacheNext_ = 0;
};

}  // namespace lunar
