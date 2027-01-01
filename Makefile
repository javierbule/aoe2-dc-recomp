.DEFAULT_GOAL := all

TARGET = build/aoe2dc.elf
PYTHON ?= python3

PORT_OBJS = \
	src/main.o src/probe.o src/media.o src/media_reader.o src/movie_clock.o src/player.o src/aica_fw.o src/aica_reverb.o \
	src/dc_live_play.o src/ps2_ui.o src/menu_layout.o src/ps2_campaign_progress.o src/genie_data.o \
	src/drs.o src/ps2_campaign.o src/ps2_scenario.o src/ps2_trigger_save.o src/ps2_object.o src/ps2_object_update.o \
	src/ps2_action.o src/ps2_action_dispatch.o src/ps2_action_factory.o \
	src/ps2_action_core_a.o src/ps2_action_core_b.o src/ps2_event.o src/ps2_command_buffer.o src/ps2_net_order.o src/ps2_net_bytes.o src/ps2_net_match.o src/ps2_net_game.o src/ps2_net_lan.o src/ps2_net_wire.o src/dc_net_lan.o src/dc_net_guard.o src/dc_net_cable.o src/ps2_net_modem.o src/dc_net_modem.o src/ps2_technology.o \
	src/ps2_group.o src/ps2_formation.o src/ps2_group_move.o src/ps2_group_order.o src/ps2_tribe.o src/ps2_tracker.o src/ps2_action_attack.o \
	src/ps2_action_build.o src/ps2_action_gather.o src/ps2_action_k3.o src/ps2_action_k67.o \
	src/ps2_action_k6A.o src/ps2_action_k6E.o src/ps2_action_k7A.o src/ps2_action_k7C.o \
	src/ps2_action_k87.o src/ps2_action_make.o src/ps2_action_missile.o src/ps2_action_move.o \
	src/ps2_terrain.o src/ps2_random.o src/ps2_math.o src/ps2_sprite.o src/ps2_spatial.o \
	src/ps2_path.o src/ps2_behavior.o src/ps2_visibility.o src/ps2_sound.o src/ps2_combat.o \
	src/ps2_triggers.o src/ps2_ai.o src/ps2_ai_units.o src/ps2_ai_transport.o src/ps2_ai_script.o src/ps2_ai_walls.o src/ps2_ai_defence.o src/ps2_ai_town.o src/ps2_ai_notice.o src/ps2_ai_site.o src/ps2_ai_plan.o src/ps2_rms.o src/ps2_rms_gen.o src/ps2_audio.o src/ps2_live_world.o src/ps2_score.o \
 src/ps2_live_save.o src/ps2_live_help.o src/dc_live_help.o src/dc_live_keys.o src/dc_live_pad.o src/dc_live_order.o src/dc_live_net.o src/dc_net_menu.o src/dc_saves.o src/dc_boot_card.o src/ps2_tech_tree.o src/dc_tech_tree.o src/ps2_history.o src/dc_history.o src/ps2_hotkeys.o src/dc_hotkeys.o src/dc_instructions.o src/ps2_live_terrain_save.o src/ps2_live_object_manifest.o src/ps2_live_visibility_save.o src/ps2_live_clock_save.o src/ps2_live_ai_save.o src/ps2_live_ui_save.o src/ps2_live_vitals_save.o src/ps2_live_index_save.o src/ps2_live_player_lists_save.o src/ps2_live_rally_save.o src/ps2_live_selection_save.o \
	src/dc_kcet_hal.o src/dc_video.o src/ps2_live_economy.o src/ps2_multimedia.o src/ps2_player_profile.o src/dc_credits.o
OBJS = $(addprefix build/obj/,$(PORT_OBJS))

all: $(TARGET)

# make AUTOTEST=1: skip intros, script menu input and dump screens to serial.
ifdef AUTOTEST
CFLAGS += -DAOE2DC_AUTOTEST
endif
# make LIVE_AUTOTEST=1: boot straight into the tutorial and report on serial.
ifdef LIVE_AUTOTEST
CFLAGS += -DAOE2DC_LIVE_AUTOTEST
endif
ifdef AUDIO_TRACE
build/obj/src/ps2_audio.o: CFLAGS += -DPS2_AUDIO_TRACE
endif
# PS2 rounds mul and add separately; forbid fused SH4 fmac in ported bodies.
build/obj/src/ps2_%.o: CFLAGS += -ffp-contract=off

ifneq ($(filter-out help clean test-%,$(if $(MAKECMDGOALS),$(MAKECMDGOALS),all)),)
ifndef KOS_BASE
$(error Load KallistiOS first: source ~/dctools/kos/environ.sh)
endif
include $(KOS_BASE)/Makefile.rules
endif

$(TARGET): $(OBJS)
	kos-cc -o $@ $(OBJS) -lm

MEMORY_FLAGS = -include src/ps2_memory.h
build/obj/src/dc_live_play.o build/obj/src/drs.o: MEMORY_FLAGS =

build/obj/src/%.o: src/%.c Makefile
	@mkdir -p $(@D)
	kos-cc $(CFLAGS) $(CPPFLAGS) $(MEMORY_FLAGS) -MMD -MP -MF $@.d -c $< -o $@

build/obj/src/main.o: src/probe.h src/player.h src/genie_data.h src/dc_kcet_hal.h
build/obj/src/genie_data.o: src/genie_data.h
build/obj/src/drs.o: src/drs.h
build/obj/src/dc_kcet_hal.o: src/dc_kcet_hal.h src/player.h src/drs.h src/genie_data.h src/menu_layout.h src/ps2_campaign.h src/ps2_object.h src/ps2_sprite.h src/ps2_visibility.h src/ps2_random.h src/ps2_ui.h src/ps2_combat.h src/ps2_live_world.h src/ps2_scenario.h src/dc_live_play.h src/dc_instructions.h src/dc_instructions_text.h src/ps2_history.h src/dc_history.h src/dc_credits.h src/ps2_hotkeys.h src/dc_hotkeys.h src/ps2_player_profile.h
build/obj/src/ps2_combat.o: src/ps2_combat.h src/ps2_object.h src/ps2_behavior.h src/ps2_spatial.h src/ps2_path.h src/ps2_math.h src/ps2_random.h src/genie_data.h
build/obj/src/ps2_score.o: src/ps2_score.h src/ps2_math.h
build/obj/src/ps2_triggers.o: src/ps2_triggers.h src/ps2_live_world.h src/ps2_combat.h src/ps2_scenario.h src/ps2_object.h src/ps2_math.h
build/obj/src/ps2_live_world.o: src/ps2_ai_script.h src/ps2_score.h src/ps2_live_world.h src/ps2_group_order.h src/ps2_group_move.h src/ps2_formation.h src/ps2_ai.h src/ps2_triggers.h src/ps2_combat.h src/ps2_object.h src/ps2_object_update.h src/ps2_action.h src/ps2_action_dispatch.h src/ps2_action_factory.h src/ps2_campaign.h src/ps2_scenario.h src/ps2_tribe.h src/ps2_tracker.h src/ps2_group.h src/ps2_spatial.h src/ps2_visibility.h src/ps2_path.h src/ps2_behavior.h src/ps2_terrain.h src/ps2_math.h src/ps2_random.h src/genie_data.h
build/obj/src/ps2_ai_script.o build/obj/src/ps2_ai_walls.o build/obj/src/ps2_ai_defence.o: src/ps2_ai_site.h src/ps2_ai_walls.h src/ps2_ai_units.h src/ps2_ai_script.h src/ps2_ai.h src/ps2_live_world.h src/ps2_campaign.h src/ps2_object.h
build/obj/src/ps2_ai_units.o build/obj/src/ps2_ai_transport.o build/obj/src/ps2_ai_town.o build/obj/src/ps2_ai_notice.o build/obj/src/ps2_ai_site.o: src/ps2_ai_notice.h src/ps2_ai_site.h src/ps2_ai_transport.h src/ps2_ai_units.h src/ps2_ai_script.h src/ps2_ai.h src/ps2_live_world.h src/ps2_group_order.h src/ps2_object.h src/ps2_behavior.h src/ps2_visibility.h src/ps2_random.h src/genie_data.h
build/obj/src/ps2_ai.o build/obj/src/ps2_ai_plan.o: src/ps2_ai_notice.h src/ps2_ai_transport.h src/ps2_ai_plan.h src/ps2_ai_site.h src/ps2_ai_units.h src/ps2_ai_script.h src/ps2_ai.h src/ps2_live_world.h src/ps2_random.h src/genie_data.h
build/obj/src/ps2_rms.o build/obj/src/ps2_rms_gen.o: src/ps2_rms.h src/ps2_rms_gen.h src/ps2_ai_walls.h src/ps2_ai_script.h src/ps2_campaign.h src/ps2_object.h src/ps2_random.h src/ps2_scenario.h src/ps2_visibility.h src/genie_data.h
build/obj/src/dc_live_play.o build/obj/src/dc_live_keys.o: src/dc_live_play.h src/dc_live_keys.h src/dc_hotkeys.h src/ps2_hotkeys.h src/dc_instructions.h src/menu_layout.h src/ps2_live_world.h src/ps2_combat.h src/ps2_campaign.h src/ps2_scenario.h src/ps2_object.h src/ps2_visibility.h src/ps2_ui.h src/drs.h src/genie_data.h
build/obj/src/dc_live_play.o: CFLAGS += -O3
build/obj/src/ps2_ui.o build/obj/src/dc_kcet_hal.o: src/disc_read.h
build/obj/src/ps2_ui.o: src/ps2_ui.h src/dc_labels.h src/dc_misprints.h
build/obj/src/menu_layout.o: src/menu_layout.h src/dc_kcet_hal.h src/ps2_ui.h src/dc_instructions_text.h
build/obj/src/ps2_campaign.o: src/ps2_campaign.h src/ps2_scenario.h src/ps2_object.h src/ps2_sprite.h src/ps2_visibility.h src/genie_data.h
build/obj/src/ps2_scenario.o: src/ps2_scenario.h src/ps2_campaign.h
build/obj/src/ps2_object.o: src/ps2_object.h src/ps2_action.h src/ps2_group.h src/genie_data.h src/ps2_campaign.h src/ps2_scenario.h src/ps2_math.h src/ps2_visibility.h src/ps2_spatial.h src/ps2_sound.h src/ps2_sprite.h
build/obj/src/ps2_action.o: src/ps2_action.h src/ps2_object.h src/genie_data.h src/ps2_scenario.h src/ps2_spatial.h src/ps2_path.h src/ps2_behavior.h src/ps2_tribe.h
build/obj/src/ps2_event.o: src/ps2_event.h
build/obj/src/ps2_technology.o: src/ps2_technology.h src/ps2_event.h src/ps2_tribe.h src/ps2_object.h src/genie_data.h src/ps2_scenario.h src/ps2_spatial.h src/ps2_path.h src/ps2_behavior.h src/ps2_math.h
build/obj/src/ps2_formation.o: src/ps2_group_move.h src/ps2_formation.h src/ps2_group.h src/ps2_object.h src/ps2_path.h src/ps2_behavior.h src/ps2_combat.h src/ps2_tribe.h src/ps2_math.h src/genie_data.h src/ps2_scenario.h src/ps2_spatial.h
build/obj/src/ps2_group_move.o: src/ps2_group_move.h src/ps2_formation.h src/ps2_group.h src/ps2_object.h src/ps2_path.h src/ps2_behavior.h src/ps2_combat.h src/ps2_tribe.h src/ps2_math.h src/genie_data.h src/ps2_scenario.h src/ps2_spatial.h
build/obj/src/ps2_group_order.o: src/ps2_group_order.h src/ps2_group_move.h src/ps2_formation.h src/ps2_group.h src/ps2_object.h src/ps2_path.h src/ps2_behavior.h src/ps2_combat.h src/ps2_tribe.h src/ps2_math.h src/genie_data.h src/ps2_scenario.h src/ps2_spatial.h
build/obj/src/ps2_group.o: src/ps2_group.h src/ps2_object.h src/genie_data.h src/ps2_scenario.h src/ps2_spatial.h src/ps2_path.h src/ps2_behavior.h
build/obj/src/ps2_tribe.o: src/ps2_tribe.h src/ps2_tracker.h src/ps2_object.h src/genie_data.h src/ps2_scenario.h src/ps2_spatial.h src/ps2_path.h src/ps2_behavior.h
build/obj/src/ps2_tracker.o: src/ps2_tracker.h src/ps2_object.h
build/obj/src/ps2_action_attack.o: src/ps2_action_attack.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
build/obj/src/ps2_action_build.o: src/ps2_action_build.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
build/obj/src/ps2_action_gather.o: src/ps2_action_gather.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
build/obj/src/ps2_action_make.o: src/ps2_action_make.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
build/obj/src/ps2_action_missile.o: src/ps2_action_missile.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h src/ps2_random.h src/genie_data.h
build/obj/src/ps2_action_move.o: src/ps2_action_move.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h src/ps2_action_attack.h src/ps2_action_build.h src/ps2_action_gather.h src/ps2_action_k3.h src/ps2_action_k67.h src/ps2_action_k6A.h src/ps2_action_k6E.h src/ps2_action_k7A.h src/ps2_action_k7C.h src/ps2_action_k87.h src/ps2_action_make.h src/ps2_action_missile.h
build/obj/src/ps2_action_dispatch.o: src/ps2_action_dispatch.h src/ps2_action.h src/ps2_action_attack.h src/ps2_action_build.h src/ps2_action_core_a.h src/ps2_action_core_b.h src/ps2_action_gather.h src/ps2_action_k3.h src/ps2_action_k67.h src/ps2_action_k6A.h src/ps2_action_k6E.h src/ps2_action_k7A.h src/ps2_action_k7C.h src/ps2_action_k87.h src/ps2_action_make.h
build/obj/src/ps2_action_factory.o: src/ps2_action_factory.h src/ps2_action.h src/ps2_action_k6A.h src/ps2_behavior.h src/ps2_object.h
build/obj/src/ps2_action_core_a.o: src/ps2_action_core_a.h src/ps2_action_dispatch.h src/ps2_action.h src/ps2_object.h src/ps2_action_gather.h src/ps2_action_k3.h src/ps2_action_missile.h src/ps2_math.h src/ps2_random.h src/ps2_sprite.h
build/obj/src/ps2_action_core_b.o: src/ps2_action_core_b.h src/ps2_action_dispatch.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h src/ps2_math.h src/ps2_path.h
build/obj/src/ps2_action_k3.o: src/ps2_action_k3.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
build/obj/src/ps2_action_k67.o: src/ps2_action_k67.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
build/obj/src/ps2_action_k6A.o: src/ps2_action_k6A.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
build/obj/src/ps2_action_k6E.o: src/ps2_action_k6E.h src/ps2_action.h src/ps2_action_factory.h src/ps2_action_gather.h src/ps2_object.h src/ps2_sound.h src/ps2_visibility.h
build/obj/src/ps2_action_k7A.o: src/ps2_action_k7A.h src/ps2_action.h src/ps2_object.h src/ps2_sound.h
build/obj/src/ps2_action_k7C.o: src/ps2_action_k7C.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
build/obj/src/ps2_action_k87.o: src/ps2_action_k87.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
build/obj/src/ps2_object_update.o: src/ps2_object_update.h src/ps2_object.h src/ps2_action.h src/ps2_sprite.h src/ps2_random.h src/ps2_sound.h
build/obj/src/ps2_terrain.o: src/ps2_terrain.h src/ps2_object.h src/ps2_spatial.h src/ps2_visibility.h src/ps2_random.h src/ps2_math.h src/ps2_scenario.h src/genie_data.h src/ps2_path.h src/ps2_behavior.h
build/obj/src/ps2_random.o: src/ps2_random.h
build/obj/src/ps2_math.o: src/ps2_math.h
build/obj/src/ps2_sprite.o: src/ps2_sprite.h src/ps2_random.h src/genie_data.h src/ps2_campaign.h src/ps2_object.h src/ps2_scenario.h src/ps2_math.h src/ps2_sound.h
build/obj/src/ps2_spatial.o: src/ps2_spatial.h src/ps2_scenario.h src/ps2_object.h src/ps2_math.h src/genie_data.h
build/obj/src/ps2_path.o: src/ps2_path.h src/ps2_math.h
build/obj/src/ps2_behavior.o: src/ps2_behavior.h src/ps2_object.h src/ps2_path.h src/ps2_random.h
build/obj/src/ps2_object.o build/obj/src/ps2_campaign.o build/obj/src/ps2_sprite.o build/obj/src/ps2_spatial.o build/obj/src/ps2_visibility.o build/obj/src/ps2_sound.o build/obj/src/ps2_combat.o build/obj/src/ps2_live_world.o build/obj/src/dc_live_play.o build/obj/src/dc_kcet_hal.o: src/ps2_path.h src/ps2_behavior.h
build/obj/src/ps2_visibility.o: src/ps2_visibility.h src/ps2_object.h src/ps2_scenario.h
build/obj/src/ps2_sound.o: src/ps2_sound.h src/ps2_sprite.h src/ps2_object.h src/ps2_math.h
build/obj/src/probe.o: src/probe.h
build/obj/src/media.o: src/media.h src/media_reader.h third_party/pl_mpeg/pl_mpeg.h
build/obj/src/media_reader.o: src/media_reader.h
build/obj/src/movie_clock.o: src/movie_clock.h
build/obj/src/player.o: src/player.h src/ps2_hotkeys.h src/media.h src/movie_clock.h src/aica_fw.h
build/obj/src/aica_fw.o: src/aica_fw.h build/generated/aica_fw_data.h
build/obj/src/aica_fw.o: CFLAGS += -Ibuild/generated
build/obj/src/dc_kcet_hal.o: src/aica_fw.h src/dc_boot_card.h
build/obj/src/dc_boot_card.o: src/dc_boot_card.h src/ps2_ui.h
build/obj/src/aica_reverb.o: src/aica_reverb.h
build/obj/src/ps2_audio.o: src/ps2_audio.h src/aica_fw.h src/aica_reverb.h
build/obj/src/dc_live_play.o build/obj/src/dc_kcet_hal.o build/obj/src/ps2_live_world.o: src/ps2_audio.h

# The version is written only in the Builder.
build/obj/src/dc_credits.o: src/dc_credits.h src/dc_credits_text.h src/dc_credits_qr.h src/ps2_ui.h build/generated/dc_version.h
build/obj/src/dc_credits.o: CFLAGS += -Ibuild/generated

build/generated/dc_version.h: tools/gen_version.py builder/aoe2dc_builder/__init__.py
	python3 tools/gen_version.py $@

build/generated/aica_fw_data.h: third_party/kos_aica/stream.drv
	@mkdir -p $(@D)
	xxd -i -n aica_stream_fw $< > $@

# What is not on the way of a frame is made small: the program and the game share
# 16 MB, and the heaviest missions leave less than half of one free.
SMALL = dc_kcet_hal dc_instructions dc_credits dc_history dc_hotkeys dc_net_menu dc_saves \
        ps2_live_save ps2_rms ps2_rms_gen ps2_scenario ps2_campaign ps2_technology ps2_tech_tree \
        ps2_ai_script ps2_net_game ps2_player_profile genie_data menu_layout
$(SMALL:%=build/obj/src/%.o): CFLAGS += -Os

# Video decoding and DRS decoders benefit from -O2/-O3.
build/obj/src/media.o build/obj/src/player.o: CFLAGS += -O3 -funroll-loops
build/obj/src/drs.o: CFLAGS += -O2

disc: $(TARGET)
	bash scripts/make-disc.sh

builder-payload: $(TARGET)
	bash scripts/make-builder-payload.sh

include mk/tests.mk

test-builder:
	"$(PYTHON)" -m unittest discover -s builder/tests -v

help:
	@printf '%s\n' \
		'Build (load the KallistiOS environment first):' \
		'  make                  build/aoe2dc.elf' \
		'  make disc             build/disc.cdi (requires local build/disc data)' \
		'  make builder-payload  builder/payload/ and build/aoe2dc-payload.zip' \
		'' \
		'Host checks (no KallistiOS environment required):' \
		'  make test-event test-campaign-progress test-movie-clock' \
		'  make test-hal test-live-world  (requires local build/disc data)' \
		'  make test-builder PYTHON=/absolute/path/to/builder/.venv/bin/python' \
		'' \
		'  make clean            remove Dreamcast compiler outputs only' \
		'See docs/DEVELOPMENT.md for setup, all test targets and local files.'

-include $(addsuffix .d,$(OBJS))

clean:
	rm -f $(TARGET) $(OBJS) $(addsuffix .d,$(OBJS))
	rm -f build/generated/dc_version.h build/generated/aica_fw_data.h

.PHONY: all clean disc builder-payload help test-builder test-hal test-hal-sanitize test-campaign test-campaign-sanitize test-campaign-progress test-movie-clock test-tribe test-tribe-sanitize test-tribe-registration test-tribe-registration-sanitize test-group test-group-sanitize test-spatial-delete test-spatial-delete-sanitize test-terrain test-terrain-sanitize test-action test-action-sanitize test-event test-event-sanitize test-technology test-technology-sanitize test-live-world test-live-world-sanitize test-ai test-rms test-audio
