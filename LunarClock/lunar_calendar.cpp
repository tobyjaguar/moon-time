// lunar_calendar.cpp — see lunar_calendar.h for the calendar scheme.
#include "lunar_calendar.h"
#include <math.h>

namespace lunar {

static constexpr double PI_D = 3.14159265358979323846;

static inline double rad(double deg) {
  // Reduce first: arguments reach ~10^6 degrees for |k| ~ 1500.
  return fmod(deg, 360.0) * (PI_D / 180.0);
}

int64_t daysFromCivil(int64_t y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t)doe - 719468;
}

void civilFromDays(int64_t z, int64_t& y, unsigned& m, unsigned& d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = (unsigned)(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y = (int64_t)yoe + era * 400 + (m <= 2);
}

double jdFromUnix(int64_t t) {
  // Split to keep precision: whole days + fraction.
  int64_t days = t / 86400, secs = t % 86400;
  if (secs < 0) { secs += 86400; --days; }
  return (double)(days + 2440587) + 0.5 + (double)secs / 86400.0;
}

int64_t unixFromJD(double jd) {
  const double z = jd - 2440587.5;  // days since 1970-01-01 00:00 UT
  const double days = floor(z);
  return (int64_t)days * 86400 + (int64_t)llround((z - days) * 86400.0);
}

int32_t astroDayOfCivil(int64_t y, unsigned m, unsigned d) {
  return (int32_t)(daysFromCivil(y, m, d) + JD_UNIX_EPOCH_NOON);
}

// Meeus ch. 49, a true (not mean) phase of the moon. kk = k for new moon, k + 0.5 for full
// moon. Returns JDE (TT). The two phases differ only in the first seven periodic terms.
static double moonPhaseJDE(double kk, bool full) {
  const double k = kk;
  const double T = k / 1236.85, T2 = T * T, T3 = T2 * T, T4 = T3 * T;

  double jde = 2451550.09766 + SYNODIC_MONTH * k + 0.00015437 * T2 - 0.000000150 * T3 +
               0.00000000073 * T4;

  const double E  = 1.0 - 0.002516 * T - 0.0000074 * T2;
  const double M  = rad(2.5534 + 29.10535670 * k - 0.0000014 * T2 - 0.00000011 * T3);
  const double Mp = rad(201.5643 + 385.81693528 * k + 0.0107582 * T2 + 0.00001238 * T3 -
                        0.000000058 * T4);
  const double F  = rad(160.7108 + 390.67050284 * k - 0.0016118 * T2 - 0.00000227 * T3 +
                        0.000000011 * T4);
  const double Om = rad(124.7746 - 1.56375588 * k + 0.0020672 * T2 + 0.00000215 * T3);

  static const double C[2][7] = {
      {-0.40720, 0.17241, 0.01608, 0.01039, 0.00739, -0.00514, 0.00208},   // new moon
      {-0.40614, 0.17302, 0.01614, 0.01043, 0.00734, -0.00515, 0.00209}};  // full moon
  const double* c = C[full ? 1 : 0];

  jde += c[0] * sin(Mp)
         + c[1] * E * sin(M)
         + c[2] * sin(2 * Mp)
         + c[3] * sin(2 * F)
         + c[4] * E * sin(Mp - M)
         + c[5] * E * sin(Mp + M)
         + c[6] * E * E * sin(2 * M)
         - 0.00111 * sin(Mp - 2 * F)
         - 0.00057 * sin(Mp + 2 * F)
         + 0.00056 * E * sin(2 * Mp + M)
         - 0.00042 * sin(3 * Mp)
         + 0.00042 * E * sin(M + 2 * F)
         + 0.00038 * E * sin(M - 2 * F)
         - 0.00024 * E * sin(2 * Mp - M)
         - 0.00017 * sin(Om)
         - 0.00007 * sin(Mp + 2 * M)
         + 0.00004 * sin(2 * Mp - 2 * F)
         + 0.00004 * sin(3 * M)
         + 0.00003 * sin(Mp + M - 2 * F)
         + 0.00003 * sin(2 * Mp + 2 * F)
         - 0.00003 * sin(Mp + M + 2 * F)
         + 0.00003 * sin(Mp - M + 2 * F)
         - 0.00002 * sin(Mp - M - 2 * F)
         - 0.00002 * sin(3 * Mp + M)
         + 0.00002 * sin(4 * Mp);

  // Planetary arguments
  static const double A[14][3] = {
      {299.77, 0.107408, 0.000325}, {251.88, 0.016321, 0.000165}, {251.83, 26.651886, 0.000164},
      {349.42, 36.412478, 0.000126}, {84.66, 18.206239, 0.000110}, {141.74, 53.303771, 0.000062},
      {207.14, 2.453732, 0.000060},  {154.84, 7.306860, 0.000056}, {34.52, 27.261239, 0.000047},
      {207.19, 0.121824, 0.000042},  {291.34, 1.844379, 0.000040}, {161.72, 24.198154, 0.000037},
      {239.56, 25.513099, 0.000035}, {331.55, 3.592518, 0.000023}};
  for (int i = 0; i < 14; ++i) {
    double arg = A[i][0] + A[i][1] * k;
    if (i == 0) arg -= 0.009173 * T2;
    jde += A[i][2] * sin(rad(arg));
  }
  return jde;
}

double newMoonJDE(int32_t k) { return moonPhaseJDE(k, false); }
double fullMoonJDE(int32_t k) { return moonPhaseJDE(k + 0.5, true); }

// Meeus ch. 27: March equinox, mean value (Table 27.B, years 1000-3000) plus the periodic
// terms of Table 27.C. Within about a minute of the full theory.
double marchEquinoxJDE(int year) {
  const double Y = (year - 2000) / 1000.0, Y2 = Y * Y;
  const double jde0 = 2451623.80984 + 365242.37404 * Y + 0.05169 * Y2 - 0.00411 * Y2 * Y -
                      0.00057 * Y2 * Y2;
  const double T = (jde0 - 2451545.0) / 36525.0;
  const double W = 35999.373 * T - 2.47;
  const double dLambda = 1.0 + 0.0334 * cos(rad(W)) + 0.0007 * cos(rad(2 * W));
  static const double S[24][3] = {
      {485, 324.96, 1934.136},  {203, 337.23, 32964.467}, {199, 342.08, 20.186},
      {182, 27.85, 445267.112}, {156, 73.14, 45036.886},  {136, 171.52, 22518.443},
      {77, 222.54, 65928.934},  {74, 296.72, 3034.906},   {70, 243.58, 9037.513},
      {58, 119.81, 33718.147},  {52, 297.17, 150.678},    {50, 21.02, 2281.232},
      {45, 247.54, 29929.562},  {44, 325.15, 31555.956},  {29, 60.93, 4443.417},
      {18, 155.12, 67555.328},  {17, 288.79, 4562.452},   {16, 198.04, 62894.029},
      {14, 199.76, 31436.921},  {12, 95.39, 14577.848},   {12, 287.11, 31931.756},
      {12, 320.81, 34777.259},  {9, 227.73, 1222.114},    {8, 15.45, 16859.074}};
  double sum = 0;
  for (int i = 0; i < 24; ++i) sum += S[i][0] * cos(rad(S[i][1] + S[i][2] * T));
  return jde0 + 0.00001 * sum / dLambda;
}

// Meeus ch. 28, eq. 28.3 (Smart): the equation of time from the Sun's mean longitude and
// the Earth's orbit. Good to a few seconds, which is plenty for a day boundary.
double equationOfTimeDays(double jd) {
  const double T = (jd - 2451545.0) / 36525.0, T2 = T * T;
  const double L0 = rad(280.46646 + 36000.76983 * T + 0.0003032 * T2);
  const double M  = rad(357.52911 + 35999.05029 * T - 0.0001537 * T2);
  const double e  = 0.016708634 - 0.000042037 * T - 0.0000001267 * T2;
  const double eps = (23.4392911 - 0.0130042 * T - 0.00000016 * T2) * (PI_D / 180.0);
  const double y = tan(eps / 2) * tan(eps / 2);
  const double E = y * sin(2 * L0) - 2 * e * sin(M) + 4 * e * y * sin(M) * cos(2 * L0) -
                   0.5 * y * y * sin(4 * L0) - 1.25 * e * e * sin(2 * M);
  return E / (2 * PI_D);  // radians of hour angle -> days
}

// The years (decimal, astronomical numbering: 0 = 1 BC) when the March equinox point crossed
// into each constellation, by the IAU boundaries. Computed with PyEphem (tests/gen_ref.py,
// checked in test_host.cpp); Meeus gives 2597 for Aquarius. Before the first crossing: Taurus.
static const struct { double year; const char* name; } AGE_STARTS[] = {
    {-1862.8, "Aries"}, {-65.6, "Pisces"}, {2597.3, "Aquarius"}, {4312.5, "Capricorn"}};

const char* astrologicalAge(double jd) {
  const double year = 2000.0 + (jd - 2451545.0) / 365.2422;
  const char* name = "Taurus";
  for (const auto& a : AGE_STARTS)
    if (year >= a.year) name = a.name;
  return name;
}

double Calendar::fullMoonUT(int32_t k) const {
  return fullMoonJDE(k) - cfg_.deltaTSeconds / 86400.0;
}
double Calendar::newMoonUT(int32_t k) const {
  return newMoonJDE(k) - cfg_.deltaTSeconds / 86400.0;
}
double Calendar::marchEquinoxUT(int year) const {
  return marchEquinoxJDE(year) - cfg_.deltaTSeconds / 86400.0;
}

// High noon: local mean noon (12:00 UT shifted by longitude) corrected by the equation of
// time. Apparent noon is earlier when the sundial runs fast (E > 0).
double Calendar::dayStartJD(int32_t n) const {
  const double meanNoon = (double)n - cfg_.longitudeDeg / 360.0;
  return meanNoon - equationOfTimeDays(meanNoon);
}

int32_t Calendar::dayOf(double jd) const {
  // The equation of time stays within +-17 minutes, so the mean-noon guess is at most one off.
  int32_t n = (int32_t)floor(jd + cfg_.longitudeDeg / 360.0);
  while (jd < dayStartJD(n)) --n;
  while (jd >= dayStartJD(n + 1)) ++n;
  return n;
}

int32_t Calendar::monthContaining(int32_t day) const {
  const double mid = (double)day - cfg_.longitudeDeg / 360.0 + 0.5;
  int32_t k = (int32_t)floor((mid - 2451550.09766) / SYNODIC_MONTH - 0.5);
  while (fullMoonDay(k + 1) <= day) ++k;
  while (fullMoonDay(k) > day) --k;
  return k;
}

int32_t Calendar::yearStartMonth(int64_t y) {
  for (auto& c : cache_)
    if (c.year == y) return c.k;
  const double eq = marchEquinoxUT((int)y);
  const int32_t eqDay = dayOf(eq);
  int32_t k = monthContaining(eqDay);  // the last True New Moon on or before the equinox day
  if (cfg_.yearStart == YearStart::FirstOnOrAfterEquinox) {
    if (fullMoonDay(k) < eqDay) ++k;
  } else if (eq - fullMoonUT(k) > fullMoonUT(k + 1) - eq) {
    ++k;
  }
  cache_[cacheNext_] = {y, k};
  cacheNext_ = (uint8_t)((cacheNext_ + 1) % 3);
  return k;
}

LunarDate Calendar::fromDay(int32_t day) {
  LunarDate r{};
  r.dayNumber = day;
  const int32_t k = monthContaining(day);
  r.fullMoonK = k;
  r.fullMoonJD = fullMoonUT(k);
  r.nextFullMoonJD = fullMoonUT(k + 1);
  const int32_t d0 = dayOf(r.fullMoonJD);
  r.daysInMonth = (uint8_t)(dayOf(r.nextFullMoonJD) - d0);  // 29 or 30
  r.day = (uint8_t)(day - d0 + 1);

  if (r.day == 1) {
    r.kind = DayKind::NewMoon;
  } else if (r.day == 30) {
    r.kind = DayKind::FreeDay;
  } else {
    r.week = (uint8_t)((r.day - 2) / 7 + 1);
    r.weekday = (uint8_t)((r.day - 2) % 7 + 1);
    r.kind = r.weekday == 7 ? DayKind::Sabbath : DayKind::Work;
  }

  // The civil year of the New Moon day decides which year to test.
  int64_t cy; unsigned cm, cd;
  civilFromDays((int64_t)d0 - JD_UNIX_EPOCH_NOON, cy, cm, cd);
  int64_t ly = cy;
  int32_t kStart = yearStartMonth(ly);
  if (k < kStart) { --ly; kStart = yearStartMonth(ly); }
  r.year = (int32_t)ly;
  r.month = (uint8_t)(k - kStart + 1);
  r.monthsInYear = (uint8_t)(yearStartMonth(ly + 1) - kStart);
  return r;
}

double Calendar::phaseFraction(double jd) const {
  int32_t k = (int32_t)floor((jd - 2451550.09766) / SYNODIC_MONTH);
  while (newMoonUT(k + 1) <= jd) ++k;
  while (newMoonUT(k) > jd) --k;
  const double a = newMoonUT(k), b = newMoonUT(k + 1);
  return (jd - a) / (b - a);
}

}  // namespace lunar
