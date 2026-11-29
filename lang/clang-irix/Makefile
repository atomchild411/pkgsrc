# $NetBSD$
#
# clang, lld and libc++ for IRIX 6.5 (n32), from a prebuilt tree.
#
# The tree is built outside pkgsrc, by tools/irix-cross/llvm/build-llvm.sh
# (the LLVM 21 port on llvm-project's iris/main): its "package" stage writes
# pkgsrc-clang-VERSION-irix65-n32.tar.gz, laid out for /opt/pkgsrc.  This
# package takes that file from CLANG_IRIX_DIST (a local directory; set in
# mk.conf) and installs it into PREFIX as it is.
#
# The distfile is ours and changes with every toolchain build, so there is
# no distinfo (NO_CHECKSUM), and "fetching" links DISTDIR's copy to the
# file in CLANG_IRIX_DIST, so a new build is picked up without a stale copy.
# Its PLIST is generated from the tarball (see the README of the overlay);
# regenerate it if a new build adds or removes files.

DISTNAME=	pkgsrc-clang-${CLANG_IRIX_VERSION}-irix65-n32
PKGNAME=	clang-irix-${CLANG_IRIX_VERSION}
# nb1: the IRIX header wrappers work against a stock 6.5.22 root too.
# nb2: lld reads SGI's own relocatable objects (llvm iris/main 349c3a1);
# new header wrappers.
# nb3: lld handles R_MIPS_LITERAL, R_MIPS_PJUMP and puts .sbss before .bss
# (llvm iris/main 39fc2ba): every n32 archive in /usr/lib32 links.
# nb4: the builtins' libc stand-ins are weak, so a program's own copy wins
# (llvm iris/main 369bd58).
# nb5: sysconf names IRIX lacks, <stdint.h> outside C99 mode, <endian.h>,
# cfmakeraw, lchmod, get_nprocs (iris/main 8828451 .. 4a504a7).
# nb6: long double is a double, as IRIX's libc and libm can take it
# (iris/main 6d2c7cb); wchar_t, wint_t and intptr_t are long, as in IRIX's
# headers (67535f6); <sys/select.h>, <fenv.h>, <math.h> and wide-character
# gaps; lld takes MIPSpro ld's -n32/-rdata_shared and drops SGI debug info
# (iris/main 07631468 .. 267a506).
# nb7: the rest of POSIX.1-2008's sysconf names (iris/main 9586a52);
# struct winsize and TIOCGWINSZ from <sys/ioctl.h> in every mode (261e226).
# nb45: llvm-readelf, as LLVM installs it (llvm-readobj, GNU style by
# that name): what installed files name for readelf.
# nb46: spin locks are libpthread's where IRIX has them (6.5.30); the
# mutex-based ones are __irix_pthread_spin_* (iris/main dbbe9a9c4f).
# nb47: pselect fails with EINTR for the signals it unblocks, as the real
# one does, instead of sleeping on (iris/main 9025898d71).
# nb48: named std::locales work (libc++ gives IRIX's mbtowc at most
# MB_LEN_MAX bytes); realpath(x, NULL) and getcwd(NULL, 0) allocate, and
# bsearch of an empty array finds nothing (wrapper headers and builtins,
# iris/main 2e552b1a89, 14c6e55e4d, f617112dfb).
# nb50: lld writes IRIX lazy binding (.MIPS.stubs and .msym), as SGI's
# ld does; -z now turns it off (iris/main ea84c72166, 670548fac8,
# 5750ce058a).
# nb51: CLOCK_MONOTONIC from the 64-bit cycle counter where IRIX has one
# (Octane, Origin, Fuel, Tezro...), else times() (iris/main ba99d0b5b6).
# nb52: the native clang, lld and llvm tools are built again from a clean
# build directory with round 57's toolchain: nb51's were still linked by
# round 56's, with its clock (iris/main ba99d0b5b6).
PKGREVISION=	51
CATEGORIES=	lang
MASTER_SITES=	# none: see do-fetch
DIST_SUBDIR=	clang-irix

MAINTAINER=	pkgsrc-users@NetBSD.org
HOMEPAGE=	https://llvm.org/
COMMENT=	Clang 21, lld and libc++ for IRIX 6.5 (n32), prebuilt
# LLVM, clang, lld, libc++, libc++abi, libunwind and compiler-rt are all
# "Apache-2.0 WITH LLVM-exception"; pkgsrc names that apache-2.0 (as for
# lang/clang, lang/libcxx).
LICENSE=	apache-2.0

CLANG_IRIX_VERSION=	21.1.8

.include "../../mk/bsd.prefs.mk"

CLANG_IRIX_DIST?=	/nonexistent/set-CLANG_IRIX_DIST-in-mk.conf

ONLY_FOR_PLATFORM=	IRIX-*-*
NO_CHECKSUM=		yes
NO_CONFIGURE=		yes
NO_BUILD=		yes
USE_LANGUAGES=		# none: nothing is compiled
USE_TOOLS+=		pax
# The tools are stripped and the archives are as built; leave them alone.
STRIP_DEBUG_SUPPORTED=	no
CHECK_SHLIBS_SUPPORTED=	no

# The same files as these packages' (bin/clang, lib/clang/21, include/c++/v1,
# lib/libc++*, lib/libunwind*, ...).
CONFLICTS+=	clang-[0-9]* lld-[0-9]* llvm-[0-9]* libLLVM-[0-9]*
CONFLICTS+=	libcxx-[0-9]* libcxxabi-[0-9]* libunwind-[0-9]*
CONFLICTS+=	compiler-rt-[0-9]*

WRKSRC=		${WRKDIR}/opt/pkgsrc

# A build-tree leftover in some tarballs, not part of the toolchain.
NOT_INSTALLED=	lib/clang/21/lib/mips64-sgi-irix6.5/libclang_rt.builtins.a.pre-compat
# The shared runtime is lang/clang-irix-libs, which programs built with
# this compiler depend on; the compiler keeps the link-time names.
NOT_INSTALLED+=	lib/libc++.so.1 lib/libc++.so.1.0 lib/libc++abi.so.1
NOT_INSTALLED+=	lib/libc++abi.so.1.0 lib/libunwind.so.1 lib/libunwind.so.1.0
DEPENDS+=	clang-irix-libs-${CLANG_IRIX_VERSION}{,nb*}:../../lang/clang-irix-libs

do-fetch:
	${RUN}src=${CLANG_IRIX_DIST:Q}/${DISTFILES:Q};			\
	[ -f "$$src" ] || ${FAIL_MSG} "$$src not found: build it (tools/irix-cross/llvm/build-llvm.sh package) or set CLANG_IRIX_DIST"; \
	${MKDIR} ${_DISTDIR:Q};						\
	${LN} -sf "$$src" ${_DISTDIR:Q}/${DISTFILES:Q}

do-install:
	cd ${WRKSRC} && ${PAX} -rw -pp . ${DESTDIR}${PREFIX}
	${RM} -f ${NOT_INSTALLED:S,^,${DESTDIR}${PREFIX}/,}
	${LN} -sf llvm-readobj ${DESTDIR}${PREFIX}/bin/llvm-readelf

.include "../../mk/bsd.pkg.mk"
