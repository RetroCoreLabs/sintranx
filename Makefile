# Makefile - the front door to the sintranx build. Every target runs CMake (the sources and
# CMakeLists.txt are under src/). Like nd100x's Makefile: one target per kind of build or check,
# and `make help` lists them.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs

# Windows folders that WSL puts in PATH are left out: CMake derives search folders from PATH, and
# each lookup there goes through WSL's slow Windows file access (set-up measured 2026-12-02: 9 s
# without them; with them a traced run was cut off at 280 s). Nothing is taken from them.
export PATH := $(shell printf '%s' "$$PATH" | tr ':' '\n' | grep -v '^/mnt/' | paste -sd: -)

# The full path, found by the shell: make runs a program by searching PATH itself and stops at
# the first entry with that name even when it is a folder (emsdk puts .../emscripten, which
# holds a folder "cmake", early in PATH: "make: cmake: Permission denied"). The shell's lookup
# skips folders.
CMAKE      ?= $(shell command -v cmake)
CTEST      ?= $(shell command -v ctest)
# Not checked for `make prereq`: that target is what installs cmake.
ifneq ($(MAKECMDGOALS),prereq)
ifeq ($(CMAKE),)
$(error cmake not found on PATH - run "make prereq", or install CMake 3.16 or newer)
endif
endif
GENERATOR  ?= Ninja
JOBS       ?= $(shell nproc 2>/dev/null || echo 4)
SRC        := src

BUILD_DIR          := build
BUILD_DIR_RELEASE  := build-release
BUILD_DIR_SANITIZE := build-san

# SINTRAN root folder for `make run` (the folder sintranx looks for programs and files in).
# The SINTRAN root `make run` uses: a folder in the build folder, made on first run with a user
# list (USERS.JSON, ndmonlib docs/users-json.md) naming SYSTEM and GUEST, so the commands ndmonlib
# carries out work at once. ROOT=<folder> runs on another root, e.g. a copy of a real SINTRAN
# file tree. Never the repository itself: ndmonlib makes its SCRATCH folder in the root.
# The list has no "ndfs.directory_pages_unreserved" (the directory's free pages, ndmonlib
# mon_config.h): a fresh host folder has no measured or computed count, so GIVE-USER-SPACE, and
# DELETE-USER of a user with pages, stop by name until one is written into USERS.JSON.
# Without ROOT=, the folder the environment variable SINTRANX_ROOT names is used, as sintranx itself
# does without --root (src/app/main.c); without that too, the folder in the build folder (`make run`
# always gives sintranx a --root, so it never meets the stop sintranx makes when no root is named).
ROOT ?= $(or $(SINTRANX_ROOT),$(BUILD_DIR)/root)

# This machine's own settings, not in git (src/local.mk): ND_ARCHIVE (the folder of SINTRAN disk
# images) and ND500_DOMS (a folder of :DOM files), which src/tools/fill-run-root.sh takes real
# Norsk Data programs from for `make run`. Without them the root gets only TRAP2.DOM.
# The tests' Norsk Data files (COS-CONN-TO-E02:PROG and the others) are taken from ~/sintranx-testdata or
# the variables of src/local.mk (src/local.mk.example lists them); a missing one makes its test FAIL and
# name the file and the folder, never skip (BUGS S118; S80 was hidden by a skip).
-include src/local.mk
export ND_ARCHIVE ND500_DOMS SX_TESTDATA SX_COS_CONN_TO_PROG SX_ND_SYSTEM_DIR SX_ND_SYSTEM SX_CHAT_DOMS SX_LED_DOM \
       SX_ND100_PACK SX_S3CP_BIN SX_S3IMED_BIN SX_ND100X WASI_SDK

# ctest runs with standard input from /dev/null: a program that waits on standard input must
# never hang a test run.
CTEST_FLAGS := --output-on-failure

.PHONY: reconfigure all debug release sanitize test test-unit test-run valgrind check run run-sanitize \
        prereq submodules docs-check docs-images format clean help

all: debug

## Builds ------------------------------------------------------------------------------------

# CMake is set up once per build folder: the set-up runs only when the folder has no
# CMakeCache.txt yet. After that the build step alone runs (CMake re-runs its own set-up when a
# CMakeLists.txt changes). `make reconfigure` does the set-up again by hand.
CONFIGURE_DEBUG    := -G $(GENERATOR) -DCMAKE_BUILD_TYPE=Debug
CONFIGURE_RELEASE  := -G $(GENERATOR) -DCMAKE_BUILD_TYPE=Release
CONFIGURE_SANITIZE := -G $(GENERATOR) -DCMAKE_BUILD_TYPE=Debug -DSX_SANITIZE=ON

# NDMONLIB=<folder>: build against that ndmonlib instead of the pinned src/external/ndmonlib,
# without moving the pin (CMake setting SX_NDMONLIB_DIR; it is the one ndmonlib in the build,
# nd100x and nd500x use it too). The folder is an ndmonlib working tree or an export of one commit
# with its submodules (README, "Building against another ndmonlib"). It needs its own build
# folder, BUILD_DIR=<folder>: build/ is the shared one and keeps the pinned ndmonlib. The setting
# is given again on every build, so a build folder follows the NDMONLIB it was last given.
NDMONLIB ?=
ifneq ($(NDMONLIB),)
ifeq ($(BUILD_DIR),build)
$(error NDMONLIB=<folder> needs its own build folder: add BUILD_DIR=<folder>, e.g. /tmp/<you>/build)
endif
NDMONLIB_SET := $(CMAKE) -S $(SRC) -B $(BUILD_DIR) -DSX_NDMONLIB_DIR=$(abspath $(NDMONLIB))
CONFIGURE_DEBUG += -DSX_NDMONLIB_DIR=$(abspath $(NDMONLIB))
endif

$(BUILD_DIR)/CMakeCache.txt:
	$(CMAKE) -S $(SRC) -B $(BUILD_DIR) $(CONFIGURE_DEBUG)

$(BUILD_DIR_RELEASE)/CMakeCache.txt:
	$(CMAKE) -S $(SRC) -B $(BUILD_DIR_RELEASE) $(CONFIGURE_RELEASE)

$(BUILD_DIR_SANITIZE)/CMakeCache.txt:
	$(CMAKE) -S $(SRC) -B $(BUILD_DIR_SANITIZE) $(CONFIGURE_SANITIZE)

debug: $(BUILD_DIR)/CMakeCache.txt ## Debug build in build/ (the default); NDMONLIB=<dir> BUILD_DIR=<dir> for another ndmonlib
	$(NDMONLIB_SET)
	$(CMAKE) --build $(BUILD_DIR) -j$(JOBS)

release: $(BUILD_DIR_RELEASE)/CMakeCache.txt ## Release build in build-release/
	$(CMAKE) --build $(BUILD_DIR_RELEASE) -j$(JOBS)

sanitize: $(BUILD_DIR_SANITIZE)/CMakeCache.txt ## Build in build-san/ with the address and undefined-behaviour sanitizers
	$(CMAKE) --build $(BUILD_DIR_SANITIZE) -j$(JOBS)

reconfigure: ## Set CMake up again in every build folder that exists (built files are kept)
	@if [ -f $(BUILD_DIR)/CMakeCache.txt ]; then rm -f $(BUILD_DIR)/CMakeCache.txt; \
		$(MAKE) --no-print-directory $(BUILD_DIR)/CMakeCache.txt; fi
	@if [ -f $(BUILD_DIR_RELEASE)/CMakeCache.txt ]; then rm -f $(BUILD_DIR_RELEASE)/CMakeCache.txt; \
		$(MAKE) --no-print-directory $(BUILD_DIR_RELEASE)/CMakeCache.txt; fi
	@if [ -f $(BUILD_DIR_SANITIZE)/CMakeCache.txt ]; then rm -f $(BUILD_DIR_SANITIZE)/CMakeCache.txt; \
		$(MAKE) --no-print-directory $(BUILD_DIR_SANITIZE)/CMakeCache.txt; fi

## Tests and memory checks -------------------------------------------------------------------

test: debug ## Every ctest entry: unit suites, the real run, valgrind (label memcheck)
	$(CTEST) --test-dir $(BUILD_DIR) $(CTEST_FLAGS) </dev/null

test-unit: debug ## Only the unit suites (label unit)
	$(CTEST) --test-dir $(BUILD_DIR) $(CTEST_FLAGS) -L unit </dev/null

test-run: debug ## Only the real run of the program, no display needed (label run)
	$(CTEST) --test-dir $(BUILD_DIR) $(CTEST_FLAGS) -L run </dev/null

valgrind: debug ## Unit tests and the real run under valgrind memcheck (label memcheck)
	@command -v valgrind >/dev/null || { echo "valgrind is not installed"; exit 2; }
	$(CTEST) --test-dir $(BUILD_DIR) $(CTEST_FLAGS) -L memcheck </dev/null

check: test sanitize docs-check ## Everything CI checks: test, then the sanitizer build's tests
	$(CTEST) --test-dir $(BUILD_DIR_SANITIZE) $(CTEST_FLAGS) </dev/null

## Running -----------------------------------------------------------------------------------

run: debug $(ROOT)/USERS.JSON $(ROOT)/DEVICES.JSON ## Start sintranx on build/root, filled with real :PROG/:BPUN/:DOM programs (ROOT=<folder> for another root)
	bash src/tools/fill-run-root.sh $(ROOT)
	$(BUILD_DIR)/sintranx --root $(ROOT)

# Made only when the root has no user list; an existing USERS.JSON is never touched.
%/USERS.JSON:
	mkdir -p $*
	echo '{"comment": "Made by make run for a fresh root; slots as on the lane-2 pack (ndmonlib docs/users-json.md).", "users": [{"name": "SYSTEM", "directory_index": 0, "user_index": 0}, {"name": "GUEST", "directory_index": 0, "user_index": 9}]}' > $@

# The logical-device database's start values (ndmonlib mon_device_records.h): every terminal has type 93,
# TDV 2200/9S ND-NOTIS (owner, 2026-12-12). Made only when missing; an existing DEVICES.JSON is never touched.
%/DEVICES.JSON:
	mkdir -p $*
	echo '{"comment": "Made by make run for a fresh root: terminal type 93 for every terminal (ndmonlib mon_device_records.h).", "terminal_type": 93}' > $@

run-sanitize: sanitize $(ROOT)/USERS.JSON $(ROOT)/DEVICES.JSON ## Start the sanitizer build of sintranx
	$(BUILD_DIR_SANITIZE)/sintranx --root $(ROOT)

## Other -------------------------------------------------------------------------------------

# The Debian/Ubuntu packages the build and the tests need: the list the Linux build job of
# .github/workflows/build.yml installs, plus the compiler, CMake and python3, which that job's
# machine already has. A package added there is added here too.
PREREQ_PACKAGES := build-essential cmake ninja-build python3 valgrind \
        libx11-dev libxext-dev libxrandr-dev libxss-dev libxcursor-dev libxi-dev libxkbcommon-dev \
        libwayland-dev libegl1-mesa-dev libgl1-mesa-dev libdecor-0-dev \
        libcurl4-openssl-dev libncurses-dev libcjson-dev openssh-client

# --no-upgrade: a package that is already installed is left at the version it has.
prereq: ## Install the missing packages the build and tests need (Debian/Ubuntu, asks for the sudo password)
	@command -v apt-get >/dev/null || { echo "make prereq needs apt-get (Debian/Ubuntu). Install these by hand:"; \
		echo "$(PREREQ_PACKAGES)"; exit 2; }
	sudo apt-get update
	sudo apt-get install -y --no-upgrade $(PREREQ_PACKAGES)

submodules: ## Fetch every submodule (SDL, nd100x, ndmonlib and theirs)
	git submodule update --init --recursive

docs-check: ## The documentation checker (house standard)
	python3 $(SRC)/tools/check-docs.py .

# The user guide's pictures (src/docs/guide/images/), taken from a headless sintranx over its MCP
# server on a fresh temporary root (src/docs/plan-user-guide.md). Real ND programs come only from
# the folders src/local.mk names; without them the tour says which chapters it skipped.
docs-images: debug ## Retake every picture of the screenshots page from a headless sintranx; fails when a picture fails its check
	python3 $(SRC)/tools/docs_tour.py $(BUILD_DIR)/sintranx $(SRC)/docs/guide/images $(SRC)/docs/images

format: ## clang-format every sintranx source file (not the submodules)
	find $(SRC)/app $(SRC)/core $(SRC)/desktop $(SRC)/kernel $(SRC)/net $(SRC)/run $(SRC)/shell \
		$(SRC)/system $(SRC)/tests -name '*.[ch]' -exec clang-format -i {} +

clean: ## Remove the build folders this Makefile makes
	rm -rf $(BUILD_DIR) $(BUILD_DIR_RELEASE) $(BUILD_DIR_SANITIZE)

help: ## This list
	@echo "sintranx - make targets (every one runs CMake; sources are under src/):"
	@grep -E '^[a-z-]+:.*## ' $(MAKEFILE_LIST) | \
		awk 'BEGIN {FS = ":.*## "} {printf "  %-14s %s\n", $$1, $$2}'
	@echo ""
	@echo "Variables: ROOT=<folder> (make run), JOBS=<n>, GENERATOR=<cmake generator>"
	@echo "           NDMONLIB=<folder> BUILD_DIR=<folder>: debug build and tests against that ndmonlib"
	@echo "           (a working tree or an export of one commit), the pin is not moved, e.g."
	@echo "           make test NDMONLIB=/tmp/me/ndmonlib-abc1234 BUILD_DIR=/tmp/me/build"
