// Host-side checks of lunar_calendar: astronomy against Meeus and PyEphem, the calendar
// against a printed reference page, and day-by-day continuity.
// Build: g++ -std=c++17 -O2 -Wall -Wextra -I.. test_host.cpp ../lunar_calendar.cpp -o test_host
// The PyEphem comparisons need the ref_*.txt files in the working directory
// (python3 gen_ref.py, requires `pip install ephem`); they are skipped if missing.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>
#include "lunar_calendar.h"

using namespace lunar;

static constexpr int FMT_LEN = 40;
static int fails = 0;

static void fmtJD(double jd, char* buf) {
  double z = jd - 2440587.5;  // days since 1970-01-01 00:00
  int64_t days = (int64_t)floor(z);
  int secs = (int)lround((z - days) * 86400);
  if (secs >= 86400) { secs -= 86400; ++days; }
  int64_t y; unsigned m, d;
  civilFromDays(days, y, m, d);
  snprintf(buf, FMT_LEN, "%04lld-%02u-%02u %02d:%02d UT", (long long)y, m, d, secs / 3600,
           (secs / 60) % 60);
}

// Civil date on which day N begins (its high noon).
static void fmtDay(int32_t n, char* buf) {
  int64_t y; unsigned m, d;
  civilFromDays((int64_t)n - JD_UNIX_EPOCH_NOON, y, m, d);
  snprintf(buf, FMT_LEN, "%04lld-%02u-%02u", (long long)y, m, d);
}

static void check(bool ok, const char* what) {
  if (!ok) { printf("FAIL: %s\n", what); ++fails; }
}

static std::vector<double> readColumn(const char* path, int skipCols = 0) {
  std::vector<double> v;
  if (FILE* f = fopen(path, "r")) {
    double a, b;
    if (skipCols) { while (fscanf(f, "%lf %lf", &a, &b) == 2) v.push_back(b); }
    else { while (fscanf(f, "%lf", &a) == 1) v.push_back(a); }
    fclose(f);
  }
  if (v.empty()) printf("SKIPPED: %s not found (run gen_ref.py)\n", path);
  return v;
}

// Compare a moon phase against PyEphem: errors over 2000-2050 and day disagreements 1900-2100.
static void comparePhase(const Calendar& cal, const char* name, const char* path, double offset,
                         double (Calendar::*phaseUT)(int32_t) const) {
  std::vector<double> ref = readColumn(path);
  double maxErr = 0, sumErr = 0;
  int n = 0, dayMismatch = 0;
  for (double r : ref) {
    int32_t k = (int32_t)lround((r - 2451550.09766) / SYNODIC_MONTH - offset);
    double ours = (cal.*phaseUT)(k);
    for (int dk = -1; dk <= 1; dk += 2)
      if (fabs((cal.*phaseUT)(k + dk) - r) < fabs(ours - r)) ours = (cal.*phaseUT)(k + dk);
    const double e = fabs(ours - r) * 86400;
    if (r > 2451544.5 && r < 2469807.5) { maxErr = fmax(maxErr, e); sumErr += e; ++n; }
    if (cal.dayOf(ours) != cal.dayOf(r)) {
      char b1[FMT_LEN], b2[FMT_LEN]; fmtJD(r, b1); fmtJD(ours, b2);
      printf("  %s on the high-noon boundary: ephem %s vs ours %s\n", name, b1, b2);
      ++dayMismatch;
    }
  }
  if (ref.empty()) return;
  printf("%s: 2000-2050 max |err| %.1f s, mean %.1f s over %d; "
         "1900-2100 %d of %zu fall on a different day\n",
         name, maxErr, sumErr / n, n, dayMismatch, ref.size());
  check(maxErr < 90, "moon phase error");
}

// Walk every day in [civil y0-01-01, y1-01-01): day, week and month continuity.
static bool continuous(Calendar& cal, int y0, int y1, const char* label) {
  const int32_t start = astroDayOfCivil(y0, 1, 1), end = astroDayOfCivil(y1, 1, 1);
  LunarDate prev = cal.fromDay(start - 1);
  for (int32_t d = start; d < end; ++d) {
    const LunarDate cur = cal.fromDay(d);
    bool ok;
    if (cur.fullMoonK == prev.fullMoonK) {
      ok = cur.day == prev.day + 1 && cur.year == prev.year && cur.month == prev.month &&
           cur.daysInMonth == prev.daysInMonth;
    } else {
      const uint8_t next = prev.month >= prev.monthsInYear ? 1 : prev.month + 1;
      ok = cur.fullMoonK == prev.fullMoonK + 1 && prev.day == prev.daysInMonth && cur.day == 1 &&
           cur.month == next && cur.year == (next == 1 ? prev.year + 1 : prev.year);
    }
    // The week pattern: Day 1 and Day 30 outside the week, Sabbaths on 8, 15, 22, 29.
    const bool sabbath = cur.day == 8 || cur.day == 15 || cur.day == 22 || cur.day == 29;
    ok = ok && (cur.daysInMonth == 29 || cur.daysInMonth == 30) && cur.day <= cur.daysInMonth;
    ok = ok && (cur.kind == DayKind::Sabbath) == sabbath && (cur.weekday == 7) == sabbath;
    ok = ok && (cur.kind == DayKind::NewMoon) == (cur.day == 1) &&
         (cur.kind == DayKind::FreeDay) == (cur.day == 30) &&
         (cur.week == 0) == (cur.day == 1 || cur.day == 30);
    if (!ok) { char b[FMT_LEN]; fmtDay(d, b); printf("%s: continuity break at %s\n", label, b); return false; }
    prev = cur;
  }
  printf("%s: %d-%d continuous\n", label, y0, y1 - 1);
  return true;
}

static void printYear(Calendar& cal, int y) {
  const int32_t k0 = cal.yearStartMonth(y), k1 = cal.yearStartMonth(y + 1);
  char eb[FMT_LEN]; fmtJD(cal.marchEquinoxUT(y), eb);
  printf("\nYear %d: %d months (March equinox %s)\n", y, k1 - k0, eb);
  for (int32_t k = k0; k < k1; ++k) {
    char fb[FMT_LEN], db[FMT_LEN];
    fmtJD(cal.fullMoonUT(k), fb);
    fmtDay(cal.fullMoonDay(k), db);
    printf("  Month %2d  Day 1 = %s  (full moon %s)  %d days\n", k - k0 + 1, db, fb,
           cal.fullMoonDay(k + 1) - cal.fullMoonDay(k));
  }
}

int main() {
  Calendar cal;  // default config: longitude -104.98 (Denver)

  // 1. Meeus worked examples
  const double jde = newMoonJDE(-283);  // 49.a: new moon of 1977 Feb, JDE 2443192.65118
  printf("Meeus 49.a: new moon JDE %.5f (expected 2443192.65118) diff %.1f s\n", jde,
         (jde - 2443192.65118) * 86400);
  check(fabs(jde - 2443192.65118) < 1e-5, "Meeus 49.a");
  const double eot = equationOfTimeDays(2448908.5) * 1440;  // 28.b: 1992 Oct 13.0, +13m42.7s
  printf("Meeus 28.b: equation of time %+.3f min (expected +13.712)\n", eot);
  check(fabs(eot - 13.712) < 0.05, "Meeus 28.b");

  // 2. Moon phases and equinoxes against PyEphem
  comparePhase(cal, "new moons", "ref_newmoons.txt", 0.0, &Calendar::newMoonUT);
  comparePhase(cal, "full moons", "ref_fullmoons.txt", 0.5, &Calendar::fullMoonUT);
  {
    // Meeus ch. 27 is good to about +-50 s, plus the Delta T gap (PyEphem extrapolates a
    // growing Delta T; this code uses a fixed 69 s). Far from the 2020s that gap dominates:
    // Delta T was ~0 s in 1900 and PyEphem has ~250 s for 2100.
    FILE* f = fopen("ref_equinoxes.txt", "r");
    double maxErr = 0, maxAll = 0; int n = 0, y; double r;
    while (f && fscanf(f, "%d %lf", &y, &r) == 2) {
      const double e = fabs(cal.marchEquinoxUT(y) - r) * 86400;
      maxAll = fmax(maxAll, e);
      if (y >= 2000 && y <= 2050) { maxErr = fmax(maxErr, e); ++n; }
    }
    if (f) {
      fclose(f);
      printf("March equinoxes: 2000-2050 max |err| %.1f s over %d; 1900-2100 max %.1f s\n", maxErr,
             n, maxAll);
    } else {
      puts("SKIPPED: ref_equinoxes.txt not found (run gen_ref.py)");
    }
    check(maxErr < 90, "equinox error");
  }

  // 3. High noon against PyEphem's solar transits
  {
    FILE* f = fopen("ref_noons.txt", "r");
    double lon, r, maxErr = 0; int n = 0;
    while (f && fscanf(f, "%lf %lf", &lon, &r) == 2) {
      Config c; c.longitudeDeg = lon;
      Calendar lc(c);
      const int32_t day = (int32_t)lround(r + lon / 360.0);
      maxErr = fmax(maxErr, fabs(lc.dayStartJD(day) - r) * 86400); ++n;
    }
    if (f) { fclose(f); printf("High noon vs solar transit 2024-2027: max |err| %.1f s over %d\n", maxErr, n); }
    else puts("SKIPPED: ref_noons.txt not found (run gen_ref.py)");
    check(maxErr < 30, "high noon error");
  }

  // 3b. Astrological ages: the crossing years in lunar_calendar.cpp against PyEphem's
  {
    FILE* f = fopen("ref_ages.txt", "r");
    double y; char name[32];
    while (f && fscanf(f, "%lf %31s", &y, name) == 2) {
      // IAU name "Capricornus" is shown as the age "Capricorn"
      const char* expect = strcmp(name, "Capricornus") == 0 ? "Capricorn" : name;
      auto jdOf = [](double yr) { return 2451545.0 + (yr - 2000.0) * 365.2422; };
      const bool ok = strcmp(astrologicalAge(jdOf(y + 0.2)), expect) == 0 &&
                      strcmp(astrologicalAge(jdOf(y - 0.2)), expect) != 0;
      printf("Age of %-9s from year %8.2f: %s\n", expect, y, ok ? "matches" : "MISMATCH");
      check(ok, "astrological age table");
    }
    if (f) fclose(f);
    else puts("SKIPPED: ref_ages.txt not found (run gen_ref.py)");
    const double today = jdFromUnix(daysFromCivil(2026, 12, 5) * 86400);
    printf("Age on 2026-12-05: %s\n", astrologicalAge(today));
    check(strcmp(astrologicalAge(today), "Pisces") == 0, "2026 is the Age of Pisces");
  }

  // 4. The printed reference: a February 2025 calendar page. Sun Jan 26 is Day 14, Mon Jan 27
  //    a Sabbath (Day 15), Tue Feb 11 Day 1 of the 12th month, Sabbaths Feb 18 and 25, and
  //    Sat Mar 1 Day 19. This holds at any longitude in the continental US; at UT noon
  //    (longitude 0) the 12th month would begin a day later, on Feb 12.
  for (double lon : {-70.0, -77.0, -90.0, -105.0, -120.0, -124.0}) {
    Config c; c.longitudeDeg = lon;
    Calendar bc(c);
    bool ok = true;
    for (int i = 0; i <= 34; ++i) {  // 2025-01-26 .. 2025-03-01
      const int32_t n = astroDayOfCivil(2025, 1, 26) + i;
      const LunarDate d = bc.fromDay(n);
      const int expDay = i < 16 ? 14 + i : i - 15;
      const int expMonth = i < 16 ? 11 : 12;
      if (d.day != expDay || d.month != expMonth || d.year != 2024) ok = false;
    }
    const LunarDate s = bc.fromDay(astroDayOfCivil(2025, 2, 18));
    ok = ok && s.kind == DayKind::Sabbath && s.week == 1;
    printf("Book page Feb 2025 at longitude %6.1f: %s\n", lon, ok ? "matches" : "MISMATCH");
    check(ok, "book page");
  }

  // 5. Invariants 1950-2099
  int y13 = 0, years = 0, badSpan = 0, beforeEq = 0;
  for (int y = 1950; y < 2100; ++y) {
    const int32_t k0 = cal.yearStartMonth(y), k1 = cal.yearStartMonth(y + 1);
    const int months = k1 - k0;
    if (months != 12 && months != 13) { printf("year %d has %d months\n", y, months); ++fails; }
    ++years;
    if (months == 13) ++y13;
    if (cal.fullMoonDay(k0) < cal.dayOf(cal.marchEquinoxUT(y))) ++beforeEq;
    for (int32_t k = k0; k < k1; ++k) {
      const int span = cal.fullMoonDay(k + 1) - cal.fullMoonDay(k);
      if (span != 29 && span != 30) ++badSpan;
    }
  }
  printf("1950-2099: %d of %d years have 13 months (Metonic rate %.1f)\n", y13, years,
         years * 7.0 / 19.0);
  check(badSpan == 0, "every month has 29 or 30 days");
  check(beforeEq == 0, "Month 1 never begins before the equinox day");

  // 6. Day-by-day continuity, at the default longitude and at Jerusalem's
  if (!continuous(cal, 2024, 2034, "longitude -104.98")) ++fails;
  Config jc; jc.longitudeDeg = 35.2;
  Calendar jer(jc);
  if (!continuous(jer, 2024, 2034, "longitude 35.2")) ++fails;

  // 7. The two year-start rules: years where they disagree
  Config nc; nc.yearStart = YearStart::NearestEquinox;
  Calendar near(nc);
  printf("\nYears 2020-2040 where 'nearest the equinox' starts a month earlier:");
  int differ = 0;
  for (int y = 2020; y <= 2040; ++y)
    if (near.yearStartMonth(y) != cal.yearStartMonth(y)) { printf(" %d", y); ++differ; }
  printf("%s\n", differ ? "" : " none");

  // 8. Print a few years
  for (int y = 2024; y <= 2027; ++y) printYear(cal, y);

  // 9. Today: 2026-12-05 19:00 UT
  const int64_t now = daysFromCivil(2026, 12, 5) * 86400 + 19 * 3600;
  const LunarDate t = cal.fromUnix(now);
  char nb[FMT_LEN]; fmtJD(cal.dayStartJD(t.dayNumber), nb);
  printf("\n2026-12-05 19:00 UT -> year %d, day %u of month %u of %u (%u days), week %u weekday %u;"
         " the day began %s\n", t.year, t.day, t.month, t.monthsInYear, t.daysInMonth, t.week,
         t.weekday, nb);
  printf("phase fraction %.3f\n", cal.phaseFraction(jdFromUnix(now)));

  printf("\n%s\n", fails ? "FAILURES" : "ALL CHECKS PASSED");
  return fails ? 1 : 0;
}
