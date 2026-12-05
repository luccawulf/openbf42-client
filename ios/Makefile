# SPDX-License-Identifier: GPL-3.0-or-later
# Throwaway spike: cross-compile the engine and a bare test app for iOS.
# Run from the repository root: `make -f ios/Makefile -k all ipa`.
# Output goes to build/ios. Game files are never part of the build.
SDK := $(shell xcrun --sdk iphoneos --show-sdk-path)
IOS_MIN ?= 15.0
OUT = build/ios
CXX = xcrun --sdk iphoneos clang++
CC = xcrun --sdk iphoneos clang
TARGET = -target arm64-apple-ios$(IOS_MIN) -isysroot $(SDK)
CPPFLAGS = -Isrc -Iios -Ivendor/minilzo
# iOS 15 (0.17.0): anything newer must be checked with @available, or the build stops.
CXXFLAGS = $(TARGET) -std=c++17 -O2 -ferror-limit=200 -Werror=unguarded-availability -Werror=unguarded-availability-new

# Same split as the macOS Makefile: the engine, then the Apple-framework adapters.
CORE_SRC = $(filter-out src/main.cpp src/front_feedback.cpp src/front_movie.cpp src/front_music.cpp src/mod_extension.cpp src/native_vehicle_audio.cpp,$(wildcard src/*.cpp))
CORE = $(patsubst src/%.cpp,$(OUT)/%.o,$(CORE_SRC)) $(OUT)/minilzo.o
ADAPTERS = $(OUT)/front_feedback.o $(OUT)/front_music.o $(OUT)/front_movie.o $(OUT)/mod_extension.o $(OUT)/native_vehicle_audio.o $(OUT)/native_credentials.o
MOVIE = $(OUT)/libopenbf42movie.a
FRAMEWORKS = -framework Foundation -framework UIKit -framework QuartzCore -framework CoreGraphics -framework Metal -framework MetalKit \
	-framework GameController -framework UniformTypeIdentifiers -framework AVFoundation -framework JavaScriptCore -framework AudioToolbox -framework Accelerate \
	-framework CoreFoundation -framework CoreVideo -framework CoreMedia -framework CoreHaptics -framework CoreMotion -lxml2
APP = $(OUT)/Payload/OpenBF42Test.app

.PHONY: all core adapters link ipa shell movie
all: core adapters link
movie: $(MOVIE)
core: $(OUT)/libopenbf42core.a
adapters: $(ADAPTERS)
link: $(OUT)/link-check
ipa: $(OUT)/OpenBF42Test.ipa
shell: $(OUT)/app.o $(OUT)/desktop_input_reader.o $(OUT)/appkit_shim.o $(OUT)/game_importer.o $(OUT)/setup_view.o $(OUT)/haptics.o

$(OUT):
	mkdir -p $@
$(OUT)/ai_hosted_round.o: CXXFLAGS += -std=c++20
# ios/expat.h stands in for expat.
$(OUT)/bfv_growth_config.o: CPPFLAGS += -I$(SDK)/usr/include/libxml2
$(OUT)/%.o: src/%.cpp | $(OUT)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(OUT)/%.o: src/%.mm | $(OUT)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fobjc-arc -MMD -MP -c $< -o $@
$(OUT)/link_check.o: ios/link_check.cpp | $(OUT)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@
$(MOVIE): ios/build_movie.sh tools/front_movie_codec.c src/front_movie_codec.h | $(OUT)
	sh ios/build_movie.sh $(OUT) $(IOS_MIN)
$(OUT)/minilzo.o: vendor/minilzo/minilzo.c | $(OUT)
	$(CC) $(CPPFLAGS) $(TARGET) -O2 -c $< -o $@
# app.mm includes src/viewer.mm, so it is compiled as one large unit.
SHELL_OBJECTS = $(OUT)/app.o $(OUT)/desktop_input_reader.o $(OUT)/appkit_shim.o $(OUT)/game_importer.o $(OUT)/setup_view.o $(OUT)/haptics.o
$(OUT)/app.o: ios/app.mm src/viewer.mm $(wildcard ios/*.h ios/*.hpp src/*.inc) | $(OUT)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fobjc-arc -Wno-unused-function -MMD -MP -c $< -o $@
$(OUT)/desktop_input_reader.o $(OUT)/appkit_shim.o $(OUT)/game_importer.o $(OUT)/setup_view.o $(OUT)/haptics.o: $(OUT)/%.o: ios/%.mm $(wildcard ios/*.h ios/*.hpp) | $(OUT)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fobjc-arc -MMD -MP -c $< -o $@
$(OUT)/libopenbf42core.a: $(CORE)
	rm -f $@
	xcrun --sdk iphoneos libtool -static -o $@ $^
# -all_load pulls in every object, so a symbol missing from iOS fails here.
$(OUT)/link-check: $(OUT)/link_check.o $(ADAPTERS) $(MOVIE) $(OUT)/libopenbf42core.a
	$(CXX) $(TARGET) $(OUT)/link_check.o $(ADAPTERS) $(MOVIE) -Wl,-force_load,$(OUT)/libopenbf42core.a $(FRAMEWORKS) -o $@
# The engine was written against the Mac's 8 MB main-thread stack; iOS defaults to 1 MB.
$(OUT)/OpenBF42Test: $(SHELL_OBJECTS) $(ADAPTERS) $(MOVIE) $(OUT)/libopenbf42core.a
	$(CXX) $(TARGET) $(SHELL_OBJECTS) $(ADAPTERS) $(MOVIE) $(OUT)/libopenbf42core.a $(FRAMEWORKS) -Wl,-dead_strip -Wl,-stack_size,0x800000 -o $@
# Ad-hoc signed only. Sideloadly re-signs the app for the person installing it.
$(OUT)/OpenBF42Test.ipa: $(OUT)/OpenBF42Test ios/Info.plist LICENSE $(wildcard ios/icons/*.png) $(wildcard ios/weather/*.m4a) licenses/ZaliaS-BF1943-Reborn.txt
	rm -rf $(OUT)/Payload $@
	mkdir -p $(APP)
	cp $(OUT)/OpenBF42Test $(APP)/
	cp ios/Info.plist $(APP)/Info.plist
	cp ios/icons/*.png $(APP)/
	cp ios/weather/*.m4a $(APP)/ && cp ios/weather/LICENSE.txt $(APP)/weather-sounds-LICENSE.txt && cp licenses/ZaliaS-BF1943-Reborn.txt $(APP)/
	cp LICENSE THIRD_PARTY.md vendor/front_movie/COPYING.LGPLv2.1 vendor/front_movie/NOTICE.txt $(APP)/
	plutil -lint $(APP)/Info.plist
	plutil -convert binary1 $(APP)/Info.plist
	codesign --force --sign - --timestamp=none $(APP)
	cd $(OUT) && zip -qry OpenBF42Test.ipa Payload

-include $(wildcard $(OUT)/*.d)
