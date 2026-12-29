#ifndef TOTO_VERSION_H
#define TOTO_VERSION_H

/* The version of TOTO, the only place where it is written. CHANGELOG.md says what each one brought.
   first number: a big step, second: TOTO plays differently, third: it plays the same */
#define TOTO_VERSION "1.2.0"

/* make writes the commit of the build into build/commit.h */
#if defined(__has_include)
    #if __has_include("commit.h")
        #include "commit.h"
    #endif
#endif

#ifndef TOTO_COMMIT
    #define TOTO_COMMIT "unknown commit"
#endif

#endif
