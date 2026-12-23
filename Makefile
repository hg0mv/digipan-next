CC ?= gcc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra
all: digipan
digipan: digipan_next_ui_stream.c psk31.c pskdx.c pskrep.c lookup.c txlevel.c worldmap.c worlddata.c worldmap.h txlevel.h psk31.h pskdx.h pskrep.h lookup.h uiscale.h scope.h bandmenu.h
	$(CC) $(CFLAGS) digipan_next_ui_stream.c psk31.c pskdx.c pskrep.c lookup.c txlevel.c worldmap.c worlddata.c -o digipan -lX11 -lasound -lpthread -lm
tools: tools/pskdx_test
tools/pskdx_test: tools/pskdx_test.c pskdx.c pskdx.h
	$(CC) $(CFLAGS) -I. tools/pskdx_test.c pskdx.c -o tools/pskdx_test -lm
check: tools/txlevel_test tools/worldmap_test tools/scope_test tools/band_test tools/band_select_test
	tools/txlevel_test
	tools/worldmap_test
	tools/scope_test
	tools/band_test
	tools/band_select_test
tools/txlevel_test: tools/txlevel_test.c txlevel.c txlevel.h
	$(CC) $(CFLAGS) -I. tools/txlevel_test.c txlevel.c -o tools/txlevel_test -lm
tools/worldmap_test: tools/worldmap_test.c worldmap.c worlddata.c worldmap.h
	$(CC) $(CFLAGS) -I. tools/worldmap_test.c worldmap.c worlddata.c -o tools/worldmap_test -lm
tools/scope_test: tools/scope_test.c scope.h
	$(CC) $(CFLAGS) -I. tools/scope_test.c -o tools/scope_test -lm
tools/band_test: tools/band_test.c bandmenu.h
	$(CC) $(CFLAGS) -I. tools/band_test.c -o tools/band_test
APPSRC = psk31.c pskdx.c pskrep.c lookup.c txlevel.c worldmap.c worlddata.c
tools/band_select_test: tools/band_select_test.c digipan_next_ui_stream.c $(APPSRC) bandmenu.h
	$(CC) $(CFLAGS) -Wno-unused-function -I. tools/band_select_test.c $(APPSRC) -o tools/band_select_test -lX11 -lasound -lpthread -lm
# ---- Windows (cross-compile on Linux with mingw-w64 / llvm-mingw, or natively in MSYS2 MinGW64) ----
WINCC ?= x86_64-w64-mingw32-gcc
WINDRES ?= x86_64-w64-mingw32-windres
WINSRC = digipan_next_ui_stream.c psk31.c pskdx.c pskrep.c lookup.c txlevel.c worldmap.c worlddata.c xwin.c alsa_win.c winport.c
windows: digipan.exe
digipan.exe: $(WINSRC) worldmap.h txlevel.h psk31.h pskdx.h pskrep.h lookup.h xwin.h alsa_win.h winport.h uiscale.h scope.h bandmenu.h digipan.rc digipan.ico
	$(WINDRES) digipan.rc -O coff -o digipan_rc.o
	$(WINCC) -std=gnu11 -O2 -Wall $(WINSRC) digipan_rc.o -o digipan.exe -lgdi32 -luser32 -lwinmm -lws2_32 -lm -mwindows -static -lpthread

.PHONY: all tools check clean install uninstall windows
clean:
	rm -f digipan digipan.exe digipan_rc.o tools/pskdx_test tools/txlevel_test tools/worldmap_test tools/scope_test tools/band_test tools/band_select_test
PREFIX ?= /usr/local
install: digipan
	install -Dm755 digipan $(DESTDIR)$(PREFIX)/bin/digipan
uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/digipan
