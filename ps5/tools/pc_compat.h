/* pc_compat.h - POSIX calls ps5_main.c uses, for the mingw PC build of tools/pc_sim.c (-include this file) */
#include <direct.h>
#include <io.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#define mkdir(p, m) _mkdir(p)
#define chmod(p, m) 0
#define setenv(k, v, o) _putenv_s(k, v)
#define localtime_r(t, tm) (localtime_s(tm, t) == 0 ? (tm) : NULL)
