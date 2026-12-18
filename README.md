# Astro Targets

A small Windows program for astrophotographers that shows **when an object is well placed in a dark sky from your site**, and ranks your own list of targets for tonight.

- **12-month schedule:** for one object, on the evenings of the 8th and 22nd of each month, it shows the dark hours, the hours it is both dark and above your minimum elevation, the highest it gets, and the Moon's phase and distance.
- **Nightly graph:** shows the object's elevation and azimuth through one night, with twilight shading, the Moon and your minimum elevation.
- **Tonight's Targets:** reads your list of objects from a text file and ranks them by how many usable hours each one has tonight.

Objects can be looked up by catalog name (M, NGC, IC, Sh2, Abell, LDN, Arp, HCG, 3C, star names, and others). You can also enter the Moon, a planet, or RA/Dec coordinates.

## Getting started

1. Download `Astro Targets.exe` and `Astro Targets.txt`, and put them in the same folder.
2. Run `Astro Targets.exe`. It is a single file and needs no installation. Windows SmartScreen may warn about an unsigned program; choose **More info → Run anyway**.
3. Enter your site at the top: latitude (north positive), longitude (**east positive, so west is negative**), minimum elevation, and your UTC offset, or leave the offset blank to use your PC's time zone.
4. Type an object such as `M51` and press **Calculate**, or press **Tonight's targets...**.

Press **F1** or the **Help** button in the program for the full instructions.

## The targets file

`Astro Targets.txt` is a plain text file with one object per line:

```
name, notes
```

- The **name** is everything before the first comma. It is looked up online, so it can be any catalog name, `Moon`, a planet, or coordinates such as `05 34 31 +22 00 52`. Capital letters don't matter.
- The **notes** are everything after the first comma: telescope, filters, framing ideas, anything. They appear in the Notes column. Notes may contain commas, and they are optional.
- Lines starting with `#` are comments; blank lines are skipped. A `#` later in a line is *not* a comment.
- Save it as plain text, ANSI or UTF-8. Notepad's default is fine.

The included file is an example list; replace it with your own targets. To use a different file, enter it in the **Targets file** box or click **...** to choose one. A file name with no folder means the file next to the program. After editing the file, press **Reload file** in the Tonight's Targets window.

Example:

```
# My winter list
M42, Both scopes. Great Orion Nebula
NGC 2264, AT72, RGB
Barnard's Star
Jupiter, Watch for the Great Red Spot
05 34 31 +22 00 52, M1 again, by coordinates
```

## Internet use and saved settings

Object names are looked up with the [CDS Sesame](https://cds.unistra.fr/cgi-bin/Sesame) name resolver, which searches SIMBAD, NED and VizieR. Each name is looked up only once. After that, the result is saved and the program works offline. The Moon, the planets and typed coordinates never need the internet.

Your site, recent objects, window sizes and saved lookups are kept in `SkyPlanner.ini` in your `%APPDATA%` folder. Delete that file to start fresh.

## Accuracy

Positions use compact approximations: low-precision Sun and Moon theory, and JPL approximate Keplerian elements for the planets, with precession from J2000. They are good to roughly a fraction of a degree, which is plenty for planning a night but not for pointing a telescope. Refraction is not modeled, apart from the standard −0.833° used for sunset and sunrise.

## Building from source

The program is one C++ file using only the Win32 API. With MinGW-w64 g++:

```
g++ -std=c++17 -O2 -static -mwindows sky_planner.cpp -lwinhttp -lcomctl32 -lgdi32 -lcomdlg32 -o "Astro Targets.exe"
```

## Qt6 build on Linux

Install a C++17 compiler, CMake, Qt 6 Widgets development files and libcurl development files. For example, on Debian or Ubuntu:

```
sudo apt install build-essential cmake qt6-base-dev libcurl4-openssl-dev
```

Build and run:

```
cmake -S . -B build
cmake --build build
./build/astro-targets
```

The example `Astro Targets.txt` file is copied into the build directory. The Linux application stores settings and cached lookups in the user's Qt application configuration directory as `SkyPlanner.ini`.
