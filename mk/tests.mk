HAL_TEST_SRCS = tests/dc_menu_test.c src/dc_kcet_hal.c src/drs.c \
	src/genie_data.c src/menu_layout.c src/ps2_ui.c src/ps2_campaign.c src/ps2_scenario.c src/ps2_object.c src/ps2_object_update.c \
	src/ps2_action.c src/ps2_action_dispatch.c src/ps2_action_factory.c src/ps2_action_core_a.c src/ps2_action_core_b.c src/ps2_event.c src/ps2_technology.c src/ps2_group.c src/ps2_formation.c src/ps2_group_move.c src/ps2_group_order.c src/ps2_tribe.c src/ps2_tracker.c src/ps2_action_attack.c src/ps2_action_build.c src/ps2_action_gather.c src/ps2_action_k3.c src/ps2_action_k67.c src/ps2_action_k6A.c src/ps2_action_k6E.c src/ps2_action_k7A.c src/ps2_action_k7C.c src/ps2_action_k87.c src/ps2_action_make.c src/ps2_action_missile.c src/ps2_action_move.c src/ps2_terrain.c src/ps2_random.c src/ps2_math.c src/ps2_sprite.c src/ps2_spatial.c src/ps2_path.c src/ps2_behavior.c src/ps2_visibility.c src/ps2_sound.c src/ps2_combat.c src/ps2_triggers.c src/ps2_ai.c src/ps2_ai_units.c src/ps2_ai_transport.c src/ps2_ai_script.c src/ps2_ai_walls.c src/ps2_ai_defence.c src/ps2_ai_town.c src/ps2_ai_notice.c src/ps2_ai_site.c src/ps2_ai_plan.c src/ps2_rms.c src/ps2_rms_gen.c src/ps2_audio.c src/ps2_live_world.c src/ps2_score.c src/dc_live_play.c
HAL_TEST_SRCS += src/ps2_trigger_save.c src/ps2_multimedia.c src/ps2_campaign_progress.c src/ps2_player_profile.c
HAL_TEST_SRCS += src/ps2_command_buffer.c src/ps2_live_save.c src/ps2_live_help.c src/dc_live_help.c src/dc_live_keys.c src/dc_live_pad.c src/dc_live_order.c src/dc_video.c src/dc_net_menu.c src/dc_saves.c src/dc_boot_card.c src/ps2_tech_tree.c src/dc_tech_tree.c src/ps2_history.c src/dc_history.c src/ps2_hotkeys.c src/dc_hotkeys.c src/dc_instructions.c src/ps2_net_order.c src/ps2_net_bytes.c src/ps2_net_match.c src/ps2_net_game.c
HAL_TEST_SRCS += src/ps2_net_modem.c src/ps2_net_wire.c
HAL_TEST_OBJS = $(addprefix build/host/,$(addsuffix .o,$(HAL_TEST_SRCS)))
HAL_TEST_SAN_OBJS = $(patsubst build/host/%,build/host_san/%,$(HAL_TEST_OBJS))
HOST_CFLAGS = -std=gnu11 -O2 -Wall -Wno-unused-function
HOST_CXXFLAGS = -std=gnu++14 -fno-exceptions -fno-rtti -fpermissive -O2 -Wno-unknown-pragmas
HOST_INCLUDES = -Isrc
HAL_TEST_SRCS += src/dc_credits.c
build/host/src/dc_credits.c.o build/host_san/src/dc_credits.c.o: build/generated/dc_version.h
build/host/src/dc_credits.c.o build/host_san/src/dc_credits.c.o: HOST_INCLUDES += -Ibuild/generated
HOST_SAN_FLAGS = -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined

build/host/%.c.o: %.c
	@mkdir -p $(@D)
	cc $(HOST_CFLAGS) $(HOST_INCLUDES) -MMD -MP -MF $@.d -c $< -o $@

build/host/%.cpp.o: %.cpp
	@mkdir -p $(@D)
	c++ $(HOST_CXXFLAGS) $(HOST_INCLUDES) -MMD -MP -MF $@.d -c $< -o $@

build/host_san/%.c.o: %.c
	@mkdir -p $(@D)
	cc $(HOST_CFLAGS) $(HOST_SAN_FLAGS) $(HOST_INCLUDES) -MMD -MP -MF $@.d -c $< -o $@

build/host_san/%.cpp.o: %.cpp
	@mkdir -p $(@D)
	c++ $(HOST_CXXFLAGS) $(HOST_SAN_FLAGS) $(HOST_INCLUDES) -MMD -MP -MF $@.d -c $< -o $@

build/tests/dc_menu_test: $(HAL_TEST_OBJS)
	@mkdir -p $(@D)
	c++ -fno-exceptions -fno-rtti -o $@ $(HAL_TEST_OBJS) -lm

build/tests/dc_menu_test_san: $(HAL_TEST_SAN_OBJS)
	@mkdir -p $(@D)
	c++ $(HOST_SAN_FLAGS) -fno-exceptions -fno-rtti -o $@ $(HAL_TEST_SAN_OBJS) -lm

test-hal: build/tests/dc_menu_test
	./build/tests/dc_menu_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-hal-sanitize: build/tests/dc_menu_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/dc_menu_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

CAMPAIGN_TEST_SRCS = tests/ps2_campaign_test.c src/ps2_campaign.c src/ps2_campaign_progress.c src/ps2_scenario.c src/ps2_ui.c src/ps2_object.c src/ps2_object_update.c src/ps2_action.c src/ps2_action_dispatch.c src/ps2_action_factory.c src/ps2_action_core_a.c src/ps2_action_core_b.c src/ps2_event.c src/ps2_technology.c src/ps2_group.c src/ps2_formation.c src/ps2_group_move.c src/ps2_group_order.c src/ps2_tribe.c src/ps2_tracker.c src/ps2_action_attack.c src/ps2_action_build.c src/ps2_action_gather.c src/ps2_action_k3.c src/ps2_action_k67.c src/ps2_action_k6A.c src/ps2_action_k6E.c src/ps2_action_k7A.c src/ps2_action_k7C.c src/ps2_action_k87.c src/ps2_action_make.c src/ps2_action_missile.c src/ps2_action_move.c src/ps2_terrain.c src/genie_data.c src/ps2_random.c src/ps2_math.c src/ps2_sprite.c src/ps2_spatial.c src/ps2_path.c src/ps2_behavior.c src/ps2_visibility.c src/ps2_sound.c src/ps2_combat.c
CAMPAIGN_TEST_SRCS += src/ps2_trigger_save.c
TRIBE_TEST_SRCS = tests/ps2_tribe_test.c $(filter-out tests/ps2_campaign_test.c,$(CAMPAIGN_TEST_SRCS))
TRIBE_REGISTRATION_TEST_SRCS = tests/ps2_tribe_registration_test.c $(filter-out tests/ps2_campaign_test.c,$(CAMPAIGN_TEST_SRCS))
GROUP_TEST_SRCS = tests/ps2_group_test.c $(filter-out tests/ps2_campaign_test.c,$(CAMPAIGN_TEST_SRCS))
SPATIAL_DELETE_TEST_SRCS = tests/ps2_spatial_delete_test.c $(filter-out tests/ps2_campaign_test.c,$(CAMPAIGN_TEST_SRCS))
TERRAIN_TEST_SRCS = tests/ps2_terrain_test.c $(filter-out tests/ps2_campaign_test.c,$(CAMPAIGN_TEST_SRCS))
ACTION_TEST_SRCS = tests/ps2_action_test.c $(filter-out tests/ps2_campaign_test.c,$(CAMPAIGN_TEST_SRCS))
EVENT_TEST_SRCS = tests/ps2_event_test.c src/ps2_event.c
TECHNOLOGY_TEST_SRCS = tests/ps2_technology_test.c $(filter-out tests/ps2_campaign_test.c,$(CAMPAIGN_TEST_SRCS))
MENU_TEST_SRCS = tests/menu_layout_test.c src/menu_layout.c src/dc_instructions.c src/ps2_ui.c
LIVE_WORLD_TEST_SRCS = tests/ps2_live_world_test.c $(filter-out tests/ps2_campaign_test.c,$(CAMPAIGN_TEST_SRCS)) \
	src/ps2_triggers.c src/ps2_ai.c src/ps2_ai_units.c src/ps2_ai_transport.c src/ps2_ai_script.c src/ps2_ai_walls.c src/ps2_ai_defence.c src/ps2_ai_town.c src/ps2_ai_notice.c src/ps2_ai_site.c src/ps2_ai_plan.c src/ps2_rms.c src/ps2_rms_gen.c \
	src/ps2_audio.c src/ps2_live_world.c src/ps2_score.c src/ps2_live_economy.c src/ps2_live_object_manifest.c src/ps2_live_visibility_save.c src/ps2_live_clock_save.c src/ps2_live_ai_save.c src/ps2_live_ui_save.c src/ps2_live_vitals_save.c src/ps2_live_index_save.c src/ps2_live_player_lists_save.c src/ps2_live_rally_save.c src/ps2_live_selection_save.c \
	src/ps2_live_terrain_save.c src/dc_live_play.c src/menu_layout.c src/ps2_live_help.c src/dc_live_help.c src/dc_saves.c src/ps2_live_save.c src/drs.c src/ps2_command_buffer.c \
	src/ps2_net_order.c src/ps2_net_bytes.c src/ps2_net_match.c src/ps2_net_game.c
HOST_TEST_CFLAGS = -std=gnu11 -Wall -Wextra -Werror -ffp-contract=off
LIVE_WORLD_TEST_SRCS += src/dc_live_keys.c src/dc_live_pad.c src/dc_live_order.c src/dc_video.c src/ps2_hotkeys.c
RMS_TEST_SRCS = tests/ps2_rms_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))
AI_TEST_SRCS = tests/ps2_ai_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))
CAMPAIGN_TEST_OBJS = $(addprefix build/engine/,$(CAMPAIGN_TEST_SRCS:.c=.o))
TRIBE_TEST_OBJS = $(addprefix build/engine/,$(TRIBE_TEST_SRCS:.c=.o))
TRIBE_REGISTRATION_TEST_OBJS = $(addprefix build/engine/,$(TRIBE_REGISTRATION_TEST_SRCS:.c=.o))
GROUP_TEST_OBJS = $(addprefix build/engine/,$(GROUP_TEST_SRCS:.c=.o))
SPATIAL_DELETE_TEST_OBJS = $(addprefix build/engine/,$(SPATIAL_DELETE_TEST_SRCS:.c=.o))
TERRAIN_TEST_OBJS = $(addprefix build/engine/,$(TERRAIN_TEST_SRCS:.c=.o))
ACTION_TEST_OBJS = $(addprefix build/engine/,$(ACTION_TEST_SRCS:.c=.o))
EVENT_TEST_OBJS = $(addprefix build/engine/,$(EVENT_TEST_SRCS:.c=.o))
TECHNOLOGY_TEST_OBJS = $(addprefix build/engine/,$(TECHNOLOGY_TEST_SRCS:.c=.o))
ENGINE_TEST_OBJS = $(sort $(CAMPAIGN_TEST_OBJS) $(TRIBE_TEST_OBJS) $(TRIBE_REGISTRATION_TEST_OBJS) $(GROUP_TEST_OBJS) $(SPATIAL_DELETE_TEST_OBJS) $(TERRAIN_TEST_OBJS) $(ACTION_TEST_OBJS) $(EVENT_TEST_OBJS) $(TECHNOLOGY_TEST_OBJS))
ENGINE_TEST_SAN_OBJS = $(patsubst build/engine/%,build/engine_san/%,$(ENGINE_TEST_OBJS))

build/engine/%.o: %.c Makefile mk/tests.mk
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 -MMD -MP -MF $@.d -c $< -o $@

build/engine_san/%.o: %.c Makefile mk/tests.mk
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) -MMD -MP -MF $@.d -c $< -o $@

build/tests/ps2_campaign_test: $(CAMPAIGN_TEST_OBJS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/tests/ps2_campaign_test_san: $(patsubst build/engine/%,build/engine_san/%,$(CAMPAIGN_TEST_OBJS))
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

build/tests/menu_layout_test: $(MENU_TEST_SRCS) src/menu_layout.h src/dc_kcet_hal.h src/ps2_ui.h src/disc_read.h src/dc_instructions_text.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $(MENU_TEST_SRCS) -o $@

test-campaign: build/tests/ps2_campaign_test build/tests/menu_layout_test
	./build/tests/ps2_campaign_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF
	./build/tests/menu_layout_test build/disc/AGE2.ELF

test-campaign-sanitize: build/tests/ps2_campaign_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_campaign_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

build/tests/ps2_campaign_progress_test: tests/ps2_campaign_progress_test.c src/ps2_campaign_progress.c src/ps2_campaign_progress.h src/ps2_player_profile.c src/ps2_player_profile.h src/ps2_hotkeys.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) tests/ps2_campaign_progress_test.c src/ps2_campaign_progress.c src/ps2_player_profile.c -o $@

test-campaign-progress: build/tests/ps2_campaign_progress_test
	./build/tests/ps2_campaign_progress_test

build/tests/movie_clock_test: tests/movie_clock_test.c src/movie_clock.c src/movie_clock.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -pedantic -Isrc -O2 tests/movie_clock_test.c src/movie_clock.c -o $@

test-movie-clock: build/tests/movie_clock_test
	./build/tests/movie_clock_test

build/tests/ps2_tribe_test: $(TRIBE_TEST_OBJS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/tests/ps2_tribe_test_san: $(patsubst build/engine/%,build/engine_san/%,$(TRIBE_TEST_OBJS))
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-tribe: build/tests/ps2_tribe_test
	./build/tests/ps2_tribe_test

test-tribe-sanitize: build/tests/ps2_tribe_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_tribe_test_san

build/tests/ps2_tribe_registration_test: $(TRIBE_REGISTRATION_TEST_OBJS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/tests/ps2_tribe_registration_test_san: $(patsubst build/engine/%,build/engine_san/%,$(TRIBE_REGISTRATION_TEST_OBJS))
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-tribe-registration: build/tests/ps2_tribe_registration_test
	./build/tests/ps2_tribe_registration_test

test-tribe-registration-sanitize: build/tests/ps2_tribe_registration_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_tribe_registration_test_san

build/tests/ps2_group_test: $(GROUP_TEST_OBJS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/tests/ps2_group_test_san: $(patsubst build/engine/%,build/engine_san/%,$(GROUP_TEST_OBJS))
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-group: build/tests/ps2_group_test
	./build/tests/ps2_group_test

test-group-sanitize: build/tests/ps2_group_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_group_test_san

build/tests/ps2_spatial_delete_test: $(SPATIAL_DELETE_TEST_OBJS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/tests/ps2_spatial_delete_test_san: $(patsubst build/engine/%,build/engine_san/%,$(SPATIAL_DELETE_TEST_OBJS))
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-spatial-delete: build/tests/ps2_spatial_delete_test
	./build/tests/ps2_spatial_delete_test

test-spatial-delete-sanitize: build/tests/ps2_spatial_delete_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_spatial_delete_test_san

build/tests/ps2_terrain_test: $(TERRAIN_TEST_OBJS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/tests/ps2_terrain_test_san: $(patsubst build/engine/%,build/engine_san/%,$(TERRAIN_TEST_OBJS))
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-terrain: build/tests/ps2_terrain_test
	./build/tests/ps2_terrain_test

test-terrain-sanitize: build/tests/ps2_terrain_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_terrain_test_san

build/tests/ps2_action_test: $(ACTION_TEST_OBJS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/tests/ps2_action_test_san: $(patsubst build/engine/%,build/engine_san/%,$(ACTION_TEST_OBJS))
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-action: build/tests/ps2_action_test
	./build/tests/ps2_action_test

test-action-sanitize: build/tests/ps2_action_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_action_test_san

build/tests/ps2_event_test: $(EVENT_TEST_OBJS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/tests/ps2_event_test_san: $(patsubst build/engine/%,build/engine_san/%,$(EVENT_TEST_OBJS))
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-event: build/tests/ps2_event_test
	./build/tests/ps2_event_test

test-event-sanitize: build/tests/ps2_event_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_event_test_san

build/tests/ps2_technology_test: $(TECHNOLOGY_TEST_OBJS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/tests/ps2_technology_test_san: $(patsubst build/engine/%,build/engine_san/%,$(TECHNOLOGY_TEST_OBJS))
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-technology: build/tests/ps2_technology_test
	./build/tests/ps2_technology_test

test-technology-sanitize: build/tests/ps2_technology_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_technology_test_san

build/tests/ps2_live_world_test: $(LIVE_WORLD_TEST_SRCS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $^ -lm -o $@

build/tests/ps2_live_world_test_san: $(LIVE_WORLD_TEST_SRCS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $^ -lm -o $@

test-live-world: build/tests/ps2_live_world_test
	./build/tests/ps2_live_world_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-world-sanitize: build/tests/ps2_live_world_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_world_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

build/tests/ps2_ai_test: $(AI_TEST_SRCS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $^ -lm -o $@

build/tests/ps2_ai_test_san: $(AI_TEST_SRCS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $^ -lm -o $@

test-ai-sanitize: build/tests/ps2_ai_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_ai_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

build/tests/ps2_rms_test: $(RMS_TEST_SRCS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $^ -lm -o $@

build/tests/ps2_rms_test_san: $(RMS_TEST_SRCS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $^ -lm -o $@

build/tests/ps2_audio_test: tests/ps2_audio_test.c src/ps2_audio.c
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $^ -lm -o $@

build/tests/aica_reverb_test: tests/aica_reverb_test.c src/aica_reverb.c tests/aica_reverb_model.h src/aica_reverb.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -Itests -O2 $(filter %.c,$^) -lm -o $@

test-audio: build/tests/ps2_audio_test build/tests/aica_reverb_test
	./build/tests/aica_reverb_test
	./build/tests/ps2_audio_test build/disc/DATA.CAT build/disc/AGE2.ELF

test-ai: build/tests/ps2_ai_test
	./build/tests/ps2_ai_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-rms: build/tests/ps2_rms_test
	./build/tests/ps2_rms_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

.PHONY: test-rms-sanitize
test-rms-sanitize: build/tests/ps2_rms_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_rms_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

-include $(addsuffix .d,$(HAL_TEST_OBJS) $(HAL_TEST_SAN_OBJS) $(ENGINE_TEST_OBJS) $(ENGINE_TEST_SAN_OBJS))

LIVE_SAVE_TEST_SRCS = tests/ps2_live_save_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_save_test: $(LIVE_SAVE_TEST_SRCS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_SAVE_TEST_SRCS) -lm -o $@

build/tests/ps2_live_save_test_san: $(LIVE_SAVE_TEST_SRCS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_SAVE_TEST_SRCS) -lm -o $@

.PHONY: test-live-save test-live-save-sanitize
test-live-save: build/tests/ps2_live_save_test
	./build/tests/ps2_live_save_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-save-sanitize: build/tests/ps2_live_save_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_save_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_GROUP_TEST_SRCS = tests/ps2_live_group_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_group_test: $(LIVE_GROUP_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_GROUP_TEST_SRCS) -lm -o $@

build/tests/ps2_live_group_test_san: $(LIVE_GROUP_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_GROUP_TEST_SRCS) -lm -o $@

.PHONY: test-live-group test-live-group-sanitize
test-live-group: build/tests/ps2_live_group_test
	./build/tests/ps2_live_group_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-group-sanitize: build/tests/ps2_live_group_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_group_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

AI_SCRIPT_TEST_SRCS = tests/ps2_ai_script_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_ai_script_test: $(AI_SCRIPT_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(AI_SCRIPT_TEST_SRCS) -lm -o $@

build/tests/ps2_ai_script_test_san: $(AI_SCRIPT_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(AI_SCRIPT_TEST_SRCS) -lm -o $@

.PHONY: test-ai-script test-ai-script-sanitize
test-ai-script: build/tests/ps2_ai_script_test
	./build/tests/ps2_ai_script_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-ai-script-sanitize: build/tests/ps2_ai_script_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_ai_script_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_MONK_TEST_SRCS = tests/ps2_live_monk_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_monk_test: $(LIVE_MONK_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_MONK_TEST_SRCS) -lm -o $@

build/tests/ps2_live_monk_test_san: $(LIVE_MONK_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_MONK_TEST_SRCS) -lm -o $@

.PHONY: test-live-monk test-live-monk-sanitize
test-live-monk: build/tests/ps2_live_monk_test
	./build/tests/ps2_live_monk_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-monk-sanitize: build/tests/ps2_live_monk_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_monk_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF


LIVE_KEYS_TEST_SRCS = tests/ps2_live_keys_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_keys_test: $(LIVE_KEYS_TEST_SRCS) tests/ps2_live_test_game.h src/dc_live_keys.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_KEYS_TEST_SRCS) -lm -o $@

build/tests/ps2_live_keys_test_san: $(LIVE_KEYS_TEST_SRCS) tests/ps2_live_test_game.h src/dc_live_keys.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_KEYS_TEST_SRCS) -lm -o $@

.PHONY: test-live-keys test-live-keys-sanitize
test-live-keys: build/tests/ps2_live_keys_test
	./build/tests/ps2_live_keys_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-keys-sanitize: build/tests/ps2_live_keys_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_keys_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_SIEGE_TEST_SRCS = tests/ps2_live_siege_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_siege_test: $(LIVE_SIEGE_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_SIEGE_TEST_SRCS) -lm -o $@

build/tests/ps2_live_siege_test_san: $(LIVE_SIEGE_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_SIEGE_TEST_SRCS) -lm -o $@

.PHONY: test-live-siege test-live-siege-sanitize
test-live-siege: build/tests/ps2_live_siege_test
	./build/tests/ps2_live_siege_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-siege-sanitize: build/tests/ps2_live_siege_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_siege_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_MINDS_TEST_SRCS = tests/ps2_live_minds_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_minds_test: $(LIVE_MINDS_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_MINDS_TEST_SRCS) -lm -o $@

build/tests/ps2_live_minds_test_san: $(LIVE_MINDS_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_MINDS_TEST_SRCS) -lm -o $@

.PHONY: test-live-minds test-live-minds-sanitize
test-live-minds: build/tests/ps2_live_minds_test
	./build/tests/ps2_live_minds_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-minds-sanitize: build/tests/ps2_live_minds_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_minds_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_CHAOS_TEST_SRCS = tests/ps2_live_chaos_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_chaos_test: $(LIVE_CHAOS_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_CHAOS_TEST_SRCS) -lm -o $@

build/tests/ps2_live_chaos_test_san: $(LIVE_CHAOS_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_CHAOS_TEST_SRCS) -lm -o $@

.PHONY: test-live-chaos test-live-chaos-sanitize
test-live-chaos: build/tests/ps2_live_chaos_test
	./build/tests/ps2_live_chaos_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-chaos-sanitize: build/tests/ps2_live_chaos_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_chaos_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_HEIGHTS_TEST_SRCS = tests/ps2_live_heights_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_heights_test: $(LIVE_HEIGHTS_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_HEIGHTS_TEST_SRCS) -lm -o $@

build/tests/ps2_live_heights_test_san: $(LIVE_HEIGHTS_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_HEIGHTS_TEST_SRCS) -lm -o $@

.PHONY: test-live-heights test-live-heights-sanitize
test-live-heights: build/tests/ps2_live_heights_test
	./build/tests/ps2_live_heights_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-heights-sanitize: build/tests/ps2_live_heights_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_heights_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_VILLAGERS_TEST_SRCS = tests/ps2_live_villagers_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_villagers_test: $(LIVE_VILLAGERS_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_VILLAGERS_TEST_SRCS) -lm -o $@

build/tests/ps2_live_villagers_test_san: $(LIVE_VILLAGERS_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_VILLAGERS_TEST_SRCS) -lm -o $@

.PHONY: test-live-villagers test-live-villagers-sanitize
test-live-villagers: build/tests/ps2_live_villagers_test
	./build/tests/ps2_live_villagers_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-villagers-sanitize: build/tests/ps2_live_villagers_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_villagers_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_FARM_TEST_SRCS = tests/ps2_live_farm_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_farm_test: $(LIVE_FARM_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_FARM_TEST_SRCS) -lm -o $@

build/tests/ps2_live_farm_test_san: $(LIVE_FARM_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_FARM_TEST_SRCS) -lm -o $@

.PHONY: test-live-farm test-live-farm-sanitize
test-live-farm: build/tests/ps2_live_farm_test
	./build/tests/ps2_live_farm_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-farm-sanitize: build/tests/ps2_live_farm_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_farm_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_MEMORY_TEST_SRCS = tests/ps2_live_memory_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_memory_test: $(LIVE_MEMORY_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_MEMORY_TEST_SRCS) -lm -o $@

build/tests/ps2_live_memory_test_san: $(LIVE_MEMORY_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_MEMORY_TEST_SRCS) -lm -o $@

.PHONY: test-live-memory test-live-memory-sanitize
test-live-memory: build/tests/ps2_live_memory_test
	./build/tests/ps2_live_memory_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-memory-sanitize: build/tests/ps2_live_memory_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_memory_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_AI_NOTICE_TEST_SRCS = tests/ps2_live_ai_notice_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_ai_notice_test: $(LIVE_AI_NOTICE_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_AI_NOTICE_TEST_SRCS) -lm -o $@

build/tests/ps2_live_ai_notice_test_san: $(LIVE_AI_NOTICE_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_AI_NOTICE_TEST_SRCS) -lm -o $@

.PHONY: test-live-ai-notice test-live-ai-notice-sanitize
test-live-ai-notice: build/tests/ps2_live_ai_notice_test
	./build/tests/ps2_live_ai_notice_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-ai-notice-sanitize: build/tests/ps2_live_ai_notice_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_ai_notice_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_MISSION_TEST_SRCS = tests/ps2_live_mission_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_mission_test: $(LIVE_MISSION_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_MISSION_TEST_SRCS) -lm -o $@

build/tests/ps2_live_mission_test_san: $(LIVE_MISSION_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_MISSION_TEST_SRCS) -lm -o $@

.PHONY: test-live-mission test-live-mission-sanitize
test-live-mission: build/tests/ps2_live_mission_test
	./build/tests/ps2_live_mission_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-mission-sanitize: build/tests/ps2_live_mission_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_mission_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_LOCKSTEP_TEST_SRCS = tests/ps2_live_lockstep_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_lockstep_test: $(LIVE_LOCKSTEP_TEST_SRCS) tests/ps2_live_test_game.h tests/ps2_net_test_world.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_LOCKSTEP_TEST_SRCS) -lm -o $@

build/tests/ps2_live_lockstep_test_san: $(LIVE_LOCKSTEP_TEST_SRCS) tests/ps2_live_test_game.h tests/ps2_net_test_world.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_LOCKSTEP_TEST_SRCS) -lm -o $@

.PHONY: test-live-lockstep test-live-lockstep-sanitize
test-live-lockstep: build/tests/ps2_live_lockstep_test
	./build/tests/ps2_live_lockstep_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-lockstep-sanitize: build/tests/ps2_live_lockstep_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_lockstep_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

NET_TEST_SRCS = tests/ps2_net_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_net_test: $(NET_TEST_SRCS) tests/ps2_live_test_game.h tests/ps2_net_test_world.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(NET_TEST_SRCS) -lm -o $@

build/tests/ps2_net_test_san: $(NET_TEST_SRCS) tests/ps2_live_test_game.h tests/ps2_net_test_world.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(NET_TEST_SRCS) -lm -o $@

.PHONY: test-net test-net-sanitize
test-net: build/tests/ps2_net_test
	./build/tests/ps2_net_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-net-sanitize: build/tests/ps2_net_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_net_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

NET_HOSTILE_TEST_SRCS = tests/ps2_net_hostile_test.c $(filter-out tests/ps2_net_test.c,$(NET_TEST_SRCS))

build/tests/ps2_net_hostile_test_san: $(NET_HOSTILE_TEST_SRCS) tests/ps2_live_test_game.h tests/ps2_net_test_world.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(NET_HOSTILE_TEST_SRCS) -lm -o $@

.PHONY: test-net-hostile
test-net-hostile: build/tests/ps2_net_hostile_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_net_hostile_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

# It includes dc_kcet_hal.c, to look at what no screen shows.
NET_HAL_TEST_OBJS = build/host_san/tests/dc_net_hal_test.c.o $(filter-out build/host_san/src/dc_kcet_hal.c.o build/host_san/tests/dc_menu_test.c.o,$(HAL_TEST_SAN_OBJS))
build/host_san/tests/dc_net_hal_test.c.o: src/dc_kcet_hal.c

build/tests/dc_net_hal_test_san: $(NET_HAL_TEST_OBJS)
	@mkdir -p $(@D)
	c++ $(HOST_SAN_FLAGS) -fno-exceptions -fno-rtti -o $@ $(NET_HAL_TEST_OBJS) -lm

.PHONY: test-net-hal
test-net-hal: build/tests/dc_net_hal_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/dc_net_hal_test_san

LIVE_COUNT_TEST_SRCS = tests/ps2_live_count_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_count_test: $(LIVE_COUNT_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_COUNT_TEST_SRCS) -lm -o $@

build/tests/ps2_live_count_test_san: $(LIVE_COUNT_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_COUNT_TEST_SRCS) -lm -o $@

.PHONY: test-live-count test-live-count-sanitize
test-live-count: build/tests/ps2_live_count_test
	./build/tests/ps2_live_count_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-count-sanitize: build/tests/ps2_live_count_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_count_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_HELP_TEST_SRCS = tests/ps2_live_help_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_help_test: $(LIVE_HELP_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_HELP_TEST_SRCS) -lm -o $@

build/tests/ps2_live_help_test_san: $(LIVE_HELP_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_HELP_TEST_SRCS) -lm -o $@

.PHONY: test-live-help test-live-help-sanitize
test-live-help: build/tests/ps2_live_help_test
	./build/tests/ps2_live_help_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-help-sanitize: build/tests/ps2_live_help_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_help_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_SPEED_TEST_SRCS = tests/ps2_live_speed_test.c $(filter-out tests/ps2_live_world_test.c src/ps2_live_world.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_speed_test: $(LIVE_SPEED_TEST_SRCS) tests/ps2_live_test_game.h src/ps2_live_world.c
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_SPEED_TEST_SRCS) -lm -o $@

build/tests/ps2_live_speed_test_san: $(LIVE_SPEED_TEST_SRCS) tests/ps2_live_test_game.h src/ps2_live_world.c
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_SPEED_TEST_SRCS) -lm -o $@

.PHONY: test-live-speed test-live-speed-sanitize
test-live-speed: build/tests/ps2_live_speed_test
	./build/tests/ps2_live_speed_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-speed-sanitize: build/tests/ps2_live_speed_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_speed_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_DRAW_FAST_TEST_SRCS = tests/ps2_live_draw_fast_test.c $(filter-out tests/ps2_live_world_test.c src/dc_live_play.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_draw_fast_test: $(LIVE_DRAW_FAST_TEST_SRCS) src/dc_live_play.c
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_DRAW_FAST_TEST_SRCS) -lm -o $@

build/tests/ps2_live_draw_fast_test_san: $(LIVE_DRAW_FAST_TEST_SRCS) src/dc_live_play.c
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_DRAW_FAST_TEST_SRCS) -lm -o $@

.PHONY: test-live-draw-fast test-live-draw-fast-sanitize
test-live-draw-fast: build/tests/ps2_live_draw_fast_test
	./build/tests/ps2_live_draw_fast_test

test-live-draw-fast-sanitize: build/tests/ps2_live_draw_fast_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_draw_fast_test_san

LIVE_PANEL_TEST_SRCS = tests/ps2_live_panel_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_panel_test: $(LIVE_PANEL_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_PANEL_TEST_SRCS) -lm -o $@

build/tests/ps2_live_panel_test_san: $(LIVE_PANEL_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_PANEL_TEST_SRCS) -lm -o $@

.PHONY: test-live-panel test-live-panel-sanitize
test-live-panel: build/tests/ps2_live_panel_test
	./build/tests/ps2_live_panel_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-panel-sanitize: build/tests/ps2_live_panel_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_panel_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_WALLS_TEST_SRCS = tests/ps2_live_walls_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_walls_test: $(LIVE_WALLS_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_WALLS_TEST_SRCS) -lm -o $@

build/tests/ps2_live_walls_test_san: $(LIVE_WALLS_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_WALLS_TEST_SRCS) -lm -o $@

.PHONY: test-live-walls test-live-walls-sanitize
test-live-walls: build/tests/ps2_live_walls_test
	./build/tests/ps2_live_walls_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-walls-sanitize: build/tests/ps2_live_walls_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_walls_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_DRAWING_TEST_SRCS = tests/ps2_live_drawing_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_drawing_test: $(LIVE_DRAWING_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_DRAWING_TEST_SRCS) -lm -o $@

build/tests/ps2_live_drawing_test_san: $(LIVE_DRAWING_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_DRAWING_TEST_SRCS) -lm -o $@

.PHONY: test-live-drawing test-live-drawing-sanitize
test-live-drawing: build/tests/ps2_live_drawing_test
	./build/tests/ps2_live_drawing_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-drawing-sanitize: build/tests/ps2_live_drawing_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_drawing_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

TECH_TREE_TEST_SRCS = tests/ps2_tech_tree_test.c src/ps2_tech_tree.c src/dc_tech_tree.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_tech_tree_test: $(TECH_TREE_TEST_SRCS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(TECH_TREE_TEST_SRCS) -lm -o $@

build/tests/ps2_tech_tree_test_san: $(TECH_TREE_TEST_SRCS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(TECH_TREE_TEST_SRCS) -lm -o $@

.PHONY: test-tech-tree test-tech-tree-sanitize
test-tech-tree: build/tests/ps2_tech_tree_test
	./build/tests/ps2_tech_tree_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-tech-tree-sanitize: build/tests/ps2_tech_tree_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_tech_tree_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

HOTKEYS_TEST_SRCS = src/ps2_hotkeys.c src/ps2_ui.c src/drs.c
build/tests/ps2_hotkeys_test: tests/ps2_hotkeys_test.c src/ps2_player_profile.c src/ps2_campaign_progress.c src/ps2_player_profile.h $(HOTKEYS_TEST_SRCS) src/ps2_hotkeys.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) -Isrc tests/ps2_hotkeys_test.c src/ps2_player_profile.c src/ps2_campaign_progress.c $(HOTKEYS_TEST_SRCS) -o $@

build/tests/dc_hotkeys_test: tests/dc_hotkeys_test.c src/dc_hotkeys.c src/dc_hotkeys.h $(HOTKEYS_TEST_SRCS) src/ps2_hotkeys.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) -Isrc tests/dc_hotkeys_test.c src/dc_hotkeys.c $(HOTKEYS_TEST_SRCS) -o $@

test-hotkeys: build/tests/ps2_hotkeys_test build/tests/dc_hotkeys_test
	./build/tests/ps2_hotkeys_test build/disc/AGE2.ELF build/disc/LANG
	./build/tests/dc_hotkeys_test build/disc/AGE2.ELF build/disc/LANG build/disc/ALL_DATA.BIN

CREDITS_TEST_SRCS = tests/dc_credits_test.c src/dc_credits.c src/ps2_ui.c src/drs.c
CREDITS_TEST_DEPS = $(CREDITS_TEST_SRCS) src/dc_credits.h src/dc_credits_text.h src/dc_credits_qr.h build/generated/dc_version.h

build/tests/dc_credits_test: $(CREDITS_TEST_DEPS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -Ibuild/generated -O2 $(CREDITS_TEST_SRCS) -o $@

build/tests/dc_credits_test_san: $(CREDITS_TEST_DEPS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -Ibuild/generated $(HOST_SAN_FLAGS) $(CREDITS_TEST_SRCS) -o $@

.PHONY: test-credits test-credits-sanitize test-version
test-credits: build/tests/dc_credits_test test-version
	./build/tests/dc_credits_test build/disc/AGE2.ELF build/disc/LANG

test-credits-sanitize: build/tests/dc_credits_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/dc_credits_test_san build/disc/AGE2.ELF build/disc/LANG

test-version: build/generated/dc_version.h
	python3 tests/test_version.py

HISTORY_TEST_SRCS = tests/ps2_history_test.c src/ps2_history.c src/dc_history.c src/ps2_ui.c src/drs.c

build/tests/ps2_history_test: $(HISTORY_TEST_SRCS) src/ps2_history.h src/dc_history.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(HISTORY_TEST_SRCS) -o $@

build/tests/ps2_history_test_san: $(HISTORY_TEST_SRCS) src/ps2_history.h src/dc_history.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(HISTORY_TEST_SRCS) -o $@

.PHONY: test-history test-history-sanitize
test-history: build/tests/ps2_history_test
	./build/tests/ps2_history_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF build/disc/LANG

test-history-sanitize: build/tests/ps2_history_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_history_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF build/disc/LANG

LIVE_TEXT_TEST_SRCS = tests/ps2_live_text_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_text_test: $(LIVE_TEXT_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_TEXT_TEST_SRCS) -lm -o $@

build/tests/ps2_live_text_test_san: $(LIVE_TEXT_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_TEXT_TEST_SRCS) -lm -o $@

.PHONY: test-live-text test-live-text-sanitize
test-live-text: build/tests/ps2_live_text_test
	printf '%s\n' 0 1 2 3 4 | xargs -P 5 -I{} ./build/tests/ps2_live_text_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF {}

test-live-text-sanitize: build/tests/ps2_live_text_test_san
	printf '%s\n' 0 1 2 3 4 | UBSAN_OPTIONS=halt_on_error=1 xargs -P 5 -I{} ./build/tests/ps2_live_text_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF {}

RMS_MAP_TEST_SRCS = tests/ps2_rms_map_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_rms_map_test: $(RMS_MAP_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(RMS_MAP_TEST_SRCS) -lm -o $@

build/tests/ps2_rms_map_test_san: $(RMS_MAP_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(RMS_MAP_TEST_SRCS) -lm -o $@

.PHONY: test-rms-map test-rms-map-sanitize
test-rms-map: build/tests/ps2_rms_map_test
	./build/tests/ps2_rms_map_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-rms-map-sanitize: build/tests/ps2_rms_map_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_rms_map_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_AI_UNITS_TEST_SRCS = tests/ps2_live_ai_units_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_ai_units_test: $(LIVE_AI_UNITS_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_AI_UNITS_TEST_SRCS) -lm -o $@

build/tests/ps2_live_ai_units_test_san: $(LIVE_AI_UNITS_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_AI_UNITS_TEST_SRCS) -lm -o $@

.PHONY: test-live-ai-units test-live-ai-units-sanitize
test-live-ai-units: build/tests/ps2_live_ai_units_test
	./build/tests/ps2_live_ai_units_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-ai-units-sanitize: build/tests/ps2_live_ai_units_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_ai_units_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_AI_PLAN_TEST_SRCS = tests/ps2_live_ai_plan_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_ai_plan_test: $(LIVE_AI_PLAN_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_AI_PLAN_TEST_SRCS) -lm -o $@

build/tests/ps2_live_ai_plan_test_san: $(LIVE_AI_PLAN_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_AI_PLAN_TEST_SRCS) -lm -o $@

.PHONY: test-live-ai-plan test-live-ai-plan-sanitize
test-live-ai-plan: build/tests/ps2_live_ai_plan_test
	./build/tests/ps2_live_ai_plan_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-ai-plan-sanitize: build/tests/ps2_live_ai_plan_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_ai_plan_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_IDLE_TEST_SRCS = tests/ps2_live_idle_test.c $(filter-out tests/ps2_live_world_test.c src/ps2_ai.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_idle_test: $(LIVE_IDLE_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_IDLE_TEST_SRCS) -lm -o $@

build/tests/ps2_live_idle_test_san: $(LIVE_IDLE_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_IDLE_TEST_SRCS) -lm -o $@

.PHONY: test-live-idle test-live-idle-sanitize
test-live-idle: build/tests/ps2_live_idle_test
	./build/tests/ps2_live_idle_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-idle-sanitize: build/tests/ps2_live_idle_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_live_idle_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_AI_TRANSPORT_TEST_SRCS = tests/ps2_live_ai_transport_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_ai_transport_test: $(LIVE_AI_TRANSPORT_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_AI_TRANSPORT_TEST_SRCS) -lm -o $@

build/tests/ps2_live_ai_transport_test_san: $(LIVE_AI_TRANSPORT_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_AI_TRANSPORT_TEST_SRCS) -lm -o $@

.PHONY: test-live-ai-transport test-live-ai-transport-sanitize
test-live-ai-transport: build/tests/ps2_live_ai_transport_test
	printf '%s\n' 0 1 2 3 | xargs -P 4 -I{} ./build/tests/ps2_live_ai_transport_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF {}

test-live-ai-transport-sanitize: build/tests/ps2_live_ai_transport_test_san
	printf '%s\n' 0 1 2 3 | UBSAN_OPTIONS=halt_on_error=1 xargs -P 4 -I{} ./build/tests/ps2_live_ai_transport_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF {}

SCENARIO_OLD_TEST_SRCS = tests/ps2_scenario_old_test.c $(filter-out tests/ps2_campaign_test.c,$(CAMPAIGN_TEST_SRCS))
build/tests/ps2_scenario_old_test: $(SCENARIO_OLD_TEST_SRCS) src/ps2_scenario.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(SCENARIO_OLD_TEST_SRCS) -lm -o $@

test-scenario-old: build/tests/ps2_scenario_old_test
	./build/tests/ps2_scenario_old_test

LIVE_STACKED_TEST_SRCS = tests/ps2_live_stacked_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_stacked_test: $(LIVE_STACKED_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_STACKED_TEST_SRCS) -lm -o $@

.PHONY: test-live-stacked
test-live-stacked: build/tests/ps2_live_stacked_test
	./build/tests/ps2_live_stacked_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

LIVE_TREASURE_TEST_SRCS = tests/ps2_live_treasure_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_treasure_test: $(LIVE_TREASURE_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_TREASURE_TEST_SRCS) -lm -o $@

.PHONY: test-live-treasure
test-live-treasure: build/tests/ps2_live_treasure_test
	./build/tests/ps2_live_treasure_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

NET_LAN_TEST_SRCS = tests/ps2_net_lan_test.c src/ps2_net_lan.c src/ps2_net_wire.c src/ps2_net_bytes.c

build/tests/ps2_net_lan_test: $(NET_LAN_TEST_SRCS) src/ps2_net_lan.h src/ps2_net_wire.h
	mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(NET_LAN_TEST_SRCS) -o $@

build/tests/ps2_net_lan_test_san: $(NET_LAN_TEST_SRCS) src/ps2_net_lan.h src/ps2_net_wire.h
	mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(NET_LAN_TEST_SRCS) -o $@

.PHONY: test-net-lan test-net-lan-sanitize
test-net-lan: build/tests/ps2_net_lan_test
	./build/tests/ps2_net_lan_test

test-net-lan-sanitize: build/tests/ps2_net_lan_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_net_lan_test_san 60000

NET_MODEM_TEST_SRCS = tests/ps2_net_modem_test.c src/ps2_net_modem.c src/ps2_net_wire.c src/ps2_net_bytes.c

build/tests/ps2_net_modem_test: $(NET_MODEM_TEST_SRCS) src/ps2_net_modem.h src/ps2_net_wire.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(NET_MODEM_TEST_SRCS) -o $@

NET_MODEM_PLAY_TEST_SRCS = tests/ps2_net_modem_play_test.c src/ps2_net_modem.c src/ps2_net_wire.c $(filter-out tests/ps2_net_test.c,$(NET_TEST_SRCS))

build/tests/ps2_net_modem_play_test: $(NET_MODEM_PLAY_TEST_SRCS) tests/ps2_net_test.c tests/ps2_live_test_game.h tests/ps2_net_test_world.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(NET_MODEM_PLAY_TEST_SRCS) -lm -o $@

.PHONY: test-net-modem test-net-modem-play
test-net-modem: build/tests/ps2_net_modem_test
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_net_modem_test

test-net-modem-play: build/tests/ps2_net_modem_play_test
	./build/tests/ps2_net_modem_play_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

NET_SLOW_TEST_SRCS = tests/ps2_net_slow_test.c src/ps2_net_game.c src/ps2_net_modem.c src/ps2_net_wire.c src/ps2_net_bytes.c \
	src/ps2_net_order.c src/ps2_command_buffer.c src/ps2_random.c src/ps2_rms.c src/ps2_rms_gen.c

# Only what the turns use is linked: there is no world in it.
build/tests/ps2_net_slow_test: $(NET_SLOW_TEST_SRCS) src/ps2_net_match.c
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 -ffunction-sections -fdata-sections -Wl,-dead_strip $(NET_SLOW_TEST_SRCS) -lm -o $@

.PHONY: test-net-slow
test-net-slow: build/tests/ps2_net_slow_test
	./build/tests/ps2_net_slow_test

NET_HEARD_TEST_SRCS = tests/ps2_net_heard_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_net_heard_test: $(NET_HEARD_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(NET_HEARD_TEST_SRCS) -lm -o $@

.PHONY: test-net-heard
test-net-heard: build/tests/ps2_net_heard_test
	./build/tests/ps2_net_heard_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

NET_MENU_TEST_SRCS = tests/dc_net_menu_test.c src/dc_net_menu.c src/ps2_net_modem.c src/ps2_net_wire.c $(filter-out tests/ps2_net_test.c,$(NET_TEST_SRCS))

build/tests/dc_net_menu_test: $(NET_MENU_TEST_SRCS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(NET_MENU_TEST_SRCS) -lm -o $@

.PHONY: test-net-elf
test-net-elf:
	sh tests/dc_net_elf_test.sh

.PHONY: test-net-menu
test-net-menu: build/tests/dc_net_menu_test
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/dc_net_menu_test

build/tests/dc_boot_card_test: tests/dc_boot_card_test.c src/dc_boot_card.c src/dc_boot_card.h src/ps2_ui.c src/ps2_ui.h src/dc_labels.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) tests/dc_boot_card_test.c src/dc_boot_card.c src/ps2_ui.c -lm -o $@

.PHONY: test-boot-card
test-boot-card: build/tests/dc_boot_card_test
	./build/tests/dc_boot_card_test build/disc/AGE2.ELF build/disc/LANG

DRS_TEST_SRCS = tests/drs_test.c src/drs.c

build/tests/drs_test: $(DRS_TEST_SRCS) src/drs.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(DRS_TEST_SRCS) -o $@

build/tests/drs_test_san: $(DRS_TEST_SRCS) src/drs.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(DRS_TEST_SRCS) -o $@

.PHONY: test-drs test-drs-sanitize
test-drs: build/tests/drs_test
	./build/tests/drs_test build/disc/ALL_DATA.BIN

test-drs-sanitize: build/tests/drs_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/drs_test_san build/disc/ALL_DATA.BIN

build/tests/dc_misprints_test: tests/dc_misprints_test.c src/dc_misprints.h src/ps2_ui.c src/ps2_ui.h src/dc_labels.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) tests/dc_misprints_test.c src/ps2_ui.c -lm -o $@

.PHONY: test-misprints
test-misprints: build/tests/dc_misprints_test
	./build/tests/dc_misprints_test build/disc/AGE2.ELF build/disc/LANG
