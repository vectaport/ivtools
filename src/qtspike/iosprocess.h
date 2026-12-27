/*
 * Included ahead of the sources that call system() or wordexp() in an iOS
 * build.  The iOS SDK marks both unavailable, since an app there cannot start
 * other programs, so here a call to either reports failure.
 */

#ifndef iosprocess_h
#define iosprocess_h

#include <cstdlib>
#include <wordexp.h>

inline int ios_no_system(const char*) { return -1; }
inline int ios_no_wordexp(const char*, wordexp_t*, int) { return WRDE_NOSPACE; }
inline void ios_no_wordfree(wordexp_t*) { }

#define system(cmd) ios_no_system(cmd)
#define wordexp(words, p, flags) ios_no_wordexp(words, p, flags)
#define wordfree(p) ios_no_wordfree(p)

#endif
