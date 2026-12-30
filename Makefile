KESTREL_BIN ?= $(shell test -x ../kestrel/target/release/kestrel && echo ../kestrel/target/release/kestrel || command -v kestrel)
# Homebrew's kestrel replaces LIBRARY_PATH and would link the installed engine, not this checkout's.
override KESTREL_BIN := $(shell tools/real_compiler.sh "$(KESTREL_BIN)")
BUILD ?= build
BREW_PREFIX ?= $(shell brew --prefix 2>/dev/null || echo /usr/local)
ifeq ($(shell uname -s),Darwin)
CXX_RUNTIME ?= c++
else
CXX_RUNTIME ?= stdc++
endif
PYTHON ?= python3
LIB_PATH := $(abspath $(BUILD))/engine:$(abspath $(BUILD))/yoga:$(abspath $(BUILD))/third_party/quickjs:$(BREW_PREFIX)/lib
KUI_LINKS := --link kui --link yogacore --link kui_quickjs --link $(CXX_RUNTIME) --link SDL3 --link freetype --link harfbuzz --link unibreak --link fribidi --link sqlite3 --link curl
# The engine decodes WebP with this library where a Linux computer has it (engine/CMakeLists.txt).
ifeq ($(shell uname -s),Linux)
KUI_LINKS += $(shell pkg-config --exists libwebp && echo --link webp)
endif
KESTREL_APP := LIBRARY_PATH="$(LIB_PATH)" $(KESTREL_BIN) build $(KUI_LINKS) --root .
KESTREL_RUN := LIBRARY_PATH="$(LIB_PATH)" $(KESTREL_BIN) run --root .

.PHONY: all engine test test.kui test.tools test.updates test.crashes test.signin test.live test.outbox test.agents test.reader test.sanitize counter app app.chat app.chat.bridge app.kmusic apps.mac run dev verify clean docs.build docs.check docs.coverage docs.reference docs.examples

all: engine

engine:
	@if [ ! -f $(BUILD)/build.ninja ]; then \
		cmake -S . -B $(BUILD) -G Ninja -DCMAKE_BUILD_TYPE=Release; \
	fi
	@if [ -f $(BUILD)/build.ninja ]; then \
		ninja -C $(BUILD); \
	else \
		cmake --build $(BUILD); \
	fi

test: engine
	ctest --test-dir $(BUILD) --output-on-failure

LONGLIST = KUI_HEADLESS=1 KUI_FRAME_MS=16 KUI_SCALE=1 KUI_FRAMES=210 KUI_SCRIPT=tests/kui/longlist.script
test.kui: engine
	LIBRARY_PATH="$(LIB_PATH)" $(KESTREL_BIN) test .
	$(KESTREL_RUN) tests/kui/stylevalues.kes
	$(KESTREL_RUN) tests/kui/keyboard.kes
	KUI_HEADLESS=1 $(KESTREL_RUN) tests/kui/preferences.kes
	KUI_HEADLESS=1 $(KESTREL_RUN) tests/kui/database.kes
	KUI_HEADLESS=1 $(KESTREL_RUN) tests/kui/secrets.kes
	$(KESTREL_RUN) tests/kui/stylecompose.kes
	$(KESTREL_RUN) tests/kui/controlbindings.kes
	$(KESTREL_RUN) tests/kui/widgets.kes
	$(KESTREL_RUN) tests/kui/filterlayers.kes
	$(KESTREL_RUN) tests/kui/list.kes
	$(KESTREL_RUN) tests/kui/scrollglide.kes
	$(KESTREL_RUN) tests/kui/updates.kes
	$(KESTREL_RUN) tests/kui/crashes.kes
	$(KESTREL_RUN) tests/kui/lyrics.kes
	$(KESTREL_RUN) tests/kui/kmusic_poll.kes
	KUI_HEADLESS=1 $(KESTREL_RUN) tests/kui/kmusic_login.kes
	$(KESTREL_APP) tests/kui/textedit.kes -o $(BUILD)/test-textedit
	./$(BUILD)/test-textedit
	$(KESTREL_APP) tests/kui/slider.kes -o $(BUILD)/test-slider
	./$(BUILD)/test-slider
	$(KESTREL_APP) tests/kui/clock.kes -o $(BUILD)/test-clock
	KUI_HEADLESS=1 KUI_FRAME_MS=16 KUI_FRAMES=60 KUI_SCRIPT=tests/kui/clock.script ./$(BUILD)/test-clock
	$(KESTREL_APP) tests/kui/frames.kes -o $(BUILD)/test-frames
	KUI_HEADLESS=1 KUI_FRAME_MS=16 KUI_FRAMES=60 KUI_SCRIPT=tests/kui/clock.script ./$(BUILD)/test-frames
	$(KESTREL_APP) tests/kui/closing.kes -o $(BUILD)/test-closing
	KUI_HEADLESS=1 KUI_FRAME_MS=16 KUI_FRAMES=60 KUI_SCRIPT=tests/kui/closing.script ./$(BUILD)/test-closing counter://first
	$(KESTREL_APP) tests/kui/ownclose.kes -o $(BUILD)/test-ownclose
	KUI_HEADLESS=1 KUI_FRAME_MS=16 KUI_FRAMES=60 KUI_SCRIPT=tests/kui/ownclose.script ./$(BUILD)/test-ownclose
	$(KESTREL_APP) tests/kui/interaction.kes -o $(BUILD)/test-interaction
	KUI_HEADLESS=1 KUI_FRAMES=30 KUI_SCRIPT=tests/kui/interaction.script ./$(BUILD)/test-interaction
	$(KESTREL_APP) tests/kui/chart.kes -o $(BUILD)/test-chart
	KUI_HEADLESS=1 KUI_FRAMES=60 KUI_SCRIPT=tests/kui/chart.script ./$(BUILD)/test-chart
	$(KESTREL_APP) tests/kui/chart_layout.kes -o $(BUILD)/test-chart-layout
	KUI_HEADLESS=1 KUI_FRAMES=3 KUI_TREE=$(BUILD)/chart-layout-tree.json ./$(BUILD)/test-chart-layout
	$(PYTHON) tests/tools/check_chart_layout.py $(BUILD)/chart-layout-tree.json
	$(KESTREL_APP) tests/kui/routing.kes -o $(BUILD)/test-routing
	KUI_HEADLESS=1 KUI_FRAMES=40 KUI_SCRIPT=tests/kui/routing.script ./$(BUILD)/test-routing
	$(KESTREL_APP) tests/kui/startup.kes -o $(BUILD)/test-startup
	KUI_HEADLESS=1 KUI_FRAMES=3 ./$(BUILD)/test-startup
	$(KESTREL_APP) tests/kui/longlist.kes -o $(BUILD)/test-longlist
	rm -rf $(BUILD)/longlist && mkdir -p $(BUILD)/longlist/list $(BUILD)/longlist/all
	$(LONGLIST) KUI_SNAPSHOT_DIR=$(BUILD)/longlist/list ./$(BUILD)/test-longlist
	ALL_ROWS=1 $(LONGLIST) KUI_SNAPSHOT_DIR=$(BUILD)/longlist/all ./$(BUILD)/test-longlist
	diff -rq $(BUILD)/longlist/list $(BUILD)/longlist/all
	KESTREL_BIN="$(KESTREL_BIN)" LIBRARY_PATH="$(LIB_PATH)" $(PYTHON) tests/kui/ergonomics.py
	KESTREL_BIN="$(KESTREL_BIN)" $(PYTHON) -m unittest discover -s tests/tools -p test_hot_state.py -q

# Packages an app twice, serves the newer one on this computer and lets the older one update itself.
test.updates: engine
	$(KESTREL_APP) tests/kui/updatesapp.kes -o $(BUILD)/test-updates
	cd tests/tools && KUI_BUILD_DIR=$(abspath $(BUILD)) $(PYTHON) -m unittest test_updates

# Packages an app, ends it in every way an app can end and sends the reports to this computer.
test.crashes: engine
	$(KESTREL_APP) tests/kui/crashapp.kes -o $(BUILD)/test-crashes
	cd tests/tools && KUI_BUILD_DIR=$(abspath $(BUILD)) $(PYTHON) -m unittest test_crashes

# Signs an app in through a pretend server on this computer.
test.signin: engine
	$(KESTREL_APP) tests/kui/signinapp.kes -o $(BUILD)/test-signin
	cd tests/tools && KUI_BUILD_DIR=$(abspath $(BUILD)) $(PYTHON) -m unittest test_signin

# Holds an app's live connection to a pretend server on this computer.
test.live: engine
	$(KESTREL_APP) tests/kui/liveapp.kes -o $(BUILD)/test-live
	cd tests/tools && KUI_BUILD_DIR=$(abspath $(BUILD)) $(PYTHON) -m unittest test_live

test.outbox: engine
	$(KESTREL_APP) tests/kui/outboxapp.kes -o $(BUILD)/test-outbox
	cd tests/tools && KUI_BUILD_DIR=$(abspath $(BUILD)) $(PYTHON) -m unittest test_outbox

test.agents: engine
	$(KESTREL_APP) tests/kui/agentapp.kes -o $(BUILD)/test-agents
	cd tests/tools && KUI_BUILD_DIR=$(abspath $(BUILD)) $(PYTHON) -m unittest test_agents

# Reads and uses apps as Orca and the media controls of a desktop do. Linux only, inside a display and a session bus:
#   dbus-run-session -- xvfb-run -a make test.reader
test.reader: engine
	$(KESTREL_APP) tests/kui/readerapp.kes -o $(BUILD)/test-reader
	$(KESTREL_APP) tests/kui/mediaapp.kes -o $(BUILD)/test-media
	cd tests/tools && KUI_BUILD_DIR=$(abspath $(BUILD)) $(PYTHON) -m unittest test_screen_reader test_media_controls

test.tools:
	$(PYTHON) -m unittest discover -s tests/tools -q

test.sanitize:
	cmake -S . -B $(BUILD)/asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DKUI_SANITIZERS=ON
	cmake --build $(BUILD)/asan
	ctest --test-dir $(BUILD)/asan -L cpu --output-on-failure

counter: engine
	$(KESTREL_APP) docs/site/examples/getting-started/counter.kes -o $(BUILD)/counter

app: engine
	$(KESTREL_APP) apps/tempo/tempo.kes -o $(BUILD)/tempo

app.chat: engine
	$(KESTREL_APP) apps/chat/app.kes -o $(BUILD)/chat

# The helper that links Chat to WhatsApp. Chat's demo runs without it.
app.chat.bridge:
	CARGO_TARGET_DIR="$(abspath $(BUILD))/chat-bridge" cargo build --release --locked --manifest-path apps/chat/bridge/Cargo.toml

app.kmusic: engine
	$(KESTREL_APP) apps/kmusic/app.kes -o $(BUILD)/kmusic

apps.mac: app.chat app.kmusic
	tools/package/macos_apps.sh

run: counter
	./$(BUILD)/counter

# Development only: rebuilds APP on each save and keeps its state and window (docs/site/guides/hot-reload.md).
dev: engine
	@test -n "$(APP)" || { echo 'usage: make dev APP=path/to/app.kes' >&2; exit 2; }
	$(PYTHON) tools/dev.py --compiler "$(KESTREL_BIN)" --build-dir $(BUILD) "$(APP)"

verify: test test.kui test.updates test.crashes test.signin test.live test.outbox test.agents

clean:
	rm -rf $(BUILD)

docs.build:
	mkdocs build --strict

docs.check: docs.build
	$(PYTHON) tools/docs/check_links.py site

docs.coverage:
	$(PYTHON) tools/doc_coverage.py
	$(KESTREL_BIN) doc kui --root . --out docs/site/reference/kui --check
	$(PYTHON) tools/docs/engine_reference.py --check

# Writes the API reference pages from the source comments.
docs.reference:
	$(KESTREL_BIN) doc kui --root . --out docs/site/reference/kui
	$(PYTHON) tools/docs/engine_reference.py

docs.examples:
	$(PYTHON) tools/docs/check_examples.py
	$(PYTHON) tools/docs/render_examples.py --check $(CLIP_CHECK)
