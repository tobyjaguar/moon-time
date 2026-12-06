"""Reference data from PyEphem (`pip install ephem`) for test_host.cpp.

Writes UT Julian Dates (PyEphem dates are Dublin JD; JD = Dublin JD + 2415020):
  ref_newmoons.txt   every new moon, 1900-2100
  ref_fullmoons.txt  every full moon, 1900-2100
  ref_equinoxes.txt  "year JD" of every March equinox, 1900-2100
  ref_noons.txt      "longitude JD" of every solar transit (high noon), 2024-2027,
                     at the longitudes in NOON_LONGITUDES
  ref_ages.txt       "year constellation" each time the March equinox point (RA 0, Dec 0 of
                     date) crosses into a new constellation, years -4000..6000 (decimal,
                     astronomical numbering: 0 = 1 BC)
"""
import ephem

DUBLIN = 2415020.0
NOON_LONGITUDES = (-120.0, -77.0, 35.2)


def phases(next_phase, path):
    d, out = ephem.Date('1900/01/01'), []
    while d < ephem.Date('2101/01/01'):
        d = next_phase(d)
        out.append(float(d) + DUBLIN)
        d = ephem.Date(d + 1)
    with open(path, 'w') as f:
        for jd in out:
            f.write(f"{jd:.8f}\n")
    print(len(out), path)


phases(ephem.next_new_moon, 'ref_newmoons.txt')
phases(ephem.next_full_moon, 'ref_fullmoons.txt')

with open('ref_equinoxes.txt', 'w') as f:
    for y in range(1900, 2101):
        f.write(f"{y} {float(ephem.next_vernal_equinox(f'{y}/1/1')) + DUBLIN:.8f}\n")
print(201, 'ref_equinoxes.txt')

n = 0
with open('ref_noons.txt', 'w') as f:
    for lon in NOON_LONGITUDES:
        obs = ephem.Observer()
        obs.lon, obs.lat = str(lon), '35'
        obs.date = ephem.Date('2024/01/01')
        sun = ephem.Sun()
        while obs.date < ephem.Date('2028/01/01'):
            t = obs.next_transit(sun)
            f.write(f"{lon} {float(t) + DUBLIN:.8f}\n")
            obs.date = ephem.Date(t + 0.5)
            n += 1
print(n, 'ref_noons.txt')


def equinox_constellation(year):
    epoch = ephem.Date(float(ephem.J2000) + (year - 2000.0) * 365.2422)
    return ephem.constellation((0.0, 0.0), epoch=epoch)[1]


with open('ref_ages.txt', 'w') as f:
    prev = equinox_constellation(-4000)
    for y in range(-3990, 6001, 10):
        c = equinox_constellation(y)
        if c != prev:
            lo, hi = y - 10.0, float(y)  # bisect to ~0.01 year
            for _ in range(30):
                mid = (lo + hi) / 2
                if equinox_constellation(mid) == prev:
                    lo = mid
                else:
                    hi = mid
            f.write(f"{hi:.2f} {c}\n")
            prev = c
print('ref_ages.txt')
