# SPDX-License-Identifier: GPL-3.0-or-later
export MACOSX_DEPLOYMENT_TARGET ?= 14.0
CXX = clang++
CC = clang
CPPFLAGS = -Isrc -Ivendor/minilzo
CXXFLAGS = -arch arm64 -std=c++17 -O2
RUNTIME = $(filter-out src/main.cpp src/front_feedback.cpp src/front_movie.cpp src/front_music.cpp src/mod_extension.cpp src/native_vehicle_audio.cpp,$(wildcard src/*.cpp))
OBJECTS = $(patsubst src/%.cpp,build/%.o,$(RUNTIME)) build/minilzo.o
FRONT = build/viewer.o build/native_credentials.o build/mod_extension.o build/native_vehicle_audio.o build/front_music.o build/front_feedback.o build/front_movie.o
FRAMEWORKS = -lexpat -framework JavaScriptCore -framework Cocoa -framework QuartzCore -framework Metal -framework MetalKit -framework AudioToolbox -framework Accelerate
.PHONY: all app release-zip test
all: build/bfview
build/OpenBF42Setup: $(wildcard src/setup/*.swift) | build
	swiftc -swift-version 5 -target arm64-apple-macos$(MACOSX_DEPLOYMENT_TARGET) -O -module-cache-path build/swift-module-cache $^ -o $@
build/game-import-tests: $(wildcard src/setup/*.swift) tests/game_import.swift | build
	swiftc -swift-version 5 -DSETUP_UI_TEST -target arm64-apple-macos$(MACOSX_DEPLOYMENT_TARGET) -module-cache-path build/swift-module-cache $^ -o $@
build/setup-picker-tests: $(wildcard src/setup/*.swift) tests/setup_picker.swift | build
	swiftc -swift-version 5 -DSETUP_UI_TEST -target arm64-apple-macos$(MACOSX_DEPLOYMENT_TARGET) -module-cache-path build/swift-module-cache $^ -o $@
build/setup-restart-tests: src/setup/Install.swift src/setup/Replace.swift tests/update_restart.swift | build
	swiftc -swift-version 5 -target arm64-apple-macos$(MACOSX_DEPLOYMENT_TARGET) -module-cache-path build/swift-module-cache $^ -o $@
.PHONY: setup-check
setup-check: build/OpenBF42Setup build/setup-restart-tests
	./build/setup-restart-tests
	python3 tests/setup_install.py
build/OpenBF42Import: tools/build_import_runtime.sh tools/import_runner.c tools/import_inventory.py tools/codename_eagle_bake.cpp | build
	sh tools/build_import_runtime.sh
app: build/OpenBF42Setup build/bfview build/OpenBF42Import build/rfa-import-reader Info.plist
	sh tools/package_client.sh
release-zip: app
	python3 tools/archive_client.py
test: build/core-tests
	./build/core-tests
build:
	mkdir -p $@
build/ai_hosted_round.o: CXXFLAGS += -std=c++20
build/%.o: src/%.cpp | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@
build/%.o: src/%.mm | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fobjc-arc -MMD -MP -c $< -o $@
build/minilzo.o: vendor/minilzo/minilzo.c | build
	$(CC) $(CPPFLAGS) -arch arm64 -O2 -MMD -MP -c $< -o $@
build/rfa-import-reader: tools/rfa_import_reader.cpp build/rfa.o build/minilzo.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $^ -o $@
build/libOpenBF42Movie.dylib: tools/build_front_movie.sh tools/front_movie_codec.c src/front_movie_codec.h | build
	sh tools/build_front_movie.sh build
build/bfview: $(FRONT) build/libOpenBF42Movie.dylib $(OBJECTS)
	$(CXX) $(CXXFLAGS) $^ $(FRAMEWORKS) -Wl,-rpath,@executable_path -Wl,-rpath,@executable_path/../Frameworks -o $@
build/core-tests.o: tests/core.cpp | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@
build/core-tests: build/core-tests.o $(OBJECTS)
	$(CXX) $(CXXFLAGS) $^ -lexpat -o $@

-include $(wildcard build/*.d)
build/audio-test-output: tests/audio_test_output.cpp src/audio_test_output.hpp | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@
.PHONY: audio-output-check
audio-output-check: build/audio-test-output
	env -u OPENBF42_TEST_SILENT ./build/audio-test-output
	env -u OPENBF42_TEST_SILENT ./build/audio-test-output silent --front-menu-check
	OPENBF42_TEST_SILENT=1 ./build/audio-test-output silent
