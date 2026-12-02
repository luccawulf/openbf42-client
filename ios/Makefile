# SPDX-License-Identifier: GPL-3.0-or-later
# Throwaway spike: cross-compile the engine for iOS. Run from the repository root
# with `make -f ios/Makefile -k`. Output goes to build/ios.
SDK := $(shell xcrun --sdk iphoneos --show-sdk-path)
IOS_MIN ?= 17.0
OUT = build/ios
CXX = xcrun --sdk iphoneos clang++
CC = xcrun --sdk iphoneos clang
TARGET = -target arm64-apple-ios$(IOS_MIN) -isysroot $(SDK)
CPPFLAGS = -Isrc -Ivendor/minilzo
CXXFLAGS = $(TARGET) -std=c++17 -O2 -ferror-limit=20

# Same split as the macOS Makefile: the engine, then the Apple-framework adapters.
CORE_SRC = $(filter-out src/main.cpp src/front_feedback.cpp src/front_movie.cpp src/front_music.cpp src/mod_extension.cpp src/native_vehicle_audio.cpp,$(wildcard src/*.cpp))
CORE = $(patsubst src/%.cpp,$(OUT)/%.o,$(CORE_SRC)) $(OUT)/minilzo.o
ADAPTERS = $(OUT)/front_feedback.o $(OUT)/front_music.o $(OUT)/mod_extension.o $(OUT)/native_vehicle_audio.o $(OUT)/native_credentials.o
# The Bink menu movie library is a separate FFmpeg build; only check that its wrapper compiles.
EXTRA = $(OUT)/front_movie.o
FRAMEWORKS = -framework Foundation -framework JavaScriptCore -framework AudioToolbox -framework Accelerate

.PHONY: all core adapters link
all: core adapters link
core: $(OUT)/libopenbf42core.a
adapters: $(ADAPTERS) $(EXTRA)
link: $(OUT)/link-check

$(OUT):
	mkdir -p $@
$(OUT)/ai_hosted_round.o: CXXFLAGS += -std=c++20
$(OUT)/%.o: src/%.cpp | $(OUT)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@
$(OUT)/%.o: src/%.mm | $(OUT)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fobjc-arc -MMD -MP -c $< -o $@
$(OUT)/link_check.o: ios/link_check.cpp | $(OUT)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@
$(OUT)/minilzo.o: vendor/minilzo/minilzo.c | $(OUT)
	$(CC) $(CPPFLAGS) $(TARGET) -O2 -c $< -o $@
$(OUT)/libopenbf42core.a: $(CORE)
	rm -f $@
	xcrun --sdk iphoneos libtool -static -o $@ $^
# -all_load pulls in every object, so a symbol missing from iOS fails here.
$(OUT)/link-check: $(OUT)/link_check.o $(ADAPTERS) $(OUT)/libopenbf42core.a
	$(CXX) $(TARGET) $(OUT)/link_check.o $(ADAPTERS) -Wl,-all_load $(OUT)/libopenbf42core.a $(FRAMEWORKS) -o $@

-include $(wildcard $(OUT)/*.d)
