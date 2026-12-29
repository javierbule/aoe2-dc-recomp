PS2_RUNTIME_TEST_SRCS = tests/ps2_app_runtime_test.cpp src/ps2_app_data.cpp \
	$(DECOMP_DIR)/src/app/tribe_app.cpp $(DECOMP_DIR)/src/render/render_manager_input_translate.cpp
PS2_RUNTIME_TEST_HEADERS = $(DECOMP_DIR)/include/game_window.h \
	$(DECOMP_DIR)/include/tribe_app.h $(DECOMP_DIR)/include/render_manager_input_translate.h
PS2_RUNTIME_TEST_FLAGS = -std=c++14 -Wall -Wextra -Werror -Wno-unknown-pragmas -I$(DECOMP_DIR)/include

build/tests/ps2_app_runtime_test: $(PS2_RUNTIME_TEST_SRCS) $(PS2_RUNTIME_TEST_HEADERS)
	@mkdir -p $(@D)
	c++ $(PS2_RUNTIME_TEST_FLAGS) -O2 $(PS2_RUNTIME_TEST_SRCS) -o $@

build/tests/ps2_app_runtime_test_san: $(PS2_RUNTIME_TEST_SRCS) $(PS2_RUNTIME_TEST_HEADERS)
	@mkdir -p $(@D)
	c++ $(PS2_RUNTIME_TEST_FLAGS) -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined $(PS2_RUNTIME_TEST_SRCS) -o $@

test-runtime: build/tests/ps2_app_runtime_test
	./build/tests/ps2_app_runtime_test build/disc/AGE2.ELF

test-runtime-sanitize: build/tests/ps2_app_runtime_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_app_runtime_test_san build/disc/AGE2.ELF

HAL_TEST_SRCS = tests/decomp_hal_test.c src/dc_kcet_hal.c src/drs.c \
	src/genie_data.c src/menu_layout.c src/ps2_ui.c src/ps2_campaign.c src/ps2_scenario.c src/ps2_object.c src/ps2_object_update.c src/ps2_abi_bridge.cpp \
	src/ps2_app_data.cpp src/ps2_action.c src/ps2_action_dispatch.c src/ps2_action_factory.c src/ps2_action_core_a.c src/ps2_action_core_b.c src/ps2_event.c src/ps2_technology.c src/ps2_group.c src/ps2_formation.c src/ps2_group_move.c src/ps2_group_order.c src/ps2_tribe.c src/ps2_tracker.c src/ps2_action_attack.c src/ps2_action_build.c src/ps2_action_gather.c src/ps2_action_k3.c src/ps2_action_k67.c src/ps2_action_k6A.c src/ps2_action_k6E.c src/ps2_action_k7A.c src/ps2_action_k7C.c src/ps2_action_k87.c src/ps2_action_make.c src/ps2_action_missile.c src/ps2_action_move.c src/ps2_terrain.c src/ps2_random.c src/ps2_math.c src/ps2_sprite.c src/ps2_spatial.c src/ps2_path.c src/ps2_behavior.c src/ps2_visibility.c src/ps2_sound.c src/ps2_combat.c src/ps2_triggers.c src/ps2_ai.c src/ps2_ai_units.c src/ps2_ai_transport.c src/ps2_ai_script.c src/ps2_ai_walls.c src/ps2_ai_defence.c src/ps2_rms.c src/ps2_rms_gen.c src/ps2_audio.c src/ps2_live_world.c src/ps2_score.c src/dc_live_play.c build/generated/elf_globals.c
HAL_TEST_SRCS += src/ps2_trigger_save.c src/ps2_multimedia.c src/ps2_campaign_progress.c src/ps2_player_profile.c
HAL_TEST_SRCS += src/ps2_command_buffer.c src/ps2_live_save.c src/ps2_live_help.c src/dc_live_help.c src/dc_saves.c src/ps2_tech_tree.c src/dc_tech_tree.c src/ps2_history.c src/dc_history.c src/dc_instructions.c
HAL_TEST_OBJS = $(addprefix build/host/,$(addsuffix .o,$(HAL_TEST_SRCS)))
HAL_TEST_SAN_OBJS = $(patsubst build/host/%,build/host_san/%,$(HAL_TEST_OBJS))
HOST_DECOMP_OBJS = $(addprefix build/host/,$(addsuffix .o,$(DECOMP_SRCS)))
HOST_DECOMP_SAN_OBJS = $(patsubst build/host/%,build/host_san/%,$(HOST_DECOMP_OBJS))
HOST_CFLAGS = -std=gnu11 -O2 -Wall -Wno-unused-function
HOST_CXXFLAGS = -std=gnu++14 -fno-exceptions -fno-rtti -fpermissive -O2 -Wno-unknown-pragmas
HOST_INCLUDES = -I$(DECOMP_DIR)/include -Isrc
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

build/host/src/dc_kcet_hal.c.o build/host_san/src/dc_kcet_hal.c.o: build/decomp_inc/.stamp
build/host/src/dc_kcet_hal.c.o build/host_san/src/dc_kcet_hal.c.o: HOST_CFLAGS += -Ibuild/decomp_inc

build/libaoe2decomp_host.a: mk/decomp_units.mk $(HOST_DECOMP_OBJS)
	rm -f $@
	ar rcs $@ $(HOST_DECOMP_OBJS)

build/libaoe2decomp_host_san.a: mk/decomp_units.mk $(HOST_DECOMP_SAN_OBJS)
	rm -f $@
	ar rcs $@ $(HOST_DECOMP_SAN_OBJS)

build/tests/decomp_hal_test: $(HAL_TEST_OBJS) build/libaoe2decomp_host.a
	@mkdir -p $(@D)
	c++ -fno-exceptions -fno-rtti -o $@ $(HAL_TEST_OBJS) -Wl,-force_load,build/libaoe2decomp_host.a -lm

build/tests/decomp_hal_test_san: $(HAL_TEST_SAN_OBJS) build/libaoe2decomp_host_san.a
	@mkdir -p $(@D)
	c++ $(HOST_SAN_FLAGS) -fno-exceptions -fno-rtti -o $@ $(HAL_TEST_SAN_OBJS) -Wl,-force_load,build/libaoe2decomp_host_san.a -lm

test-hal: build/tests/decomp_hal_test
	./build/tests/decomp_hal_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-hal-sanitize: build/tests/decomp_hal_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/decomp_hal_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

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
MENU_TEST_SRCS = tests/menu_layout_test.c src/menu_layout.c src/ps2_ui.c
LIVE_WORLD_TEST_SRCS = tests/ps2_live_world_test.c $(filter-out tests/ps2_campaign_test.c,$(CAMPAIGN_TEST_SRCS)) \
	src/ps2_triggers.c src/ps2_ai.c src/ps2_ai_units.c src/ps2_ai_transport.c src/ps2_ai_script.c src/ps2_ai_walls.c src/ps2_ai_defence.c src/ps2_rms.c src/ps2_rms_gen.c \
	src/ps2_audio.c src/ps2_live_world.c src/ps2_score.c src/ps2_live_economy.c src/ps2_live_object_manifest.c src/ps2_live_visibility_save.c src/ps2_live_clock_save.c src/ps2_live_ai_save.c src/ps2_live_ui_save.c src/ps2_live_vitals_save.c src/ps2_live_index_save.c src/ps2_live_player_lists_save.c src/ps2_live_rally_save.c src/ps2_live_selection_save.c \
	src/ps2_live_terrain_save.c src/dc_live_play.c src/ps2_live_help.c src/dc_live_help.c src/dc_saves.c src/ps2_live_save.c src/drs.c src/ps2_command_buffer.c
HOST_TEST_CFLAGS = -std=gnu11 -Wall -Wextra -Werror -ffp-contract=off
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

build/tests/ps2_campaign_progress_test: tests/ps2_campaign_progress_test.c src/ps2_campaign_progress.c src/ps2_campaign_progress.h src/ps2_player_profile.c src/ps2_player_profile.h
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

test-audio: build/tests/ps2_audio_test
	./build/tests/ps2_audio_test build/disc/DATA.CAT build/disc/AGE2.ELF

test-ai: build/tests/ps2_ai_test
	./build/tests/ps2_ai_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-rms: build/tests/ps2_rms_test
	./build/tests/ps2_rms_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

.PHONY: test-rms-sanitize
test-rms-sanitize: build/tests/ps2_rms_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/tests/ps2_rms_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

-include $(addsuffix .d,$(HAL_TEST_OBJS) $(HAL_TEST_SAN_OBJS) $(HOST_DECOMP_OBJS) $(HOST_DECOMP_SAN_OBJS) $(ENGINE_TEST_OBJS) $(ENGINE_TEST_SAN_OBJS))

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

LIVE_AI_TRANSPORT_TEST_SRCS = tests/ps2_live_ai_transport_test.c $(filter-out tests/ps2_live_world_test.c,$(LIVE_WORLD_TEST_SRCS))

build/tests/ps2_live_ai_transport_test: $(LIVE_AI_TRANSPORT_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $(LIVE_AI_TRANSPORT_TEST_SRCS) -lm -o $@

build/tests/ps2_live_ai_transport_test_san: $(LIVE_AI_TRANSPORT_TEST_SRCS) tests/ps2_live_test_game.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $(LIVE_AI_TRANSPORT_TEST_SRCS) -lm -o $@

.PHONY: test-live-ai-transport test-live-ai-transport-sanitize
test-live-ai-transport: build/tests/ps2_live_ai_transport_test
	printf '%s\n' 0 1 2 | xargs -P 3 -I{} ./build/tests/ps2_live_ai_transport_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF {}

test-live-ai-transport-sanitize: build/tests/ps2_live_ai_transport_test_san
	printf '%s\n' 0 1 2 | UBSAN_OPTIONS=halt_on_error=1 xargs -P 3 -I{} ./build/tests/ps2_live_ai_transport_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF {}
