UNAME_S  := $(shell uname -s)
CXX      := g++
CXXFLAGS := -std=c++20 -O2 -pthread -Wall -Wextra -Wno-unused-parameter
LAUNCHER_CXXFLAGS :=
PREFIX   ?= $(HOME)/.local
VERSION  ?= 2.8.0

CORE_OBJS := \
  build/bookmarks.o \
  build/privacy_manager.o

ifeq ($(UNAME_S),Darwin)
  CXX       := clang++
  UI_OBJ    := build/browser_ui_macos.o
  # HOR EYE US Passkeys: Security (keychain / Secure Enclave) + LocalAuthentication (Touch ID / password).
  LIBS      := -framework Cocoa -framework WebKit -framework QuartzCore -framework Security -framework LocalAuthentication
  TEST_LIBS :=
  PLATFORM  := macos-$(shell uname -m)
  LAUNCHER_OBJ := build/launcher.o build/launcher_ui_macos.o
  LAUNCHER_LIBS := -framework Cocoa
else
  UI_OBJ   := build/browser_ui.o
  HAVE_PKG := $(shell pkg-config --exists webkit2gtk-4.1 gtk+-3.0 2>/dev/null && echo yes || echo no)
  ifeq ($(HAVE_PKG),yes)
    LIBS := $(shell pkg-config --libs webkit2gtk-4.1 gtk+-3.0 libsoup-3.0 gdk-pixbuf-2.0)
  else
    LIBS := \
      /usr/lib64/libwebkit2gtk-4.1.so.0 \
      /usr/lib64/libjavascriptcoregtk-4.1.so.0 \
      /usr/lib64/libgtk-3.so.0 \
      /usr/lib64/libgdk-3.so.0 \
      /usr/lib64/libgdk_pixbuf-2.0.so.0 \
      /usr/lib64/libcairo.so.2 \
      /usr/lib64/libsoup-3.0.so.0 \
      /usr/lib64/libgio-2.0.so.0 \
      /usr/lib64/libgobject-2.0.so.0 \
      /usr/lib64/libglib-2.0.so.0
  endif
  # HOR EYE US Passkeys: OpenSSL 3 libcrypto (EVP) + dlsym for the WebKitGTK >= 2.40 reply API.
  HAVE_CRYPTO_PKG := $(shell pkg-config --exists libcrypto 2>/dev/null && echo yes || echo no)
  ifeq ($(HAVE_CRYPTO_PKG),yes)
    CXXFLAGS += $(shell pkg-config --cflags libcrypto)
    LIBS     += $(shell pkg-config --libs libcrypto)
  else
    LIBS     += -lcrypto
  endif
  LIBS      += -ldl
  TEST_LIBS := $(LIBS)
  PLATFORM  := linux-$(shell uname -m)
  LAUNCHER_GTK_CFLAGS := $(shell pkg-config --cflags gtk+-3.0 2>/dev/null)
  LAUNCHER_GTK_LIBS := $(shell pkg-config --libs gtk+-3.0 2>/dev/null)
  ifneq ($(strip $(LAUNCHER_GTK_LIBS)),)
    LAUNCHER_CXXFLAGS := $(LAUNCHER_GTK_CFLAGS) -DPEROW_LAUNCHER_GTK=1
  endif
  LAUNCHER_OBJ := build/launcher.o
  LAUNCHER_LIBS := $(LAUNCHER_GTK_LIBS)
endif

BROWSER_OBJS := $(CORE_OBJS) $(UI_OBJ) build/main.o
TARGET       := perow
LAUNCHER_TARGET := perow-launcher
TEST_TARGET  := build/test_suite

.PHONY: all test test-package install uninstall package clean go-runtime go-udp legend legend-check

all: $(TARGET) $(LAUNCHER_TARGET)

build/%.o: src/%.cpp src/*.hpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/browser_ui_macos.o: src/browser_ui_macos.mm src/*.hpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -ObjC++ -fobjc-arc -c $< -o $@

$(TARGET): $(BROWSER_OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(BROWSER_OBJS) $(LIBS)

build/launcher.o: src/launcher.cpp src/*.hpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(LAUNCHER_CXXFLAGS) -c $< -o $@

build/launcher_ui_macos.o: src/launcher_ui_macos.mm src/launcher_ui.hpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -ObjC++ -fobjc-arc -c $< -o $@

$(LAUNCHER_TARGET): $(LAUNCHER_OBJ) src/launcher_ui.hpp src/updater.hpp src/config.hpp src/platform.hpp
	$(CXX) $(CXXFLAGS) $(LAUNCHER_CXXFLAGS) -o $@ $(LAUNCHER_OBJ) $(LAUNCHER_LIBS)

# Optional Go parts, `make` alone needs no Go: the interpreter for text/go pages and the goudp:// helper.
GOENV := GOPROXY=off GOTOOLCHAIN=local

go-runtime: build/goruntime.wasm

build/goruntime.wasm: goweb/runtime/*.go goweb/runtime/go.mod goweb/runtime/go.sum
	@mkdir -p build
	cd goweb/runtime && $(GOENV) GOOS=js GOARCH=wasm go build -buildvcs=false -trimpath -ldflags="-s -w" -o $(CURDIR)/$@ .

build/horeyeus-udp: $(shell find goweb/udpchat -name '*.go' -o -name go.mod -o -name go.sum)
	@mkdir -p build
	cd goweb/udpchat && $(GOENV) CGO_ENABLED=0 go build -buildvcs=false -trimpath -ldflags="-s -w" -o $(CURDIR)/$@ ./cmd/horeyeus-udp

# chatd + app.wasm: "Run a server on this PC" in the Driftline panel.
build/chatd: $(shell find goweb/udpchat -name '*.go' -o -name go.mod -o -name go.sum)
	@mkdir -p build
	cd goweb/udpchat && $(GOENV) CGO_ENABLED=0 go build -buildvcs=false -trimpath -ldflags="-s -w" -o $(CURDIR)/$@ ./cmd/chatd

build/app.wasm: $(shell find goweb/udpchat -name '*.go' -o -name go.mod -o -name go.sum)
	@mkdir -p build
	cd goweb/udpchat && $(GOENV) GOOS=js GOARCH=wasm go build -buildvcs=false -trimpath -ldflags="-s -w" -o $(CURDIR)/$@ ./cmd/app

go-udp: build/horeyeus-udp build/chatd build/app.wasm

test: $(TEST_TARGET)
	./$(TEST_TARGET)

$(TEST_TARGET): $(CORE_OBJS) tests/test_suite.cpp src/*.hpp tests/*.inc
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ $(CORE_OBJS) tests/test_suite.cpp $(TEST_LIBS)

# Code legend (needs GHC, not part of `all` or `test`): build/legend prints where every file, section,
# function and type is and what it does. `make legend-check` fails when code and descriptions disagree.
LEGEND_SRC := $(wildcard scripts/legend/*.hs scripts/legend/Descriptions/*.hs)

legend: build/legend

build/legend: $(LEGEND_SRC)
	@mkdir -p build/legend-obj
	ghc -O1 -v0 -iscripts/legend -outputdir build/legend-obj -o $@ scripts/legend/Legend.hs

legend-check: build/legend
	./build/legend check

# The Linux package carries the Go parts next to the binary, where the browser looks for them.
ifneq ($(UNAME_S),Darwin)
  PACKAGE_GO := build/goruntime.wasm build/horeyeus-udp build/chatd build/app.wasm
endif
PACKAGE_FILE = dist/perow-$(PLATFORM).tar.gz

package: $(TARGET) $(LAUNCHER_TARGET) $(PACKAGE_GO)
	@mkdir -p dist/perow-$(PLATFORM)/assets
	cp $(TARGET) $(LAUNCHER_TARGET) $(PACKAGE_GO) dist/perow-$(PLATFORM)/
# Copies installed from an earlier release look for the old program names inside an update package. Hard links, not
# symbolic ones: the install script takes regular files only.
	ln -f dist/perow-$(PLATFORM)/$(TARGET) dist/perow-$(PLATFORM)/horeyeus-base
	ln -f dist/perow-$(PLATFORM)/$(LAUNCHER_TARGET) dist/perow-$(PLATFORM)/horeyeus-launcher
	cp -r assets/* dist/perow-$(PLATFORM)/assets/
	cp README.md LICENSE dist/perow-$(PLATFORM)/
	tar -czf $(PACKAGE_FILE) -C dist perow-$(PLATFORM)
	@echo "Packaged $(PACKAGE_FILE)"

# Applies the built package the way an installed launcher does.
test-package: package $(TEST_TARGET)
	HOREYEUS_TEST_PACKAGE=$(CURDIR)/$(PACKAGE_FILE) ./$(TEST_TARGET)

# What an install under the earlier names put there. Single files only: share/horeyeus-base is also the old profile
# folder, which stays.
OLD_INSTALL = $(PREFIX)/bin/horeyeus-base $(PREFIX)/bin/horeyeus-launcher \
  $(PREFIX)/share/applications/horeyeus-base.desktop $(PREFIX)/share/icons/hicolor/scalable/apps/horeyeus-base.svg \
  $(foreach sz,48 64 128 256,$(PREFIX)/share/icons/hicolor/$(sz)x$(sz)/apps/horeyeus-base.png) \
  $(addprefix $(PREFIX)/share/horeyeus-base/,goruntime.wasm horeyeus-udp chatd app.wasm)

install: $(TARGET) $(LAUNCHER_TARGET)
	install -Dm755 $(TARGET) $(PREFIX)/bin/$(TARGET)
	install -Dm755 $(LAUNCHER_TARGET) $(PREFIX)/bin/$(LAUNCHER_TARGET)
	if [ -f build/goruntime.wasm ]; then install -Dm644 build/goruntime.wasm $(PREFIX)/share/perow/goruntime.wasm; fi
	if [ -f build/horeyeus-udp ]; then install -Dm755 build/horeyeus-udp $(PREFIX)/share/perow/horeyeus-udp; fi
	if [ -f build/chatd ]; then install -Dm755 build/chatd $(PREFIX)/share/perow/chatd; fi
	if [ -f build/app.wasm ]; then install -Dm644 build/app.wasm $(PREFIX)/share/perow/app.wasm; fi
	for f in assets/icons/*.svg; do install -Dm644 $$f $(PREFIX)/share/perow/icons/$$(basename $$f); done
	install -Dm644 assets/perow.desktop $(PREFIX)/share/applications/perow.desktop
	-if [ "$$(xdg-settings get default-web-browser 2>/dev/null)" = horeyeus-base.desktop ]; then xdg-settings set default-web-browser perow.desktop; fi
	rm -f $(OLD_INSTALL)
	install -Dm644 assets/perow-mark.svg $(PREFIX)/share/icons/hicolor/scalable/apps/perow.svg
	@for sz in 48 64 128 256; do \
	  if [ -f assets/perow-$${sz}.png ]; then \
	    install -Dm644 assets/perow-$${sz}.png $(PREFIX)/share/icons/hicolor/$${sz}x$${sz}/apps/perow.png; \
	  fi; \
	done
	-update-desktop-database $(PREFIX)/share/applications 2>/dev/null || true
	-gtk-update-icon-cache -f -t $(PREFIX)/share/icons/hicolor 2>/dev/null || true

uninstall:
	rm -f $(OLD_INSTALL)
	rm -f $(PREFIX)/bin/$(TARGET)
	rm -f $(PREFIX)/bin/$(LAUNCHER_TARGET)
	rm -f $(PREFIX)/share/perow/goruntime.wasm $(PREFIX)/share/perow/horeyeus-udp $(PREFIX)/share/perow/chatd $(PREFIX)/share/perow/app.wasm
	rm -f $(PREFIX)/share/applications/perow.desktop
	rm -f $(PREFIX)/share/icons/hicolor/scalable/apps/perow.svg
	rm -f $(PREFIX)/share/icons/hicolor/48x48/apps/perow.png
	rm -f $(PREFIX)/share/icons/hicolor/64x64/apps/perow.png
	rm -f $(PREFIX)/share/icons/hicolor/128x128/apps/perow.png
	rm -f $(PREFIX)/share/icons/hicolor/256x256/apps/perow.png
	-update-desktop-database $(PREFIX)/share/applications 2>/dev/null || true
	-gtk-update-icon-cache -f -t $(PREFIX)/share/icons/hicolor 2>/dev/null || true

clean:
	rm -rf $(TARGET) $(LAUNCHER_TARGET) build dist
