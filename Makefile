# Host builds, no libDaisy: `make host` -> build/host/tests and build/host/render; `make test` runs the tests in
# parallel and checks docs/MIDI.md is current; `make midi-doc` regenerates docs/MIDI.md from daisy/src/params.h.

HOST_DIR := build/host
HOST_CXXFLAGS := -std=gnu++17 -O2 -g -Wall -Wextra -Werror -Idaisy/src -Ihost
GTEST_CFLAGS := $(shell pkg-config --cflags gtest_main)
GTEST_LIBS := $(shell pkg-config --libs gtest_main)
TEST_SOURCES := $(wildcard tests/*.cpp)
DSP_HEADERS := $(wildcard daisy/src/*.h daisy/src/dsp/*.h tests/*.h)
TEST_OBJ_DIR := $(HOST_DIR)/obj/tests
TEST_OBJECTS := $(TEST_SOURCES:tests/%.cpp=$(TEST_OBJ_DIR)/%.o)
HOST_JOBS := $(shell nproc)
TEST_JOBS ?= $(HOST_JOBS)

# Parallel by default; an explicit -j on the command line wins.
ifeq ($(filter -j%,$(MAKEFLAGS)),)
MAKEFLAGS += -j$(HOST_JOBS)
endif

host: $(HOST_DIR)/tests $(HOST_DIR)/render

# Rewritten only when the set of test sources changes, so a removed test file relinks the binary without it.
$(TEST_OBJ_DIR)/sources: FORCE | $(TEST_OBJ_DIR)
	@echo '$(TEST_SOURCES)' | cmp -s - $@ || echo '$(TEST_SOURCES)' > $@

# Also deletes the objects and dependency files of removed test sources: nothing would reuse them.
$(HOST_DIR)/tests: $(TEST_OBJECTS) $(TEST_OBJ_DIR)/sources
	rm -f $(filter-out $(TEST_OBJECTS) $(TEST_OBJECTS:.o=.d) $(TEST_OBJ_DIR)/sources,$(wildcard $(TEST_OBJ_DIR)/*))
	$(CXX) $(TEST_OBJECTS) -o $@ $(GTEST_LIBS)

$(TEST_OBJ_DIR)/%.o: tests/%.cpp | $(TEST_OBJ_DIR)
	$(CXX) $(HOST_CXXFLAGS) $(GTEST_CFLAGS) -MMD -MP -c $< -o $@

-include $(TEST_OBJECTS:.o=.d)

$(HOST_DIR)/render: host/render.cpp host/wav.h $(DSP_HEADERS) | $(HOST_DIR)
	$(CXX) $(HOST_CXXFLAGS) host/render.cpp -o $@

$(HOST_DIR)/gen_midi_doc: host/gen_midi_doc.cpp $(DSP_HEADERS) | $(HOST_DIR)
	$(CXX) $(HOST_CXXFLAGS) host/gen_midi_doc.cpp -o $@

$(HOST_DIR) $(TEST_OBJ_DIR):
	mkdir -p $@

FORCE:

# Every test in its own process, TEST_JOBS at a time: a passing test's output is dropped, a failing one's printed.
test: host check-midi-doc
	@list=$$($(HOST_DIR)/tests --gtest_list_tests) || exit 1; \
	names=$$(printf '%s\n' "$$list" | awk '/^[^ ]/ {suite = $$1} /^  / {print suite $$1}'); \
	[ -n "$$names" ] || { echo "no host tests listed"; exit 1; }; \
	n=$$(printf '%s\n' "$$names" | wc -l); \
	printf '%s\n' "$$names" | xargs -P $(TEST_JOBS) -I {} \
	  sh -c 'out=$$("$$0" --gtest_filter="$$1" 2>&1) || { printf "%s\n" "$$out"; exit 1; }' $(HOST_DIR)/tests {} \
	  && echo "$$n host tests passed"

midi-doc: $(HOST_DIR)/gen_midi_doc
	$(HOST_DIR)/gen_midi_doc > docs/MIDI.md

# Fails when docs/MIDI.md is not what `make midi-doc` would write.
check-midi-doc: $(HOST_DIR)/gen_midi_doc
	$(HOST_DIR)/gen_midi_doc | diff -u docs/MIDI.md -

clean:
	rm -rf build

# Every pedal host a release ships firmware for (daisy/Makefile BOARD=).
BOARDS := hothouse burningbungalow terrarium funbox
RELEASE_DIR := build/release
# Release assets in build/release: bad_tape_<board>.bin for every board, editor.html, THIRD_PARTY_NOTICES.txt (from
# the latest GitHub release) and SHA256SUMS. Refuses a tree with tracked changes (the build id would read +dirty).
release:
	@test -z "$$(git status --porcelain --untracked-files=no)" || { echo "release: commit tracked changes first (the build id would be +dirty)" >&2; exit 1; }
	rm -rf $(RELEASE_DIR) && mkdir -p $(RELEASE_DIR)
	for b in $(BOARDS); do $(MAKE) -C daisy BOARD=$$b || exit 1; done
	for b in $(BOARDS); do cp daisy/build/$$b/bad_tape.bin $(RELEASE_DIR)/bad_tape_$$b.bin || exit 1; done
	$(MAKE) -C editor html
	cp editor/dist/editor.html $(RELEASE_DIR)/
	gh release download --pattern THIRD_PARTY_NOTICES.txt --dir $(RELEASE_DIR)
	cd $(RELEASE_DIR) && sha256sum bad_tape_*.bin editor.html THIRD_PARTY_NOTICES.txt > SHA256SUMS

.PHONY: host test midi-doc check-midi-doc clean release FORCE
