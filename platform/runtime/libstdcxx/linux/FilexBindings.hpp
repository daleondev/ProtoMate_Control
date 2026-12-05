#pragma once

// These declarations only apply while compiling the controller's two GCC 16
// filesystem objects. Host libc, SDL and the supervisor keep their native ABI.
// Fortified glibc headers can redirect calls to separate host-only *_chk entry points.
#undef _FORTIFY_SOURCE
#pragma redefine_extname stat _stat
#pragma redefine_extname mkdir _mkdir
#pragma redefine_extname remove filex_remove
#pragma redefine_extname rename _rename
#pragma redefine_extname truncate _truncate
#pragma redefine_extname getcwd filex_getcwd
#pragma redefine_extname chdir _chdir
#pragma redefine_extname realpath filex_realpath
#pragma redefine_extname utime _utime
#pragma redefine_extname statvfs filex_statvfs
#pragma redefine_extname opendir filex_opendir
#pragma redefine_extname readdir filex_readdir
#pragma redefine_extname closedir filex_closedir

#include <cstdlib>

// FileX has ordinary directory streams, second-resolution timestamps and no
// POSIX permission bits or links. Use the same portable paths as Newlib.
#undef _GLIBCXX_HAVE_DIRFD
#undef _GLIBCXX_HAVE_FDOPENDIR
#undef _GLIBCXX_HAVE_OPENAT
#undef _GLIBCXX_HAVE_UNLINKAT
#undef _GLIBCXX_USE_LSTAT
#undef _GLIBCXX_HAVE_LINK
#undef _GLIBCXX_HAVE_READLINK
#undef _GLIBCXX_HAVE_SYMLINK
#undef _GLIBCXX_USE_CHMOD
#undef _GLIBCXX_USE_FCHMOD
#undef _GLIBCXX_USE_FCHMODAT
#undef _GLIBCXX_USE_UTIMENSAT
