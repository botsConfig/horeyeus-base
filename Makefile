UNAME_S  := $(shell uname -s)
CXX      := g++
CXXFLAGS := -std=c++20 -O2 -pthread -Wall -Wextra -Wno-unused-parameter
PREFIX   ?= $(HOME)/.local
VERSION  ?= 1.0.0

CORE_OBJS := \
  build/bookmarks.o \
  build/privacy_manager.o

ifeq ($(UNAME_S),Darwin)
  CXX       := clang++
  UI_OBJ    := build/browser_ui_macos.o
  LIBS      := -framework Cocoa -framework WebKit
  TEST_LIBS :=
  PLATFORM  := macos-$(shell uname -m)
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
      /usr/lib64/libsoup-3.0.so.0 \
      /usr/lib64/libgio-2.0.so.0 \
      /usr/lib64/libgobject-2.0.so.0 \
      /usr/lib64/libglib-2.0.so.0
  endif
  TEST_LIBS := $(LIBS)
  PLATFORM  := linux-$(shell uname -m)
endif

BROWSER_OBJS := $(CORE_OBJS) $(UI_OBJ) build/main.o
TARGET       := prowseir-base
LAUNCHER_TARGET := prowseir-launcher
TEST_TARGET  := build/test_suite

.PHONY: all test install uninstall package clean

all: $(TARGET) $(LAUNCHER_TARGET)

build/%.o: src/%.cpp src/*.hpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/browser_ui_macos.o: src/browser_ui_macos.mm src/*.hpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -ObjC++ -fobjc-arc -c $< -o $@

$(TARGET): $(BROWSER_OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(BROWSER_OBJS) $(LIBS)

$(LAUNCHER_TARGET): src/launcher.cpp src/updater.hpp src/config.hpp src/platform.hpp
	$(CXX) $(CXXFLAGS) src/launcher.cpp -o $@

test: $(TEST_TARGET)
	./$(TEST_TARGET)

$(TEST_TARGET): $(CORE_OBJS) tests/test_suite.cpp src/*.hpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ $(CORE_OBJS) tests/test_suite.cpp $(TEST_LIBS)

package: $(TARGET) $(LAUNCHER_TARGET)
	@mkdir -p dist/prowseir-base-$(PLATFORM)/assets
	cp $(TARGET) $(LAUNCHER_TARGET) dist/prowseir-base-$(PLATFORM)/
	cp -r assets/* dist/prowseir-base-$(PLATFORM)/assets/
	cp README.md LICENSE dist/prowseir-base-$(PLATFORM)/
	tar -czf dist/prowseir-base-$(VERSION)-$(PLATFORM).tar.gz -C dist prowseir-base-$(PLATFORM)
	@echo "Packaged dist/prowseir-base-$(VERSION)-$(PLATFORM).tar.gz"

install: $(TARGET) $(LAUNCHER_TARGET)
	install -Dm755 $(TARGET) $(PREFIX)/bin/$(TARGET)
	install -Dm755 $(LAUNCHER_TARGET) $(PREFIX)/bin/$(LAUNCHER_TARGET)
	install -Dm644 assets/prowseir-base.desktop $(PREFIX)/share/applications/prowseir-base.desktop
	install -Dm644 assets/horeyeus-mark.svg $(PREFIX)/share/icons/hicolor/scalable/apps/prowseir-base.svg
	@for sz in 48 64 128 256; do \
	  if [ -f assets/prowseir-$${sz}.png ]; then \
	    install -Dm644 assets/prowseir-$${sz}.png $(PREFIX)/share/icons/hicolor/$${sz}x$${sz}/apps/prowseir-base.png; \
	  fi; \
	done
	-update-desktop-database $(PREFIX)/share/applications 2>/dev/null || true
	-gtk-update-icon-cache -f -t $(PREFIX)/share/icons/hicolor 2>/dev/null || true

uninstall:
	rm -f $(PREFIX)/bin/$(TARGET)
	rm -f $(PREFIX)/bin/$(LAUNCHER_TARGET)
	rm -f $(PREFIX)/share/applications/prowseir-base.desktop
	rm -f $(PREFIX)/share/icons/hicolor/scalable/apps/prowseir-base.svg
	rm -f $(PREFIX)/share/icons/hicolor/48x48/apps/prowseir-base.png
	rm -f $(PREFIX)/share/icons/hicolor/64x64/apps/prowseir-base.png
	rm -f $(PREFIX)/share/icons/hicolor/128x128/apps/prowseir-base.png
	rm -f $(PREFIX)/share/icons/hicolor/256x256/apps/prowseir-base.png
	-update-desktop-database $(PREFIX)/share/applications 2>/dev/null || true
	-gtk-update-icon-cache -f -t $(PREFIX)/share/icons/hicolor 2>/dev/null || true

clean:
	rm -rf $(TARGET) $(LAUNCHER_TARGET) build dist
