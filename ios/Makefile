# SPDX-License-Identifier: GPL-3.0-or-later
# Throwaway spike: cross-compile the engine and a bare test app for iOS.
# Run from the repository root: `make -f ios/Makefile -k all ipa`.
# Output goes to build/ios. Game files are never part of the build.
# PLATFORM=xros builds the native Vision Pro app (phase 1) into build/xros; the default is iOS.
PLATFORM ?= ios
# GAME=bfv builds the Battlefield Vietnam app (BFV port, phase 0): the same code with its own name,
# app ID, icon and version, so it sits beside OpenBF42 on a device. The default is OpenBF42.
GAME ?= bf1942
ifeq ($(PLATFORM),xros)
SDK_NAME = xros
OS_MIN ?= 26.0
OUT = build/xros
IPA_NAME = OpenBF42Vision
else
SDK_NAME = iphoneos
IOS_MIN ?= 15.0
OS_MIN = $(IOS_MIN)
OUT = build/ios
IPA_NAME = OpenBF42Test
endif
ifeq ($(GAME),bfv)
GAME_FLAGS = -DOPENBF42_BFV
IPA_NAME := $(if $(filter xros,$(PLATFORM)),OpenBFVVision,OpenBFV)
APP_ICONS = ios/bfv/icons
VISION_ICON = ios/bfv/vision_icon/compiled
BFV_APP_NAME = OpenBFV
BFV_VERSION = 0.2.10
BFV_BUILD = 12
else
APP_ICONS = ios/icons
VISION_ICON = ios/vision_icon/compiled
endif
SDK := $(shell xcrun --sdk $(SDK_NAME) --show-sdk-path)
CXX = xcrun --sdk $(SDK_NAME) clang++
CC = xcrun --sdk $(SDK_NAME) clang
TARGET = -target arm64-apple-$(PLATFORM)$(OS_MIN) -isysroot $(SDK)
CPPFLAGS = -Isrc -Iios -Ivendor/minilzo $(GAME_FLAGS)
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
ipa: $(OUT)/$(IPA_NAME).ipa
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
	sh ios/build_movie.sh $(OUT) $(OS_MIN) $(SDK_NAME) $(PLATFORM)
$(OUT)/minilzo.o: vendor/minilzo/minilzo.c | $(OUT)
	$(CC) $(CPPFLAGS) $(TARGET) -O2 -c $< -o $@
# app.mm includes src/viewer.mm, so it is compiled as one large unit.
SHELL_OBJECTS = $(OUT)/app.o $(OUT)/desktop_input_reader.o $(OUT)/appkit_shim.o $(OUT)/game_importer.o $(OUT)/setup_view.o $(OUT)/haptics.o
ifeq ($(PLATFORM),xros)
# Surround mode (0.21.0): the SwiftUI immersive space is Swift; the rest is in app.mm.
SHELL_OBJECTS += $(OUT)/vision_swift.o $(OUT)/replay_bridge.o
# Replay Table (0.22.0): the C side of the replay volume.
$(OUT)/replay_bridge.o: ios/replay_bridge.mm ios/replay_bridge.h src/replay_recording.hpp src/replay_json.hpp src/replay_statics.hpp | $(OUT)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fobjc-arc -MMD -MP -c $< -o $@
SWIFT_LIBS = -L$(SDK)/usr/lib/swift -L$(dir $(shell xcrun --sdk xros --find swiftc))../lib/swift/xros -Wl,-rpath,/usr/lib/swift
VISION_FRAMEWORKS = -framework CompositorServices -framework ARKit -framework SwiftUI -framework RealityKit
# One whole-module compile for the Swift files (surround 0.21.0, Replay Table 0.22.0), into one object.
$(OUT)/vision_swift.o: ios/vision_surround.swift ios/vision_replay.swift ios/vision_bridge.h ios/replay_bridge.h | $(OUT)
	xcrun --sdk xros swiftc -parse-as-library -O -wmo -target arm64-apple-xros$(OS_MIN) -sdk $(SDK) -module-name OpenBF42Surround 		-import-objc-header ios/vision_bridge.h -c ios/vision_surround.swift ios/vision_replay.swift -o $@
endif
$(OUT)/app.o: ios/app.mm src/viewer.mm $(wildcard ios/*.h ios/*.hpp src/*.inc) | $(OUT)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fobjc-arc -Wno-unused-function -MMD -MP -c $< -o $@
$(OUT)/desktop_input_reader.o $(OUT)/appkit_shim.o $(OUT)/game_importer.o $(OUT)/setup_view.o $(OUT)/haptics.o: $(OUT)/%.o: ios/%.mm $(wildcard ios/*.h ios/*.hpp) | $(OUT)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fobjc-arc -MMD -MP -c $< -o $@
$(OUT)/libopenbf42core.a: $(CORE)
	rm -f $@
	xcrun --sdk $(SDK_NAME) libtool -static -o $@ $^
# -all_load pulls in every object, so a symbol missing from iOS fails here.
$(OUT)/link-check: $(OUT)/link_check.o $(ADAPTERS) $(MOVIE) $(OUT)/libopenbf42core.a
	$(CXX) $(TARGET) $(OUT)/link_check.o $(ADAPTERS) $(MOVIE) -Wl,-force_load,$(OUT)/libopenbf42core.a $(FRAMEWORKS) -o $@
# The engine was written against the Mac's 8 MB main-thread stack; iOS defaults to 1 MB.
$(OUT)/OpenBF42Test: $(SHELL_OBJECTS) $(ADAPTERS) $(MOVIE) $(OUT)/libopenbf42core.a
	$(CXX) $(TARGET) $(SHELL_OBJECTS) $(ADAPTERS) $(MOVIE) $(OUT)/libopenbf42core.a $(FRAMEWORKS) $(VISION_FRAMEWORKS) $(SWIFT_LIBS) -Wl,-dead_strip -Wl,-stack_size,0x800000 -o $@
# Ad-hoc signed only. Sideloadly re-signs the app for the person installing it.
$(OUT)/$(IPA_NAME).ipa: $(OUT)/OpenBF42Test ios/Info.plist $(wildcard $(VISION_ICON)/*) LICENSE $(wildcard $(APP_ICONS)/*.png) $(wildcard ios/weather/*.m4a) licenses/ZaliaS-BF1943-Reborn.txt
	rm -rf $(OUT)/Payload $@
	mkdir -p $(APP)
	cp $(OUT)/OpenBF42Test $(APP)/
	cp ios/Info.plist $(APP)/Info.plist
ifeq ($(GAME),bfv)
	plutil -replace CFBundleIdentifier -string org.openbf42.bfv $(APP)/Info.plist
	plutil -replace CFBundleName -string $(BFV_APP_NAME) $(APP)/Info.plist
	plutil -replace CFBundleDisplayName -string $(BFV_APP_NAME) $(APP)/Info.plist
	plutil -replace CFBundleShortVersionString -string $(BFV_VERSION) $(APP)/Info.plist
	plutil -replace CFBundleVersion -string $(BFV_BUILD) $(APP)/Info.plist
endif
ifeq ($(PLATFORM),xros)
	# The Vision Pro app shares the iOS plist (one version number) with its platform keys changed.
	plutil -replace CFBundleSupportedPlatforms -json '["XROS"]' $(APP)/Info.plist
	plutil -replace DTPlatformName -string xros $(APP)/Info.plist
	plutil -replace MinimumOSVersion -string $(OS_MIN) $(APP)/Info.plist
	plutil -replace UIDeviceFamily -json '[7]' $(APP)/Info.plist
	for key in LSRequiresIPhoneOS UIRequiresFullScreen UIStatusBarHidden UISupportedInterfaceOrientations CADisableMinimumFrameDurationOnPhone CFBundleIcons CFBundleIcons~ipad NSMotionUsageDescription; do plutil -remove $$key $(APP)/Info.plist; done
	# Surround mode opens a second scene (the immersive space) and follows the head.
	plutil -replace UIApplicationSceneManifest.UIApplicationSupportsMultipleScenes -bool YES $(APP)/Info.plist
	# The layered 3D icon, compiled from ios/vision_icon by the "Vision Pro icon" workflow (actool needs
	# Apple silicon); see ios/build_vision_icon.sh. Its Info.plist keys come with it.
	cp $(VISION_ICON)/Assets.car $(APP)/
	/usr/libexec/PlistBuddy -c "Merge $(VISION_ICON)/partial.plist" $(APP)/Info.plist
	plutil -replace NSWorldSensingUsageDescription -string "Surround mode follows your head to show the battlefield all around you." $(APP)/Info.plist
endif
	cp $(APP_ICONS)/*.png $(APP)/
	cp ios/weather/*.m4a $(APP)/ && cp ios/weather/LICENSE.txt $(APP)/weather-sounds-LICENSE.txt && cp licenses/ZaliaS-BF1943-Reborn.txt $(APP)/
	cp LICENSE THIRD_PARTY.md vendor/front_movie/COPYING.LGPLv2.1 vendor/front_movie/NOTICE.txt $(APP)/
	plutil -lint $(APP)/Info.plist
	plutil -convert binary1 $(APP)/Info.plist
	codesign --force --sign - --timestamp=none $(APP)
	cd $(OUT) && zip -qry $(IPA_NAME).ipa Payload

-include $(wildcard $(OUT)/*.d)
