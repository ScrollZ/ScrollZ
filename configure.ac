
AC_PREREQ(2.59)
AC_INIT(source/irc.c)
AC_CONFIG_HEADERS([include/defs.h])

dnl configure.in for ScrollZ
dnl
dnl Copyright (c) 1993-2002 Matthew R. Green.
dnl All rights reserved.
dnl
dnl Redistribution and use in source and binary forms, with or without
dnl modification, are permitted provided that the following conditions
dnl are met:
dnl 1. Redistributions of source code must retain the above copyright
dnl    notice, this list of conditions and the following disclaimer.
dnl 2. Redistributions in binary form must reproduce the above copyright
dnl    notice, this list of conditions and the following disclaimer in the
dnl    documentation and/or other materials provided with the distribution.
dnl 3. The name of the author may not be used to endorse or promote products
dnl    derived from this software without specific prior written permission.
dnl
dnl THIS SOFTWARE IS PROVIDED BY THE AUTHORS ``AS IS'' AND ANY EXPRESS OR
dnl IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
dnl OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
dnl IN NO EVENT SHALL THE AUTHORS BE LIABLE FOR ANY DIRECT, INDIRECT,
dnl INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
dnl BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
dnl LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED
dnl AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
dnl OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
dnl OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
dnl SUCH DAMAGE.
dnl
dnl certain portions have other attributions, see below.
dnl
dnl thanks to the screen 3.3 configure.in for giving me examples to
dnl work from and steal ;)
dnl
dnl @(#)$Id: configure.in,v 1.56 2009-12-21 14:56:02 f Exp $

# So many systems seem to need this that it is better do it here automatically.
if test "x$prefix" != xNONE; then
  if test -d "$prefix/lib"; then
    LIBS="-L${prefix}/lib $LIBS"
  fi
else
  if test -d "$ac_default_prefix/lib"; then
    LIBS="-L${ac_default_prefix}/lib $LIBS"
  fi
fi

dnl
dnl grok the version number - from source/irc.c
dnl

VERSION=`sed -n -e 's/"$//' -e '/#define[ 	]*SCROLLZ_VERSION[ 	]*"/s///p' -e '/#define SCROLLZ_VERSION/q' < ${srcdir}/source/irc.c`
IRCIIVERSION=`sed -n -e 's/"[[^"]]*$//' -e '/^#define[ 	]*IRCII_VERSION[ 	]*"/s///p' -e '/^#define IRCII_VERSION/q' < ${srcdir}/source/irc.c` 
echo this is ScrollZ version $VERSION + ircII version $IRCIIVERSION
echo
AC_SUBST(VERSION)

CATEGORIES='build change-request doc pending runtime'
AC_SUBST(CATEGORIES)

dnl so that the generated configure has an id.
echo '$Id: configure.in,v 1.56 2009-12-21 14:56:02 f Exp $' > /dev/null

dnl
dnl initial stuff
dnl

AC_PROG_CC
AC_PROG_CPP

AC_PROG_GREP
AC_PROG_EGREP

dnl
dnl setup variables
dnl
srcdir=`(cd $srcdir; pwd)`
AC_SUBST(srcdir)
objdir=`pwd`
AC_SUBST(objdir)


dnl
dnl check for NeXT.. and -bsd switch
dnl

AC_MSG_CHECKING([for NeXT])
AC_PREPROC_IFELSE(
  [
    AC_LANG_SOURCE([[
#if defined(NeXT) || defined(__NeXT) || defined(__NeXT__)
#error NeXT detected
#endif
    ]])
  ],
  [AC_MSG_RESULT([no])],
  [AC_MSG_RESULT([yes])
   nextstep=1]
)

dnl AC_AIX is broken.  blah.

AC_MSG_CHECKING([for AIX])
AC_PREPROC_IFELSE(
  [AC_LANG_SOURCE([[
#ifdef _AIX
#error AIX detected
#endif
  ]])],
  [AC_MSG_RESULT([no])],
  [
    AC_MSG_RESULT([yes])
    aix=1
    AC_DEFINE([_ALL_SOURCE], [1], [Define for AIX])
  ]
)

AC_CHECK_LIB(sun, getpwnam)

AC_MSG_CHECKING([for qnx])
case "`uname -s`" in
dnl bleck - wish i could ditch this qnx test, but we need to bump the stack
  QNX*)
    AC_MSG_RESULT([yes])
    if test -z "$GCC"; then
      LDFLAGS="-N256k -M"
      CFLAGS="-w4 -Otax -zc -Wc,-fr= -Wc,-wcd=121"
    fi
    ;;
  *)
    AC_MSG_RESULT([no])
esac

AC_MSG_CHECKING([for solaris])
if /bin/sun 2> /dev/null
then
  uname=`uname -r`
  case "$uname" in
    4.*)
      AC_MSG_RESULT([no])
      sunos4=1
      ;;
    5.*)
      svr4=1
      ;;
  esac
else
  AC_MSG_RESULT([no])
  AC_MSG_CHECKING([for SVR4])
  AC_PREPROC_IFELSE(
    [AC_LANG_SOURCE([[
#if defined(SVR4) || defined(__svr4__) || defined(__SVR4)
#error SVR4 detected
#endif
    ]])],
    [],
    [svr4=1]
  )
fi

if test -n "$svr4"
then
  AC_MSG_RESULT([yes])
  LIBS="-L/usr/ccs/lib $LIBS"
else
  if test ! -n "$sunos4"
  then
    AC_MSG_RESULT([no])
  fi
fi

dnl
dnl testing for svr3/wollengong tcp's /usr/netinclude
dnl

AC_MSG_CHECKING([for -I/usr/netinclude])
if test -d /usr/netinclude; then
  AC_MSG_RESULT([yes])
  CFLAGS="$CFLAGS -I/usr/netinclude"
else
  AC_MSG_RESULT([no])
fi

dnl
dnl check for hpux, and hpux version
dnl

AC_MSG_CHECKING([for hpux version])
if test -f /hp-ux -o -f /stand/vmunix; then
  AC_MSG_RESULT([yes])
  hpux=1
  uname=`uname -r` 2> /dev/null
  case $uname in
	A.09* | A.9* | a.9* | a.09* | 9* | 09* | B.09*)
		;;
	A.08* | A.8* | a.8* | a.08* | 8* | 08*)
		AC_DEFINE([HPUX8], [1], [])
		;;
	A.07* | A.B7* | A.7* | a.7* | a.07* | 7* | 07*)
		AC_DEFINE([HPUX7], [1], [])
		;;
	*)
		AC_DEFINE([HPUXUNKNOWN], [1], [])
		;;
  esac
else
  AC_MSG_RESULT([no])
fi

AC_MSG_CHECKING([for ultrix])
AC_PREPROC_IFELSE(
  [AC_LANG_SOURCE([[
#if defined(ultrix) || defined(__ultrix) || defined(__ultrix)
#error ultrix detected
#endif
  ]])],
  [AC_MSG_RESULT([no])],
  [
    AC_MSG_RESULT([yes])
    test -z "$GCC" && CC="$CC -YBSD"
  ]
)

AC_MSG_CHECKING([for sequent/ptx])
AC_PREPROC_IFELSE(
  [AC_LANG_SOURCE([[
#ifdef _SEQUENT_
#error sequent/ptx detected
#endif
  ]])],
  [AC_MSG_RESULT([no])],
  [
    AC_MSG_RESULT([yes])
    LIBS="$LIBS -lseq"
    seqptx=1
  ]
)


AC_MSG_CHECKING([whether to enable UTF-8 (iconv) support])
AC_ARG_ENABLE(utf8,
[  --disable-utf8          Disable UTF-8 (iconv) support],
[ case "$enableval" in
  no) AC_MSG_RESULT([no])
      ;;
  *) AC_MSG_RESULT([yes])
     ;;
  esac ],
[ AC_MSG_RESULT([yes])
  enable_utf8=yes
])

dnl check for FreeBSD, so we can find iconv.h in /usr/local/include
AC_MSG_CHECKING([for FreeBSD])
case "`uname -s`" in
  FreeBSD*)
    AC_MSG_RESULT([yes])
    CFLAGS="$CFLAGS -I/usr/local/include"
    CPPFLAGS="$CPPFLAGS -I/usr/local/include"
    LIBS="$LIBS -L/usr/local/lib"
    freebsd=1
    ;;
  *)
    AC_MSG_RESULT([no])
esac

dnl check for OpenBSD, so we can find iconv.h in /usr/local/include
AC_MSG_CHECKING([for OpenBSD])
case "`uname -s`" in
  OpenBSD*)
    AC_MSG_RESULT([yes])
    CFLAGS="$CFLAGS -I/usr/local/include"
    CPPFLAGS="$CPPFLAGS -I/usr/local/include"
    LIBS="$LIBS -L/usr/local/lib"
    openbsd=1
    ;;
  *)
    AC_MSG_RESULT([no])
esac

dnl check for IRIX, so we can find iconv.h in /usr/nekoware/include
AC_MSG_CHECKING([for IRIX])
case "`uname -s`" in
  IRIX*)
    AC_MSG_RESULT([yes])
    CFLAGS="$CFLAGS -I/usr/nekoware/include"
    CPPFLAGS="$CPPFLAGS -I/usr/nekoware/include"
    LIBS="$LIBS -L/usr/nekoware/lib"
    freebsd=1
    ;;
  *)
    AC_MSG_RESULT([no])
esac

if test "x$enable_utf8" = "xyes" ; then
  if test -n "$freebsd"; then
     case "`uname -r`" in
       10.*)
         ;;
       *)
         LIBS="$LIBS -liconv"
         ;;
     esac
  fi
  if test -n "$openbsd"; then
     LIBS="$LIBS -liconv"
  fi
  dnl macOS keeps iconv in libiconv rather than libSystem
  case "`uname -s`" in
    Darwin*)
      LIBS="$LIBS -liconv"
      ;;
  esac
fi

AC_CHECK_HEADERS([sys/un.h sys/select.h sys/fcntl.h sys/ioctl.h sys/file.h sys/time.h sys/wait.h sys/twg_config.h sys/ptem.h sys/uio.h])dnl sys/ ones
AC_CHECK_HEADERS([unistd.h fcntl.h string.h memory.h netdb.h limits.h])dnl non sys/ ones
AC_CHECK_HEADERS([stdarg.h varargs.h])dnl look for varadic function header
AC_CHECK_HEADERS([process.h termcap.h])dnl others

if test "x$enable_utf8" = "xyes" ; then
AC_CHECK_HEADERS(iconv.h)
fi

if test -n "$ultrix" -o -n "$nextstep"; then
  # POSIX termios is broken on Ultrix so don't look for it.
  # NEXTSTEP POSIX is broken so don't look for it.
  AC_CHECK_HEADERS([termio.h sgtty.h])dnl sigh.
else
  AC_CHECK_HEADERS([termios.h termio.h sgtty.h])dnl sigh.
fi

AC_CHECK_FUNC([fchmod], [], [AC_DEFINE([NEED_FCHMOD], [1], [Define if fchmod is unavailable])])
AC_CHECK_FUNC([getcwd], [], [AC_DEFINE([NEED_GETCWD], [1], [Define if getcwd is unavailable])])
AC_CHECK_FUNC([getpgid], [AC_DEFINE([HAVE_GETPGID], [1], [Define if getpgid is available])], [])
AC_CHECK_FUNC([getsid], [AC_DEFINE([HAVE_GETSID], [1], [Define if getsid is available])], [])
AC_CHECK_FUNC([getloadavg], [AC_DEFINE([HAVEGETLOADAVG], [1], [Define if getloadavg is available])], [])
AC_CHECK_FUNC([memmove], [AC_DEFINE([HAVE_MEMMOVE], [1], [Define if memmove is available])], [])
AC_CHECK_FUNC([scandir], [AC_DEFINE([HAVE_SCANDIR], [1], [Define if scandir is available])], [])
AC_CHECK_FUNC([setsid], [AC_DEFINE([HAVE_SETSID], [1], [Define if setsid is available])], [])
AC_CHECK_FUNC([strerror], [], [AC_DEFINE([NEED_STRERROR], [1], [Define if strerror is unavailable])])
AC_CHECK_FUNC([strftime], [AC_DEFINE([HAVE_STRFTIME], [1], [Define if strftime is available])], [])
AC_CHECK_FUNC([uname], [AC_DEFINE([HAVE_UNAME], [1], [Define if uname is available])], [])
AC_CHECK_FUNC([writev], [AC_DEFINE([HAVE_WRITEV], [1], [Define if writev is available])], [])
AC_CHECK_FUNC([vasprintf], [AC_DEFINE([HAVE_VASPRINTF], [1], [Define if vasprintf is available])], [])
AC_CHECK_FUNC([fputc], [AC_DEFINE([HAVE_FPUTC], [1], [Define if fputc is available])], [])
AC_CHECK_FUNC([fwrite], [AC_DEFINE([HAVE_FWRITE], [1], [Define if fwrite is available])], [])
AC_CHECK_FUNC([snprintf], [AC_DEFINE([HAVE_SNPRINTF], [1], [Define if snprintf is available])], [])
AC_CHECK_FUNC([vsnprintf], [AC_DEFINE([HAVE_VSNPRINTF], [1], [Define if vsnprintf is available])], [])

if test "x$enable_utf8" = "xyes" ; then
AC_CHECK_FUNC([iconv_open], [AC_DEFINE([HAVE_ICONV_OPEN], [1], [Define if iconv_open is available])], [])
fi

if test -n "$openbsd" ; then
AC_CHECK_FUNC([libiconv_open], [AC_DEFINE([HAVE_ICONV_OPEN], [1], [Define if libiconv_open is available])], [])
fi

AC_CHECK_HEADERS([sys/time.h time.h])
AC_CACHE_CHECK(
  [whether sys/time.h and time.h may both be included],
  [ac_cv_header_time],
  [
    AC_COMPILE_IFELSE(
      [AC_LANG_PROGRAM(
        [[
#include <sys/types.h>
#include <sys/time.h>
#include <time.h>
        ]],
        [[]]
      )],
      [ac_cv_header_time=yes],
      [ac_cv_header_time=no]
    )
  ]
)

if test "x$ac_cv_header_time" = "xyes"; then
  AC_DEFINE([TIME_WITH_SYS_TIME], [1],
    [Define if sys/time.h and time.h can both be included])
fi

AC_HEADER_DIRENT

dnl ----------------------------------------------------------------------
dnl Determine signal handler return type
dnl ----------------------------------------------------------------------
AC_MSG_CHECKING([return type of signal handlers])
AC_COMPILE_IFELSE(
  [AC_LANG_PROGRAM(
    [[
#include <sys/types.h>
#include <signal.h>

static void handler(int sig)
{
}
    ]],
    [[
signal(SIGINT, handler);
    ]]
  )],
  [
    AC_MSG_RESULT([void])
    AC_DEFINE([RETSIGTYPE], [void],
      [Return type of signal handlers])
  ],
  [
    AC_MSG_RESULT([int])
    AC_DEFINE([RETSIGTYPE], [int],
      [Return type of signal handlers])
  ]
)

AC_TYPE_MODE_T
AC_TYPE_PID_T
AC_TYPE_SIZE_T
AC_TYPE_UID_T
AC_CHECK_TYPE(ssize_t,int)

if test x$ac_cv_header_sys_twg_config_h = xyes
then
  AC_DEFINE([WINS], [1], [])
fi

dnl
dnl check if we need snprintf.c
dnl
if test x$ac_cv_func_snprintf != xyes || test x$ac_cv_func_vsnprintf != xyes
then
  EXTRA_OBJECTS=snprintf.o
  EXTRA_SOURCES=snprintf.c
else
  EXTRA_OBJECTS=
  EXTRA_SOURCES=
fi
AC_SUBST(EXTRA_OBJECTS)
AC_SUBST(EXTRA_SOURCES)

dnl
dnl check for struct linger
dnl

AC_MSG_CHECKING([for struct linger])
AC_COMPILE_IFELSE(
  [AC_LANG_PROGRAM(
    [[
#include <sys/types.h>
#include <sys/socket.h>
    ]],
    [[
struct linger l;
(void) l;
    ]]
  )],
  [AC_MSG_RESULT([yes])],
  [
    AC_DEFINE([NO_STRUCT_LINGER], [1], [Define if struct linger is unavailable])
    AC_MSG_RESULT([no, ugh.])
  ]
)

dnl
dnl grok process groups
dnl

if test x$ac_cv_func_getsid != xyes && test x$ac_cv_func_getpgid != xyes
then
  AC_MSG_CHECKING([if getpgrp takes an argument])
  AC_RUN_IFELSE(
    [AC_LANG_PROGRAM(
    [[
#include <sys/types.h>
#include <unistd.h>
#include <signal.h>
    ]],
    [[
int pid;
int pgid;

pid = fork();

if (pid < 0)
  return 1;

if (pid == 0)
{
#ifdef HAVE_SETSID
  setsid();
#else
  setpgrp(0, getpid());
#endif /* HAVE_SETSID */
  sleep(10);
  return 0;
}
else
{
  sleep(2);
  pgid = getpgrp(pid);
  kill(pid, SIGKILL);

  if (pid != pgid)
    return 1;
}

return 0;
    ]]
  )],
  [AC_MSG_RESULT([yes])],
  [
    AC_MSG_RESULT([no, your getpgrp is painful])
    AC_DEFINE([BROKEN_GETPGRP], [1],
      [Define if getpgrp has incompatible behavior])
  ],
  [:]
)
fi

dnl
dnl work out wait type..
dnl

AC_CHECK_FUNC([waitpid], [],
  [
    AC_MSG_CHECKING([for bsd wait])
    AC_LINK_IFELSE(
      [AC_LANG_PROGRAM(
        [[
#include <sys/types.h>
#include <sys/wait.h>
        ]],
        [[
union wait x;
int y;
#ifdef WEXITSTATUS
  y = WEXITSTATUS(x);
#endif
        ]]
      )],
      [
        AC_DEFINE([BSDWAIT], [1],
          [Define if BSD-style wait is supported])
        bsdwait=1
        AC_MSG_RESULT([yes])
      ],
      [
        AC_MSG_RESULT([no])
        AC_DEFINE([NEED_WAITPID], [1],
          [Define if waitpid compatibility is needed])
      ]
    )
  ]
)

dnl
dnl checking for select()
dnl

olibs="$LIBS"
AC_CHECK_FUNC(select, ,
  AC_CHECK_LIB(socket, select, LIBS="$LIBS -lsocket",
    AC_CHECK_LIB(nsl, select, LIBS="$LIBS -lnsl",
      AC_CHECK_LIB(inet, select, LIBS="$LIBS -linet",
        AC_CHECK_LIB(cposix, select, LIBS="$LIBS -lcposix",
          AC_CHECK_LIB(net, select, LIBS="$LIBS -lnet",
            AC_MSG_WARN(i can not find select.  you might need to help me)))))))

dnl
dnl termcap or curses
dnl if termcap, check for tputs declaration
dnl
if test x$aix = x1
then
  LIBS="-lcurses $LIBS"
  AC_DEFINE([INCLUDE_CURSES_H], [1], [])
else
  olibs="$LIBS"
  case "`uname -s`" in
    Linux*)
      if test -d /usr/include/ncurses; then
	CFLAGS="-I/usr/include/ncurses $CFLAGS"
      fi
      ;;
  esac
  AC_CHECK_LIB(termcap, tgetent, LIBS="-ltermcap $olibs",
    AC_CHECK_LIB(tinfo, tgetent, LIBS="-ltinfo $olibs",
      AC_CHECK_LIB(termlib, tgetent, LIBS="-ltermlib $olibs",
        AC_CHECK_LIB(curses, tgetent, LIBS="-lcurses $olibs",
          AC_CHECK_LIB(ncurses, tgetent, LIBS="-lncurses $olibs",
            AC_CHECK_LIB(xtermcap, tgetent, LIBS="-lxtermcap $olibs",
              AC_MSG_ERROR(Can not find curses or termcap library. Installing package libncurses5-dev or ncurses-devel usually fixes this problem.)))))))
  AC_MSG_CHECKING([for tputs in curses.h])
  AC_COMPILE_IFELSE(
    [AC_LANG_PROGRAM(
      [[
#include <curses.h>
      ]],
      [[
(void) tputs;
      ]]
    )],
      [
        AC_DEFINE([INCLUDE_CURSES_H], [1], [Define if tputs is declared in curses.h])
        AC_MSG_RESULT([yes])
      ],
      [
      blahhack=1
      AC_MSG_RESULT([no])
    ]
  )
fi

dnl
dnl libiconv (Sunfreeware gcc)
dnl
dnl
if test "x$enable_utf8" = "xyes" ; then
if test -n "$svr4" -a -n "$GCC"
then
  AC_CHECK_LIB(iconv, iconv_open, LIBS="$LIBS -liconv")
fi
fi

dnl <term.h> is broken on most systems; ignoreit.

dnl if test x$blahhack = x1
dnl then
dnl   AC_MSG_CHECKING([for tputs in term.h])
dnl   AC_EGREP_CPP([tputs( |	|\()],[#include <term.h>
dnl ], AC_DEFINE([INCLUDE_TERM_H], [1], []) AC_MSG_RESULT([yes]), AC_MSG_RESULT([no]))
dnl fi

dnl
dnl signal handling
dnl

AC_CHECK_FUNC([sigaction],
  [
    AC_DEFINE([USE_SIGACTION], [1],
      [Define if POSIX sigaction is available])
    AC_MSG_RESULT([using POSIX signals])
  ],
  [
    AC_CHECK_FUNC([sigset],
      [
        AC_DEFINE([USE_SIGSET], [1],
          [Define if System V sigset is available])
        AC_MSG_RESULT([using System V signals])
      ],
      [
        AC_MSG_CHECKING([for reliable signals])

        AC_RUN_IFELSE(
          [AC_LANG_PROGRAM(
            [[
#include <sys/types.h>
#include <signal.h>
#include <unistd.h>

#ifndef SIGCHLD
# define SIGCHLD SIGCLD
#endif

#ifdef USE_SIGSET
# define signal sigset
#endif

int got;

#ifdef SIGVOID
void
#endif
hand(int sig)
{
  got++;
}
            ]],
            [[
signal(SIGCHLD, hand);
kill(getpid(), SIGCHLD);
kill(getpid(), SIGCHLD);

if (got < 2)
  return 1;

return 0;
            ]]
          )],
          [
            AC_MSG_RESULT([using BSD signals])
          ],
          [
            AC_DEFINE([SYSVSIGNALS], [1],
              [Define if System V signal semantics are required])
            AC_MSG_RESULT([using System V signals, you lose])
          ],
          [:]
        )
      ]
    )
  ]
)

if test x$bsdwait = x1
then
  AC_MSG_CHECKING([for wait3 declaration])
  AC_COMPILE_IFELSE(
    [AC_LANG_PROGRAM(
      [[
#include <sys/types.h>
#include <signal.h>
#include <sys/wait.h>
      ]],
      [[
(void) wait3;
      ]]
    )],
    [
      AC_DEFINE([WAIT3_DECLARED], [1], [Define if wait3 is declared])
      AC_MSG_RESULT([yes])
    ],
    [AC_MSG_RESULT([no])]
  )
else
  AC_MSG_CHECKING([for waitpid declaration])
  AC_COMPILE_IFELSE(
    [AC_LANG_PROGRAM(
      [[
#include <sys/types.h>
#include <signal.h>
#include <sys/wait.h>
      ]],
      [[
(void) waitpid;
      ]]
    )],
    [
      AC_DEFINE([WAITPID_DECLARED], [1], [Define if waitpid is declared])
      AC_MSG_RESULT([yes])
    ],
    [AC_MSG_RESULT([no])]
  )
fi

dnl
dnl check for errno declaration
dnl

AC_MSG_CHECKING([for errno declaration])

AC_COMPILE_IFELSE(
  [AC_LANG_PROGRAM(
    [[
#include <sys/types.h>
#include <errno.h>
    ]],
    [[
int i = errno;
    ]]
  )],
  [
    AC_MSG_RESULT([yes])
    AC_DEFINE([ERRNO_DECLARED], [1],
      [Define if errno is declared])
  ],
  [
    AC_MSG_RESULT([no])
  ]
)

dnl
dnl check for sys_errlist declaration
dnl

AC_MSG_CHECKING([for sys_errlist declaration])

AC_COMPILE_IFELSE(
  [AC_LANG_PROGRAM(
    [[
#include <sys/types.h>
#include <stdio.h>
#include <errno.h>
    ]],
    [[
const char *s = sys_errlist[0];
    ]]
  )],
  [
    AC_MSG_RESULT([yes])
    AC_DEFINE([SYS_ERRLIST_DECLARED], [1],
      [Define if sys_errlist is declared])
  ],
  [
    AC_MSG_RESULT([no])
  ]
)

dnl
dnl check the type of iconv(3)'s 2nd argument
dnl

if test "x$enable_utf8" = "xyes" ; then
AC_MSG_CHECKING([for const iconv 2nd argument])
AC_COMPILE_IFELSE(
  [AC_LANG_PROGRAM(
    [[
#include <stddef.h>
#include <iconv.h>
    ]],
    [[
size_t (*iconv_func)(iconv_t, const char **, size_t *,
                     char **, size_t *);
iconv_func = iconv;
    ]]
  )],
  [
    AC_MSG_RESULT([yes])
    AC_DEFINE([ICONV_CONST_ARG2], [1],
              [Define if iconv has a const second argument])
  ],
  [AC_MSG_RESULT([no])]
)
fi

dnl
dnl need this for dcc stuff
dnl

AC_MSG_CHECKING([for a 32 bit integer])
AC_COMPUTE_INT([SIZEOF_UNSIGNED_LONG],
  [sizeof(unsigned long)],
  [[#include <sys/types.h>]],
  [SIZEOF_UNSIGNED_LONG=0])

AC_COMPUTE_INT([SIZEOF_UNSIGNED_INT],
  [sizeof(unsigned int)],
  [[#include <sys/types.h>]],
  [SIZEOF_UNSIGNED_INT=0])

AS_IF([test "$SIZEOF_UNSIGNED_LONG" = 4], [
  AC_MSG_RESULT([unsigned long])
  AC_DEFINE([UNSIGNED_LONG32], [1],
    [Define if unsigned long is 32 bits])
], [
  AS_IF([test "$SIZEOF_UNSIGNED_INT" = 4], [
    AC_MSG_RESULT([unsigned int])
    AC_DEFINE([UNSIGNED_INT32], [1],
      [Define if unsigned int is 32 bits])
  ], [
    AC_MSG_RESULT([none, using unsigned long])
    AC_DEFINE([UNKNOWN_32INT], [1],
      [Define if neither unsigned long nor unsigned int is 32 bits])
  ])
])

dnl
dnl libraries
dnl

dnl i think this was only needed for solaris with -lucb.
dnl AC_CHECK_LIB([elf], [elf_begin], [LIBS="$LIBS -lelf"])
dnl AC_CHECK_LIB([nls], [nls_function],
dnl   [libnls=1; AC_DEFINE([HAVE_LIB_NLS], [1])])
if test -z "$libsocket"; then
  AC_CHECK_LIB([socket], [socket],
    [LIBS="$LIBS -lsocket"])
fi

dnl this is for isc. need the nsl_s library as well.
if test -z "$libinet"; then
  AC_CHECK_LIB([inet], [socket],
    [libnsl=1; LIBS="$LIBS -linet -lnsl_s"])
fi

AC_CHECK_FUNC([gethostname], [],
  [AC_CHECK_LIB([nsl], [gethostname],
    [LIBS="$LIBS -lnsl"])])

AC_CHECK_LIB([dgc], [inet_addr],
  [LIBS="$LIBS -ldgc"])

AC_CHECK_LIB([resolv], [gethostbyname],
  [
    olibs=$LIBS
    LIBS="$LIBS -lresolv"

    AC_RUN_IFELSE(
      [AC_LANG_PROGRAM(
        [[
#include <sys/types.h>
#include <netdb.h>
        ]],
        [[
struct hostent *hp;

hp = gethostbyname("`uname -n`");
return 0;
        ]]
      )],
      [],
      [LIBS=$olibs],
      [:]
    )
  ],
  [
    AC_CHECK_LIB([nsl], [gethostbyname],
      [LIBS="$LIBS -lnsl"])
  ]
)

AC_CHECK_LIB([resolv], [inet_aton],
  [LIBS="$LIBS -lresolv"])
dnl AC_CHECK_LIB([PW], [some_function], [LIBS="$LIBS -lPW"])

dnl
dnl check for non-blocking fd style available..
dnl
AC_DEFUN([CHECK_NONBLOCK_METHOD],
[
  AC_RUN_IFELSE(
    [AC_LANG_PROGRAM(
      [[
#include <sys/types.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <signal.h>
#include <errno.h>
#include <stdlib.h>
#include <unistd.h>

static void alarmed(int signum)
{
  _exit(1);
}
      ]],
      [[
int fd;
int n;
char buf[12];

fd = socket(AF_INET, SOCK_DGRAM, 0);
if (fd < 0)
  return 1;

$1

signal(SIGALRM, alarmed);
alarm(3);

n = recvfrom(fd, buf, sizeof(buf), 0, NULL, NULL);

alarm(0);
close(fd);

return (n < 0 &&
        (errno == EAGAIN || errno == EWOULDBLOCK)) ? 0 : 1;
      ]]
    )],
    [$2],
    [$3],
    [:]
  )
])

AC_MSG_CHECKING([for non-blocking])

CHECK_NONBLOCK_METHOD(
  [if (fcntl(fd, F_SETFL, O_NONBLOCK) == -1) return 1;],
  [
    AC_DEFINE([NBLOCK_POSIX], [1],
      [Define if POSIX non-blocking sockets work])
    AC_MSG_RESULT([POSIX])
  ],
  [
    CHECK_NONBLOCK_METHOD(
      [if (fcntl(fd, F_SETFL, O_NDELAY) == -1) return 1;],
      [
        AC_DEFINE([NBLOCK_BSD], [1],
          [Define if BSD non-blocking sockets work])
        AC_MSG_RESULT([BSD])
      ],
      [
        CHECK_NONBLOCK_METHOD(
          [
            int on = 1;
            if (ioctl(fd, FIONBIO, &on) == -1) return 1;
          ],
          [
            AC_DEFINE([NBLOCK_SYSV], [1],
              [Define if System V non-blocking sockets work])
            AC_MSG_RESULT([System V])
          ],
          [
            AC_MSG_RESULT([none])
            AC_MSG_WARN([I cannot find a working non-blocking system])
          ]
        )
      ]
    )
  ]
)

dnl this is all stolen from perl-4.036's Configure.  larry is god.
dnl well, most of it.  couple of tweaks to make it work better.
echo "generating a list of signal names..."
set X `cat /usr/include/signal.h /usr/include/sys/signal.h /usr/include/linux/signal.h 2>&1 | sed 's/^#[ 	]*/#/' | awk '
$1 ~ /^#define$/ && $2 ~ /^SIG[A-Z0-9]*$/ && $3 ~ /^[1-9][0-9]*$/ {
  [sig[$3] = substr($2,4,20)]
  if (max < $3 && $3 < 60) {
	max = $3
  }
}

END {
  for (i=1; i<=max; i++) {
    [if (sig[i] == "")]
      printf "%d", i
    else
      [printf "%s", sig[i]]
    if (i < max)
      printf " "
  }
  printf "\n"
}
'`
shift
case $# in
0)
  set X `kill -l 2> /dev/null`
  shift
  case $# in
  0)
    if test -f /bin/csh; then
      set X `/bin/csh -cf 'kill -l'`
      shift
      case $# in
      0)
dnl this is a reasonable default; HUP, QUIT, ABRT, KILL, BUS, SEGV, ALRM and 
dnl TERM are all reasonably portable defaults -- i (mrg) haven't ever seen
dnl a system where they are different than these.
        set HUP INT QUIT ILL TRAP ABRT EMT FPE KILL BUS SEGV SYS PIPE ALRM TERM
        ;;
      esac
    fi
    ;;
  esac
  ;;
esac

sig_name="ZERO $*"
if test -f source/sig.inc; then
  /bin/rm -f source/sig.inc
fi

[echo $sig_name | sed -e 's/$/"};/' -e 's/ /", "/g' -e 's/^/char *signals[] = { "/' -e 's/};/, NULL};/' >> source/sig.inc]

dnl work out UNIX mail dir..

AC_MSG_CHECKING([for unix mail directory])

for foo in /var/spool/mail /usr/spool/mail /var/mail /usr/mail
do
  if test -d $foo; then
    mdir=$foo
    break
  fi
done

if test -n "$mdir"; then
  UNIX_MAIL=\"$mdir\"
  AC_MSG_RESULT($mdir)
  AC_DEFINE_UNQUOTED(UNIX_MAIL, "$mdir")
else
  AC_MSG_RESULT(none)
  AC_MSG_CHECKING([for AMS mail])
  if test "x$HOME" != "/" -o -z "x$HOME" && test -d "$HOME/Mailbox"; then
    AC_MSG_RESULT(using Mailbox)
    AC_DEFINE_UNQUOTED(AMS_MAIL, "Mailbox")
  else
    AC_MSG_RESULT([no])
  fi
fi


if test -z "$CFLAGS"; then CFLAGS=-O ; fi
if test -z "$LDFLAGS"; then LDFLAGS= ; fi
RM="rm -f"
LN="ln -s"

if test ! -n "$bindir";
then
	bindir=\${exec_prefix}/bin
fi
AC_SUBST(bindir)

if test ! -n "$IRCLIB";
then
	IRCLIB=\${datadir}/scrollz
fi
AC_SUBST(IRCLIB)

if test "x$exec_prefix" = "xNONE"; then
  if test "x$prefix" = "xNONE"; then
    libdir="$ac_default_prefix/lib"
  else
    if test "x$libdir" = "xNONE"; then
      libdir="$prefix/lib"
    fi
  fi
else
  libdir="$exec_prefix/lib"
fi

AC_MSG_CHECKING([for ElectricFence library])
AC_ARG_WITH(efence,
[  --with-efence[=PATH]    Compile with the ElectricFence debugging library.],
[ case "$withval" in
  no)
    AC_MSG_RESULT([no])
    ;;		
  *)
    AC_MSG_RESULT([yes])
    if test "x$withval" = xyes; then
      withval="-lefence"
    else
      if test -d "$withval"; then
        if test -d "$withval/lib"; then
	  withval="-L$withval/lib -lefence"
	else
	  withval="-L$withval -lefence"
	fi
      fi
    fi
    LIBS="$withval $LIBS"
    ;;
  esac ],
  AC_MSG_RESULT([no])
)

AC_MSG_CHECKING([paranoia status])
AC_ARG_WITH(paranoid,
[  --with-paranoid         Sets the compile-time paranoid flag.],
[ AC_MSG_RESULT([yes])
  AC_DEFINE_UNQUOTED(PARANOID, 1) ],
  AC_MSG_RESULT(none)
)

AC_MSG_CHECKING([for /dev/urandom])
if test -c /dev/urandom; then
  AC_MSG_RESULT([yes])
  AC_DEFINE_UNQUOTED(HAVE_DEV_RANDOM, 1)
  AC_DEFINE_UNQUOTED(DEV_RANDOM_PATH, "/dev/urandom")
else
  AC_MSG_RESULT([no])
  AC_MSG_CHECKING([for /dev/random])
  if test -c /dev/random; then
    AC_MSG_RESULT([yes])
    AC_DEFINE_UNQUOTED(HAVE_DEV_RANDOM, 1)
    AC_DEFINE_UNQUOTED(DEV_RANDOM_PATH, "/dev/random")
  else
    AC_MSG_RESULT([no])
  fi
fi

AC_MSG_CHECKING([for default server])
AC_ARG_WITH(default-server,
[  --with-default-server=SERVER[:PORT]     Connect to SERVER by default.],
[ if test "$withval"; then
    AC_MSG_RESULT($withval)
    AC_DEFINE_UNQUOTED(DEFAULT_SERVER, "$withval")
  else
    AC_MSG_RESULT(none)
  fi ],
  AC_MSG_RESULT(none)
)

AC_CHECK_LIB(c, crypt,
  [AC_DEFINE([HAVE_CRYPT], [1], [])
   LIBS="-lc $LIBS"],
  AC_CHECK_LIB(crypt, crypt,
    [AC_DEFINE([HAVE_CRYPT], [1], [])
     LIBS="-lcrypt $LIBS"],
    AC_CHECK_LIB(des, des,
      [AC_DEFINE([HAVE_CRYPT], [1], [])
       LIBS="-ldes $LIBS"])))


dnl ----------------------------------------------------------------------
dnl SOCKS support
dnl ----------------------------------------------------------------------
AC_MSG_CHECKING([whether to support SOCKS])
AC_ARG_WITH([socks],
  [AS_HELP_STRING([--with-socks],
    [compile with SOCKS firewall traversal support])],
  [
    case "$withval" in
      no)
        AC_MSG_RESULT([no])
        ;;
      yes)
        AC_MSG_RESULT([yes])

        AC_CHECK_LIB([socks5], [SOCKSconnect],
          [
            socks=5
            LIBS="-lsocks5 $LIBS"
          ],
          [
            AC_CHECK_LIB([socks], [Rconnect],
              [
                socks=4
                LIBS="-lsocks $LIBS"
              ],
              [
                AC_MSG_ERROR([Could not find socks library. You must first install socks.])
              ]
            )
          ]
        )
        ;;
    esac
  ],
  [AC_MSG_RESULT([no])]
)


dnl ----------------------------------------------------------------------
dnl SOCKS5 support
dnl ----------------------------------------------------------------------
if test "x$socks" = "x"; then
  AC_MSG_CHECKING([whether to support SOCKS5])
  AC_ARG_WITH([socks5],
    [AS_HELP_STRING([--with-socks5@<:@=PATH@:>@],
      [compile with SOCKS5 firewall traversal support])],
    [
      case "$withval" in
        no)
          AC_MSG_RESULT([no])
          ;;

        *)
          AC_MSG_RESULT([yes])
          socks=5

          if test "x$withval" = "xyes"; then
            withval="-lsocks5"
          else
            if test -d "$withval"; then
              if test -d "$withval/include"; then
                CFLAGS="$CFLAGS -I$withval/include"
              else
                CFLAGS="$CFLAGS -I$withval"
              fi

              if test -d "$withval/lib"; then
                withval="-L$withval/lib -lsocks5"
              else
                withval="-L$withval -lsocks5"
              fi
            fi
          fi

          LIBS="$withval $LIBS"

          dnl If SOCKS was compiled with Kerberos support, we will need
          dnl to link against Kerberos libraries.
          dnl Temporarily append them to LIBS.

          TMPLIBS="$LIBS"
          LIBS="$LIBS $KERBEROS_LIBS"

          AC_LINK_IFELSE(
            [AC_LANG_CALL([], [SOCKSconnect])],
            [],
            [
              AC_MSG_ERROR([Could not find the $withval library. You must first install socks5.])
            ]
          )

          LIBS="$TMPLIBS"
          ;;
      esac
    ],
    [AC_MSG_RESULT([no])]
  )

fi


dnl ----------------------------------------------------------------------
dnl SOCKS4 support
dnl ----------------------------------------------------------------------
if test "x$socks" = "x"; then
  AC_MSG_CHECKING([whether to support SOCKS4])
  AC_ARG_WITH([socks4],
    [AS_HELP_STRING([--with-socks4@<:@=PATH@:>@],
      [compile with SOCKS4 firewall traversal support])],
    [
      case "$withval" in
        no)
          AC_MSG_RESULT([no])
          ;;

        *)
          AC_MSG_RESULT([yes])
          socks=4

          if test "x$withval" = "xyes"; then
            withval="-lsocks"
          else
            if test -d "$withval"; then
              withval="-L$withval -lsocks"
            fi
          fi

          LIBS="$withval $LIBS"

          AC_LINK_IFELSE(
            [AC_LANG_CALL([], [Rconnect])],
            [],
            [
              AC_MSG_ERROR([Could not find the $withval library. You must first install socks.])
            ]
          )
          ;;
      esac
    ],
    [AC_MSG_RESULT([no])]
  )

fi

dnl ----------------------------------------------------------------------
dnl SOCKS4 function mappings
dnl ----------------------------------------------------------------------
if test "x$socks" = "x4"; then
  AC_DEFINE([SOCKS], [1],
    [Define if SOCKS support is enabled])

  AC_DEFINE([SOCKS4], [1],
    [Define if SOCKS4 is used])

  AC_DEFINE([connect], [Rconnect], [SOCKS function mapping])
  AC_DEFINE([getsockname], [Rgetsockname], [SOCKS function mapping])
  AC_DEFINE([bind], [Rbind], [SOCKS function mapping])
  AC_DEFINE([accept], [Raccept], [SOCKS function mapping])
  AC_DEFINE([listen], [Rlisten], [SOCKS function mapping])
  AC_DEFINE([select], [Rselect], [SOCKS function mapping])

fi

dnl ----------------------------------------------------------------------
dnl SOCKS5 function mappings
dnl ----------------------------------------------------------------------
if test "x$socks" = "x5"; then
  AC_DEFINE([SOCKS], [1],
    [Define if SOCKS support is enabled])

  AC_DEFINE([SOCKS5], [1],
    [Define if SOCKS5 is used])

  AC_DEFINE([connect], [SOCKSconnect], [SOCKS function mapping])
  AC_DEFINE([getsockname], [SOCKSgetsockname], [SOCKS function mapping])
  AC_DEFINE([getpeername], [SOCKSgetpeername], [SOCKS function mapping])
  AC_DEFINE([bind], [SOCKSbind], [SOCKS function mapping])
  AC_DEFINE([accept], [SOCKSaccept], [SOCKS function mapping])
  AC_DEFINE([listen], [SOCKSlisten], [SOCKS function mapping])
  AC_DEFINE([select], [SOCKSselect], [SOCKS function mapping])
  AC_DEFINE([recvfrom], [SOCKSrecvfrom], [SOCKS function mapping])
  AC_DEFINE([sendto], [SOCKSsendto], [SOCKS function mapping])
  AC_DEFINE([recv], [SOCKSrecv], [SOCKS function mapping])
  AC_DEFINE([send], [SOCKSsend], [SOCKS function mapping])
  AC_DEFINE([read], [SOCKSread], [SOCKS function mapping])
  AC_DEFINE([write], [SOCKSwrite], [SOCKS function mapping])
  AC_DEFINE([rresvport], [SOCKSrresvport], [SOCKS function mapping])
  AC_DEFINE([shutdown], [SOCKSshutdown], [SOCKS function mapping])
  AC_DEFINE([close], [SOCKSclose], [SOCKS function mapping])
  AC_DEFINE([dup], [SOCKSdup], [SOCKS function mapping])
  AC_DEFINE([dup2], [SOCKSdup2], [SOCKS function mapping])
  AC_DEFINE([fclose], [SOCKSfclose], [SOCKS function mapping])
  AC_DEFINE([gethostbyname], [SOCKSgethostbyname], [SOCKS function mapping])

fi


AC_MSG_CHECKING([whether to enable ipv6])
if test "x$socks" = "x4" -o "x$socks" = "x5"; then
AC_MSG_RESULT([no, because you enabled SOCKS$socks support])
else
AC_ARG_ENABLE(ipv6,
[  --enable-ipv6           Enable ipv6 (with ipv4) support],
[ case "$enableval" in
  yes) AC_MSG_RESULT([yes])
       AC_DEFINE([INET6], [1], [])
       ipv6=yes
       ;;
  esac ])
if test "x$ipv6" = "xno" -o "x$ipv6" = "x" ; then
       AC_MSG_RESULT([no])
       ipv6=no
fi

ipv6type=unknown
ipv6lib=none
ipv6trylibc=no

if test "x$ipv6" = "xyes"; then
        AC_MSG_CHECKING([ipv6 stack type])
        for i in inria kame linux-glibc linux-libinet6 toshiba v6d zeta; do
                case $i in
                inria)
                        dnl http://www.kame.net/
                        AC_PREPROC_IFELSE(
  [AC_LANG_SOURCE([[
#include <netinet/in.h>
#ifndef IPV6_INRIA_VERSION
#error Not INRIA
#endif
  ]])],
  [
    ipv6type=$i
    AC_DEFINE([INET6], [1], [Define to enable IPv6])
  ],
  []
)
                        ;;
                kame)
                        dnl http://www.kame.net/
                        AC_PREPROC_IFELSE(
  [AC_LANG_SOURCE([[
#include <netinet/in.h>
#ifndef __KAME__
#error Not KAME
#endif
  ]])],
  [
    ipv6type=$i
    ipv6lib=inet6
    ipv6libdir=/usr/local/v6/lib
    ipv6trylibc=yes
    AC_DEFINE([INET6], [1], [Define to enable IPv6])
  ],
  []
)
                        ;;
                linux-glibc)
                        dnl http://www.v6.linux.or.jp/
                        AC_PREPROC_IFELSE(
  [AC_LANG_SOURCE([[
#include <features.h>
#if !defined(__GLIBC__) || __GLIBC__ < 2 || __GLIBC_MINOR__ < 1
#error Not a suitable GLIBC version
#endif
  ]])],
  [
    ipv6type=$i
    AC_DEFINE([INET6], [1], [Define to enable IPv6])
  ],
  []
)
                        ;;
                linux-libinet6)
                        dnl http://www.v6.linux.or.jp/
                        if test -d /usr/inet6 -a -f /usr/include/netinet/ip6.h; then
                                ipv6type=$i
                                ipv6lib=inet6
                                ipv6libdir=/usr/inet6/lib
                                ipv6trylibc=yes;
                                CFLAGS="-I/usr/inet6/include $CFLAGS"
                                AC_DEFINE([INET6], [1], [])
                        fi
                        ;;
                toshiba)
                        AC_PREPROC_IFELSE(
  [AC_LANG_SOURCE([[
#include <sys/param.h>
#ifndef _TOSHIBA_INET6
#error Not Toshiba IPv6
#endif
  ]])],
  [
    ipv6type=$i
    ipv6lib=inet6
    ipv6libdir=/usr/local/v6/lib
    AC_DEFINE([INET6], [1], [Define to enable IPv6])
  ],
  []
)
                        ;;
                v6d)
                        AC_PREPROC_IFELSE(
  [AC_LANG_SOURCE([[
#include </usr/local/v6/include/sys/v6config.h>
#ifndef __V6D__
#error Not V6D
#endif
  ]])],
  [
    ipv6type=$i
    ipv6lib=v6
    ipv6libdir=/usr/local/v6/lib
    CFLAGS="-I/usr/local/v6/include $CFLAGS"
  ],
  []
)
                        ;;
                zeta)
                        AC_PREPROC_IFELSE(
  [AC_LANG_SOURCE([[
#include <sys/param.h>
#ifndef _ZETA_MINAMI_INET6
#error Not ZETA
#endif
  ]])],
  [
    ipv6type=$i
    ipv6lib=inet6
    ipv6libdir=/usr/local/v6/lib
    AC_DEFINE([INET6], [1], [Define to enable IPv6])
  ],
  []
)
                        ;;
                esac
                if test "x$ipv6type" != "xunknown"; then
                        break
                fi
        done
        AC_MSG_RESULT([$ipv6type])
fi
if test "x$ipv6" = "xyes" -a "x$ipv6lib" != "xnone"; then
        if test -d "$ipv6libdir" -a -f "$ipv6libdir/lib$ipv6lib.a"; then
                LIBS="-L$ipv6libdir -l$ipv6lib $LIBS"
                AC_MSG_RESULT([You have $ipv6lib library, using it])
        else
                if test "x$ipv6trylibc" = "xyes"; then
                        AC_MSG_RESULT([You do not have (need) $ipv6lib library, using libc])
                else
                        AC_MSG_ERROR([Fatal: no $ipv6lib library found.  cannot continue.
You need to fetch lib$ipv6lib.a from appropriate
ipv6 kit and compile beforehand.])
                fi
        fi
fi
fi dnl End of ipv6 check

AC_MSG_CHECKING([getaddrinfo implementation])
AC_RUN_IFELSE(
  [AC_LANG_PROGRAM(
    [[
#include <sys/types.h>
#include <netdb.h>
#include <string.h>
#include <sys/socket.h>
#include <netinet/in.h>
    ]],
    [[
int passive, gaierr, inet4 = 0, inet6 = 0;
struct addrinfo hints, *ai, *aitop;
char straddr[INET6_ADDRSTRLEN], strport[16];

for (passive = 0; passive <= 1; passive++) {
  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;
  hints.ai_flags = passive ? AI_PASSIVE : 0;
  hints.ai_socktype = SOCK_STREAM;

  aitop = NULL;

  if ((gaierr = getaddrinfo(NULL, "54321", &hints, &aitop)) != 0) {
    (void)gai_strerror(gaierr);
    goto bad;
  }

  for (ai = aitop; ai; ai = ai->ai_next) {
    if (ai->ai_addr == NULL ||
        ai->ai_addrlen == 0 ||
        getnameinfo(ai->ai_addr, ai->ai_addrlen,
                    straddr, sizeof(straddr),
                    strport, sizeof(strport),
                    NI_NUMERICHOST | NI_NUMERICSERV) != 0) {
      goto bad;
    }

    switch (ai->ai_family) {
    case AF_INET:
      if (strcmp(strport, "54321") != 0)
        goto bad;

      if (passive) {
        if (strcmp(straddr, "0.0.0.0") != 0)
          goto bad;
      } else {
        if (strcmp(straddr, "127.0.0.1") != 0)
          goto bad;
      }

      inet4++;
      break;

    case AF_INET6:
      if (strcmp(strport, "54321") != 0)
        goto bad;

      if (passive) {
        if (strcmp(straddr, "::") != 0)
          goto bad;
      } else {
        if (strcmp(straddr, "::1") != 0)
          goto bad;
      }

      inet6++;
      break;

    case AF_UNSPEC:
      goto bad;

    default:
      /* Another address family may be supported. */
      break;
    }
  }

  freeaddrinfo(aitop);
  aitop = NULL;
}

if (inet4 != 0 && inet4 != 2)
  goto bad;

if (inet6 != 0 && inet6 != 2)
  goto bad;

return 0;

bad:
if (aitop)
  freeaddrinfo(aitop);

return 1;
    ]]
  )],
  [
    AC_MSG_RESULT([good])
    buggygetaddrinfo=no
  ],
  [
    AC_MSG_RESULT([buggy])
    buggygetaddrinfo=yes
  ],
  [
    AC_MSG_RESULT([buggy (cross-compiling)])
    buggygetaddrinfo=yes
  ]
)

if test "x$buggygetaddrinfo" = "xyes"; then
  if test "x$ipv6" = "xyes" && test "x$ipv6type" != "xlinux"; then
    AC_MSG_ERROR([
Fatal: You must get a working getaddrinfo() function.
       Alternatively, you can specify "--disable-ipv6".
    ])
  elif test "x$ipv6type" = "xlinux"; then
    AC_MSG_ERROR([
Warning: getaddrinfo() implementation on your system seems to be buggy.
         Better upgrade your system library to the newest version
         of GNU C library (glibc).
    ])
  fi
fi


AC_MSG_CHECKING([for struct sockaddr's sa_len])
AC_COMPILE_IFELSE(
  [AC_LANG_PROGRAM(
    [[
#include <sys/types.h>
#include <sys/socket.h>
    ]],
    [[
struct sockaddr sa;
int i;

i = sa.sa_len;
    ]]
  )],
  [
    AC_DEFINE([HAVE_SOCKADDR_SA_LEN], [1],
      [Define if struct sockaddr has an sa_len member])
    AC_MSG_RESULT([yes])
  ],
  [
    AC_MSG_RESULT([no])
  ]
)


dnl ----------------------------------------------------------------------
dnl GNU TLS / SSL support
dnl ----------------------------------------------------------------------
AC_MSG_CHECKING([whether to enable SSL])
AC_ARG_WITH([ssl],
  [AS_HELP_STRING([--with-ssl@<:@=PATH@:>@],
    [prefix where GNU TLS is installed (optional)])],
  [
    case "$withval" in
      no)
        AC_MSG_RESULT([no])
        ssl=no
        ;;

      *)
        AC_MSG_RESULT([yes])

        olibs="$LIBS"
        ocflags="$CFLAGS"

        if test "x$withval" = "xyes"; then
          gnutls_prefix=""
        else
          gnutls_prefix="$withval"
        fi

        AC_MSG_CHECKING([for GNU TLS])

        if ! pkg-config --exists gnutls >/dev/null 2>&1; then
          AC_MSG_RESULT([no])
          ssl=no
        else
          if test -n "$gnutls_prefix" &&
             test -d "$gnutls_prefix/include"; then
            CFLAGS="$ocflags -I$gnutls_prefix/include"
          else
            CFLAGS="$ocflags `pkg-config --cflags gnutls`"
          fi

          if test -n "$gnutls_prefix" &&
             test -d "$gnutls_prefix/lib"; then
            LIBS="-L$gnutls_prefix/lib -lgnutls $olibs"
          else
            LIBS="`pkg-config --libs gnutls` $olibs"
          fi

          AC_LINK_IFELSE(
            [AC_LANG_PROGRAM(
              [[
#include <gnutls/gnutls.h>
              ]],
              [[
gnutls_check_version(NULL);
              ]]
            )],
            [
              AC_MSG_RESULT([yes])
              AC_DEFINE([HAVE_SSL], [1],
                [Define if GNU TLS support is available])
              ssl=yes
            ],
            [
              AC_MSG_RESULT([no])
              LIBS="$olibs"
              CFLAGS="$ocflags"
              ssl=no
            ]
          )
        fi
        ;;
    esac
  ],
  [
    AC_MSG_RESULT([no])
    ssl=no
  ]
)


dnl ----------------------------------------------------------------------
dnl OpenSSL support
dnl ----------------------------------------------------------------------
AC_MSG_CHECKING([whether to enable OpenSSL])

if test "x$ssl" = "xyes"; then

  AC_MSG_RESULT([no (you enabled GNU TLS support)])

else

  AC_ARG_WITH([openssl],
    [AS_HELP_STRING([--with-openssl@<:@=PATH@:>@],
      [prefix where OpenSSL is installed (optional)])],
    [
      case "$withval" in
        no)
          AC_MSG_RESULT([no])
          openssl=no
          ;;

        *)
          AC_MSG_RESULT([yes])

          olibs="$LIBS"
          ocflags="$CFLAGS"

          if test "x$withval" = "xyes"; then
            openssl_prefix=""
          else
            openssl_prefix="$withval"
          fi

          AC_MSG_CHECKING([for OpenSSL])

          if test -n "$openssl_prefix" &&
             test -d "$openssl_prefix/include"; then
            CFLAGS="-I$openssl_prefix/include $CFLAGS"
          fi

          if test -n "$openssl_prefix" &&
             test -d "$openssl_prefix/lib"; then
            LIBS="-L$openssl_prefix/lib $LIBS -lssl -lcrypto"
          else
            LIBS="$LIBS -lssl -lcrypto"
          fi

          AC_LINK_IFELSE(
            [AC_LANG_PROGRAM(
              [[
#include <openssl/opensslv.h>
              ]],
              [[
return OPENSSL_VERSION_NUMBER == 0;
              ]]
            )],
            [
              AC_MSG_RESULT([yes])
              AC_DEFINE([HAVE_OPENSSL], [1],
                [Define if OpenSSL support is available])
              openssl=yes
            ],
            [
              AC_MSG_RESULT([no])
              LIBS="$olibs"
              CFLAGS="$ocflags"
              openssl=no
            ]
          )
          ;;
      esac
    ],
    [
      AC_MSG_RESULT([no])
      openssl=no
    ]
  )
fi



dnl ----------------------------------------------------------------------
dnl POSIX regular expression support
dnl ----------------------------------------------------------------------
AC_MSG_CHECKING([whether to enable regexp support])
AC_ARG_ENABLE([regexp],
  [AS_HELP_STRING([--enable-regexp],
    [enable POSIX.2 regexp support])],
  [
    case "$enableval" in
      yes)
        AC_LINK_IFELSE(
          [AC_LANG_PROGRAM(
            [[
#include <sys/types.h>
#include <regex.h>
            ]],
            [[
regex_t preg;
int rc;

rc = regcomp(&preg, "blah", REG_EXTENDED);
if (rc != 0)
  return 1;

regfree(&preg);
return 0;
            ]]
          )],
          [
            AC_MSG_RESULT([yes])
            AC_DEFINE([HAVE_REGCOMP], [1],
              [Define if POSIX regular expression support is available])
            regexp=yes
          ],
          [
            AC_MSG_RESULT([no])
            regexp=no
          ]
        )
        ;;

      no)
        AC_MSG_RESULT([no])
        regexp=no
        ;;

      *)
        AC_MSG_ERROR([--enable-regexp accepts only yes or no])
        ;;
    esac
  ],
  [
    AC_MSG_RESULT([no])
    regexp=no
  ]
)



dnl ----------------------------------------------------------------------
dnl FiSH encryption support (requires GMP)
dnl ----------------------------------------------------------------------
AC_MSG_CHECKING([whether to enable FiSH support])
AC_ARG_ENABLE([fish],
  [AS_HELP_STRING([--disable-fish],
    [disable FiSH encryption support])],
  [
    enable_fish="$enableval"
  ],
  [
    enable_fish=yes
  ]
)

if test "x$enable_fish" != "xno"; then

  olibs="$LIBS"
  LIBS="$LIBS -lgmp"

  AC_LINK_IFELSE(
    [AC_LANG_PROGRAM(
      [[
#include <sys/types.h>
#include <gmp.h>
      ]],
      [[
mpz_t val;

mpz_init(val);
mpz_clear(val);

return 0;
      ]]
    )],
    [
      AC_MSG_RESULT([yes])
      AC_DEFINE([HAVE_GMP], [1],
        [Define if the GMP library is available])
      fish=yes
    ],
    [
      AC_MSG_RESULT([no])
      LIBS="$olibs"
      fish=no
    ]
  )

else

  AC_MSG_RESULT([no])
  fish=no

fi



dnl ----------------------------------------------------------------------
dnl Desktop notification support (libnotify)
dnl ----------------------------------------------------------------------
AC_MSG_CHECKING([whether to enable notification support])
AC_ARG_ENABLE([notify],
  [AS_HELP_STRING([--enable-notify],
    [enable notification support])],
  [
    case "$enableval" in
      yes)
        AC_MSG_RESULT([yes])

        olibs="$LIBS"
        ocflags="$CFLAGS"

        AC_MSG_CHECKING([for libnotify])

        if ! pkg-config --exists libnotify >/dev/null 2>&1; then
          AC_MSG_RESULT([no])
          notify=no
        else
          CFLAGS="$ocflags `pkg-config --cflags libnotify`"
          LIBS="`pkg-config --libs libnotify` $olibs"

          AC_LINK_IFELSE(
            [AC_LANG_PROGRAM(
              [[
#include <libnotify/notify.h>
              ]],
              [[
notify_notification_new("name", "test", NULL);
              ]]
            )],
            [
              AC_MSG_RESULT([yes])
              AC_DEFINE([HAVE_LIBNOTIFY], [1],
                [Define if libnotify is available])
              notify=yes
            ],
            [
              AC_MSG_RESULT([no])
              LIBS="$olibs"
              CFLAGS="$ocflags"
              notify=no
            ]
          )
        fi
        ;;

      *)
        AC_MSG_RESULT([no])
        notify=no
        ;;
    esac
  ],
  [
    AC_MSG_RESULT([no])
    notify=no
  ]
)


if test -n "$hpux"
then
	# HP-UX's pax is broken
	AC_CHECK_PROGS(COPY_DIRECTORY, tar cpio)
else
	AC_CHECK_PROGS(COPY_DIRECTORY, pax tar cpio)
fi
if test "x$COPY_DIRECTORY" = "xpax";
then
    INSTALL_HELP_CMD='cd help; pax -r -w -s ";.*/\.?CVS$$;;" -s ";.*/\.?CVS/.*;;" . $(DESTDIR)/$(HELP_DIR)'
else
    if test "x$COPY_DIRECTORY" = "xtar";
    then
	INSTALL_HELP_CMD='cd help; tar -cf - . | ( cd $(DESTDIR)/$(HELP_DIR); tar -xf - )'
    else
	if test "x$COPY_DIRECTORY" = "xcpio";
	then
	    INSTALL_HELP_CMD='cd help; find . -print | cpio -pdu $(DESTDIR)/$(HELP_DIR)'
	else
	    INSTALL_HELP_CMD="@echo \"I couldn't figure out a way to install the help files.\""
	fi
    fi
fi
AC_SUBST(INSTALL_HELP_CMD)
if test "x$COPY_DIRECTORY" = "xpax";
then
    INSTALL_TRANSLATION_CMD='cd translation; pax -r -w -s ";.*/\.?CVS$$;;" -s ";.*/\.?CVS/.*;;" . $(DESTDIR)/$(TRANS_PATH)'
else
    if test "x$COPY_DIRECTORY" = "xtar";
    then
	INSTALL_TRANSLATION_CMD='cd translation; tar -cf - . | ( cd $(DESTDIR)/$(TRANS_PATH); tar -xf - )'
    else
	if test "x$COPY_DIRECTORY" = "xcpio";
	then
	    INSTALL_TRANSLATION_CMD='cd translation; find . -print | cpio -pdu $(DESTDIR)/$(TRANS_PATH)'
	else
	    INSTALL_TRANSLATION_CMD="@echo \"I couldn't figure out a way to install the translation files.\""
	fi
    fi
fi
AC_SUBST(INSTALL_TRANSLATION_CMD)

AC_CHECK_PROGS(ZCAT, gzcat zcat gunzip gzip uncompress uncompress)
case "x$ZCAT" in
  xgzcat)
    ZSUFFIX=".gz"
    ZARGS=
    ;;
  xzcat)
    ZSUFFIX=".Z"
    ZARGS=
    ;;
  xgunzip)
    ZSUFFIX=".gz"
    ZARGS="-c"
    ;;
  xgzip)
    ZSUFFIX=".gz"
    ZARGS="-dc"
    ;;
  xuncompress)
    ZSUFFIX=".Z"
    ZARGS="-c"
    ;;
  xcompress)
    ZSUFFIX=".Z"
    ZARGS="-dc"
    ;;
esac
AC_DEFINE_UNQUOTED(ZCAT,"$ZCAT")
AC_DEFINE_UNQUOTED(ZSUFFIX,"$ZSUFFIX")
if test x"$ZARGS" != x; then
  AC_DEFINE_UNQUOTED(ZARGS,"$ZARGS")
fi

AC_FIND_PROGRAM(SENDMAIL,sendmail,/usr/sbin:/usr/lib:/usr/ucblib)

AC_SUBST(RM)
AC_SUBST(LN)
AC_CONFIG_FILES([Makefile source/Makefile ircbug])
AC_OUTPUT

#if test ! -f config.h; then
#  cp ${srcdir}/include/config.h.dist config.h
#fi

echo
echo well there we are, you now might want to look in config.h and 
echo see if there is anything you might want to tune, else you can
echo just run a make here..  good luck!
echo

