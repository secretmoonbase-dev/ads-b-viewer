# ads-b-viewer core slices: pure modules + their test binaries.
# Objects live in build/ (generated, never committed).

CXX      := g++
# -MMD -MP: emit a .d next to each .o listing every header actually
# included (found at the bottom), so editing a shared header rebuilds
# every object compiled against it. The hand-listed header prereqs
# below are documentation; the .d files are the dependency truth.
CXXFLAGS := -std=c++23 -Wall -Werror -pedantic -MMD -MP -Isource -Isource/third_party
CURL_CFLAGS := $(shell pkg-config --cflags libcurl)
CURL_LIBS   := $(shell pkg-config --libs libcurl)
SDL_CFLAGS  := $(shell pkg-config --cflags sdl2 SDL2_image)
SDL_LIBS    := $(shell pkg-config --libs sdl2 SDL2_image)
BUILD    := build

.PHONY: test probe app clean

# test: build every test binary, then run all of them.
test: $(BUILD)/test_config_kv $(BUILD)/test_viewer_config $(BUILD)/test_projection $(BUILD)/test_ingest $(BUILD)/test_track_store $(BUILD)/test_tile_ring $(BUILD)/test_tile_fill $(BUILD)/test_tile_pump $(BUILD)/test_viewport $(BUILD)/test_e2e_replay $(BUILD)/test_track_persist $(BUILD)/test_color_band $(BUILD)/test_label $(BUILD)/test_plane_glyph $(BUILD)/test_toggle_panel $(BUILD)/test_font_stb $(BUILD)/test_controls $(BUILD)/test_status_bar $(BUILD)/test_plane_panel $(BUILD)/test_plane_pick $(BUILD)/test_qrcode $(BUILD)/test_plane_photo $(BUILD)/test_config_defaults $(BUILD)/test_receiver_site
	@$(BUILD)/test_config_kv
	@$(BUILD)/test_viewer_config
	@$(BUILD)/test_projection
	@$(BUILD)/test_ingest
	@$(BUILD)/test_track_store
	@$(BUILD)/test_tile_ring
	@$(BUILD)/test_tile_fill
	@$(BUILD)/test_tile_pump
	@$(BUILD)/test_viewport
	@$(BUILD)/test_e2e_replay
	@$(BUILD)/test_track_persist
	@$(BUILD)/test_color_band
	@$(BUILD)/test_label
	@$(BUILD)/test_plane_glyph
	@$(BUILD)/test_toggle_panel
	@$(BUILD)/test_font_stb
	@$(BUILD)/test_controls
	@$(BUILD)/test_status_bar
	@$(BUILD)/test_plane_panel
	@$(BUILD)/test_plane_pick
	@$(BUILD)/test_qrcode
	@$(BUILD)/test_plane_photo
	@$(BUILD)/test_config_defaults
	@$(BUILD)/test_receiver_site

# plane_glyph is pure: the aircraft silhouette outline, rotated to heading
# (story 15). Rotation math only; window placement is render_glue's.
$(BUILD)/test_plane_glyph: $(BUILD)/test_plane_glyph.o $(BUILD)/plane_glyph.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# toggle_panel is pure: the gear menu's layout and tap handling (stories 31-32).
$(BUILD)/test_toggle_panel: $(BUILD)/test_toggle_panel.o $(BUILD)/toggle_panel.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# plane_panel is pure: the stats sidebar's geometry and tap rules (Issue 11,
# Decision 0015); the half-open contains rule is borrowed from toggle_panel.
$(BUILD)/test_plane_panel: $(BUILD)/test_plane_panel.o $(BUILD)/plane_panel.o $(BUILD)/toggle_panel.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# plane_pick is pure (Issue 11): the anchor world pixel arrives as a
# parameter (map_paint is SDL shell), so the projection math and the
# entry type's own links carry the test.
$(BUILD)/test_plane_pick: $(BUILD)/test_plane_pick.o $(BUILD)/plane_pick.o $(BUILD)/track_store.o $(BUILD)/ingest.o $(BUILD)/projection.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# qrcode is pure (Issue 12, Decision 0016): text in, module matrix out.
# The Nayuki encoder is vendored verbatim under source/third_party/nayuki
# - a real translation unit with its own .o (not the stb IMPLEMENTATION
# pattern), so it stands outside the generic source/%.cpp rule.
$(BUILD)/test_qrcode: $(BUILD)/test_qrcode.o $(BUILD)/qrcode.o $(BUILD)/qrcodegen.o
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BUILD)/qrcodegen.o: source/third_party/nayuki/qrcodegen.cpp source/third_party/nayuki/qrcodegen.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# plane_photo is pure (Issue 12, Decision 0016): the planespotters answer's
# parse and TTL cache. The nlohmann include lands via -Isource/third_party,
# the same vendored header ingest reads with.
$(BUILD)/test_plane_photo: $(BUILD)/test_plane_photo.o $(BUILD)/plane_photo.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# font_stb is the vendored stb_truetype wrapper (story 18): file I/O at the
# seam, but the seam itself is deterministic, so it is tested like
# track_persist - scratch files under build/ plus the ratified host font.
$(BUILD)/test_font_stb: $(BUILD)/test_font_stb.o $(BUILD)/font_stb.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# color_band is pure: the band table parse plus its lookup (stories 16-17).
$(BUILD)/test_color_band: $(BUILD)/test_color_band.o $(BUILD)/color_band.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# label is pure: text selection and placement below an icon (story 18).
$(BUILD)/test_label: $(BUILD)/test_label.o $(BUILD)/label.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# status_bar is pure (Issue 06): chip text and geometry out of store +
# viewport + rate state. The counts lean on viewport's culling (hence
# projection), the entry type is track_store over ingest state, the band
# sentinels and the Rect are header-only, and the test's layout_for pulls
# in toggle_panel.
$(BUILD)/test_status_bar: $(BUILD)/test_status_bar.o $(BUILD)/status_bar.o $(BUILD)/viewport.o $(BUILD)/projection.o $(BUILD)/track_store.o $(BUILD)/ingest.o $(BUILD)/toggle_panel.o
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BUILD)/test_config_kv: $(BUILD)/test_config_kv.o $(BUILD)/config_kv.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# config_defaults is pure (Decision 0017): the first-run table's guard test
# runs it through viewer_config::validate — defaults can never drift from
# the operator schema.
$(BUILD)/test_config_defaults: $(BUILD)/test_config_defaults.o $(BUILD)/config_defaults.o $(BUILD)/receiver_site.o $(BUILD)/viewer_config.o $(BUILD)/color_band.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# receiver_site is pure-parse + thin-read (Decision 0017): the tests feed
# text; the read is a file stream over the same parse.
$(BUILD)/test_receiver_site: $(BUILD)/test_receiver_site.o $(BUILD)/receiver_site.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# viewer_config types color_bands through color_band (story 19).
$(BUILD)/test_viewer_config: $(BUILD)/test_viewer_config.o $(BUILD)/viewer_config.o $(BUILD)/color_band.o
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BUILD)/test_projection: $(BUILD)/test_projection.o $(BUILD)/projection.o
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BUILD)/test_ingest: $(BUILD)/test_ingest.o $(BUILD)/ingest.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# track_store is pure, but its input type is ingest's validated state.
$(BUILD)/test_track_store: $(BUILD)/test_track_store.o $(BUILD)/track_store.o $(BUILD)/ingest.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# tile_ring is pure: projection's math plus its own selection logic.
$(BUILD)/test_tile_ring: $(BUILD)/test_tile_ring.o $(BUILD)/tile_ring.o $(BUILD)/projection.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# tile_fill is pure (Decision 0011): a map hole and the cached tiles decide
# the overscale fill; TileIndex is a header type, so no projection.cpp here.
$(BUILD)/test_tile_fill: $(BUILD)/test_tile_fill.o $(BUILD)/tile_fill.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# tile_pump is pure (Decision 0011): queue order and token admission from
# numbers alone; TileIndex is a header type, so no projection.cpp here.
$(BUILD)/test_tile_pump: $(BUILD)/test_tile_pump.o $(BUILD)/tile_pump.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# viewport is pure: pan goes through projection's world-pixel round-trip.
$(BUILD)/test_viewport: $(BUILD)/test_viewport.o $(BUILD)/viewport.o $(BUILD)/projection.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# controls is pure over the SDL event structs (frame batching, 2026-11-01):
# its test hand-builds SDL_Event values, so no SDL runtime links into
# make test; only compiling needs the SDL headers. Issue 11 adds the
# sidebar's pure module to the link (tap_at composes both panels' rules).
$(BUILD)/test_controls: $(BUILD)/test_controls.o $(BUILD)/controls.o $(BUILD)/viewport.o $(BUILD)/projection.o $(BUILD)/toggle_panel.o $(BUILD)/plane_panel.o
	$(CXX) $(CXXFLAGS) $^ -o $@
$(BUILD)/test_controls.o: source/tests/test_controls.cpp source/tests/check.hpp source/controls.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) -c $< -o $@
$(BUILD)/controls.o: source/controls.cpp source/controls.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) -c $< -o $@

# test_e2e_replay is the spec's --replay seam (0003): the replay adapter plus
# the pure ingest/track store end-to-end. The adapter is libcurl-linked (it
# is the I/O shell), but this test only takes its file paths — no network,
# no SDL. It sleeps the fixtures' captured pace (~9 s) by design.
$(BUILD)/test_e2e_replay: $(BUILD)/test_e2e_replay.o $(BUILD)/ingest_adapter.o $(BUILD)/ingest.o $(BUILD)/track_store.o
	$(CXX) $(CXXFLAGS) $^ $(CURL_LIBS) -o $@
$(BUILD)/ingest_adapter.o: source/ingest_adapter.cpp source/ingest_adapter.hpp source/ingest.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(CURL_CFLAGS) -c $< -o $@

# track_persist is the reboot wrapper beside the pure store (story 26): its
# test drives the file seam on scratch paths under build/, like record/replay.
$(BUILD)/test_track_persist: $(BUILD)/test_track_persist.o $(BUILD)/track_persist.o $(BUILD)/track_store.o $(BUILD)/ingest.o
	$(CXX) $(CXXFLAGS) $^ -o $@

# render_glue is the SDL shell (0009): never linked into make test (no SDL
# in unit tests - spec's testing decisions). Proof is the probe harness:
# make probe, then SDL_VIDEODRIVER=dummy ./build/render_probe — pixel
# checks on the Plan 02 fixture ring, canvas saved to build/render_probe.bmp.
# map_paint is the tile painter split from render_glue (guard payment,
# Issue 06): SDL shell like render_glue, so the same flag rule and the
# same rule that it never links into make test. chrome is the chrome-draw
# split (the named extraction in Design/Module Size Guards, paid by
# Issue 12): SDL shell likewise.
$(BUILD)/map_paint.o: source/map_paint.cpp source/map_paint.hpp source/render_glue.hpp source/tile_fill.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(CURL_CFLAGS) -c $< -o $@
$(BUILD)/chrome.o: source/chrome.cpp source/chrome.hpp source/plane_photo.hpp source/qrcode.hpp source/render_glue.hpp source/status_bar.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) -c $< -o $@
$(BUILD)/render_glue.o: source/render_glue.cpp source/render_glue.hpp source/chrome.hpp source/map_paint.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(CURL_CFLAGS) -c $< -o $@
# The probe's chip/legend checks call status_bar directly (chip_box, stats_of),
# so it links the pure module too — status_bar stays out of make test's SDL rule
# set by nature (it needs no SDL flags at all).
$(BUILD)/render_probe: $(BUILD)/render_probe.o $(BUILD)/render_glue.o $(BUILD)/chrome.o $(BUILD)/map_paint.o $(BUILD)/color_band.o $(BUILD)/font_stb.o $(BUILD)/ingest.o $(BUILD)/label.o $(BUILD)/plane_glyph.o $(BUILD)/plane_panel.o $(BUILD)/projection.o $(BUILD)/qrcode.o $(BUILD)/qrcodegen.o $(BUILD)/status_bar.o $(BUILD)/tile_fetch.o $(BUILD)/tile_fill.o $(BUILD)/tile_ring.o $(BUILD)/toggle_panel.o $(BUILD)/track_store.o $(BUILD)/viewport.o
	$(CXX) $(CXXFLAGS) $^ $(CURL_LIBS) $(SDL_LIBS) -o $@
$(BUILD)/render_probe.o: source/tools/render_probe.cpp source/chrome.hpp source/render_glue.hpp source/map_paint.hpp source/status_bar.hpp source/tile_fetch.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(CURL_CFLAGS) -c $< -o $@

# app: the viewer binary — SDL/libcurl glue, built but never run by make
# targets. Running needs the config file at the Decision 0004 path.
# event_loop is the frame loop main.cpp held (guard payment, Issue 06):
# SDL glue like render_glue, so the same flag rule and the same rule that
# it never links into make test.
app: $(BUILD)/ads-b-viewer
$(BUILD)/ads-b-viewer: $(BUILD)/main.o $(BUILD)/render_glue.o $(BUILD)/chrome.o $(BUILD)/map_paint.o $(BUILD)/event_loop.o $(BUILD)/color_band.o $(BUILD)/config_defaults.o $(BUILD)/config_kv.o $(BUILD)/receiver_site.o $(BUILD)/controls.o $(BUILD)/font_stb.o $(BUILD)/ingest.o $(BUILD)/ingest_adapter.o $(BUILD)/label.o $(BUILD)/plane_glyph.o $(BUILD)/plane_panel.o $(BUILD)/plane_photo.o $(BUILD)/plane_photo_fetch.o $(BUILD)/plane_pick.o $(BUILD)/projection.o $(BUILD)/qrcode.o $(BUILD)/qrcodegen.o $(BUILD)/status_bar.o $(BUILD)/tile_fetch.o $(BUILD)/tile_fill.o $(BUILD)/tile_pump.o $(BUILD)/tile_ring.o $(BUILD)/toggle_panel.o $(BUILD)/track_persist.o $(BUILD)/track_store.o $(BUILD)/viewer_config.o $(BUILD)/viewport.o
	$(CXX) $(CXXFLAGS) $^ $(CURL_LIBS) $(SDL_LIBS) -o $@
$(BUILD)/main.o: source/main.cpp source/chrome.hpp source/config_defaults.hpp source/controls.hpp source/event_loop.hpp source/map_paint.hpp source/receiver_site.hpp source/render_glue.hpp source/tile_fetch.hpp source/tile_pump.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(CURL_CFLAGS) -c $< -o $@
$(BUILD)/event_loop.o: source/event_loop.cpp source/event_loop.hpp source/controls.hpp source/ingest_adapter.hpp source/tile_ring.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(CURL_CFLAGS) -c $< -o $@

# tile_fetch is a thin libcurl wrapper: never linked into make test (no
# network in unit tests). Proof is the probe harness: make probe, then
# ./build/tile_fetch_probe <scratch cache dir> — operator spot-check pattern.
probe: $(BUILD)/tile_fetch_probe $(BUILD)/render_probe $(BUILD)/plane_photo_probe
$(BUILD)/tile_fetch_probe: $(BUILD)/tile_fetch_probe.o $(BUILD)/tile_fetch.o $(BUILD)/tile_pump.o $(BUILD)/tile_ring.o $(BUILD)/projection.o
	$(CXX) $(CXXFLAGS) $^ $(CURL_LIBS) -o $@
$(BUILD)/tile_fetch_probe.o: source/tools/tile_fetch_probe.cpp source/tile_fetch.hpp source/tile_pump.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(CURL_CFLAGS) -c $< -o $@

# plane_photo_probe proves the photo chain live (Issue 12): JSON, parse,
# image bytes, nothing written. The config half is the same schema load
# main does, so the probe runs with the host's real User-Agent.
$(BUILD)/plane_photo_probe: $(BUILD)/plane_photo_probe.o $(BUILD)/plane_photo_fetch.o $(BUILD)/plane_photo.o $(BUILD)/config_kv.o $(BUILD)/viewer_config.o $(BUILD)/color_band.o
	$(CXX) $(CXXFLAGS) $^ $(CURL_LIBS) -o $@
$(BUILD)/plane_photo_probe.o: source/tools/plane_photo_probe.cpp source/plane_photo_fetch.hpp source/config_kv.hpp source/viewer_config.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(CURL_CFLAGS) -c $< -o $@

# The fetch shell is libcurl: same CURL_CFLAGS rule tile_fetch keeps
# (the Pi's dev-package layout needs the explicit include flags).
$(BUILD)/plane_photo_fetch.o: source/plane_photo_fetch.cpp source/plane_photo_fetch.hpp source/plane_photo.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(CURL_CFLAGS) -c $< -o $@
$(BUILD)/tile_fetch.o: source/tile_fetch.cpp source/tile_fetch.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(CURL_CFLAGS) -c $< -o $@

$(BUILD)/test_tile_ring.o: source/tests/test_tile_ring.cpp source/tests/check.hpp source/tile_ring.hpp source/projection/tile_index.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# viewer_config.cpp leans on the color_band header for the band table.
$(BUILD)/viewer_config.o: source/viewer_config.cpp source/viewer_config.hpp source/color_band.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# projection.cpp leans on the map subpackage header.
$(BUILD)/projection.o: source/projection.cpp source/projection.hpp source/projection/tile_index.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# Every test binary shares the check.hpp harness, so it is a prerequisite here.
$(BUILD)/test_%.o: source/tests/test_%.cpp source/tests/check.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/%.o: source/%.cpp source/%.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD):
	@mkdir -p $(BUILD)

# Compiler-generated header dependencies: each .o owns a .d naming the
# headers it was compiled against. -MP keeps them valid across header
# moves. Objects built before this existed have no .d and stale edges
# were already seen (ingest.hpp layout change segfaulted a stale
# track_store.o), so a clean rebuild is due once after landing.
-include $(wildcard $(BUILD)/*.d)

clean:
	@rm -rf $(BUILD)
