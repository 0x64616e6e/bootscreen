PROGS=	bootscreen bootscreenctl
NO_SHARED= yes
MAN=
CFLAGS+= -Iinclude -Isrc
SRCS.bootscreen= src/bootscreen.c
SRCS.bootscreenctl= src/bootscreen.c
BINDIR= /usr/local/bin

.include <bsd.progs.mk>
