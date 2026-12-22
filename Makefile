BIN = ./bin/game
INCLUDES = -I./src -I./src/libsys

CFLAGS_COMMON = -std=c99 -Wall -Wno-missing-braces -g -DDEBUG -DMEM_DEBUG -O3
CFLAGS = $(CFLAGS_COMMON)

BASE_SRCS = src/libsys/*.c \
			src/libsys/audio/*.c \
			src/libsys/graphics/*.c \
			src/*.c \
			src/levels/*.c \
			src/menu/*.c

# PLATFORM defaults to the host; `make PLATFORM=windows` cross-compiles with mingw.
UNAME := $(shell uname)
ifeq ($(UNAME),Darwin)
	PLATFORM ?= macos
else ifeq ($(UNAME),Linux)
	PLATFORM ?= linux
else
	PLATFORM ?= windows
endif

# AVX2 only exists on x86-64 (Apple Silicon and other arm64 hosts skip it).
ifeq ($(shell uname -m),x86_64)
	ARCH_FLAGS = -mavx2
endif

TARGET = dke

ifeq ($(PLATFORM),macos)
	CC ?= clang
	CFLAGS += -DPLATFORM_MACOS $(ARCH_FLAGS)
	LDFLAGS = -framework Cocoa -framework AudioToolbox -framework GameController
	SRCS = src/libsys/platforms/macos.m $(BASE_SRCS)
endif
ifeq ($(PLATFORM),linux)
	CC = clang
	CFLAGS += -DPLATFORM_LINUX -D_DEFAULT_SOURCE $(ARCH_FLAGS)
	LDFLAGS = -lX11 -lpthread -lm -ldl -Wl,--wrap=fopen,--wrap=stat,--wrap=access,--wrap=opendir
	SRCS = src/libsys/platforms/linux.c $(BASE_SRCS)
endif
ifeq ($(PLATFORM),windows)
	CC = x86_64-w64-mingw32-gcc
	CFLAGS += -DPLATFORM_WINDOWS -mavx2
	LDFLAGS = -lmingw32 -mwindows -lgdi32 -lwinmm -static -lpthread
	SRCS = src/libsys/platforms/windows.c $(BASE_SRCS)
	TARGET = dke.exe
endif

dke:
	$(CC) $(INCLUDES) $(CFLAGS) $(SRCS) $(LDFLAGS) -o $(BIN)/$(TARGET)

run:
	cd $(BIN) && ./dke

clean:
	rm -f $(BIN)/dke $(BIN)/dke.exe

.PHONY: dke run clean

# PlayStation Vita: platforms/vita/CMakeLists.txt -> build/vita/dke.vpk
VITASDK ?= $(HOME)/vitasdk
.PHONY: vita
vita:
	VITASDK=$(VITASDK) PATH="$(VITASDK)/bin:$$PATH" cmake -S platforms/vita -B build/vita
	VITASDK=$(VITASDK) PATH="$(VITASDK)/bin:$$PATH" cmake --build build/vita --parallel

# Android: platforms/android/build.sh -> platforms/android/build/dke.apk
# (needs ANDROID_HOME with an NDK, build-tools and a platform, and a JDK).
.PHONY: android android-install android-clean
android:
	platforms/android/build.sh $(VERSION)
android-install: android
	adb install -r platforms/android/build/dke.apk
android-clean:
	rm -rf platforms/android/build

# ---------------------------------------------------------------------------
# Windows, 32 bit (mingw-w64), for PCs without AVX2 or a 64-bit system
# -> build/win32/dke.exe
# ---------------------------------------------------------------------------
ENGINE_C    = $(wildcard $(BASE_SRCS))
WIN32_CC   ?= i686-w64-mingw32-gcc
.PHONY: win32
win32:
	@mkdir -p build/win32
	$(WIN32_CC) $(INCLUDES) $(filter-out -g,$(CFLAGS_COMMON)) -march=pentium4 -msse2 -mfpmath=sse -DPLATFORM_WINDOWS \
	    src/libsys/platforms/windows.c $(ENGINE_C) \
	    -mwindows -static -lgdi32 -lwinmm -lpthread -s -o build/win32/dke.exe

# ---------------------------------------------------------------------------
# Windows 95/98 and MS-DOS, with Open Watcom 2.0 in ~/watcom (or WATCOM=...)
# -> build/win9x/dke.exe, build/dos/dke.exe
# tools/watcom_src.py rewrites the few things its C compiler does not take.
# ---------------------------------------------------------------------------
WATCOM     ?= $(HOME)/watcom
WATCOM_BIN ?= $(firstword $(wildcard $(if $(filter Darwin,$(UNAME)),$(if $(filter arm64,$(shell uname -m)),$(WATCOM)/armo64 $(WATCOM)/bino64,$(WATCOM)/bino64),$(WATCOM)/binl64 $(WATCOM)/binl)))
WCC         = WATCOM=$(WATCOM) $(WATCOM_BIN)/wcc386
WLINK       = PATH="$(WATCOM_BIN):$$PATH" WATCOM=$(WATCOM) $(WATCOM_BIN)/wlink
# -s no stack probes, -fp5 for a Pentium. Not -oa: the engine reads its
# structures through more than one type.
WCC_FLAGS   = -zq -za99 -5r -fp5 -fpi87 -zp8 -obilmrt -s -wcd=111 -wcd=201 -wcd=202 -fr=$(@:.obj=.err) \
              -fi=src/libsys/watcom.h -i=src -i=src/libsys
ENGINE_H    = $(wildcard src/*.h src/*/*.h src/*/*/*.h)

W9X_SRC     = src/libsys/platforms/windows.c $(ENGINE_C)
W9X_OBJ     = $(patsubst src/%.c,build/win9x/%.obj,$(W9X_SRC))
.PHONY: win9x
win9x: build/win9x/dke.exe
build/win9x/dke.exe: $(W9X_OBJ)
	@for o in $(W9X_OBJ); do echo "file $$o"; done > $@.lnk
	$(WLINK) option quiet system nt_win option stack=1m name $@ \
	    library user32.lib,gdi32.lib,winmm.lib @$@.lnk
build/win9x/%.obj: src/%.c $(ENGINE_H) tools/watcom_src.py
	@mkdir -p $(dir $@)
	@python3 tools/watcom_src.py $< $(@:.obj=.c)
	$(WCC) -bt=nt -bm -DPLATFORM_WINDOWS -DPLATFORM_WIN9X -DDKE_SLOW_FPU -i=$(dir $<) $(WCC_FLAGS) -i=$(WATCOM)/h -i=$(WATCOM)/h/nt -fo=$@ $(@:.obj=.c)

# ---------------------------------------------------------------------------
# Web browsers, with Emscripten: a static site in build/web/
# ---------------------------------------------------------------------------
EMCC       ?= emcc
WEB_SRC     = src/libsys/platforms/web.c $(ENGINE_C)
WEB_OBJ     = $(patsubst src/%.c,build/web-obj/%.o,$(WEB_SRC))
.PHONY: web web-serve
web: build/web/dke.js build/web/index.html
build/web/dke.js: $(WEB_OBJ)
	@mkdir -p $(dir $@)
	$(EMCC) $(WEB_OBJ) -O2 -sASYNCIFY -sASYNCIFY_STACK_SIZE=131072 -sSTACK_SIZE=4194304 \
	    -sALLOW_MEMORY_GROWTH -sINITIAL_MEMORY=134217728 -sINVOKE_RUN=0 -sEXIT_RUNTIME=0 \
	    -Wl,--wrap=fopen,--wrap=fclose,--wrap=stat,--wrap=access \
	    -sEXPORTED_FUNCTIONS=_main,_web_event,_web_pad,_web_setenv,_web_audio_read,_malloc,_free \
	    -sEXPORTED_RUNTIME_METHODS=callMain,ccall,FS,HEAPU8 -o $@
build/web/index.html: platforms/web/index.html
	@mkdir -p $(dir $@)
	cp $< $@
build/web-obj/%.o: src/%.c $(ENGINE_H)
	@mkdir -p $(dir $@)
	$(EMCC) -std=gnu99 -O2 -Wall -Wno-missing-braces -DPLATFORM_WEB -DDEBUG -DDKE_NO_THREADS -fno-strict-aliasing \
	    $(INCLUDES) -c $< -o $@
web-serve: web
	cd build/web && python3 -m http.server 8080

# ---------------------------------------------------------------------------
# iOS and iPadOS, with Xcode
#   make ios-sim   build/ios-sim/DKE.app, for the simulator
#   make ios       build/ios/dke.ipa, unsigned: AltStore, Sideloadly or Xcode
#                  sign it when they install it
# ---------------------------------------------------------------------------
IOS_MIN     = 15.0
IOS_VERSION = $(patsubst v%,%,$(or $(VERSION),0.0.0))
IOS_FLAGS   = -std=gnu99 -O2 -w -DPLATFORM_IOS -DDEBUG $(INCLUDES)
IOS_ICON    = platforms/android/res/mipmap-xxxhdpi/ic_launcher_background.png
IOS_LIBS    = -framework UIKit -framework AVFoundation -framework AudioToolbox \
              -framework GameController -framework QuartzCore -framework CoreGraphics
IOS_SIM_CC  = xcrun --sdk iphonesimulator clang -target $(shell uname -m)-apple-ios$(IOS_MIN)-simulator
IOS_DEV_CC  = xcrun --sdk iphoneos clang -target arm64-apple-ios$(IOS_MIN)
IOS_ENGINE  = $(IOS_FLAGS) -include src/libsys/platforms/ios_files.h -Dmain=dke_main

.PHONY: ios ios-sim
ios-sim: $(patsubst src/%.c,build/ios-sim/obj/%.o,$(ENGINE_C))
	@mkdir -p build/ios-sim/DKE.app
	$(IOS_SIM_CC) $(IOS_FLAGS) -fobjc-arc src/libsys/platforms/ios.m $^ $(IOS_LIBS) -o build/ios-sim/DKE.app/dke
	platforms/ios/bundle.sh build/ios-sim $(IOS_VERSION) $(IOS_ICON)
	codesign -s - --force build/ios-sim/DKE.app
ios: $(patsubst src/%.c,build/ios/obj/%.o,$(ENGINE_C))
	@mkdir -p build/ios/Payload/DKE.app
	$(IOS_DEV_CC) $(IOS_FLAGS) -fobjc-arc src/libsys/platforms/ios.m $^ $(IOS_LIBS) -o build/ios/Payload/DKE.app/dke
	platforms/ios/bundle.sh build/ios/Payload $(IOS_VERSION) $(IOS_ICON)
	cd build/ios && zip -qr dke.ipa Payload
build/ios-sim/obj/%.o: src/%.c $(ENGINE_H)
	@mkdir -p $(dir $@)
	$(IOS_SIM_CC) $(IOS_ENGINE) -c $< -o $@
build/ios/obj/%.o: src/%.c $(ENGINE_H)
	@mkdir -p $(dir $@)
	$(IOS_DEV_CC) $(IOS_ENGINE) -c $< -o $@

# ---------------------------------------------------------------------------
# PlayStation Portable, with pspdev in ~/pspdev (or PSPDEV=...)
# -> build/psp/DKE/EBOOT.PBP
# ---------------------------------------------------------------------------
PSPDEV ?= $(HOME)/pspdev
.PHONY: psp
psp:
	@mkdir -p build/psp
	PSPDEV=$(PSPDEV) PATH="$(PSPDEV)/bin:$$PATH" $(MAKE) -C platforms/psp EBOOT

# MS-DOS: a DOS/4G-style program with the DOS/32A stub, which loads
# dos32a.exe from the program's folder.
DOS_SRC     = src/libsys/platforms/dos.c $(ENGINE_C)
DOS_OBJ     = $(patsubst src/%.c,build/dos/obj/%.obj,$(DOS_SRC))
.PHONY: dos
dos: build/dos/dke.exe
build/dos/dke.exe: $(DOS_OBJ)
	@for o in $(DOS_OBJ); do echo "file $$o"; done > build/dos/dke.lnk
	$(WLINK) option quiet system dos4g option stub=$(WATCOM)/binw/stub32a.exe option stack=1m name $@ @build/dos/dke.lnk
	cp $(WATCOM)/binw/dos32a.exe build/dos/
build/dos/obj/%.obj: src/%.c $(ENGINE_H) tools/watcom_src.py
	@mkdir -p $(dir $@)
	@python3 tools/watcom_src.py $< $(@:.obj=.c)
	$(WCC) -bt=dos -DPLATFORM_DOS -DDKE_NO_THREADS -DDKE_SLOW_FPU $(DOS_DEFS) -i=$(dir $<) $(WCC_FLAGS) -i=$(WATCOM)/h -fo=$@ $(@:.obj=.c)
