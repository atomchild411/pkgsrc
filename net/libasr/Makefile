# $NetBSD: Makefile,v 1.9 2025/09/13 16:16:21 vins Exp $

DISTNAME=	libasr-20250910
PKGREVISION=	1
CATEGORIES=	net
MASTER_SITES=	ftp://ftp.NetBSD.org/pub/NetBSD/misc/vins/dists/
EXTRACT_SUFX=	.tar.xz

MAINTAINER=	vins@NetBSD.org
HOMEPAGE=	https://man.openbsd.org/asr_run.3
COMMENT=	Asynchronous DNS resolver library
LICENSE=	isc AND modified-bsd AND 2-clause-bsd

GNU_CONFIGURE=		yes
USE_LIBTOOL=		yes

CFLAGS.NetBSD+=		-D_OPENBSD_SOURCE	# strtonum()
# IRIX's <resolv.h> is BIND 4's; libasr keeps these bits for itself (glibc's values).
CPPFLAGS.IRIX+=		-DRES_USE_EDNS0=0x40000000 -DRES_USE_DNSSEC=0x00200000
LDFLAGS.SunOS+=		-lresolv -lsocket -lnsl	# libresolv(3LIB)

.include "../../security/openssl/buildlink3.mk"
.include "../../devel/libevent/buildlink3.mk"
.include "../../mk/bsd.pkg.mk"
