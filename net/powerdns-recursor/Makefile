# $NetBSD: Makefile,v 1.69.2.1 2026/11/11 09:33:16 maya Exp $

DISTNAME=	pdns-recursor-5.4.8
PKGNAME=	${DISTNAME:S/pdns/powerdns/}
PKGREVISION=	1
CATEGORIES=	net
MASTER_SITES=	https://downloads.powerdns.com/releases/
EXTRACT_SUFX=	.tar.xz

MAINTAINER=	drixter@e-utp.net
HOMEPAGE=	https://www.powerdns.com/
COMMENT=	PowerDNS resolver/recursing nameserver
LICENSE=	gnu-gpl-v2

GNU_CONFIGURE=		yes
USE_TOOLS+=		gmake pkg-config
USE_LIBTOOL=		yes
USE_LANGUAGES=		c c++
USE_CXX_FEATURES+=	c++17
CONFIGURE_ARGS+=	--sysconfdir=${PKG_SYSCONFDIR}
CONFIGURE_ARGS+=	--with-libsodium
CONFIGURE_ARGS+=	--enable-dns-over-tls
CONFIGURE_ARGS+=	--with-boost=${BUILDLINK_PREFIX.boost-headers}

CHECK_WRKREF_SKIP+=	sbin/pdns_recursor

EGDIR=			${PREFIX}/share/examples/powerdns-recursor
CONF_FILES=		${EGDIR}/recursor.yml-dist ${PKG_SYSCONFDIR}/recursor.yml
INSTALLATION_DIRS+=	${EGDIR}
INSTALL_MAKE_FLAGS=	${MAKE_FLAGS} sysconfdir=${EGDIR}

RCD_SCRIPTS=		pdns_recursor

SMF_NAME=		pdns-recursor
SMF_METHODS=		pdns_recursor

do-build:
	cd ${WRKSRC} && ${BUILD_MAKE_CMD} ${BUILD_TARGET}

.include "cargo-depends.mk"
.include "../../lang/python/tool.mk"
.include "../../devel/boost-headers/buildlink3.mk"
.include "../../devel/boost-libs/buildlink3.mk"
.include "../../devel/zlib/buildlink3.mk"
.include "../../lang/rust/cargo.mk"
# Cross-compiling, cargo builds the Rust library under target/<target>/.
.if !empty(RUST_CROSS_TARGET)
MAKE_FLAGS+=		RUSTC_TARGET_ARCH=${RUST_CROSS_TARGET}
# The sample configuration is pdns_recursor --config=default, which cannot
# run here: ship one that names no settings, so all are at their defaults.
SUBST_CLASSES+=		ymldist
SUBST_STAGE.ymldist=	pre-configure
SUBST_MESSAGE.ymldist=	Not running pdns_recursor for the sample configuration.
SUBST_FILES.ymldist=	Makefile.in
SUBST_SED.ymldist=	-e 's,\./pdns_recursor --config=default 2> /dev/null,echo "\# All settings at their defaults: see pdns_recursor --config=default",'
.endif
.include "../../lang/lua/buildlink3.mk"
.include "../../security/openssl/buildlink3.mk"
.include "../../security/libsodium/buildlink3.mk"
.include "../../devel/protobuf/buildlink3.mk"
.include "../../www/curl/buildlink3.mk"
.include "../../security/gnutls/buildlink3.mk"
.include "../../net/fstrm/buildlink3.mk"
.include "../../mk/bsd.pkg.mk"
