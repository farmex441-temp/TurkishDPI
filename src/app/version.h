#ifndef TURKISHDPI_VERSION_H
#define TURKISHDPI_VERSION_H
/* make VERSION=X.Y.Z relabels a build (tools/README.md): the Makefile passes
 * the three numbers and the bare token X.Y.Z (no quotes: they do not survive
 * every windres/rc preprocessor). The two string macros are made from the token
 * here, so the exe's file version follows. Without VERSION the values below
 * apply. CI's tag guard reads the column-0 #define lines below, so keep them
 * one per line; the indented definitions in this block are not seen by it.
 *
 * 2.99.0 is the number of the 3.0.0 pre-releases (tags v2.99.0-rcN): a
 * pre-release must carry a number BELOW the final version, otherwise a copy
 * of it would never see the final release as newer (version_newer compares
 * the three numbers) and sys_install_copy would not replace it either. */
#ifdef TURKISHDPI_VERSION_TOKEN
# define TURKISHDPI_STR2(x) #x
# define TURKISHDPI_STR(x) TURKISHDPI_STR2(x)
# define TURKISHDPI_WSTR2(s) L##s
# define TURKISHDPI_WSTR3(s) TURKISHDPI_WSTR2(s)
# define TURKISHDPI_WSTR(x) TURKISHDPI_WSTR3(TURKISHDPI_STR(x))
# define TURKISHDPI_VERSION_A TURKISHDPI_STR(TURKISHDPI_VERSION_TOKEN)
# define TURKISHDPI_VERSION_W TURKISHDPI_WSTR(TURKISHDPI_VERSION_TOKEN)
#endif
#ifndef TURKISHDPI_VER_MAJOR
#define TURKISHDPI_VER_MAJOR 2
#endif
#ifndef TURKISHDPI_VER_MINOR
#define TURKISHDPI_VER_MINOR 99
#endif
#ifndef TURKISHDPI_VER_PATCH
#define TURKISHDPI_VER_PATCH 0
#endif
#ifndef TURKISHDPI_VERSION_A
#define TURKISHDPI_VERSION_A "2.99.0"
#endif
#ifndef TURKISHDPI_VERSION_W
#define TURKISHDPI_VERSION_W L"2.99.0"
#endif
#define TURKISHDPI_URL L"https://github.com/farmex441-temp/TurkishDPI"
#define TURKISHDPI_RELEASES_URL L"https://github.com/farmex441-temp/TurkishDPI/releases/latest"
/* release downloads: https://github.com<path>/releases/download/<tag>/<asset> */
#define TURKISHDPI_REPO_PATH_A "/farmex441-temp/TurkishDPI"
#define TURKISHDPI_RELEASE_API L"/repos/farmex441-temp/TurkishDPI/releases/latest"
#endif
