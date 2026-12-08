# Included from the root graph. The host tools and native client share the
# archive parser and SHA-256 implementation; the server has no guest runtime.
PKG_DIR := src/user/pkg
PKG_COMMON := $(PKG_DIR)/format.c $(PKG_DIR)/sha256.c $(PKG_DIR)/io.c
PKG_CLIENT := $(PKG_DIR)/pkg.c $(PKG_DIR)/http.c $(PKG_DIR)/tls.c $(PKG_COMMON)
PKG_HEADERS := $(wildcard $(PKG_DIR)/*.h)
PKG_OBJECTS := $(patsubst $(PKG_DIR)/%.c,$(BUILD_DIR)/pkg/%.o,$(PKG_CLIENT))
PKG_TLS_FLAGS := -Isrc/user/thirdparty/mbedtls/include \
	-Isrc/user/thirdparty/mbedtls/opensillicon \
	-DMBEDTLS_CONFIG_FILE='"opensillicon_mbedtls_config.h"'
PKG_TLS_LIBS := $(addprefix $(BUILD_DIR)/mbedtls/,libmbedtls.a libmbedx509.a libmbedcrypto.a)
PKG_HOST_TLS_LIBS := $(addprefix $(BUILD_DIR)/mbedtls-host/,libmbedtls.a libmbedx509.a libmbedcrypto.a)
.PHONY: $(BUILD_DIR)/mbedtls/.pkg-ready $(BUILD_DIR)/mbedtls-host/.pkg-ready

# Generic hook used by package recipes created with `make pkg-new`.
.PHONY: pkg-from-stage
pkg-from-stage: $(BUILD_DIR)/pkg/pkg-build
	@test -n "$(PKG_NAME)" -a -n "$(PKG_VERSION)" -a -n "$(PKG_STAGE)" || \
		{ echo 'pkg-from-stage requires PKG_NAME, PKG_VERSION and PKG_STAGE' >&2; exit 2; }
	$(BUILD_DIR)/pkg/pkg-build "$(PKG_NAME)" "$(PKG_VERSION)" "$(PKG_STAGE)" \
		src/tools/pkg/repo/_pkges/$(PKG_NAME)-$(PKG_VERSION).spkg "$(PKG_DESCRIPTION)"

$(BUILD_DIR)/mbedtls/.pkg-ready: $(LIBC_ARCHIVE)
	sh src/tools/builders/build_mbedtls.sh
$(BUILD_DIR)/mbedtls-host/.pkg-ready:
	sh src/tools/builders/build_mbedtls.sh host

# PCRE2 is GLib's regular expression engine. Keep only the 8-bit static
# library required by GLib; executable JIT mappings are not used on this OS.
PCRE2_ARCHIVE := $(BUILD_DIR)/pcre2/lib/libpcre2-8.a
.PHONY: pcre2
pcre2: $(PCRE2_ARCHIVE)

$(PCRE2_ARCHIVE): src/tools/builders/build_pcre2.sh src/tools/builders/build_helpers.sh \
		$(LIBC_ARCHIVE) src/mk/common.mk
	sh src/tools/builders/build_pcre2.sh

PCRE2_SMOKE := $(BUILD_DIR)/pcre2/pcre2-smoke.elf
PCRE2_SMOKE_STAGE := $(BUILD_DIR)/pcre2/smoke-stage
PCRE2_SMOKE_PKG := src/tools/pkg/repo/_pkges/pcre2-smoke-10.49.spkg
$(BUILD_DIR)/pcre2/pcre2-smoke.o: src/user/tests/pcre2-smoke.c \
		$(PCRE2_ARCHIVE) src/mk/common.mk
	mkdir -p $(@D)
	$(CC) $(LIBC_CFLAGS) -Isrc/build/pcre2/stage/usr/include -c $< -o $@

$(PCRE2_SMOKE): $(BUILD_DIR)/pcre2/pcre2-smoke.o $(LIBC_BUILD_DIR)/crt1.o \
		$(LIBC_ARCHIVE) $(PCRE2_ARCHIVE) src/user/c_linker.ld
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o \
		$(BUILD_DIR)/pcre2/pcre2-smoke.o -Wl,--start-group \
		$(PCRE2_ARCHIVE) $(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@

.PHONY: pcre2-smoke pcre2-smoke-package
pcre2-smoke: $(PCRE2_SMOKE)
pcre2-smoke-package: $(PCRE2_SMOKE) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(PCRE2_SMOKE_STAGE)
	mkdir -p $(PCRE2_SMOKE_STAGE)/usr/bin
	cp $(PCRE2_SMOKE) $(PCRE2_SMOKE_STAGE)/usr/bin/pcre2-smoke
	$(BUILD_DIR)/pkg/pkg-build pcre2-smoke 10.49 $(PCRE2_SMOKE_STAGE) \
		$(PCRE2_SMOKE_PKG) 'PCRE2 static guest smoke test'

.PHONY: pcre2-system-check
pcre2-system-check: pcre2-smoke-package \
		$(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/pcre2-test-tls
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/pcre2-test-tls/server.key \
		-out $(BUILD_DIR)/pcre2-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) live-iso PKG_CA_CERT=$(BUILD_DIR)/pcre2-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py

# Static foreign-function calls used by GObject signal marshalling.
LIBFFI_ARCHIVE := $(BUILD_DIR)/libffi/lib/libffi.a
.PHONY: libffi
libffi: $(LIBFFI_ARCHIVE)

$(LIBFFI_ARCHIVE): src/tools/builders/build_libffi.sh src/tools/builders/build_helpers.sh \
		$(LIBC_ARCHIVE) src/mk/common.mk
	sh src/tools/builders/build_libffi.sh

LIBFFI_SMOKE := $(BUILD_DIR)/libffi/libffi-smoke.elf
LIBFFI_SMOKE_STAGE := $(BUILD_DIR)/libffi/smoke-stage
LIBFFI_SMOKE_PKG := src/tools/pkg/repo/_pkges/libffi-smoke-3.4.8.spkg
$(BUILD_DIR)/libffi/libffi-smoke.o: src/user/tests/libffi-smoke.c \
		$(LIBFFI_ARCHIVE) src/mk/common.mk
	mkdir -p $(@D)
	$(CC) $(LIBC_CFLAGS) -Isrc/build/libffi/stage/usr/include -c $< -o $@

$(LIBFFI_SMOKE): $(BUILD_DIR)/libffi/libffi-smoke.o $(LIBC_BUILD_DIR)/crt1.o \
		$(LIBC_ARCHIVE) $(LIBFFI_ARCHIVE) src/user/c_linker.ld
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o \
		$(BUILD_DIR)/libffi/libffi-smoke.o -Wl,--start-group \
		$(LIBFFI_ARCHIVE) $(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@

.PHONY: libffi-smoke libffi-smoke-package
libffi-smoke: $(LIBFFI_SMOKE)
libffi-smoke-package: $(LIBFFI_SMOKE) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(LIBFFI_SMOKE_STAGE)
	mkdir -p $(LIBFFI_SMOKE_STAGE)/usr/bin
	cp $(LIBFFI_SMOKE) $(LIBFFI_SMOKE_STAGE)/usr/bin/libffi-smoke
	$(BUILD_DIR)/pkg/pkg-build libffi-smoke 3.4.8 $(LIBFFI_SMOKE_STAGE) \
		$(LIBFFI_SMOKE_PKG) 'LIBFFI static guest smoke test'

.PHONY: libffi-system-check
libffi-system-check: libffi-smoke-package \
		$(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/libffi-test-tls
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/libffi-test-tls/server.key \
		-out $(BUILD_DIR)/libffi-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) live-iso PKG_CA_CERT=$(BUILD_DIR)/libffi-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py --library libffi

# Modern GLib remains isolated from GTK1/XMMS.
GLIB_LIBS := $(addprefix $(BUILD_DIR)/glib/stage/usr/lib/,libgio-2.0.a libgmodule-2.0.a libgobject-2.0.a libglib-2.0.a)
GLIB_READY := $(BUILD_DIR)/glib/.ready
.PHONY: glib
glib: $(GLIB_READY)

$(GLIB_READY): src/tools/builders/build_glib.sh src/tools/builders/patches/glib-opensillicon-credentials.patch src/tools/builders/meson_cross.py src/tools/builders/build_helpers.sh \
		$(LIBC_ARCHIVE) $(LIBFFI_ARCHIVE) $(PCRE2_ARCHIVE) $(LIBZ_ARCHIVE) src/mk/common.mk
	sh src/tools/builders/build_glib.sh

GLIB_SMOKE := $(BUILD_DIR)/glib/glib-smoke.elf
GLIB_SMOKE_STAGE := $(BUILD_DIR)/glib/smoke-stage
GLIB_SMOKE_PKG := src/tools/pkg/repo/_pkges/glib-smoke-2.80.5.spkg
$(BUILD_DIR)/glib/glib-smoke.o: src/user/tests/glib-smoke.c \
		$(GLIB_READY) src/mk/common.mk
	mkdir -p $(@D)
	$(CC) $(LIBC_CFLAGS) -Isrc/build/glib/stage/usr/include/glib-2.0 -Isrc/build/glib/stage/usr/lib/glib-2.0/include -c $< -o $@

$(GLIB_SMOKE): $(BUILD_DIR)/glib/glib-smoke.o $(LIBC_BUILD_DIR)/crt1.o \
		$(LIBC_ARCHIVE) $(GLIB_READY) src/user/c_linker.ld
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o \
		$(BUILD_DIR)/glib/glib-smoke.o -Wl,--start-group \
		$(GLIB_LIBS) $(LIBFFI_ARCHIVE) $(PCRE2_ARCHIVE) $(LIBZ_ARCHIVE) $(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@

.PHONY: glib-smoke glib-smoke-package
glib-smoke: $(GLIB_SMOKE)
glib-smoke-package: $(GLIB_SMOKE) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(GLIB_SMOKE_STAGE)
	mkdir -p $(GLIB_SMOKE_STAGE)/usr/bin
	cp $(GLIB_SMOKE) $(GLIB_SMOKE_STAGE)/usr/bin/glib-smoke
	$(BUILD_DIR)/pkg/pkg-build glib-smoke 2.80.5 $(GLIB_SMOKE_STAGE) \
		$(GLIB_SMOKE_PKG) 'GLIB static guest smoke test'

.PHONY: glib-system-check
glib-system-check: glib-smoke-package \
		$(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/glib-test-tls
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/glib-test-tls/server.key \
		-out $(BUILD_DIR)/glib-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) live-iso PKG_CA_CERT=$(BUILD_DIR)/glib-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py --library glib

# Raster compositing used by Cairo and GTK3.
PIXMAN_ARCHIVE := $(BUILD_DIR)/pixman/lib/libpixman-1.a
.PHONY: pixman
pixman: $(PIXMAN_ARCHIVE)

$(PIXMAN_ARCHIVE): src/tools/builders/build_pixman.sh src/tools/builders/build_helpers.sh \
		$(LIBC_ARCHIVE) src/mk/common.mk
	sh src/tools/builders/build_pixman.sh

PIXMAN_SMOKE := $(BUILD_DIR)/pixman/pixman-smoke.elf
PIXMAN_SMOKE_STAGE := $(BUILD_DIR)/pixman/smoke-stage
PIXMAN_SMOKE_PKG := src/tools/pkg/repo/_pkges/pixman-smoke-0.42.2.spkg
$(BUILD_DIR)/pixman/pixman-smoke.o: src/user/tests/pixman-smoke.c \
		$(PIXMAN_ARCHIVE) src/mk/common.mk
	mkdir -p $(@D)
	$(CC) $(LIBC_CFLAGS) -Isrc/build/pixman/stage/usr/include/pixman-1 -c $< -o $@

$(PIXMAN_SMOKE): $(BUILD_DIR)/pixman/pixman-smoke.o $(LIBC_BUILD_DIR)/crt1.o \
		$(LIBC_ARCHIVE) $(PIXMAN_ARCHIVE) src/user/c_linker.ld
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o \
		$(BUILD_DIR)/pixman/pixman-smoke.o -Wl,--start-group \
		$(PIXMAN_ARCHIVE) $(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@

.PHONY: pixman-smoke pixman-smoke-package
pixman-smoke: $(PIXMAN_SMOKE)
pixman-smoke-package: $(PIXMAN_SMOKE) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(PIXMAN_SMOKE_STAGE)
	mkdir -p $(PIXMAN_SMOKE_STAGE)/usr/bin
	cp $(PIXMAN_SMOKE) $(PIXMAN_SMOKE_STAGE)/usr/bin/pixman-smoke
	$(BUILD_DIR)/pkg/pkg-build pixman-smoke 0.42.2 $(PIXMAN_SMOKE_STAGE) \
		$(PIXMAN_SMOKE_PKG) 'PIXMAN static guest smoke test'

.PHONY: pixman-system-check
pixman-system-check: pixman-smoke-package \
		$(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/pixman-test-tls
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/pixman-test-tls/server.key \
		-out $(BUILD_DIR)/pixman-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) live-iso PKG_CA_CERT=$(BUILD_DIR)/pixman-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py --library pixman

X11_PREFIX ?= $(BUILD_DIR)/x11/prefix

# Target font discovery and matching for Cairo/Pango.
EXPAT_ARCHIVE := $(BUILD_DIR)/expat/stage/usr/lib/libexpat.a
.PHONY: expat
expat: $(EXPAT_ARCHIVE)
$(EXPAT_ARCHIVE): src/tools/builders/build_expat.sh $(LIBC_ARCHIVE) \
		$(shell find src/tools/pkg/repo/_src/netsurf/deps/expat -type f)
	sh src/tools/builders/build_expat.sh

# Reuse the existing PNG/FreeType recipe without building X11 applications.
$(X11_PREFIX)/lib/libfreetype.a: $(LIBC_ARCHIVE) $(LIBZ_ARCHIVE) \
		src/tools/builders/build_feh.sh
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH sh src/tools/builders/build_feh.sh font-libraries

FONTCONFIG_ARCHIVE := $(BUILD_DIR)/fontconfig/lib/libfontconfig.a
.PHONY: fontconfig
fontconfig: $(FONTCONFIG_ARCHIVE)

$(FONTCONFIG_ARCHIVE): src/tools/builders/build_fontconfig.sh src/tools/builders/build_helpers.sh \
		$(LIBC_ARCHIVE) $(EXPAT_ARCHIVE) $(X11_PREFIX)/lib/libfreetype.a src/mk/common.mk
	sh src/tools/builders/build_fontconfig.sh

FONTCONFIG_SMOKE := $(BUILD_DIR)/fontconfig/fontconfig-smoke.elf
FONTCONFIG_SMOKE_STAGE := $(BUILD_DIR)/fontconfig/smoke-stage
FONTCONFIG_SMOKE_PKG := src/tools/pkg/repo/_pkges/fontconfig-smoke-2.15.0.spkg
$(BUILD_DIR)/fontconfig/fontconfig-smoke.o: src/user/tests/fontconfig-smoke.c \
		$(FONTCONFIG_ARCHIVE) src/mk/common.mk
	mkdir -p $(@D)
	$(CC) $(LIBC_CFLAGS) -Isrc/build/fontconfig/stage/usr/include -c $< -o $@

$(FONTCONFIG_SMOKE): $(BUILD_DIR)/fontconfig/fontconfig-smoke.o $(LIBC_BUILD_DIR)/crt1.o \
		$(LIBC_ARCHIVE) $(FONTCONFIG_ARCHIVE) src/user/c_linker.ld
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o \
		$(BUILD_DIR)/fontconfig/fontconfig-smoke.o -Wl,--start-group \
		$(FONTCONFIG_ARCHIVE) $(EXPAT_ARCHIVE) $(X11_PREFIX)/lib/libfreetype.a $(X11_PREFIX)/lib/libpng16.a $(LIBZ_ARCHIVE) $(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@

.PHONY: fontconfig-smoke fontconfig-smoke-package
fontconfig-smoke: $(FONTCONFIG_SMOKE)
fontconfig-smoke-package: $(FONTCONFIG_SMOKE) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(FONTCONFIG_SMOKE_STAGE)
	mkdir -p $(FONTCONFIG_SMOKE_STAGE)/usr/bin
	cp $(FONTCONFIG_SMOKE) $(FONTCONFIG_SMOKE_STAGE)/usr/bin/fontconfig-smoke
	mkdir -p $(FONTCONFIG_SMOKE_STAGE)/usr/share/fontconfig-smoke
	cp src/tools/pkg/repo/_src/twm/fonts/truetype/liberation/LiberationSans-Regular.ttf \
		$(FONTCONFIG_SMOKE_STAGE)/usr/share/fontconfig-smoke/
	cp src/tools/pkg/repo/_src/twm/fonts/truetype/liberation/OFL.txt \
		$(FONTCONFIG_SMOKE_STAGE)/usr/share/fontconfig-smoke/
	cp src/build/fontconfig/source/COPYING $(FONTCONFIG_SMOKE_STAGE)/usr/share/fontconfig-smoke/Fontconfig-COPYING
	cp src/tools/pkg/repo/_src/netsurf/deps/expat/COPYING $(FONTCONFIG_SMOKE_STAGE)/usr/share/fontconfig-smoke/Expat-COPYING
	$(BUILD_DIR)/pkg/pkg-build fontconfig-smoke 2.15.0 $(FONTCONFIG_SMOKE_STAGE) \
		$(FONTCONFIG_SMOKE_PKG) 'FONTCONFIG static guest smoke test'

.PHONY: fontconfig-system-check
fontconfig-system-check: fontconfig-smoke-package \
		$(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/fontconfig-test-tls
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/fontconfig-test-tls/server.key \
		-out $(BUILD_DIR)/fontconfig-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) live-iso PKG_CA_CERT=$(BUILD_DIR)/fontconfig-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py --library fontconfig

$(X11_PREFIX)/lib/libX11.a: $(LIBC_ARCHIVE) $(LIBZ_ARCHIVE) src/tools/builders/build_x11_apps.sh
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH sh src/tools/builders/build_x11_apps.sh libraries
XRENDER_ARCHIVE := $(BUILD_DIR)/xrender/lib/libXrender.a
$(XRENDER_ARCHIVE): src/tools/builders/build_xrender.sh $(LIBC_ARCHIVE) $(X11_PREFIX)/lib/libX11.a
	sh src/tools/builders/build_xrender.sh
CAIRO_LIBS := $(BUILD_DIR)/cairo/stage/usr/lib/libcairo.a $(FONTCONFIG_ARCHIVE) $(EXPAT_ARCHIVE) \
 $(PIXMAN_ARCHIVE) $(XRENDER_ARCHIVE) $(X11_PREFIX)/lib/libfreetype.a $(X11_PREFIX)/lib/libpng16.a \
 $(X11_PREFIX)/lib/libX11.a $(X11_PREFIX)/lib/libXext.a $(X11_PREFIX)/lib/libxcb.a \
 $(X11_PREFIX)/lib/libxcb-render.a $(X11_PREFIX)/lib/libxcb-shm.a $(X11_PREFIX)/lib/libXau.a $(LIBZ_ARCHIVE)
CAIRO_READY := $(BUILD_DIR)/cairo/.ready
.PHONY: cairo
cairo: $(CAIRO_READY)

$(CAIRO_READY): src/tools/builders/build_cairo.sh src/tools/builders/build_helpers.sh \
		$(LIBC_ARCHIVE) $(GLIB_READY) $(FONTCONFIG_ARCHIVE) $(PIXMAN_ARCHIVE) $(XRENDER_ARCHIVE) src/tools/builders/meson_cross.py src/mk/common.mk
	sh src/tools/builders/build_cairo.sh

CAIRO_SMOKE := $(BUILD_DIR)/cairo/cairo-smoke.elf
CAIRO_SMOKE_STAGE := $(BUILD_DIR)/cairo/smoke-stage
CAIRO_SMOKE_PKG := src/tools/pkg/repo/_pkges/cairo-smoke-1.18.4.spkg
$(BUILD_DIR)/cairo/cairo-smoke.o: src/user/tests/cairo-smoke.c \
		$(CAIRO_READY) src/mk/common.mk
	mkdir -p $(@D)
	$(CC) $(LIBC_CFLAGS) -Isrc/build/cairo/stage/usr/include/cairo -Isrc/build/fontconfig/stage/usr/include -Isrc/tools/pkg/repo/_src/twm/deps/libz -c $< -o $@

$(CAIRO_SMOKE): $(BUILD_DIR)/cairo/cairo-smoke.o $(LIBC_BUILD_DIR)/crt1.o \
		$(LIBC_ARCHIVE) $(CAIRO_READY) src/user/c_linker.ld
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o \
		$(BUILD_DIR)/cairo/cairo-smoke.o -Wl,--start-group \
		$(CAIRO_LIBS) $(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@

.PHONY: cairo-smoke cairo-smoke-package
cairo-smoke: $(CAIRO_SMOKE)
cairo-smoke-package: $(CAIRO_SMOKE) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(CAIRO_SMOKE_STAGE)
	mkdir -p $(CAIRO_SMOKE_STAGE)/usr/bin
	cp $(CAIRO_SMOKE) $(CAIRO_SMOKE_STAGE)/usr/bin/cairo-smoke
	mkdir -p $(CAIRO_SMOKE_STAGE)/usr/share/cairo-smoke
	cp src/tools/pkg/repo/_src/twm/fonts/truetype/liberation/LiberationSans-Regular.ttf \
		$(CAIRO_SMOKE_STAGE)/usr/share/cairo-smoke/
	cp src/tools/pkg/repo/_src/twm/fonts/truetype/liberation/OFL.txt $(CAIRO_SMOKE_STAGE)/usr/share/cairo-smoke/
	cp src/build/cairo/source/COPYING $(CAIRO_SMOKE_STAGE)/usr/share/cairo-smoke/Cairo-COPYING
	cp src/build/cairo/source/COPYING-LGPL-2.1 src/build/cairo/source/COPYING-MPL-1.1 $(CAIRO_SMOKE_STAGE)/usr/share/cairo-smoke/
	$(BUILD_DIR)/pkg/pkg-build cairo-smoke 1.18.4 $(CAIRO_SMOKE_STAGE) \
		$(CAIRO_SMOKE_PKG) 'CAIRO static guest smoke test'

.PHONY: cairo-system-check
cairo-system-check: cairo-smoke-package \
		$(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/cairo-test-tls
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/cairo-test-tls/server.key \
		-out $(BUILD_DIR)/cairo-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) live-iso PKG_CA_CERT=$(BUILD_DIR)/cairo-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py --library cairo

# Unicode shaping for Pango/GTK3.
HARFBUZZ_ARCHIVE := $(BUILD_DIR)/harfbuzz/stage/usr/lib/libharfbuzz.a
.PHONY: harfbuzz
harfbuzz: $(HARFBUZZ_ARCHIVE)

$(HARFBUZZ_ARCHIVE): src/tools/builders/build_harfbuzz.sh src/tools/builders/build_helpers.sh \
		$(LIBC_ARCHIVE) $(GLIB_READY) $(X11_PREFIX)/lib/libfreetype.a src/tools/builders/meson_cross.py src/mk/common.mk
	sh src/tools/builders/build_harfbuzz.sh

HARFBUZZ_SMOKE := $(BUILD_DIR)/harfbuzz/harfbuzz-smoke.elf
HARFBUZZ_SMOKE_STAGE := $(BUILD_DIR)/harfbuzz/smoke-stage
HARFBUZZ_SMOKE_PKG := src/tools/pkg/repo/_pkges/harfbuzz-smoke-10.2.0.spkg
$(BUILD_DIR)/harfbuzz/harfbuzz-smoke.o: src/user/tests/harfbuzz-smoke.c \
		$(HARFBUZZ_ARCHIVE) src/mk/common.mk
	mkdir -p $(@D)
	$(CC) $(LIBC_CFLAGS) -Isrc/build/harfbuzz/stage/usr/include/harfbuzz -c $< -o $@

$(HARFBUZZ_SMOKE): $(BUILD_DIR)/harfbuzz/harfbuzz-smoke.o $(LIBC_BUILD_DIR)/crt1.o \
		$(LIBC_ARCHIVE) $(HARFBUZZ_ARCHIVE) src/user/c_linker.ld
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--strip-debug -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o \
		$(BUILD_DIR)/harfbuzz/harfbuzz-smoke.o -Wl,--start-group \
		$(HARFBUZZ_ARCHIVE) $(X11_PREFIX)/lib/libfreetype.a $(GLIB_LIBS) $(LIBFFI_ARCHIVE) $(PCRE2_ARCHIVE) $(LIBZ_ARCHIVE) $(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@

.PHONY: harfbuzz-smoke harfbuzz-smoke-package
harfbuzz-smoke: $(HARFBUZZ_SMOKE)
harfbuzz-smoke-package: $(HARFBUZZ_SMOKE) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(HARFBUZZ_SMOKE_STAGE)
	mkdir -p $(HARFBUZZ_SMOKE_STAGE)/usr/bin
	cp $(HARFBUZZ_SMOKE) $(HARFBUZZ_SMOKE_STAGE)/usr/bin/harfbuzz-smoke
	mkdir -p $(HARFBUZZ_SMOKE_STAGE)/usr/share/harfbuzz-smoke
	cp src/tools/pkg/repo/_src/twm/fonts/truetype/liberation/LiberationSans-Regular.ttf \
		$(HARFBUZZ_SMOKE_STAGE)/usr/share/harfbuzz-smoke/
	cp src/tools/pkg/repo/_src/twm/fonts/truetype/liberation/OFL.txt $(HARFBUZZ_SMOKE_STAGE)/usr/share/harfbuzz-smoke/
	cp src/build/harfbuzz/source/COPYING $(HARFBUZZ_SMOKE_STAGE)/usr/share/harfbuzz-smoke/HarfBuzz-COPYING
	$(BUILD_DIR)/pkg/pkg-build harfbuzz-smoke 10.2.0 $(HARFBUZZ_SMOKE_STAGE) \
		$(HARFBUZZ_SMOKE_PKG) 'HARFBUZZ static guest smoke test'

.PHONY: harfbuzz-system-check
harfbuzz-system-check: harfbuzz-smoke-package \
		$(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/harfbuzz-test-tls
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/harfbuzz-test-tls/server.key \
		-out $(BUILD_DIR)/harfbuzz-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) live-iso PKG_CA_CERT=$(BUILD_DIR)/harfbuzz-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py --library harfbuzz

# Unicode bidirectional layout required by Pango.
FRIBIDI_ARCHIVE := $(BUILD_DIR)/fribidi/stage/usr/lib/libfribidi.a
.PHONY: fribidi
fribidi: $(FRIBIDI_ARCHIVE)

$(FRIBIDI_ARCHIVE): src/tools/builders/build_fribidi.sh src/tools/builders/build_helpers.sh \
		$(LIBC_ARCHIVE) src/tools/builders/meson_cross.py src/mk/common.mk
	sh src/tools/builders/build_fribidi.sh

FRIBIDI_SMOKE := $(BUILD_DIR)/fribidi/fribidi-smoke.elf
FRIBIDI_SMOKE_STAGE := $(BUILD_DIR)/fribidi/smoke-stage
FRIBIDI_SMOKE_PKG := src/tools/pkg/repo/_pkges/fribidi-smoke-1.0.16.spkg
$(BUILD_DIR)/fribidi/fribidi-smoke.o: src/user/tests/fribidi-smoke.c \
		$(FRIBIDI_ARCHIVE) src/mk/common.mk
	mkdir -p $(@D)
	$(CC) $(LIBC_CFLAGS) -Isrc/build/fribidi/stage/usr/include/fribidi -c $< -o $@

$(FRIBIDI_SMOKE): $(BUILD_DIR)/fribidi/fribidi-smoke.o $(LIBC_BUILD_DIR)/crt1.o \
		$(LIBC_ARCHIVE) $(FRIBIDI_ARCHIVE) src/user/c_linker.ld
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o \
		$(BUILD_DIR)/fribidi/fribidi-smoke.o -Wl,--start-group \
		$(FRIBIDI_ARCHIVE) $(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@

.PHONY: fribidi-smoke fribidi-smoke-package
fribidi-smoke: $(FRIBIDI_SMOKE)
fribidi-smoke-package: $(FRIBIDI_SMOKE) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(FRIBIDI_SMOKE_STAGE)
	mkdir -p $(FRIBIDI_SMOKE_STAGE)/usr/bin
	cp $(FRIBIDI_SMOKE) $(FRIBIDI_SMOKE_STAGE)/usr/bin/fribidi-smoke
	mkdir -p $(FRIBIDI_SMOKE_STAGE)/usr/share/licenses/fribidi-smoke
	cp src/build/fribidi/source/COPYING $(FRIBIDI_SMOKE_STAGE)/usr/share/licenses/fribidi-smoke/
	$(BUILD_DIR)/pkg/pkg-build fribidi-smoke 1.0.16 $(FRIBIDI_SMOKE_STAGE) \
		$(FRIBIDI_SMOKE_PKG) 'FRIBIDI static guest smoke test'

.PHONY: fribidi-system-check
fribidi-system-check: fribidi-smoke-package \
		$(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/fribidi-test-tls
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/fribidi-test-tls/server.key \
		-out $(BUILD_DIR)/fribidi-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) live-iso PKG_CA_CERT=$(BUILD_DIR)/fribidi-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py --library fribidi

# Font layout: full runtime gate includes the Fontconfig worker thread.
PANGO_LIBS := $(addprefix $(BUILD_DIR)/pango/stage/usr/lib/,libpangocairo-1.0.a libpangoft2-1.0.a libpango-1.0.a)
PANGO_READY := $(BUILD_DIR)/pango/.ready
.PHONY: pango
pango: $(PANGO_READY)

$(PANGO_READY): src/tools/builders/build_pango.sh src/tools/builders/meson_cross.py \
		$(GLIB_READY) $(CAIRO_READY) $(HARFBUZZ_ARCHIVE) $(FRIBIDI_ARCHIVE)
	sh src/tools/builders/build_pango.sh

PANGO_SMOKE := $(BUILD_DIR)/pango/pango-smoke.elf
PANGO_SMOKE_STAGE := $(BUILD_DIR)/pango/smoke-stage
PANGO_SMOKE_PKG := src/tools/pkg/repo/_pkges/pango-smoke-1.54.0.spkg
$(BUILD_DIR)/pango/pango-smoke.o: src/user/tests/pango-smoke.c \
		$(PANGO_READY) src/mk/common.mk
	mkdir -p $(@D)
	$(CC) $(LIBC_CFLAGS) -Isrc/build/pango/stage/usr/include/pango-1.0 -Isrc/build/cairo/stage/usr/include/cairo -Isrc/build/fontconfig/stage/usr/include -Isrc/build/glib/stage/usr/include/glib-2.0 -Isrc/build/glib/stage/usr/lib/glib-2.0/include -Isrc/build/harfbuzz/stage/usr/include/harfbuzz -c $< -o $@

$(PANGO_SMOKE): $(BUILD_DIR)/pango/pango-smoke.o $(LIBC_BUILD_DIR)/crt1.o \
		$(LIBC_ARCHIVE) $(PANGO_READY) src/user/c_linker.ld
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--strip-debug -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o \
		$(BUILD_DIR)/pango/pango-smoke.o -Wl,--start-group \
		$(PANGO_LIBS) $(CAIRO_LIBS) $(HARFBUZZ_ARCHIVE) $(FRIBIDI_ARCHIVE) $(GLIB_LIBS) $(LIBFFI_ARCHIVE) $(PCRE2_ARCHIVE) $(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@

.PHONY: pango-smoke pango-smoke-package
pango-smoke: $(PANGO_SMOKE)
pango-smoke-package: $(PANGO_SMOKE) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(PANGO_SMOKE_STAGE)
	mkdir -p $(PANGO_SMOKE_STAGE)/usr/bin
	cp $(PANGO_SMOKE) $(PANGO_SMOKE_STAGE)/usr/bin/pango-smoke
	mkdir -p $(PANGO_SMOKE_STAGE)/usr/share/pango-smoke
	cp src/tools/pkg/repo/_src/twm/fonts/truetype/liberation/LiberationSans-Regular.ttf \
		$(PANGO_SMOKE_STAGE)/usr/share/pango-smoke/
	cp src/tools/pkg/repo/_src/twm/fonts/truetype/liberation/OFL.txt $(PANGO_SMOKE_STAGE)/usr/share/pango-smoke/
	cp src/build/pango/source/COPYING $(PANGO_SMOKE_STAGE)/usr/share/pango-smoke/Pango-COPYING
	$(BUILD_DIR)/pkg/pkg-build pango-smoke 1.54.0 $(PANGO_SMOKE_STAGE) \
		$(PANGO_SMOKE_PKG) 'PANGO static guest smoke test'

.PHONY: pango-system-check
pango-system-check: pango-smoke-package \
		$(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/pango-test-tls
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/pango-test-tls/server.key \
		-out $(BUILD_DIR)/pango-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) live-iso PKG_CA_CERT=$(BUILD_DIR)/pango-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py --library pango

# PNG and JPEG from the existing static image recipe.
$(X11_PREFIX)/lib/libjpeg.a: $(LIBC_ARCHIVE) $(LIBZ_ARCHIVE) src/tools/builders/build_feh.sh
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH sh src/tools/builders/build_feh.sh image-libraries

GDK_PIXBUF_LIBS := $(addprefix $(BUILD_DIR)/gdk-pixbuf/stage/usr/lib/,libgdk_pixbuf-2.0.a)
GDK_PIXBUF_READY := $(BUILD_DIR)/gdk-pixbuf/.ready
.PHONY: gdk-pixbuf
gdk-pixbuf: $(GDK_PIXBUF_READY)

$(GDK_PIXBUF_READY): src/tools/builders/build_gdk_pixbuf.sh src/tools/builders/meson_cross.py \
		$(GLIB_READY) $(X11_PREFIX)/lib/libjpeg.a
	sh src/tools/builders/build_gdk_pixbuf.sh

GDK_PIXBUF_SMOKE := $(BUILD_DIR)/gdk-pixbuf/gdk-pixbuf-smoke.elf
GDK_PIXBUF_SMOKE_STAGE := $(BUILD_DIR)/gdk-pixbuf/smoke-stage
GDK_PIXBUF_SMOKE_PKG := src/tools/pkg/repo/_pkges/gdk-pixbuf-smoke-2.42.12.spkg
$(BUILD_DIR)/gdk-pixbuf/gdk-pixbuf-smoke.o: src/user/tests/gdk-pixbuf-smoke.c \
		$(GDK_PIXBUF_READY) src/mk/common.mk
	mkdir -p $(@D)
	$(CC) $(LIBC_CFLAGS) -Isrc/build/gdk-pixbuf/stage/usr/include/gdk-pixbuf-2.0 -Isrc/build/glib/stage/usr/include/glib-2.0 -Isrc/build/glib/stage/usr/lib/glib-2.0/include -c $< -o $@

$(GDK_PIXBUF_SMOKE): $(BUILD_DIR)/gdk-pixbuf/gdk-pixbuf-smoke.o $(LIBC_BUILD_DIR)/crt1.o \
		$(LIBC_ARCHIVE) $(GDK_PIXBUF_READY) src/user/c_linker.ld
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--strip-debug -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o \
		$(BUILD_DIR)/gdk-pixbuf/gdk-pixbuf-smoke.o -Wl,--start-group \
		$(GDK_PIXBUF_LIBS) $(X11_PREFIX)/lib/libpng16.a $(X11_PREFIX)/lib/libjpeg.a $(LIBZ_ARCHIVE) $(GLIB_LIBS) $(LIBFFI_ARCHIVE) $(PCRE2_ARCHIVE) $(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@

.PHONY: gdk-pixbuf-smoke gdk-pixbuf-smoke-package
gdk-pixbuf-smoke: $(GDK_PIXBUF_SMOKE)
gdk-pixbuf-smoke-package: $(GDK_PIXBUF_SMOKE) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(GDK_PIXBUF_SMOKE_STAGE)
	mkdir -p $(GDK_PIXBUF_SMOKE_STAGE)/usr/bin
	cp $(GDK_PIXBUF_SMOKE) $(GDK_PIXBUF_SMOKE_STAGE)/usr/bin/gdk-pixbuf-smoke
	mkdir -p $(GDK_PIXBUF_SMOKE_STAGE)/usr/share/gdk-pixbuf-smoke
	cp src/build/gdk-pixbuf/source/COPYING $(GDK_PIXBUF_SMOKE_STAGE)/usr/share/gdk-pixbuf-smoke/COPYING
	$(BUILD_DIR)/pkg/pkg-build gdk-pixbuf-smoke 2.42.12 $(GDK_PIXBUF_SMOKE_STAGE) \
		$(GDK_PIXBUF_SMOKE_PKG) 'GDK_PIXBUF static guest smoke test'

.PHONY: gdk-pixbuf-system-check
gdk-pixbuf-system-check: gdk-pixbuf-smoke-package \
		$(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/gdk-pixbuf-test-tls
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/gdk-pixbuf-test-tls/server.key \
		-out $(BUILD_DIR)/gdk-pixbuf-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) live-iso PKG_CA_CERT=$(BUILD_DIR)/gdk-pixbuf-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py --library gdk-pixbuf

# GTK accessibility and GL dispatch build dependencies.
ATK_READY := $(BUILD_DIR)/atk/.ready
.PHONY: atk
atk: $(ATK_READY)
$(ATK_READY): src/tools/builders/build_atk.sh src/tools/builders/meson_cross.py $(GLIB_READY)
	sh src/tools/builders/build_atk.sh

EPOXY_READY := $(BUILD_DIR)/libepoxy/.ready
.PHONY: libepoxy
libepoxy: $(EPOXY_READY)
$(EPOXY_READY): src/tools/builders/build_libepoxy.sh src/tools/builders/meson_cross.py $(X11_PREFIX)/lib/libX11.a
	sh src/tools/builders/build_libepoxy.sh

DBUS_LIBS := $(addprefix $(BUILD_DIR)/dbus/stage/usr/lib/,libdbus-1.a)
DBUS_READY := $(BUILD_DIR)/dbus/.ready
.PHONY: dbus
dbus: $(DBUS_READY)

$(DBUS_READY): src/tools/builders/build_dbus.sh src/tools/builders/meson_cross.py \
		$(LIBC_ARCHIVE) $(EXPAT_ARCHIVE)
	sh src/tools/builders/build_dbus.sh

DBUS_SMOKE := $(BUILD_DIR)/dbus/dbus-smoke.elf
DBUS_SMOKE_STAGE := $(BUILD_DIR)/dbus/smoke-stage
DBUS_SMOKE_PKG := src/tools/pkg/repo/_pkges/dbus-smoke-1.16.0.spkg
$(BUILD_DIR)/dbus/dbus-smoke.o: src/user/tests/dbus-smoke.c \
		$(DBUS_READY) $(GLIB_READY) src/mk/common.mk
	mkdir -p $(@D)
	$(CC) $(LIBC_CFLAGS) -Isrc/build/dbus/stage/usr/include/dbus-1.0 -Isrc/build/dbus/stage/usr/lib/dbus-1.0/include -Isrc/build/glib/stage/usr/include/glib-2.0 -Isrc/build/glib/stage/usr/lib/glib-2.0/include -c $< -o $@

$(DBUS_SMOKE): $(BUILD_DIR)/dbus/dbus-smoke.o $(LIBC_BUILD_DIR)/crt1.o \
		$(LIBC_ARCHIVE) $(DBUS_READY) src/user/c_linker.ld
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--strip-debug -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o \
		$(BUILD_DIR)/dbus/dbus-smoke.o -Wl,--start-group \
		$(DBUS_LIBS) $(GLIB_LIBS) $(LIBFFI_ARCHIVE) $(PCRE2_ARCHIVE) $(LIBZ_ARCHIVE) $(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@

.PHONY: dbus-smoke dbus-smoke-package
dbus-smoke: $(DBUS_SMOKE)
dbus-smoke-package: $(DBUS_SMOKE) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(DBUS_SMOKE_STAGE)
	mkdir -p $(DBUS_SMOKE_STAGE)/usr/bin
	cp $(DBUS_SMOKE) $(DBUS_SMOKE_STAGE)/usr/bin/dbus-smoke
	mkdir -p $(DBUS_SMOKE_STAGE)/usr/share/dbus-smoke
	cp src/build/dbus/stage/usr/bin/* $(DBUS_SMOKE_STAGE)/usr/bin/
	mkdir -p $(DBUS_SMOKE_STAGE)/usr/share
	cp -R src/build/dbus/stage/usr/share/dbus-1 $(DBUS_SMOKE_STAGE)/usr/share/
	cp src/build/dbus/source/COPYING $(DBUS_SMOKE_STAGE)/usr/share/dbus-smoke/COPYING
	$(BUILD_DIR)/pkg/pkg-build dbus-smoke 1.16.0 $(DBUS_SMOKE_STAGE) \
		$(DBUS_SMOKE_PKG) 'DBUS static guest smoke test'

.PHONY: dbus-system-check
dbus-system-check: dbus-smoke-package \
		$(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/dbus-test-tls
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/dbus-test-tls/server.key \
		-out $(BUILD_DIR)/dbus-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) live-iso PKG_CA_CERT=$(BUILD_DIR)/dbus-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py --library dbus

AT_SPI_CORE_READY := $(BUILD_DIR)/at-spi2-core/.ready
AT_SPI_ATK_READY := $(BUILD_DIR)/at-spi2-atk/.ready
XRANDR_ARCHIVE := $(BUILD_DIR)/xrandr/lib/libXrandr.a
GTK3_READY := $(BUILD_DIR)/gtk3/.ready
.PHONY: at-spi2-core at-spi2-atk xrandr gtk3
at-spi2-core: $(AT_SPI_CORE_READY)
at-spi2-atk: $(AT_SPI_ATK_READY)
xrandr: $(XRANDR_ARCHIVE)
gtk3: $(GTK3_READY)

$(AT_SPI_CORE_READY): src/tools/builders/build_at_spi2_core.sh src/tools/builders/meson_cross.py $(GLIB_READY) $(DBUS_READY)
	sh src/tools/builders/build_at_spi2_core.sh
$(AT_SPI_ATK_READY): src/tools/builders/build_at_spi2_atk.sh src/tools/builders/meson_cross.py $(AT_SPI_CORE_READY) $(ATK_READY)
	sh src/tools/builders/build_at_spi2_atk.sh
$(XRANDR_ARCHIVE): src/tools/builders/build_xrandr.sh src/tools/builders/meson_cross.py $(XRENDER_ARCHIVE)
	sh src/tools/builders/build_xrandr.sh
$(GTK3_READY): src/tools/builders/build_gtk3.sh src/tools/builders/meson_cross.py \
		src/tools/builders/patches/gtk3-static-builder-cursor.patch $(PANGO_READY) \
		$(GDK_PIXBUF_READY) $(AT_SPI_ATK_READY) $(EPOXY_READY) $(XRANDR_ARCHIVE)
	sh src/tools/builders/build_gtk3.sh

GTK3_SMOKE := $(BUILD_DIR)/gtk3/gtk3-smoke.elf
GTK3_SMOKE_STAGE := $(BUILD_DIR)/gtk3/smoke-stage
.PHONY: gtk3-smoke-package
$(BUILD_DIR)/gtk3/gtk3-smoke.o: src/user/tests/gtk3-smoke.c $(GTK3_READY)
	$(CC) $(LIBC_CFLAGS) $$(PKG_CONFIG_LIBDIR=$(abspath $(BUILD_DIR)/gtk3/pkgconfig) pkg-config --cflags gtk+-3.0) -c $< -o $@
$(GTK3_SMOKE): $(BUILD_DIR)/gtk3/gtk3-smoke.o $(LIBC_ARCHIVE) src/user/c_linker.ld
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--strip-debug -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o $< \
		-L$(LIBC_BUILD_DIR) -Wl,--start-group \
		$$(PKG_CONFIG_LIBDIR=$(abspath $(BUILD_DIR)/gtk3/pkgconfig) pkg-config --libs --static gtk+-3.0) \
		$(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@
gtk3-smoke-package: $(GTK3_SMOKE) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(GTK3_SMOKE_STAGE)
	mkdir -p $(GTK3_SMOKE_STAGE)/usr/bin $(GTK3_SMOKE_STAGE)/usr/share/gtk3-smoke
	cp $(GTK3_SMOKE) $(GTK3_SMOKE_STAGE)/usr/bin/gtk3-smoke
	cp src/tools/pkg/repo/_src/twm/fonts/truetype/liberation/LiberationSans-Regular.ttf \
		src/tools/pkg/repo/_src/twm/fonts/truetype/liberation/OFL.txt $(GTK3_SMOKE_STAGE)/usr/share/gtk3-smoke/
	cp src/build/gtk3/source/COPYING $(GTK3_SMOKE_STAGE)/usr/share/gtk3-smoke/GTK-COPYING
	$(BUILD_DIR)/pkg/pkg-build gtk3-smoke 3.24.43 $(GTK3_SMOKE_STAGE) \
		src/tools/pkg/repo/_pkges/gtk3-smoke-3.24.43.spkg 'GTK3 static window guest check'

.PHONY: gtk3-system-check
gtk3-system-check: gtk3-smoke-package $(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/gtk3-test-tls
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/gtk3-test-tls/server.key -out $(BUILD_DIR)/gtk3-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) live-iso PKG_CA_CERT=$(BUILD_DIR)/gtk3-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py --library gtk3

LIBXFCE4UTIL_ARCHIVE := $(BUILD_DIR)/libxfce4util/lib/libxfce4util.a
XFCONF_ARCHIVE := $(BUILD_DIR)/xfconf/lib/libxfconf-0.a
LIBXFCE4UI_ARCHIVE := $(BUILD_DIR)/libxfce4ui/lib/libxfce4ui-2.a
.PHONY: libxfce4util xfconf libxfce4ui
libxfce4util: $(LIBXFCE4UTIL_ARCHIVE)
xfconf: $(XFCONF_ARCHIVE)
libxfce4ui: $(LIBXFCE4UI_ARCHIVE)
$(LIBXFCE4UTIL_ARCHIVE): src/tools/builders/build_libxfce4util.sh src/tools/builders/meson_cross.py $(GLIB_READY)
	sh src/tools/builders/build_libxfce4util.sh
$(XFCONF_ARCHIVE): src/tools/builders/build_xfconf.sh $(LIBXFCE4UTIL_ARCHIVE) src/tools/builders/meson_cross.py
	sh src/tools/builders/build_xfconf.sh
$(LIBXFCE4UI_ARCHIVE): src/tools/builders/build_libxfce4ui.sh src/tools/builders/patches/libxfce4ui-static-dialog-resource.patch \
		$(XFCONF_ARCHIVE) $(GTK3_READY) src/tools/builders/meson_cross.py
	sh src/tools/builders/build_libxfce4ui.sh

XFCE_UI_SMOKE := $(BUILD_DIR)/xfce-ui/xfce-ui-smoke.elf
XFCE_UI_SMOKE_STAGE := $(BUILD_DIR)/xfce-ui/smoke-stage
.PHONY: xfce-ui-smoke-package
$(BUILD_DIR)/xfce-ui/xfce-ui-smoke.o: src/user/tests/xfce-ui-smoke.c $(LIBXFCE4UI_ARCHIVE)
	mkdir -p $(@D)
	$(CC) $(LIBC_CFLAGS) $$(PKG_CONFIG_LIBDIR=$(abspath $(BUILD_DIR)/libxfce4ui/pkgconfig) pkg-config --cflags libxfce4ui-2 libxfconf-0) -c $< -o $@
$(XFCE_UI_SMOKE): $(BUILD_DIR)/xfce-ui/xfce-ui-smoke.o $(BUILD_DIR)/x11/prefix/lib/libICE.a $(LIBC_ARCHIVE) src/user/c_linker.ld
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--strip-debug -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o $< \
		-L$(LIBC_BUILD_DIR) -Wl,--start-group \
		$$(PKG_CONFIG_LIBDIR=$(abspath $(BUILD_DIR)/libxfce4ui/pkgconfig) pkg-config --libs --static libxfce4ui-2 libxfconf-0 ice) \
		$(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@
xfce-ui-smoke-package: $(XFCE_UI_SMOKE) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(XFCE_UI_SMOKE_STAGE)
	mkdir -p $(XFCE_UI_SMOKE_STAGE)/usr/bin $(XFCE_UI_SMOKE_STAGE)/usr/share/xfce-ui-smoke
	cp $(XFCE_UI_SMOKE) $(XFCE_UI_SMOKE_STAGE)/usr/bin/xfce-ui-smoke
	cp src/tools/pkg/repo/_src/twm/fonts/truetype/liberation/LiberationSans-Regular.ttf \
		src/tools/pkg/repo/_src/twm/fonts/truetype/liberation/OFL.txt $(XFCE_UI_SMOKE_STAGE)/usr/share/xfce-ui-smoke/
	cp src/build/libxfce4ui/source/COPYING $(XFCE_UI_SMOKE_STAGE)/usr/share/xfce-ui-smoke/Xfce-COPYING
	mkdir -p $(XFCE_UI_SMOKE_STAGE)/usr/lib/xfce4/xfconf $(XFCE_UI_SMOKE_STAGE)/usr/share/dbus-1/services
	cp src/build/xfconf/stage/usr/lib/xfce4/xfconf/xfconfd $(XFCE_UI_SMOKE_STAGE)/usr/lib/xfce4/xfconf/
	strip --strip-debug $(XFCE_UI_SMOKE_STAGE)/usr/lib/xfce4/xfconf/xfconfd
	cp src/build/xfconf/stage/usr/share/dbus-1/services/org.xfce.Xfconf.service $(XFCE_UI_SMOKE_STAGE)/usr/share/dbus-1/services/
	$(BUILD_DIR)/pkg/pkg-build xfce-ui-smoke 4.20.0 $(XFCE_UI_SMOKE_STAGE) \
		src/tools/pkg/repo/_pkges/xfce-ui-smoke-4.20.0.spkg 'XFCE_UI static window guest check'

.PHONY: xfce-ui-system-check
xfce-ui-system-check: xfce-ui-smoke-package $(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/xfce-ui-test-tls
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/xfce-ui-test-tls/server.key -out $(BUILD_DIR)/xfce-ui-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) live-iso PKG_CA_CERT=$(BUILD_DIR)/xfce-ui-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py --library xfce-ui

WNCK_READY := $(BUILD_DIR)/libwnck/.ready
XINERAMA_ARCHIVE := $(BUILD_DIR)/xinerama/lib/libXinerama.a
.PHONY: libwnck xinerama
libwnck: $(WNCK_READY)
xinerama: $(XINERAMA_ARCHIVE)
$(WNCK_READY): src/tools/builders/build_libwnck.sh src/tools/builders/meson_cross.py $(GTK3_READY)
	sh src/tools/builders/build_libwnck.sh
$(XINERAMA_ARCHIVE): src/tools/builders/build_xinerama.sh src/tools/builders/meson_cross.py $(XRENDER_ARCHIVE)
	sh src/tools/builders/build_xinerama.sh

XFWM4_BINARY := $(BUILD_DIR)/xfwm4/xfwm4
XFWM4_SMOKE_STAGE := $(BUILD_DIR)/xfwm4/smoke-stage
.PHONY: xfwm4 xfwm4-smoke-package xfwm4-system-check
xfwm4: $(XFWM4_BINARY)
$(XFWM4_BINARY): src/tools/builders/build_xfwm4.sh src/tools/builders/meson_cross.py $(WNCK_READY) $(XINERAMA_ARCHIVE) $(LIBXFCE4UI_ARCHIVE) $(LIBC_ARCHIVE)
	sh src/tools/builders/build_xfwm4.sh
xfwm4-smoke-package: $(XFWM4_BINARY) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(XFWM4_SMOKE_STAGE)
	mkdir -p $(XFWM4_SMOKE_STAGE)/usr/bin $(XFWM4_SMOKE_STAGE)/usr/share/xfwm4-smoke \
		$(XFWM4_SMOKE_STAGE)/usr/share/themes $(XFWM4_SMOKE_STAGE)/usr/etc/xdg/xfce4/xfconf/xfce-perchannel-xml
	cp $(XFWM4_BINARY) $(XFWM4_SMOKE_STAGE)/usr/bin/xfwm4
	strip --strip-debug $(XFWM4_SMOKE_STAGE)/usr/bin/xfwm4
	cp -R src/build/xfwm4/stage/usr/share/xfwm4 $(XFWM4_SMOKE_STAGE)/usr/share/
	cp -R src/build/xfwm4/stage/usr/share/themes/Default $(XFWM4_SMOKE_STAGE)/usr/share/themes/
	cp src/build/libxfce4ui/stage/usr/etc/xdg/xfce4/xfconf/xfce-perchannel-xml/xfce4-keyboard-shortcuts.xml \
		$(XFWM4_SMOKE_STAGE)/usr/etc/xdg/xfce4/xfconf/xfce-perchannel-xml/
	printf '%s\n' '<fontconfig><dir>/usr/share/fonts</dir><cachedir>/tmp/fontconfig-cache</cachedir></fontconfig>' \
		> $(XFWM4_SMOKE_STAGE)/usr/share/xfwm4-smoke/fonts.conf
	cp src/build/xfwm4/source/COPYING $(XFWM4_SMOKE_STAGE)/usr/share/xfwm4-smoke/
	$(BUILD_DIR)/pkg/pkg-build xfwm4-smoke 4.20.0 $(XFWM4_SMOKE_STAGE) \
		src/tools/pkg/repo/_pkges/xfwm4-smoke-4.20.0.spkg 'Static xfwm4 window manager guest check'
xfwm4-system-check: xfce-ui-smoke-package xfwm4-smoke-package $(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/xfwm4-test-tls
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/xfwm4-test-tls/server.key -out $(BUILD_DIR)/xfwm4-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) live-iso PKG_CA_CERT=$(BUILD_DIR)/xfwm4-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py --library xfwm4

HOST_CC ?= cc
PKG_HOST_FLAGS := -std=c11 -O2 -g -Wall -Wextra -Werror \
	-D_POSIX_C_SOURCE=200809L -DPKG_HOST -I$(PKG_DIR)

$(BUILD_DIR)/pkg/%.o: $(PKG_DIR)/%.c $(PKG_HEADERS) src/mk/common.mk
	mkdir -p $(@D)
	$(CC) $(LIBC_CFLAGS) $(PKG_TLS_FLAGS) -MMD -MP -I$(PKG_DIR) -c $< -o $@

$(BUILD_DIR)/coreutils/pkg.elf: $(PKG_OBJECTS) $(LIBC_BUILD_DIR)/crt1.o \
		$(LIBC_ARCHIVE) $(BUILD_DIR)/mbedtls/.pkg-ready src/user/c_linker.ld
	mkdir -p $(@D)
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o \
		$(PKG_OBJECTS) -Wl,--start-group $(PKG_TLS_LIBS) $(LIBC_ARCHIVE) \
		-Wl,--end-group -lgcc -o $@

$(BUILD_DIR)/pkg/pkg-host: $(PKG_CLIENT) $(PKG_HEADERS) $(BUILD_DIR)/mbedtls-host/.pkg-ready
	mkdir -p $(@D)
	$(HOST_CC) $(PKG_HOST_FLAGS) $(PKG_TLS_FLAGS) $(PKG_CLIENT) $(PKG_HOST_TLS_LIBS) -o $@

$(BUILD_DIR)/pkg/pkg-build: src/tools/pkg/build.c $(PKG_COMMON) $(PKG_HEADERS)
	mkdir -p $(@D)
	$(HOST_CC) $(PKG_HOST_FLAGS) $< $(PKG_COMMON) -o $@

$(BUILD_DIR)/pkg/pkg-server: src/tools/pkg/server/server.c $(PKG_COMMON) $(PKG_DIR)/tls.c $(PKG_HEADERS) $(BUILD_DIR)/mbedtls-host/.pkg-ready
	mkdir -p $(@D)
	$(HOST_CC) $(PKG_HOST_FLAGS) $(PKG_TLS_FLAGS) $< $(PKG_COMMON) $(PKG_DIR)/tls.c \
		$(PKG_HOST_TLS_LIBS) -o $@

$(BUILD_DIR)/pkg/hello-system-stage/usr/bin/hello: src/tools/pkg/repo/_src/hello/hello.c \
		$(LIBC_BUILD_DIR)/crt1.o $(LIBC_ARCHIVE) src/user/c_linker.ld
	mkdir -p $(@D)
	$(CC) $(LIBC_CFLAGS) -c $< -o $(BUILD_DIR)/pkg/hello.o
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o \
		$(BUILD_DIR)/pkg/hello.o $(LIBC_ARCHIVE) -o $@

src/tools/pkg/repo/_pkges/hello-1.0.0.spkg: $(BUILD_DIR)/pkg/hello-system-stage/usr/bin/hello \
		$(BUILD_DIR)/pkg/pkg-build
	$(BUILD_DIR)/pkg/pkg-build hello 1.0.0 $(BUILD_DIR)/pkg/hello-system-stage $@ \
		'Hello program for OpenSillicon'

# X11, NetSurf and Doom builds belong to package targets, not the base root graph.
# Doom (doomgeneric) with the X11 back-end from opensillicon/.
DOOM_DIR := src/tools/pkg/repo/_src/doom
DOOM_BUILD_DIR := $(BUILD_DIR)/doom
DOOM_RESX ?= 320
DOOM_RESY ?= 200


DOOM_VENDOR_SOURCES := dummy am_map doomdef doomstat dstrings d_event d_items \
	d_iwad d_loop d_main d_mode d_net f_finale f_wipe g_game hu_lib hu_stuff \
	info i_cdmus i_endoom i_joystick i_scale i_sound i_system i_timer memio \
	m_argv m_bbox m_cheat m_config m_controls m_fixed m_menu m_misc m_random \
	p_ceilng p_doors p_enemy p_floor p_inter p_lights p_map p_maputl p_mobj \
	p_plats p_pspr p_saveg p_setup p_sight p_spec p_switch p_telept p_tick \
	p_user r_bsp r_data r_draw r_main r_plane r_segs r_sky r_things sha1 sounds \
	statdump st_lib st_stuff s_sound tables v_video wi_stuff w_checksum \
	w_file w_main w_wad z_zone w_file_stdc i_input i_video doomgeneric
DOOM_OBJECTS := $(addprefix $(DOOM_BUILD_DIR)/,$(addsuffix .o,$(DOOM_VENDOR_SOURCES))) \
	$(DOOM_BUILD_DIR)/doomgeneric_opensillicon.o

# Upstream is C89-era code: keep its warnings visible but do not let them fail
# the build.  Doom prints floats through varargs, so SSE must stay enabled like
# the other X11 clients; only the kernel and the core libc are SSE-free.
DOOM_CFLAGS := $(filter-out -mno-sse -mno-sse2 -mno-mmx -msoft-float,$(LIBC_CFLAGS)) \
	-Wno-error -I$(DOOM_DIR)/doomgeneric -I$(X11_PREFIX)/include \
	-idirafter /usr/include -DOPEN_SILLICON \
	-DDOOMGENERIC_RESX=$(DOOM_RESX) -DDOOMGENERIC_RESY=$(DOOM_RESY)

X11_DOOM_LIBS := $(X11_PREFIX)/lib/libX11.a $(X11_PREFIX)/lib/libxcb.a \
	$(X11_PREFIX)/lib/libXau.a

$(DOOM_BUILD_DIR):
	mkdir -p $@

$(DOOM_BUILD_DIR)/%.o: $(DOOM_DIR)/doomgeneric/%.c \
		$(wildcard $(DOOM_DIR)/doomgeneric/*.h) | $(DOOM_BUILD_DIR)
	$(CC) $(DOOM_CFLAGS) -c $< -o $@

$(DOOM_BUILD_DIR)/doomgeneric_opensillicon.o: \
		$(DOOM_DIR)/opensillicon/doomgeneric_opensillicon.c \
		$(wildcard $(DOOM_DIR)/doomgeneric/*.h) | $(DOOM_BUILD_DIR)
	$(CC) $(DOOM_CFLAGS) -c $< -o $@

# The X11 client libraries come from the shared X11 build prefix.
$(BUILD_DIR)/doom/doom: $(DOOM_OBJECTS) $(LIBC_BUILD_DIR)/crt1.o $(LIBC_ARCHIVE) \
		$(BUILD_DIR)/x11/.apps-ready
	$(CC) $(USER_C_LDFLAGS) $(LIBC_BUILD_DIR)/crt1.o $(DOOM_OBJECTS) \
		-Wl,--start-group $(LIBC_ARCHIVE) $(X11_DOOM_LIBS) -lgcc -Wl,--end-group -o $@

LIBZ_SOURCES := gzlib gzread gzclose compress uncompr adler32 crc32 deflate trees inflate inffast inftrees zutil
LIBZ_OBJECTS := $(addprefix $(LIBZ_BUILD_DIR)/,$(addsuffix .o,$(LIBZ_SOURCES)))

$(LIBZ_BUILD_DIR):
	mkdir -p $@

$(LIBZ_BUILD_DIR)/%.o: src/tools/pkg/repo/_src/twm/deps/libz/%.c $(wildcard src/tools/pkg/repo/_src/twm/deps/libz/*.h) \
		$(wildcard src/build/musl/sysroot/include/*.h src/build/musl/sysroot/include/sys/*.h) | $(LIBZ_BUILD_DIR)
	$(CC) $(LIBC_CFLAGS) -DDYNAMIC_CRC_TABLE -DNO_GZCOMPRESS -DZ_HAVE_UNISTD_H \
		-Isrc/tools/pkg/repo/_src/twm/deps/libz -c $< -o $@

$(LIBZ_ARCHIVE): $(LIBZ_OBJECTS)
	ar rcs $@ $^

LIBFONTENC_CPPFLAGS := -D_POSIX_C_SOURCE=200809L -nostdinc -I$(abspath src/build/musl/sysroot/include) \
	-I$(abspath src/tools/pkg/repo/_src/twm/tinyx/include) -I$(abspath src/tools/pkg/repo/_src/twm/deps/libfontenc/include) \
	-isystem $(shell $(CC) -print-file-name=include) -idirafter /usr/include \
	-DFONT_ENCODINGS_DIRECTORY=\"/usr/share/fonts/encodings\"
LIBFONTENC_CFLAGS := -std=c11 -O2 -ffreestanding -fno-builtin \
	-fno-stack-protector -fno-pic -fno-pie -m64 -mno-red-zone -Wall -Wextra
LIBFONTENC_OBJECTS := $(addprefix $(LIBFONTENC_BUILD_DIR)/,fontenc.o encparse.o reallocarray.o)
LIBFONTENC_PKGCONFIG := $(LIBFONTENC_BUILD_DIR)/pkgconfig
LIBFONTENC_PC := $(LIBFONTENC_PKGCONFIG)/fontenc.pc
XORGPROTO_BUILD_DIR := $(BUILD_DIR)/x11/xorgproto
XORGPROTO_ARCHIVE := $(XORGPROTO_BUILD_DIR)/download/xorgproto-2024.1.tar.xz
XORGPROTO_SOURCE_DIR := $(XORGPROTO_BUILD_DIR)/source
XORGPROTO_CONFIG_DIR := $(XORGPROTO_BUILD_DIR)/build
XORGPROTO_INSTALL_STAMP := $(XORGPROTO_BUILD_DIR)/.installed
XORGPROTO_SHA256 := 372225fd40815b8423547f5d890c5debc72e88b91088fbfb13158c20495ccb59
MESON ?= meson

$(LIBFONTENC_BUILD_DIR):
	mkdir -p $@

$(LIBFONTENC_BUILD_DIR)/%.o: src/tools/pkg/repo/_src/twm/deps/libfontenc/src/%.c \
		$(wildcard src/tools/pkg/repo/_src/twm/deps/libfontenc/src/*.h) \
		$(wildcard src/tools/pkg/repo/_src/twm/deps/libfontenc/include/X11/fonts/*.h) | $(LIBFONTENC_BUILD_DIR)
	$(CC) $(LIBFONTENC_CPPFLAGS) $(LIBFONTENC_CFLAGS) -c $< -o $@

$(LIBFONTENC_ARCHIVE): $(LIBFONTENC_OBJECTS)
	ar rcs $@ $^

# libXfont's configure checks libfontenc with pkg-config. Publish metadata for
# the target archive built here instead of requiring a host development package.
$(LIBFONTENC_PC): $(LIBFONTENC_ARCHIVE)
	mkdir -p $(LIBFONTENC_PKGCONFIG)
	printf '%s\n' \
		'prefix=$(abspath $(LIBFONTENC_BUILD_DIR))' \
		'exec_prefix=$${prefix}' \
		'libdir=$${prefix}' \
		'includedir=$(abspath src/tools/pkg/repo/_src/twm/deps/libfontenc/include)' \
		'' \
		'Name: fontenc' \
		'Description: X11 font encoding library for OpenSillicon' \
		'Version: 1.1.8' \
		'Libs: $${libdir}/libfontenc.a' \
		'Cflags: -I$${includedir}' > $@

$(XORGPROTO_ARCHIVE):
	mkdir -p $(@D)
	curl --fail --location --silent --show-error \
		https://xorg.freedesktop.org/archive/individual/proto/xorgproto-2024.1.tar.xz \
		-o $@.tmp
	printf '%s  %s\n' $(XORGPROTO_SHA256) $@.tmp | sha256sum -c -
	mv $@.tmp $@

$(XORGPROTO_INSTALL_STAMP): $(XORGPROTO_ARCHIVE)
	mkdir -p $(XORGPROTO_SOURCE_DIR)
	printf '%s  %s\n' $(XORGPROTO_SHA256) $(XORGPROTO_ARCHIVE) | sha256sum -c -
	tar -xf $(XORGPROTO_ARCHIVE) -C $(XORGPROTO_SOURCE_DIR) --strip-components=1
	if test -f $(XORGPROTO_CONFIG_DIR)/build.ninja; then \
		$(MESON) setup --reconfigure $(XORGPROTO_CONFIG_DIR) $(XORGPROTO_SOURCE_DIR) \
			--prefix=$(abspath $(X11_PREFIX)) --buildtype=release -Dlegacy=true; \
	else \
		$(MESON) setup $(XORGPROTO_CONFIG_DIR) $(XORGPROTO_SOURCE_DIR) \
			--prefix=$(abspath $(X11_PREFIX)) --buildtype=release -Dlegacy=true; \
	fi
	$(MESON) install -C $(XORGPROTO_CONFIG_DIR)
	touch $@

LIBXFONT_CPPFLAGS := -nostdinc -I$(abspath src/build/musl/sysroot/include) \
	-I$(abspath src/tools/pkg/repo/_src/twm/deps/libz) -I$(abspath src/tools/pkg/repo/_src/twm/tinyx/include) \
	-I$(abspath src/tools/pkg/repo/_src/twm/deps/libxfont/include) \
	-isystem $(shell $(CC) -print-file-name=include) \
	-idirafter /usr/include -DOPEN_SILLICON
LIBXFONT_CFLAGS := -std=c11 -O2 -ffreestanding -fno-builtin \
	-fno-stack-protector -fno-pic -fno-pie -m64 -mno-red-zone -mno-mmx \
	-msse2 -mfpmath=sse -Wall -Wextra

$(LIBXFONT_BUILD_DIR):
	mkdir -p $@

$(LIBXFONT_ARCHIVE): $(LIBZ_ARCHIVE) $(LIBFONTENC_ARCHIVE) $(LIBFONTENC_PC) \
		src/tools/pkg/repo/_src/twm/deps/libxfont/configure src/tools/pkg/repo/_src/twm/deps/libxfont/configure.ac \
		$(wildcard src/tools/pkg/repo/_src/twm/deps/libxfont/src/*.[ch]) \
		$(wildcard src/tools/pkg/repo/_src/twm/deps/libxfont/src/*/*.[ch]) \
		$(wildcard src/tools/pkg/repo/_src/twm/deps/libxfont/include/X11/fonts/*.h) | $(LIBXFONT_BUILD_DIR)
	cd $(LIBXFONT_BUILD_DIR) && \
		ac_cv_func_readlink=no ac_cv_lib_z_inflateInit2_=yes \
		ac_cv_lib_m_hypot=yes \
		CPPFLAGS='$(LIBXFONT_CPPFLAGS)' CFLAGS='$(LIBXFONT_CFLAGS)' \
		PKG_CONFIG_PATH=$(abspath $(LIBFONTENC_PKGCONFIG)):/usr/lib64/pkgconfig:/usr/share/pkgconfig \
		$(abspath src/tools/pkg/repo/_src/twm/deps/libxfont/configure) --host=x86_64-elf \
		--disable-freetype --disable-fc --enable-bdfformat \
		--disable-shared --enable-static
	$(MAKE) -C $(LIBXFONT_BUILD_DIR) ACLOCAL=true AUTOMAKE=true \
		AUTOCONF=true AUTOHEADER=true
	cp $(LIBXFONT_BUILD_DIR)/src/.libs/libXfont.a $@

TINYX_CPPFLAGS := -nostdinc -I$(abspath src/include) \
	-I$(abspath src/build/musl/sysroot/include) -I$(abspath src/tools/pkg/repo/_src/twm/deps/libz) \
	-I$(abspath src/tools/pkg/repo/_src/twm/deps/libfontenc/include) -I$(abspath src/tools/pkg/repo/_src/twm/deps/libxfont/include) \
	-I$(abspath $(TINYX_SOURCE_DIR)/include) \
	-I$(abspath $(TINYX_BUILD_DIR)/include) \
	-isystem $(shell $(CC) -print-file-name=include) -idirafter /usr/include \
	-DOPEN_SILLICON
TINYX_CFLAGS := -std=gnu11 -O2 -ffreestanding -fno-builtin \
	-fno-stack-protector -fno-pic -fno-pie -m64 -mno-red-zone \
	-msse2 -mfpmath=sse -Wno-unused-parameter
TINYX_FONT_LIBS := -Wl,--start-group $(abspath $(LIBXFONT_ARCHIVE)) \
	$(abspath $(LIBFONTENC_ARCHIVE)) $(abspath $(LIBZ_ARCHIVE)) \
	$(abspath $(LIBC_ARCHIVE)) -Wl,--end-group
TINYX_SOURCES := $(shell find src/tools/pkg/repo/_src/twm/tinyx -type f ! -path '*/.git/*' -print)

# Configure only when sources or the build configuration change. Runtime
# archives are link inputs; changing libc must not regenerate the source tree.
TINYX_CONFIG_STAMP := $(TINYX_BUILD_DIR)/.opensillicon-configured
$(TINYX_CONFIG_STAMP): $(TINYX_SOURCES) src/user/pkg/Makefile src/mk/common.mk \
        $(wildcard src/build/musl/sysroot/include/*.h src/build/musl/sysroot/include/sys/*.h) \
        $(wildcard src/include/abi/*.h) src/user/c_linker.ld \
		$(XORGPROTO_INSTALL_STAMP) | $(LIBXFONT_ARCHIVE) \
        $(LIBC_ARCHIVE) $(LIBC_BUILD_DIR)/crt1.o
	mkdir -p $(TINYX_SOURCE_DIR) $(TINYX_BUILD_DIR)
	tar --exclude=.git -cf - -C src/tools/pkg/repo/_src/twm/tinyx . | tar -xf - -C $(TINYX_SOURCE_DIR)
	find $(TINYX_SOURCE_DIR) -name Makefile.am -exec touch {} +
	touch $(TINYX_SOURCE_DIR)/configure.ac
	cd $(TINYX_SOURCE_DIR) && autoreconf -fi
	cd $(TINYX_BUILD_DIR) && \
		OPEN_SILLICON_LIBS='$(TINYX_FONT_LIBS)' \
		OPEN_SILLICON_CRT0='$(abspath $(LIBC_BUILD_DIR)/crt1.o)' \
		OPEN_SILLICON_LDFLAGS='-nostdlib -static -no-pie \
			-Wl,--build-id=none -Wl,-z,noexecstack \
			-Wl,-T,$(abspath src/user/c_linker.ld)' \
		CPPFLAGS='$(TINYX_CPPFLAGS)' CFLAGS='$(TINYX_CFLAGS)' \
		PKG_CONFIG_PATH='$(abspath $(LIBXFONT_BUILD_DIR)):$(abspath $(LIBFONTENC_PKGCONFIG)):$(abspath $(X11_PREFIX)/share/pkgconfig)'$${PKG_CONFIG_PATH:+:"$$PKG_CONFIG_PATH"} \
		ac_cv_func_readlink=no \
		ac_cv_lib_z_inflateInit2_=yes ac_cv_lib_m_hypot=yes \
		$(abspath $(TINYX_SOURCE_DIR))/configure --host=x86_64-elf \
		--enable-kdrive --enable-xopensillicon \
				--with-fontdir=/usr/share/fonts \
		--with-default-font-path=built-ins,/usr/share/fonts/misc
	touch $@

$(TINYX_BINARY): $(TINYX_CONFIG_STAMP) $(LIBC_ARCHIVE) $(LIBZ_ARCHIVE) \
        $(LIBFONTENC_ARCHIVE) $(LIBXFONT_ARCHIVE) $(LIBC_BUILD_DIR)/crt1.o
	$(MAKE) -C $(TINYX_BUILD_DIR)
	test -x "$@"

$(TINYX_BINARY): | $(BUILD_DIR)

$(BUILD_DIR)/startx.o: src/tools/pkg/repo/_src/twm/startx/startx.c \
		src/include/abi/ioctl.h $(LIBC_ARCHIVE) | $(BUILD_DIR)
	$(CC) $(LIBC_CFLAGS) -c $< -o $@

$(BUILD_DIR)/startx.elf: $(BUILD_DIR)/startx.o $(LIBC_BUILD_DIR)/crt1.o $(LIBC_ARCHIVE) src/user/c_linker.ld
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o \
		$(BUILD_DIR)/startx.o $(LIBC_ARCHIVE) -o $@

.PHONY: $(BUILD_DIR)/x11/.apps-ready
$(BUILD_DIR)/x11/.apps-ready: $(TINYX_BINARY) $(LIBC_ARCHIVE) $(LIBZ_ARCHIVE) \
		$(LIBFONTENC_ARCHIVE) $(LIBXFONT_ARCHIVE) $(NCURSES_ARCHIVE)
	sh src/tools/builders/build_x11_if_needed.sh

.PHONY: $(BUILD_DIR)/netsurf/.ready
$(BUILD_DIR)/netsurf/.ready: $(BUILD_DIR)/x11/.apps-ready $(LIBC_ARCHIVE) $(LIBC_BUILD_DIR)/crt1.o
	sh src/tools/builders/build_netsurf.sh

# Desktop applications are built on demand as packages. The root image does
# not depend on these targets, so none of their binaries or resources ship in
# the base system.
XORG_BINS := $(BUILD_DIR)/x11/.apps-ready $(TINYX_BINARY) $(BUILD_DIR)/startx.elf
XORG_FONTS := $(wildcard src/tools/pkg/repo/_src/twm/fonts/truetype/liberation/*)
XORG_STAGE := $(BUILD_DIR)/pkg/xorg-stage
NETSURF_STAGE := $(BUILD_DIR)/pkg/netsurf-stage
DOOM_STAGE := $(BUILD_DIR)/pkg/doom-stage

$(BUILD_DIR)/pkg/xorg-stage.ready: $(XORG_BINS) $(XORG_FONTS) \
		src/tools/pkg/repo/_src/twm/fonts/gallant.bdf \
		src/tools/pkg/repo/_src/twm/fonts/fonts.dir \
		src/tools/pkg/repo/_src/twm/startx/system.twmrc \
		src/tools/pkg/repo/_src/twm/feh/share/fonts/yudit.ttf \
		src/tools/pkg/repo/_src/twm/feh/share/fonts/NotoSans-Medium.ttf \
		src/tools/pkg/repo/_src/twm/feh/share/images/feh.png \
		src/tools/pkg/repo/_src/twm/startx/background.jpg
	rm -rf $(XORG_STAGE)
	mkdir -p $(XORG_STAGE)/usr/bin $(XORG_STAGE)/usr/etc \
		$(XORG_STAGE)/usr/share/fonts/misc \
		$(XORG_STAGE)/usr/share/fonts/truetype/liberation \
		$(XORG_STAGE)/usr/share/feh/fonts $(XORG_STAGE)/usr/share/feh/images \
		$(XORG_STAGE)/usr/share/xorg
	cp $(TINYX_BINARY) $(XORG_STAGE)/usr/bin/X
	cp $(BUILD_DIR)/startx.elf $(XORG_STAGE)/usr/bin/startx
	cp $(BUILD_DIR)/x11/twm/src/twm $(XORG_STAGE)/usr/bin/twm
	cp $(BUILD_DIR)/x11/xterm/xterm $(XORG_STAGE)/usr/bin/xterm
	cp $(BUILD_DIR)/x11/feh/src/feh $(XORG_STAGE)/usr/bin/feh
	cp src/tools/pkg/repo/_src/twm/startx/system.twmrc $(XORG_STAGE)/usr/etc/twmrc
	cp src/tools/pkg/repo/_src/twm/fonts/gallant.bdf src/tools/pkg/repo/_src/twm/fonts/fonts.dir $(XORG_STAGE)/usr/share/fonts/misc/
	cp $(XORG_FONTS) $(XORG_STAGE)/usr/share/fonts/truetype/liberation/
	cp src/tools/pkg/repo/_src/twm/feh/share/fonts/yudit.ttf src/tools/pkg/repo/_src/twm/feh/share/fonts/NotoSans-Medium.ttf $(XORG_STAGE)/usr/share/feh/fonts/
	cp src/tools/pkg/repo/_src/twm/feh/share/images/feh.png $(XORG_STAGE)/usr/share/feh/images/
	cp src/tools/pkg/repo/_src/twm/startx/background.jpg $(XORG_STAGE)/usr/share/xorg/background.jpg
	touch $@

TWM_PACKAGE := src/tools/pkg/repo/_pkges/twm-1.0.2.spkg
XFCE_PACKAGE_REPO := $(BUILD_DIR)/xfce-packages/_pkges
XFCE_TWM_PACKAGE := $(XFCE_PACKAGE_REPO)/$(notdir $(TWM_PACKAGE))
$(TWM_PACKAGE) $(XFCE_TWM_PACKAGE): $(BUILD_DIR)/pkg/xorg-stage.ready $(BUILD_DIR)/pkg/pkg-build
	mkdir -p $(@D)
	$(BUILD_DIR)/pkg/pkg-build twm 1.0.2 $(XORG_STAGE) $@ 'TinyX desktop with twm, X11 clients and fonts'

X11_CLIENT_PREFIX := $(BUILD_DIR)/x11/prefix
X11_CLIENT_CFLAGS := -std=c11 -O2 -ffreestanding -fno-builtin -fno-strict-aliasing \
	-fno-stack-protector -fno-pic -fno-pie -m64 -mno-red-zone -DOPEN_SILLICON \
	-nostdinc -Isrc/build/musl/sysroot/include -I$(X11_CLIENT_PREFIX)/include \
	-I$(BUILD_DIR)/x11/libX11/include \
	-isystem $(shell $(CC) -print-file-name=include) -idirafter /usr/include
X11_CLIENT_LIBS := -lXaw7 -lXpm -lXmu -lXt -lSM -lICE -lXext -lX11 -lxcb -lXau
X11_CLIENT_SOURCE := src/tools/pkg/repo/_src

$(BUILD_DIR)/x11/clients/xeyes: private CLIENT_FLAGS := -DPACKAGE_STRING='"xeyes 1.3.1"'
$(BUILD_DIR)/x11/clients/xeyes: private CLIENT_LIBS := -lXi -lXfixes
$(BUILD_DIR)/x11/clients/xeyes: $(wildcard $(X11_CLIENT_SOURCE)/xeyes/*.[ch] $(X11_CLIENT_SOURCE)/xeyes/*.bit)
$(BUILD_DIR)/x11/clients/xclock: private CLIENT_FLAGS := -DNO_I18N -DHAVE_GETPID -DPACKAGE_STRING='"xclock 1.2.0"'
$(BUILD_DIR)/x11/clients/xclock: $(wildcard $(X11_CLIENT_SOURCE)/xclock/*.[ch] $(X11_CLIENT_SOURCE)/xclock/*.bit)

$(addprefix $(BUILD_DIR)/x11/clients/,xeyes xclock): $(BUILD_DIR)/x11/.apps-ready \
		$(LIBC_ARCHIVE) $(LIBC_BUILD_DIR)/crt1.o src/user/c_linker.ld src/user/pkg/Makefile
	mkdir -p $(@D)
	$(CC) $(X11_CLIENT_CFLAGS) $(CLIENT_FLAGS) $(filter %.c,$^) \
		-nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o -L$(X11_CLIENT_PREFIX)/lib \
		-Wl,--start-group $(CLIENT_LIBS) $(X11_CLIENT_LIBS) $(X11_CLIENT_PREFIX)/lib/libi18n.a \
		$(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@

define X11_CLIENT_PACKAGE
src/tools/pkg/repo/_pkges/$(1)-$(2).spkg: $(BUILD_DIR)/x11/clients/$(1) \
		$(X11_CLIENT_SOURCE)/$(1)/COPYING $(BUILD_DIR)/pkg/pkg-build
	install -D -m 755 $$< $(BUILD_DIR)/pkg/$(1)-stage/usr/bin/$(1)
	install -D -m 644 $(X11_CLIENT_SOURCE)/$(1)/COPYING \
		$(BUILD_DIR)/pkg/$(1)-stage/usr/share/licenses/$(1)/COPYING
	$(BUILD_DIR)/pkg/pkg-build $(1) $(2) $(BUILD_DIR)/pkg/$(1)-stage $$@ '$(3)'
endef

$(eval $(call X11_CLIENT_PACKAGE,xeyes,1.3.1,X11 eyes that follow the pointer))
$(eval $(call X11_CLIENT_PACKAGE,xclock,1.2.0,Analog and digital clock for X11))

FETCH_STAGE := $(BUILD_DIR)/fetch/stage
src/tools/pkg/repo/_pkges/fetch-1.0.0.spkg: $(BUILD_DIR)/coreutils/fetch.elf \
		src/user/pkg/Makefile $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(FETCH_STAGE)
	install -D -m 755 $(BUILD_DIR)/coreutils/fetch.elf $(FETCH_STAGE)/usr/bin/fetch
	$(BUILD_DIR)/pkg/pkg-build fetch 1.0.0 $(FETCH_STAGE) $@ 'OpenSillicon system information command'

NANO_DIR := src/tools/pkg/repo/_src/nano
NANO_STAGE := $(BUILD_DIR)/nano/stage
NANO_NCURSES_COPYING := $(BUILD_DIR)/nano/deps/ncurses-6.5/COPYING
NANO_SOURCES := $(shell find $(NANO_DIR)/upstream/src -type f ! -path '*/.git/*'; find $(NANO_DIR)/upstream -maxdepth 1 -type f ! -path '*/.git/*')

$(BUILD_DIR)/nano/nano: $(NANO_SOURCES) $(NANO_DIR)/build.sh $(NCURSES_ARCHIVE) \
		$(LIBC_ARCHIVE) $(LIBC_BUILD_DIR)/crt1.o src/user/c_linker.ld
	sh $(NANO_DIR)/build.sh

src/tools/pkg/repo/_pkges/nano-9.3.1.spkg: $(BUILD_DIR)/nano/nano \
		$(NANO_DIR)/README.md $(NANO_DIR)/GPL-3.0.txt $(NANO_NCURSES_COPYING) \
		$(BUILD_DIR)/pkg/pkg-build
	rm -rf $(NANO_STAGE)
	install -D -m 755 $(BUILD_DIR)/nano/nano $(NANO_STAGE)/usr/bin/nano
	install -D -m 644 $(NANO_DIR)/GPL-3.0.txt $(NANO_STAGE)/usr/share/licenses/nano/GPL-3.0.txt
	install -D -m 644 $(NANO_NCURSES_COPYING) $(NANO_STAGE)/usr/share/licenses/nano/ncurses-COPYING
	install -D -m 644 $(NANO_DIR)/README.md $(NANO_STAGE)/usr/share/doc/nano/README.md
	$(BUILD_DIR)/pkg/pkg-build nano 9.3.1 $(NANO_STAGE) $@ 'GNU nano text editor for OpenSillicon'

HTOP_DIR := src/tools/pkg/repo/_src/htop
HTOP_STAGE := $(BUILD_DIR)/htop/stage
HTOP_NCURSES_COPYING := $(BUILD_DIR)/nano/deps/ncurses-6.5/COPYING
HTOP_SOURCES := $(wildcard $(HTOP_DIR)/upstream/*.[ch] \
	$(HTOP_DIR)/upstream/generic/*.[ch] $(HTOP_DIR)/upstream/unsupported/*.[ch] \
	$(HTOP_DIR)/upstream/opensillicon/*.[ch]) $(HTOP_DIR)/upstream/Makefile.am

$(BUILD_DIR)/htop/htop: $(HTOP_SOURCES) $(HTOP_DIR)/build.sh $(NCURSES_ARCHIVE) \
		$(LIBC_ARCHIVE) $(LIBC_BUILD_DIR)/crt1.o \
		src/include/abi/process_info.h src/include/abi/syscall.h src/user/c_linker.ld
	sh $(HTOP_DIR)/build.sh

src/tools/pkg/repo/_pkges/htop-3.5.3.1.spkg: $(BUILD_DIR)/htop/htop \
		$(HTOP_DIR)/README.md $(HTOP_DIR)/upstream/COPYING \
		$(HTOP_NCURSES_COPYING) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(HTOP_STAGE)
	install -D -m 755 $(BUILD_DIR)/htop/htop $(HTOP_STAGE)/usr/bin/htop
	install -D -m 644 $(HTOP_DIR)/upstream/COPYING $(HTOP_STAGE)/usr/share/licenses/htop/COPYING
	install -D -m 644 $(HTOP_NCURSES_COPYING) $(HTOP_STAGE)/usr/share/licenses/htop/ncurses-COPYING
	install -D -m 644 $(HTOP_DIR)/README.md $(HTOP_STAGE)/usr/share/doc/htop/README.md
	$(BUILD_DIR)/pkg/pkg-build htop 3.5.3.1 $(HTOP_STAGE) $@ 'Interactive process viewer for OpenSillicon'

QUAKE_DIR := src/tools/pkg/repo/_src/quake
QUAKE_BUILD := $(BUILD_DIR)/quake
QUAKE_STAGE := $(QUAKE_BUILD)/stage
QUAKE_ENGINE := $(wildcard $(QUAKE_DIR)/WinQuake/*.c)
QUAKE_PORT := $(wildcard $(QUAKE_DIR)/opensillicon/*.c)
QUAKE_HEADERS := $(wildcard $(QUAKE_DIR)/WinQuake/*.h $(QUAKE_DIR)/opensillicon/*.h) \
	$(QUAKE_DIR)/WinQuake/progdefs.q1
QUAKE_OBJECTS := $(addprefix $(QUAKE_BUILD)/,$(notdir $(QUAKE_ENGINE:.c=.o) $(QUAKE_PORT:.c=.o)))
QUAKE_CFLAGS := $(X11_CLIENT_CFLAGS) -std=gnu11 -fcommon -Dstricmp=strcasecmp \
	-I$(QUAKE_DIR)/WinQuake -I$(QUAKE_DIR)/opensillicon

$(QUAKE_BUILD)/%.o: $(QUAKE_DIR)/WinQuake/%.c $(QUAKE_HEADERS) src/user/pkg/Makefile
	mkdir -p $(@D)
	$(CC) $(QUAKE_CFLAGS) -include format.h -c $< -o $@

$(QUAKE_BUILD)/%.o: $(QUAKE_DIR)/opensillicon/%.c $(QUAKE_HEADERS) src/user/pkg/Makefile
	mkdir -p $(@D)
	$(CC) $(QUAKE_CFLAGS) -c $< -o $@

$(QUAKE_BUILD)/vid_x11.o: | $(BUILD_DIR)/x11/.apps-ready

$(QUAKE_BUILD)/quake: $(QUAKE_OBJECTS) $(BUILD_DIR)/x11/.apps-ready \
		$(LIBC_ARCHIVE) $(LIBC_BUILD_DIR)/crt1.o src/user/c_linker.ld
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o $(QUAKE_OBJECTS) \
		-Wl,--start-group $(X11_DOOM_LIBS) $(X11_PREFIX)/lib/libi18n.a \
		$(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@

src/tools/pkg/repo/_pkges/quake-1.09.spkg: $(QUAKE_BUILD)/quake $(QUAKE_DIR)/COPYING \
		$(QUAKE_DIR)/README.md $(BUILD_DIR)/pkg/pkg-build
	install -D -m 755 $< $(QUAKE_STAGE)/usr/bin/quake
	install -D -m 644 $(QUAKE_DIR)/COPYING $(QUAKE_STAGE)/usr/share/licenses/quake/COPYING
	install -D -m 644 $(QUAKE_DIR)/README.md $(QUAKE_STAGE)/usr/share/doc/quake/README.md
	$(BUILD_DIR)/pkg/pkg-build quake 1.09 $(QUAKE_STAGE) $@ 'Quake software renderer for TinyX'

JAVAC ?= javac
JAR ?= jar
MINIJVM_DIR := src/tools/pkg/repo/_src/minijvm
MINIJVM_BUILD := $(BUILD_DIR)/minijvm
MINIJVM_STAGE := $(MINIJVM_BUILD)/stage
MINIJVM_SOURCES := $(shell find $(MINIJVM_DIR)/vendor $(MINIJVM_DIR)/opensillicon -type f)
MINIJVM_CLASSES := $(shell find $(MINIJVM_DIR)/classlib -type f)
MINIJVM_LWJGL_CLASSES := $(shell find $(MINIJVM_DIR)/lwjgl/java -type f)
MINIJVM_MESA_ARCHIVE := $(MINIJVM_BUILD)/mesa/MesaLib-7.8.2.tar.bz2
MINIJVM_MESA := $(MINIJVM_BUILD)/mesa/Mesa-7.8.2
MINIJVM_OSMESA := $(MINIJVM_MESA)/lib/libOSMesa.a

$(MINIJVM_MESA_ARCHIVE):
	mkdir -p $(@D)
	curl --fail --location --silent --show-error --max-time 120 \
		https://archive.mesa3d.org/older-versions/7.x/7.8.2/MesaLib-7.8.2.tar.bz2 -o $@.tmp
	printf '%s  %s\n' 505bf418dceba05837f4ea1b1972b9620c35f8cb94bc4d1e6d573c15f562576d $@.tmp | sha256sum -c -
	mv $@.tmp $@

$(MINIJVM_OSMESA): $(MINIJVM_MESA_ARCHIVE) $(MINIJVM_DIR)/opensillicon/build-mesa.sh $(LIBC_ARCHIVE)
	+sh $(MINIJVM_DIR)/opensillicon/build-mesa.sh $(abspath $<) $(abspath $(dir $<)) \
		$(abspath src/build/musl/sysroot/include) "$(CC)" "$(HOST_CC)"

$(MINIJVM_BUILD)/java: $(MINIJVM_SOURCES) $(LIBC_ARCHIVE) $(BUILD_DIR)/x11/.apps-ready \
		$(MINIJVM_OSMESA) $(BUILD_DIR)/mbedtls/libmbedcrypto.a $(LIBC_BUILD_DIR)/crt1.o src/user/c_linker.ld
	sh $(MINIJVM_DIR)/opensillicon/build.sh $(MINIJVM_DIR) $(MINIJVM_BUILD) \
		$(CC) $(LIBC_ARCHIVE) $(LIBC_BUILD_DIR)/crt1.o $(X11_PREFIX) $(MINIJVM_MESA) \
		$(MINIJVM_OSMESA) $(X11_DOOM_LIBS) $(X11_PREFIX)/lib/libi18n.a \
		$(X11_PREFIX)/lib/libpng16.a $(LIBZ_ARCHIVE) $(BUILD_DIR)/mbedtls/libmbedcrypto.a

$(MINIJVM_BUILD)/minijvm_rt.jar: $(MINIJVM_CLASSES) $(MINIJVM_DIR)/opensillicon/build-classlib.sh
	sh $(MINIJVM_DIR)/opensillicon/build-classlib.sh $(MINIJVM_DIR)/classlib $@ $(JAVAC) $(JAR)

$(MINIJVM_BUILD)/lwjgl.jar: $(MINIJVM_LWJGL_CLASSES) $(MINIJVM_DIR)/opensillicon/build-classlib.sh
	sh $(MINIJVM_DIR)/opensillicon/build-classlib.sh $(MINIJVM_DIR)/lwjgl $@ $(JAVAC) $(JAR)

src/tools/pkg/repo/_pkges/minijvm-2021.12.4.spkg: $(MINIJVM_BUILD)/java \
		$(MINIJVM_BUILD)/minijvm_rt.jar $(MINIJVM_BUILD)/lwjgl.jar $(MINIJVM_DIR)/README.md $(MINIJVM_DIR)/LICENSE \
		src/tools/pkg/repo/_src/twm/deps/libpng/LICENSE \
		$(MINIJVM_DIR)/licenses/mbedtls.Apache-2.0.txt $(BUILD_DIR)/pkg/pkg-build
	install -D -m 755 $< $(MINIJVM_STAGE)/usr/bin/java
	install -D -m 644 $(MINIJVM_BUILD)/minijvm_rt.jar $(MINIJVM_STAGE)/usr/share/minijvm/minijvm_rt.jar
	install -D -m 644 $(MINIJVM_BUILD)/lwjgl.jar $(MINIJVM_STAGE)/usr/share/minijvm/lwjgl.jar
	install -D -m 644 $(MINIJVM_DIR)/LICENSE $(MINIJVM_STAGE)/usr/share/licenses/minijvm/LICENSE
	install -D -m 644 $(MINIJVM_MESA)/docs/license.html $(MINIJVM_STAGE)/usr/share/licenses/minijvm/mesa.html
	install -D -m 644 src/tools/pkg/repo/_src/twm/deps/libpng/LICENSE $(MINIJVM_STAGE)/usr/share/licenses/minijvm/libpng.LICENSE
	install -D -m 644 $(MINIJVM_DIR)/licenses/mbedtls.Apache-2.0.txt $(MINIJVM_STAGE)/usr/share/licenses/minijvm/mbedtls.Apache-2.0.txt
	install -D -m 644 $(MINIJVM_DIR)/README.md $(MINIJVM_STAGE)/usr/share/doc/minijvm/README.md
	$(BUILD_DIR)/pkg/pkg-build minijvm 2021.12.4 $(MINIJVM_STAGE) $@ 'miniJVM with a Java 8 class library subset'

MINECRAFT_DIR := src/tools/pkg/repo/_src/minecraft
MINECRAFT_BUILD := $(BUILD_DIR)/minecraft
MINECRAFT_STAGE := $(MINECRAFT_BUILD)/stage
MINECRAFT_CLIENT_JAR ?= $(MINECRAFT_DIR)/client.jar
MINECRAFT_SUPPORT_JARS := \
	src/build/minecraft-package-input/lwjgl-2.9.0.jar \
	src/build/minecraft-package-input/lwjgl_util-2.9.0.jar \
	src/build/minecraft-package-input/jinput-2.0.5.jar \
	src/build/minecraft-package-input/jutils-1.0.0.jar

$(MINECRAFT_BUILD)/minecraft: $(MINECRAFT_DIR)/minecraft.c $(LIBC_ARCHIVE) $(LIBC_BUILD_DIR)/crt1.o src/user/c_linker.ld
	mkdir -p $(@D)
	$(CC) $(LIBC_CFLAGS) -c $< -o $(MINECRAFT_BUILD)/minecraft.o
	$(CC) $(USER_C_LDFLAGS) $(LIBC_BUILD_DIR)/crt1.o $(MINECRAFT_BUILD)/minecraft.o $(LIBC_ARCHIVE) -lgcc -o $@

$(MINECRAFT_BUILD)/compat.jar: $(MINECRAFT_DIR)/compat/ahy.java $(MINECRAFT_CLIENT_JAR)
	mkdir -p $(MINECRAFT_BUILD)/compat
	$(JAVAC) --release 8 -encoding UTF-8 -cp $(MINECRAFT_CLIENT_JAR) -d $(MINECRAFT_BUILD)/compat $<
	$(JAR) cf $@ -C $(MINECRAFT_BUILD)/compat .

src/tools/pkg/repo/_pkges/minecraft-1.0.0.spkg: $(MINECRAFT_BUILD)/minecraft $(MINECRAFT_BUILD)/compat.jar \
		$(MINECRAFT_DIR)/README.md $(MINECRAFT_CLIENT_JAR) $(MINECRAFT_SUPPORT_JARS) \
		$(BUILD_DIR)/pkg/pkg-build
	@test -f "$(MINECRAFT_CLIENT_JAR)" || { echo 'Minecraft 1.0.0 client JAR is missing; set MINECRAFT_CLIENT_JAR=...' >&2; exit 1; }
	install -D -m 755 $(MINECRAFT_BUILD)/minecraft $(MINECRAFT_STAGE)/usr/bin/minecraft
	install -D -m 644 $(MINECRAFT_BUILD)/compat.jar $(MINECRAFT_STAGE)/usr/share/minecraft/compat.jar
	install -D -m 644 $(MINECRAFT_CLIENT_JAR) $(MINECRAFT_STAGE)/usr/share/minecraft/client.jar
	install -D -m 644 src/build/minecraft-package-input/lwjgl-2.9.0.jar $(MINECRAFT_STAGE)/usr/share/minecraft/lwjgl-2.9.0.jar
	install -D -m 644 src/build/minecraft-package-input/lwjgl_util-2.9.0.jar $(MINECRAFT_STAGE)/usr/share/minecraft/lwjgl_util-2.9.0.jar
	install -D -m 644 src/build/minecraft-package-input/jinput-2.0.5.jar $(MINECRAFT_STAGE)/usr/share/minecraft/jinput-2.0.5.jar
	install -D -m 644 src/build/minecraft-package-input/jutils-1.0.0.jar $(MINECRAFT_STAGE)/usr/share/minecraft/jutils-1.0.0.jar
	install -D -m 644 $(MINECRAFT_DIR)/README.md $(MINECRAFT_STAGE)/usr/share/doc/minecraft/README.md
	$(BUILD_DIR)/pkg/pkg-build minecraft 1.0.0 $(MINECRAFT_STAGE) $@ 'Minecraft 1.0.0 client for OpenSillicon'

TCC_PACKAGE_DIR := src/tools/pkg/repo/_src/tcc
TCC_SOURCE := $(TCC_PACKAGE_DIR)/tinycc
TCC_PORT := $(TCC_PACKAGE_DIR)/opensillicon
TCC_BUILD := $(BUILD_DIR)/tcc
TCC_STAGE := $(TCC_BUILD)/stage
TCC_HEADERS := $(shell find src/build/musl/sysroot/include -type f -name '*.h' 2>/dev/null)
TCC_BUILTIN_HEADERS := $(wildcard $(TCC_SOURCE)/include/*.h)
TCC_RUNTIME := $(addprefix $(TCC_BUILD)/,libtcc1.o va_list.o alloca86_64.o)
TCC_CFLAGS := -std=gnu11 -O2 -ffreestanding -fno-builtin -fno-stack-protector \
	-fno-pie -mno-red-zone -nostdinc -Isrc/build/musl/sysroot/include \
	-isystem $(shell $(CC) -print-file-name=include)

$(TCC_BUILD)/tcc: $(wildcard $(TCC_SOURCE)/*.[ch] $(TCC_SOURCE)/*.def) \
		$(TCC_PORT)/config.h $(TCC_HEADERS) $(LIBC_ARCHIVE) \
		$(LIBC_BUILD_DIR)/crt1.o src/user/c_linker.ld src/user/pkg/Makefile
	mkdir -p $(@D)
	$(CC) $(TCC_CFLAGS) -I$(TCC_PORT) \
		-nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o \
		$(TCC_SOURCE)/tcc.c $(LIBC_ARCHIVE) -lgcc -o $@

$(TCC_BUILD)/%.o: $(TCC_SOURCE)/lib/%.c src/user/pkg/Makefile
	mkdir -p $(@D)
	$(CC) $(TCC_CFLAGS) -c $< -o $@

$(TCC_BUILD)/alloca86_64.o: $(TCC_SOURCE)/lib/alloca86_64.S
	mkdir -p $(@D)
	$(CC) $(USER_ASFLAGS) -c $< -o $@

$(TCC_BUILD)/libtcc1.a: $(TCC_RUNTIME)
	$(AR) rcs $@ $^

src/tools/pkg/repo/_pkges/tcc-0.9.27.spkg: $(TCC_BUILD)/tcc $(TCC_BUILD)/libtcc1.a \
		$(TCC_BUILTIN_HEADERS) $(TCC_PORT)/include/stdint.h $(TCC_HEADERS) src/include/abi/disk.h \
		$(TCC_SOURCE)/COPYING $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(TCC_STAGE)
	install -D -m 755 $(TCC_BUILD)/tcc $(TCC_STAGE)/usr/bin/tcc
	install -D -m 644 $(LIBC_ARCHIVE) $(TCC_STAGE)/usr/lib/tcc/lib/libc.a
	install -D -m 644 $(TCC_BUILD)/libtcc1.a $(TCC_STAGE)/usr/lib/tcc/lib/libtcc1.a
	install -D -m 644 $(LIBC_BUILD_DIR)/crt1.o $(TCC_STAGE)/usr/lib/tcc/lib/crt0.o
	install -D -m 644 src/include/abi/disk.h $(TCC_STAGE)/usr/lib/tcc/include/abi/disk.h
	cp -R src/build/musl/sysroot/include/. $(TCC_STAGE)/usr/lib/tcc/include/
	install -m 644 $(TCC_BUILTIN_HEADERS) $(TCC_PORT)/include/stdint.h $(TCC_STAGE)/usr/lib/tcc/include/
	install -D -m 644 $(TCC_SOURCE)/COPYING $(TCC_STAGE)/usr/share/licenses/tcc/COPYING
	$(BUILD_DIR)/pkg/pkg-build tcc 0.9.27 $(TCC_STAGE) $@ 'Tiny C Compiler for OpenSillicon'

NETSURF_RESOURCES := adblock.css credits.html default.css internal.css \
	licence.html netsurf.png quirks.css welcome.html Messages
$(BUILD_DIR)/pkg/netsurf-stage.ready: $(BUILD_DIR)/netsurf/.ready \
		src/tools/pkg/repo/_src/netsurf/opensillicon/Choices \
		src/tools/pkg/repo/_src/netsurf/netsurf/COPYING
	rm -rf $(NETSURF_STAGE)
	mkdir -p $(NETSURF_STAGE)/usr/bin $(NETSURF_STAGE)/usr/etc/netsurf \
		$(NETSURF_STAGE)/usr/share/netsurf
	cp $(BUILD_DIR)/netsurf/netsurf $(NETSURF_STAGE)/usr/bin/netsurf
	cp src/tools/pkg/repo/_src/netsurf/opensillicon/Choices $(NETSURF_STAGE)/usr/etc/netsurf/Choices
	for resource in $(NETSURF_RESOURCES); do cp $(BUILD_DIR)/netsurf/resources/$$resource $(NETSURF_STAGE)/usr/share/netsurf/$$resource; done
	cp src/tools/pkg/repo/_src/netsurf/netsurf/COPYING $(NETSURF_STAGE)/usr/share/netsurf/COPYING
	touch $@

src/tools/pkg/repo/_pkges/netsurf-1.0.0.spkg: $(BUILD_DIR)/pkg/netsurf-stage.ready $(BUILD_DIR)/pkg/pkg-build
	$(BUILD_DIR)/pkg/pkg-build netsurf 1.0.0 $(NETSURF_STAGE) $@ 'NetSurf web browser for X11'

$(BUILD_DIR)/pkg/doom-stage.ready: $(BUILD_DIR)/doom/doom \
		src/tools/pkg/repo/_src/doom/doom1.wad
	rm -rf $(DOOM_STAGE)
	mkdir -p $(DOOM_STAGE)/usr/bin $(DOOM_STAGE)/usr/share/doom
	cp $(BUILD_DIR)/doom/doom $(DOOM_STAGE)/usr/bin/doom
	cp src/tools/pkg/repo/_src/doom/doom1.wad $(DOOM_STAGE)/usr/share/doom/doom.wad
	touch $@

src/tools/pkg/repo/_pkges/doom-1.0.0.spkg: $(BUILD_DIR)/pkg/doom-stage.ready $(BUILD_DIR)/pkg/pkg-build
	$(BUILD_DIR)/pkg/pkg-build doom 1.0.0 $(DOOM_STAGE) $@ 'Doom with shareware game data'

-include $(PKG_OBJECTS:.o=.d)

XMMS_DIR := src/tools/pkg/repo/_src/xmms
XMMS_BUILD := $(BUILD_DIR)/xmms
XMMS_STAGE := $(XMMS_BUILD)/stage
XMMS_SOURCES := $(shell find $(XMMS_DIR) -type f)

# The release includes these manuals. Avoid make's implicit makeinfo rule.
$(filter %.info,$(XMMS_SOURCES)): ;

$(XMMS_BUILD)/xmms: $(XMMS_SOURCES) $(LIBC_ARCHIVE) $(LIBZ_ARCHIVE) \
		$(BUILD_DIR)/x11/.apps-ready $(LIBC_BUILD_DIR)/crt1.o src/user/c_linker.ld
	python3 $(XMMS_DIR)/opensillicon/build.py

$(XMMS_BUILD)/sources.tar.gz: $(XMMS_SOURCES)
	mkdir -p $(@D)
	tar -czf $@ -C $(dir $(XMMS_DIR)) xmms

src/tools/pkg/repo/_pkges/xmms-1.2.11.spkg: $(XMMS_BUILD)/xmms \
		$(XMMS_BUILD)/sources.tar.gz $(BUILD_DIR)/pkg/pkg-build
	install -D -m 755 $< $(XMMS_STAGE)/usr/bin/xmms
	strip --strip-debug $(XMMS_STAGE)/usr/bin/xmms
	install -D -m 644 $(XMMS_DIR)/README.md $(XMMS_STAGE)/usr/share/doc/xmms/README.md
	install -D -m 644 $(XMMS_DIR)/upstream/COPYING $(XMMS_STAGE)/usr/share/licenses/xmms/COPYING
	install -D -m 644 $(XMMS_DIR)/deps/glib-1.2.10/COPYING $(XMMS_STAGE)/usr/share/licenses/xmms/GLib.COPYING
	install -D -m 644 $(XMMS_DIR)/deps/gtk+-1.2.10/COPYING $(XMMS_STAGE)/usr/share/licenses/xmms/GTK.COPYING
	install -D -m 644 src/tools/pkg/repo/_src/twm/deps/libX11/COPYING $(XMMS_STAGE)/usr/share/licenses/xmms/libX11.COPYING
	install -D -m 644 src/tools/pkg/repo/_src/twm/deps/libXext/COPYING $(XMMS_STAGE)/usr/share/licenses/xmms/libXext.COPYING
	install -D -m 644 src/tools/pkg/repo/_src/twm/deps/libXau/COPYING $(XMMS_STAGE)/usr/share/licenses/xmms/libXau.COPYING
	install -D -m 644 src/tools/pkg/repo/_src/twm/deps/libxcb/COPYING $(XMMS_STAGE)/usr/share/licenses/xmms/libxcb.COPYING
	install -D -m 644 src/tools/pkg/repo/_src/twm/deps/libz/LICENSE $(XMMS_STAGE)/usr/share/licenses/xmms/libz.LICENSE
	install -D -m 644 $(XMMS_BUILD)/sources.tar.gz $(XMMS_STAGE)/usr/share/doc/xmms/sources.tar.gz
	$(BUILD_DIR)/pkg/pkg-build xmms 1.2.11 $(XMMS_STAGE) $@ 'XMMS music player with native HDA output and WAV/MP3 decoders'

.PHONY: check-pkg
check-pkg:
	python3 src/tools/checks/pkg.py
GARCON_ARCHIVE := $(BUILD_DIR)/garcon/lib/libgarcon-1.a
EXO_ARCHIVE := $(BUILD_DIR)/exo/lib/libexo-2.a
DISPLAY_INFO_READY := $(BUILD_DIR)/libdisplay-info/.ready
XFCE_WINDOWING_READY := $(BUILD_DIR)/libxfce4windowing/.ready
XFCE_PANEL_BINARY := $(BUILD_DIR)/xfce4-panel/xfce4-panel
.PHONY: garcon exo libdisplay-info libxfce4windowing xfce4-panel
garcon: $(GARCON_ARCHIVE)
exo: $(EXO_ARCHIVE)
libdisplay-info: $(DISPLAY_INFO_READY)
libxfce4windowing: $(XFCE_WINDOWING_READY)
xfce4-panel: $(XFCE_PANEL_BINARY)
$(GARCON_ARCHIVE): src/tools/builders/build_garcon.sh src/tools/builders/meson_cross.py $(LIBXFCE4UI_ARCHIVE)
	sh src/tools/builders/build_garcon.sh
$(EXO_ARCHIVE): src/tools/builders/build_exo.sh src/tools/builders/meson_cross.py $(LIBXFCE4UI_ARCHIVE)
	sh src/tools/builders/build_exo.sh
$(DISPLAY_INFO_READY): src/tools/builders/build_libdisplay_info.sh src/tools/builders/meson_cross.py $(LIBC_ARCHIVE)
	sh src/tools/builders/build_libdisplay_info.sh
$(XFCE_WINDOWING_READY): src/tools/builders/build_libxfce4windowing.sh src/tools/builders/build_xfce_dev_tools.sh src/tools/builders/meson_cross.py $(DISPLAY_INFO_READY) $(WNCK_READY) $(XRANDR_ARCHIVE)
	sh src/tools/builders/build_libxfce4windowing.sh
$(XFCE_PANEL_BINARY): src/tools/builders/build_xfce4_panel.sh src/tools/builders/xfce_panel_static.py src/tools/builders/patches/xfce4-panel-opensillicon-static.patch $(GARCON_ARCHIVE) $(EXO_ARCHIVE) $(XFCE_WINDOWING_READY) $(LIBC_ARCHIVE)
	sh src/tools/builders/build_xfce4_panel.sh

XFCE_PANEL_SMOKE_STAGE := $(BUILD_DIR)/xfce4-panel/smoke-stage
.PHONY: xfce4-panel-smoke-package xfce4-panel-system-check
xfce4-panel-smoke-package: $(XFCE_PANEL_BINARY) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(XFCE_PANEL_SMOKE_STAGE)
	mkdir -p $(XFCE_PANEL_SMOKE_STAGE)/usr/bin $(XFCE_PANEL_SMOKE_STAGE)/usr/share/xfce4 \
		$(XFCE_PANEL_SMOKE_STAGE)/usr/etc/xdg/xfce4/xfconf/xfce-perchannel-xml \
		$(XFCE_PANEL_SMOKE_STAGE)/usr/etc/xdg/menus $(XFCE_PANEL_SMOKE_STAGE)/usr/share/xfce4-panel-smoke
	cp $(XFCE_PANEL_BINARY) $(XFCE_PANEL_SMOKE_STAGE)/usr/bin/xfce4-panel
	strip --strip-debug $(XFCE_PANEL_SMOKE_STAGE)/usr/bin/xfce4-panel
	cp -R src/build/xfce4-panel/stage/usr/share/xfce4/panel $(XFCE_PANEL_SMOKE_STAGE)/usr/share/xfce4/
	cp src/build/garcon/stage/usr/etc/xdg/menus/xfce-applications.menu $(XFCE_PANEL_SMOKE_STAGE)/usr/etc/xdg/menus/
	cp src/tools/builders/xfce-panel-default.xml $(XFCE_PANEL_SMOKE_STAGE)/usr/etc/xdg/xfce4/xfconf/xfce-perchannel-xml/xfce4-panel.xml
	cp src/build/xfce4-panel/source/COPYING $(XFCE_PANEL_SMOKE_STAGE)/usr/share/xfce4-panel-smoke/
	$(BUILD_DIR)/pkg/pkg-build xfce4-panel-smoke 4.20.0 $(XFCE_PANEL_SMOKE_STAGE) \
		src/tools/pkg/repo/_pkges/xfce4-panel-smoke-4.20.0.spkg 'Static XFCE panel with builtin plugins guest check'
xfce4-panel-system-check: xfce-ui-smoke-package xfwm4-smoke-package xfce4-panel-smoke-package $(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/xfce4-panel-test-tls
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/xfce4-panel-test-tls/server.key -out $(BUILD_DIR)/xfce4-panel-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) live-iso PKG_CA_CERT=$(BUILD_DIR)/xfce4-panel-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py --library xfce4-panel

LIBYAML_READY := $(BUILD_DIR)/libyaml/.ready
ICEAUTH_BINARY := $(BUILD_DIR)/iceauth/iceauth
XFCE_SESSION_BINARY := $(BUILD_DIR)/xfce4-session/xfce4-session
XFSETTINGS_BINARY := $(BUILD_DIR)/xfce4-settings/xfsettingsd
XFDESKTOP_BINARY := $(BUILD_DIR)/xfdesktop/xfdesktop
THUNAR_BINARY := $(BUILD_DIR)/thunar/Thunar
.PHONY: xfce-packages
xfce-packages: $(XFCE_SESSION_BINARY) $(XFSETTINGS_BINARY) $(XFDESKTOP_BINARY) $(THUNAR_BINARY) \
		$(XFWM4_BINARY) $(XFCE_PANEL_BINARY) $(DBUS_READY) $(LIBC_ARCHIVE) \
		$(BUILD_DIR)/pkg/pkg-build $(XFCE_TWM_PACKAGE)
	python3 src/tools/builders/package_xfce.py

.PHONY: libyaml iceauth xfce4-session xfce4-settings xfdesktop thunar xfce-session-smoke-package xfce-session-system-check
libyaml: $(LIBYAML_READY)
iceauth: $(ICEAUTH_BINARY)
xfce4-session: $(XFCE_SESSION_BINARY)
xfce4-settings: $(XFSETTINGS_BINARY)
xfdesktop: $(XFDESKTOP_BINARY)
thunar: $(THUNAR_BINARY)
$(LIBYAML_READY): src/tools/builders/build_libyaml.sh $(LIBC_ARCHIVE)
	sh src/tools/builders/build_libyaml.sh
$(ICEAUTH_BINARY): src/tools/builders/build_iceauth.sh $(BUILD_DIR)/x11/.apps-ready $(LIBC_ARCHIVE)
	sh src/tools/builders/build_iceauth.sh
$(XFCE_SESSION_BINARY): src/tools/builders/build_xfce4_session.sh $(LIBXFCE4UI_ARCHIVE) $(XFCE_WINDOWING_READY) $(ICEAUTH_BINARY) $(LIBC_ARCHIVE)
	sh src/tools/builders/build_xfce4_session.sh
$(XFSETTINGS_BINARY): src/tools/builders/build_xfce4_settings.sh src/tools/builders/patches/xfce4-settings-numlock-without-xkb.patch \
		src/tools/builders/patches/xfce4-settings-mouse-without-xinput.patch \
		$(LIBXFCE4UI_ARCHIVE) $(GARCON_ARCHIVE) $(EXO_ARCHIVE) $(LIBC_ARCHIVE)
	sh src/tools/builders/build_xfce4_settings.sh
$(XFDESKTOP_BINARY): src/tools/builders/build_xfdesktop.sh src/tools/builders/patches/xfdesktop-backdrop-lifetime.patch \
		src/tools/builders/patches/xfdesktop-desktop-directory.patch src/tools/builders/patches/xfdesktop-optional-directory-monitors.patch \
		$(LIBXFCE4UI_ARCHIVE) $(GARCON_ARCHIVE) $(EXO_ARCHIVE) $(XFCE_WINDOWING_READY) $(LIBYAML_READY) $(LIBC_ARCHIVE)
	sh src/tools/builders/build_xfdesktop.sh
$(THUNAR_BINARY): src/tools/builders/build_thunar.sh src/tools/builders/thunar_static.py src/tools/builders/patches/thunar-opensillicon-static.patch $(LIBXFCE4UI_ARCHIVE) $(EXO_ARCHIVE) $(LIBC_ARCHIVE)
	sh src/tools/builders/build_thunar.sh
xfce-session-system-check: xfce-packages xfce-session-smoke-package $(BUILD_DIR)/pkg/pkg-server
	mkdir -p $(BUILD_DIR)/xfce-session-test-tls $(BUILD_DIR)/xfce-session-system-check
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 \
		-subj '/CN=10.15.3.2' -addext 'subjectAltName=IP:10.15.3.2' \
		-keyout $(BUILD_DIR)/xfce-session-test-tls/server.key -out $(BUILD_DIR)/xfce-session-test-tls/ca.pem
	PATH='$(CURDIR)/src/build/host-tools/bin':$$PATH \
		$(MAKE) iso root ROOT_IMAGE=$(BUILD_DIR)/xfce-session-system-check/installed-root.img \
		ROOT_RESERVE_MIB=512 ROOT_INODES=2048 PKG_CA_CERT=$(BUILD_DIR)/xfce-session-test-tls/ca.pem
	OVMF_CODE='$(OVMF_CODE)' QEMU='$(QEMU)' \
		python3 src/user/tests/static-library-system-check.py --library xfce-session \
		--root-image $(BUILD_DIR)/xfce-session-system-check/installed-root.img

XFDESKTOP_RENDER_CHECK := $(BUILD_DIR)/xfdesktop/xfdesktop-render-check.elf
$(BUILD_DIR)/xfdesktop/xfdesktop-render-check.o: src/user/tests/xfdesktop-render-check.c $(XFDESKTOP_BINARY)
	$(CC) $(LIBC_CFLAGS) -Isrc/build/xfdesktop/source/src -Isrc/build/xfdesktop/source/common \
		$$(PKG_CONFIG_LIBDIR=$(abspath $(BUILD_DIR)/xfdesktop/pkgconfig) pkg-config --cflags libxfce4windowing-0 libxfce4ui-2 libxfconf-0) -c $< -o $@
$(XFDESKTOP_RENDER_CHECK): $(BUILD_DIR)/xfdesktop/xfdesktop-render-check.o $(XFDESKTOP_BINARY) $(LIBC_ARCHIVE)
	$(CC) -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--strip-debug -Wl,-z,noexecstack \
		-Wl,-T,src/user/c_linker.ld $(LIBC_BUILD_DIR)/crt1.o $< \
		src/build/xfdesktop/build/src/xfdesktop-xfdesktop-backdrop-renderer.o \
		-L$(LIBC_BUILD_DIR) -Wl,--start-group src/build/xfdesktop/build/common/.libs/libxfdesktop.a \
		$$(PKG_CONFIG_LIBDIR=$(abspath $(BUILD_DIR)/xfdesktop/pkgconfig) pkg-config --libs --static libxfce4windowing-0 libxfce4ui-2 libxfconf-0) \
		$(LIBC_ARCHIVE) -Wl,--end-group -lgcc -o $@
XFCE_SESSION_CHECK_STAGE := $(BUILD_DIR)/xfce4-session/smoke-stage
xfce-session-smoke-package: $(XFCE_UI_SMOKE) $(XFDESKTOP_RENDER_CHECK) $(BUILD_DIR)/pkg/pkg-build
	rm -rf $(XFCE_SESSION_CHECK_STAGE)
	mkdir -p $(XFCE_SESSION_CHECK_STAGE)/usr/bin $(XFCE_PACKAGE_REPO)
	cp $(XFCE_UI_SMOKE) $(XFCE_SESSION_CHECK_STAGE)/usr/bin/xfce-ui-smoke
	cp $(XFDESKTOP_RENDER_CHECK) $(XFCE_SESSION_CHECK_STAGE)/usr/bin/xfdesktop-render-check
	$(BUILD_DIR)/pkg/pkg-build xfce-session-smoke 4.20.0 $(XFCE_SESSION_CHECK_STAGE) \
		$(XFCE_PACKAGE_REPO)/xfce-session-smoke-4.20.0.spkg 'Native XFCE session guest check'
