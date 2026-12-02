TARGET = aoe2dc.elf
DECOMP_DIR = third_party/age-of-empires-2-decomp
DECOMP_ARCHIVE = build/libaoe2decomp.a

OBJS = src/main.o src/probe.o src/media.o src/media_reader.o src/movie_clock.o src/player.o src/aica_fw.o \
	   src/dc_live_play.o \
       src/ps2_ui.o src/menu_layout.o src/ps2_campaign_progress.o src/genie_data.o \
       src/drs.o src/ps2_campaign.o src/ps2_scenario.o src/ps2_object.o src/ps2_object_update.o src/ps2_action.o src/ps2_action_dispatch.o src/ps2_action_factory.o src/ps2_action_core_a.o src/ps2_action_core_b.o src/ps2_event.o src/ps2_technology.o src/ps2_group.o src/ps2_tribe.o src/ps2_tracker.o src/ps2_action_attack.o src/ps2_action_build.o src/ps2_action_gather.o src/ps2_action_k3.o src/ps2_action_k67.o src/ps2_action_k6A.o src/ps2_action_k6E.o src/ps2_action_k7A.o src/ps2_action_k7C.o src/ps2_action_k87.o src/ps2_action_make.o src/ps2_action_missile.o src/ps2_action_move.o src/ps2_terrain.o src/ps2_random.o src/ps2_math.o src/ps2_sprite.o src/ps2_spatial.o src/ps2_path.o src/ps2_behavior.o src/ps2_visibility.o src/ps2_sound.o src/ps2_combat.o src/ps2_triggers.o src/ps2_ai.o src/ps2_rms.o src/ps2_audio.o src/ps2_live_world.o src/dc_kcet_hal.o src/ps2_abi_bridge.o src/ps2_app_data.o build/elf_globals.o

include decomp_units.mk

DECOMP_OBJS = $(patsubst $(DECOMP_DIR)/%,build/decomp_obj/%.o,$(DECOMP_SRCS))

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
src/ps2_audio.o: CFLAGS += -DPS2_AUDIO_TRACE
endif
# PS2 rounds mul and add separately; forbid fused SH4 fmac in ported bodies.
src/ps2_%.o: CFLAGS += -ffp-contract=off

include $(KOS_BASE)/Makefile.rules

$(DECOMP_ARCHIVE): decomp_units.mk $(DECOMP_OBJS)
	rm -f $@
	sh-elf-ar rcs $@ $(DECOMP_OBJS)

$(TARGET): $(OBJS) $(DECOMP_ARCHIVE)
	kos-c++ -fno-exceptions -fno-rtti -o $@ $(OBJS) -Wl,--whole-archive $(DECOMP_ARCHIVE) -Wl,--no-whole-archive

build/decomp_obj/%.cpp.o: $(DECOMP_DIR)/%.cpp
	@mkdir -p $(dir $@)
	kos-c++ -std=gnu++14 -fno-exceptions -fno-rtti -fpermissive -O2 -Wno-unknown-pragmas -I$(DECOMP_DIR)/include -c $< -o $@

build/decomp_obj/%.c.o: $(DECOMP_DIR)/%.c
	@mkdir -p $(dir $@)
	kos-cc -std=gnu11 -O2 -I$(DECOMP_DIR)/include -c $< -o $@

build/decomp_inc/.stamp: src/dc_kcet_hal.c tools/decomp_cc.py $(DECOMP_DIR)/include/game_window.h
	@mkdir -p build/decomp_inc
	python3 -c 'import sys; sys.path.insert(0, "tools"); import decomp_cc; decomp_cc.stage_headers(open("src/dc_kcet_hal.c", encoding="latin-1").read(), ["$(DECOMP_DIR)/include"], "build/decomp_inc", set())'
	@touch $@

src/ps2_abi_bridge.o: src/ps2_abi_bridge.cpp src/ps2_math.h $(DECOMP_DIR)/include/base_list.h
	kos-c++ -std=gnu++14 -fno-exceptions -fno-rtti -fpermissive -O2 -Wno-unknown-pragmas -I$(DECOMP_DIR)/include -c $< -o $@

src/ps2_app_data.o: src/ps2_app_data.cpp $(DECOMP_DIR)/include/game_window.h $(DECOMP_DIR)/include/render_manager_input_translate.h
	kos-c++ -std=gnu++14 -fno-exceptions -fno-rtti -O2 -c $< -o $@

build/decomp_obj/src/app/tribe_app.cpp.o build/decomp_obj/src/kcet/game_window.c.o: $(DECOMP_DIR)/include/game_window.h

build/elf_globals.c: tools/extract_elf_globals.py build/disc/AGE2.ELF $(DECOMP_DIR)/config/SLES-50282/symbols.txt
	python3 tools/extract_elf_globals.py

build/elf_globals.o: build/elf_globals.c src/elf_globals.h src/disc_read.h
	kos-cc -std=gnu11 -O2 -Isrc -c $< -o $@

src/main.o: src/elf_globals.h src/probe.h src/player.h src/genie_data.h src/dc_kcet_hal.h src/decomp_manifest_info.h
src/genie_data.o: src/genie_data.h
src/drs.o: src/drs.h
src/dc_kcet_hal.o: src/dc_kcet_hal.h src/decomp_manifest_info.h src/player.h src/drs.h src/genie_data.h src/menu_layout.h src/ps2_campaign.h src/ps2_object.h src/ps2_sprite.h src/ps2_visibility.h src/ps2_random.h src/ps2_ui.h src/ps2_combat.h src/ps2_live_world.h src/ps2_scenario.h src/dc_live_play.h build/decomp_inc/.stamp
src/dc_kcet_hal.o: CFLAGS += -O2 -Ibuild/decomp_inc -I$(DECOMP_DIR)/include
src/ps2_combat.o: src/ps2_combat.h src/ps2_object.h src/ps2_behavior.h src/ps2_spatial.h src/ps2_path.h src/ps2_math.h src/ps2_random.h src/genie_data.h
src/ps2_triggers.o: src/ps2_triggers.h src/ps2_live_world.h src/ps2_combat.h src/ps2_scenario.h src/ps2_object.h src/ps2_math.h
src/ps2_live_world.o: src/ps2_live_world.h src/ps2_ai.h src/ps2_triggers.h src/ps2_combat.h src/ps2_object.h src/ps2_object_update.h src/ps2_action.h src/ps2_action_dispatch.h src/ps2_action_factory.h src/ps2_campaign.h src/ps2_scenario.h src/ps2_tribe.h src/ps2_tracker.h src/ps2_group.h src/ps2_spatial.h src/ps2_visibility.h src/ps2_path.h src/ps2_behavior.h src/ps2_terrain.h src/ps2_math.h src/ps2_random.h src/genie_data.h
src/ps2_ai.o: src/ps2_ai.h src/ps2_live_world.h src/ps2_random.h src/genie_data.h
src/ps2_rms.o: src/ps2_rms.h src/ps2_campaign.h src/ps2_object.h src/ps2_random.h src/ps2_scenario.h src/ps2_visibility.h src/genie_data.h
src/dc_live_play.o: src/dc_live_play.h src/ps2_live_world.h src/ps2_combat.h src/ps2_campaign.h src/ps2_scenario.h src/ps2_object.h src/ps2_visibility.h src/ps2_ui.h src/drs.h src/genie_data.h
src/dc_live_play.o: CFLAGS += -O2
src/ps2_ui.o src/dc_kcet_hal.o: src/disc_read.h
src/ps2_ui.o: src/ps2_ui.h
src/menu_layout.o: src/menu_layout.h src/dc_kcet_hal.h src/ps2_ui.h
src/ps2_campaign.o: src/ps2_campaign.h src/ps2_scenario.h src/ps2_object.h src/ps2_sprite.h src/ps2_visibility.h src/genie_data.h
src/ps2_scenario.o: src/ps2_scenario.h src/ps2_campaign.h
src/ps2_object.o: src/ps2_object.h src/ps2_action.h src/ps2_group.h src/genie_data.h src/ps2_campaign.h src/ps2_scenario.h src/ps2_math.h src/ps2_visibility.h src/ps2_spatial.h src/ps2_sound.h src/ps2_sprite.h
src/ps2_action.o: src/ps2_action.h src/ps2_object.h src/genie_data.h src/ps2_scenario.h src/ps2_spatial.h src/ps2_path.h src/ps2_behavior.h src/ps2_tribe.h
src/ps2_event.o: src/ps2_event.h
src/ps2_technology.o: src/ps2_technology.h src/ps2_event.h src/ps2_tribe.h src/ps2_object.h src/genie_data.h src/ps2_scenario.h src/ps2_spatial.h src/ps2_path.h src/ps2_behavior.h src/ps2_math.h
src/ps2_group.o: src/ps2_group.h src/ps2_object.h src/genie_data.h src/ps2_scenario.h src/ps2_spatial.h src/ps2_path.h src/ps2_behavior.h
src/ps2_tribe.o: src/ps2_tribe.h src/ps2_tracker.h src/ps2_object.h src/genie_data.h src/ps2_scenario.h src/ps2_spatial.h src/ps2_path.h src/ps2_behavior.h
src/ps2_tracker.o: src/ps2_tracker.h src/ps2_object.h
src/ps2_action_attack.o: src/ps2_action_attack.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
src/ps2_action_build.o: src/ps2_action_build.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
src/ps2_action_gather.o: src/ps2_action_gather.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
src/ps2_action_make.o: src/ps2_action_make.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
src/ps2_action_missile.o: src/ps2_action_missile.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h src/ps2_random.h src/genie_data.h
src/ps2_action_move.o: src/ps2_action_move.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h src/ps2_action_attack.h src/ps2_action_build.h src/ps2_action_gather.h src/ps2_action_k3.h src/ps2_action_k67.h src/ps2_action_k6A.h src/ps2_action_k6E.h src/ps2_action_k7A.h src/ps2_action_k7C.h src/ps2_action_k87.h src/ps2_action_make.h src/ps2_action_missile.h
src/ps2_action_dispatch.o: src/ps2_action_dispatch.h src/ps2_action.h src/ps2_action_attack.h src/ps2_action_build.h src/ps2_action_core_a.h src/ps2_action_core_b.h src/ps2_action_gather.h src/ps2_action_k3.h src/ps2_action_k67.h src/ps2_action_k6A.h src/ps2_action_k6E.h src/ps2_action_k7A.h src/ps2_action_k7C.h src/ps2_action_k87.h src/ps2_action_make.h
src/ps2_action_factory.o: src/ps2_action_factory.h src/ps2_action.h src/ps2_action_k6A.h src/ps2_behavior.h src/ps2_object.h
src/ps2_action_core_a.o: src/ps2_action_core_a.h src/ps2_action_dispatch.h src/ps2_action.h src/ps2_object.h src/ps2_action_gather.h src/ps2_action_k3.h src/ps2_action_missile.h src/ps2_math.h src/ps2_random.h src/ps2_sprite.h
src/ps2_action_core_b.o: src/ps2_action_core_b.h src/ps2_action_dispatch.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h src/ps2_math.h src/ps2_path.h
src/ps2_action_k3.o: src/ps2_action_k3.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
src/ps2_action_k67.o: src/ps2_action_k67.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
src/ps2_action_k6A.o: src/ps2_action_k6A.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
src/ps2_action_k6E.o: src/ps2_action_k6E.h src/ps2_action.h src/ps2_action_factory.h src/ps2_action_gather.h src/ps2_object.h src/ps2_sound.h src/ps2_visibility.h
src/ps2_action_k7A.o: src/ps2_action_k7A.h src/ps2_action.h src/ps2_object.h src/ps2_sound.h
src/ps2_action_k7C.o: src/ps2_action_k7C.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
src/ps2_action_k87.o: src/ps2_action_k87.h src/ps2_action.h src/ps2_object.h src/ps2_behavior.h
src/ps2_object_update.o: src/ps2_object_update.h src/ps2_object.h src/ps2_action.h src/ps2_sprite.h src/ps2_random.h src/ps2_sound.h
src/ps2_terrain.o: src/ps2_terrain.h src/ps2_object.h src/ps2_spatial.h src/ps2_visibility.h src/ps2_random.h src/ps2_math.h src/ps2_scenario.h src/genie_data.h src/ps2_path.h src/ps2_behavior.h
src/ps2_random.o: src/ps2_random.h
src/ps2_math.o: src/ps2_math.h
src/ps2_sprite.o: src/ps2_sprite.h src/ps2_random.h src/genie_data.h src/ps2_campaign.h src/ps2_object.h src/ps2_scenario.h src/ps2_math.h src/ps2_sound.h
src/ps2_spatial.o: src/ps2_spatial.h src/ps2_scenario.h src/ps2_object.h src/ps2_math.h src/genie_data.h
src/ps2_path.o: src/ps2_path.h src/ps2_math.h
src/ps2_behavior.o: src/ps2_behavior.h src/ps2_object.h src/ps2_path.h src/ps2_random.h
src/ps2_object.o src/ps2_campaign.o src/ps2_sprite.o src/ps2_spatial.o src/ps2_visibility.o src/ps2_sound.o src/ps2_combat.o src/ps2_live_world.o src/dc_live_play.o src/dc_kcet_hal.o: src/ps2_path.h src/ps2_behavior.h
src/ps2_visibility.o: src/ps2_visibility.h src/ps2_object.h src/ps2_scenario.h
src/ps2_sound.o: src/ps2_sound.h src/ps2_sprite.h src/ps2_object.h src/ps2_math.h
src/probe.o: src/probe.h
src/media.o: src/media.h src/media_reader.h third_party/pl_mpeg/pl_mpeg.h
src/media_reader.o: src/media_reader.h
src/movie_clock.o: src/movie_clock.h
src/player.o: src/player.h src/media.h src/movie_clock.h src/aica_fw.h
src/aica_fw.o: src/aica_fw.h src/aica_fw_data.h
src/dc_kcet_hal.o: src/aica_fw.h
src/ps2_audio.o: src/ps2_audio.h src/aica_fw.h
src/dc_live_play.o src/dc_kcet_hal.o src/ps2_live_world.o: src/ps2_audio.h

src/aica_fw_data.h: third_party/kos_aica/stream.drv
	xxd -i -n aica_stream_fw $< > $@

# Video decoding and DRS decoders benefit from -O2/-O3.
src/media.o src/player.o: CFLAGS += -O3 -funroll-loops
src/drs.o: CFLAGS += -O2

disc: $(TARGET)
	bash scripts/make-disc.sh

builder-payload: $(TARGET)
	bash scripts/make-builder-payload.sh

PS2_RUNTIME_TEST_SRCS = tests/ps2_app_runtime_test.cpp src/ps2_app_data.cpp \
	$(DECOMP_DIR)/src/app/tribe_app.cpp $(DECOMP_DIR)/src/render/render_manager_input_translate.cpp
PS2_RUNTIME_TEST_HEADERS = $(DECOMP_DIR)/include/game_window.h \
	$(DECOMP_DIR)/include/tribe_app.h $(DECOMP_DIR)/include/render_manager_input_translate.h
PS2_RUNTIME_TEST_FLAGS = -std=c++14 -Wall -Wextra -Werror -Wno-unknown-pragmas -I$(DECOMP_DIR)/include

build/ps2_app_runtime_test: $(PS2_RUNTIME_TEST_SRCS) $(PS2_RUNTIME_TEST_HEADERS)
	@mkdir -p $(@D)
	c++ $(PS2_RUNTIME_TEST_FLAGS) -O2 $(PS2_RUNTIME_TEST_SRCS) -o $@

build/ps2_app_runtime_test_san: $(PS2_RUNTIME_TEST_SRCS) $(PS2_RUNTIME_TEST_HEADERS)
	@mkdir -p $(@D)
	c++ $(PS2_RUNTIME_TEST_FLAGS) -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined $(PS2_RUNTIME_TEST_SRCS) -o $@

test-runtime: build/ps2_app_runtime_test
	./build/ps2_app_runtime_test build/disc/AGE2.ELF

test-runtime-sanitize: build/ps2_app_runtime_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/ps2_app_runtime_test_san build/disc/AGE2.ELF

HAL_TEST_SRCS = tests/decomp_hal_test.c src/dc_kcet_hal.c src/drs.c \
	src/genie_data.c src/menu_layout.c src/ps2_ui.c src/ps2_campaign.c src/ps2_scenario.c src/ps2_object.c src/ps2_object_update.c src/ps2_abi_bridge.cpp \
	src/ps2_app_data.cpp src/ps2_action.c src/ps2_action_dispatch.c src/ps2_action_factory.c src/ps2_action_core_a.c src/ps2_action_core_b.c src/ps2_event.c src/ps2_technology.c src/ps2_group.c src/ps2_tribe.c src/ps2_tracker.c src/ps2_action_attack.c src/ps2_action_build.c src/ps2_action_gather.c src/ps2_action_k3.c src/ps2_action_k67.c src/ps2_action_k6A.c src/ps2_action_k6E.c src/ps2_action_k7A.c src/ps2_action_k7C.c src/ps2_action_k87.c src/ps2_action_make.c src/ps2_action_missile.c src/ps2_action_move.c src/ps2_terrain.c src/ps2_random.c src/ps2_math.c src/ps2_sprite.c src/ps2_spatial.c src/ps2_path.c src/ps2_behavior.c src/ps2_visibility.c src/ps2_sound.c src/ps2_combat.c src/ps2_triggers.c src/ps2_ai.c src/ps2_rms.c src/ps2_audio.c src/ps2_live_world.c src/dc_live_play.c build/elf_globals.c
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

build/libaoe2decomp_host.a: decomp_units.mk $(HOST_DECOMP_OBJS)
	rm -f $@
	ar rcs $@ $(HOST_DECOMP_OBJS)

build/libaoe2decomp_host_san.a: decomp_units.mk $(HOST_DECOMP_SAN_OBJS)
	rm -f $@
	ar rcs $@ $(HOST_DECOMP_SAN_OBJS)

build/decomp_hal_test: $(HAL_TEST_OBJS) build/libaoe2decomp_host.a
	c++ -fno-exceptions -fno-rtti -o $@ $(HAL_TEST_OBJS) -Wl,-force_load,build/libaoe2decomp_host.a -lm

build/decomp_hal_test_san: $(HAL_TEST_SAN_OBJS) build/libaoe2decomp_host_san.a
	c++ $(HOST_SAN_FLAGS) -fno-exceptions -fno-rtti -o $@ $(HAL_TEST_SAN_OBJS) -Wl,-force_load,build/libaoe2decomp_host_san.a -lm

test-hal: build/decomp_hal_test
	./build/decomp_hal_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-hal-sanitize: build/decomp_hal_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/decomp_hal_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

CAMPAIGN_TEST_SRCS = tests/ps2_campaign_test.c src/ps2_campaign.c src/ps2_campaign_progress.c src/ps2_scenario.c src/ps2_object.c src/ps2_object_update.c src/ps2_action.c src/ps2_action_dispatch.c src/ps2_action_factory.c src/ps2_action_core_a.c src/ps2_action_core_b.c src/ps2_event.c src/ps2_technology.c src/ps2_group.c src/ps2_tribe.c src/ps2_tracker.c src/ps2_action_attack.c src/ps2_action_build.c src/ps2_action_gather.c src/ps2_action_k3.c src/ps2_action_k67.c src/ps2_action_k6A.c src/ps2_action_k6E.c src/ps2_action_k7A.c src/ps2_action_k7C.c src/ps2_action_k87.c src/ps2_action_make.c src/ps2_action_missile.c src/ps2_action_move.c src/ps2_terrain.c src/genie_data.c src/ps2_random.c src/ps2_math.c src/ps2_sprite.c src/ps2_spatial.c src/ps2_path.c src/ps2_behavior.c src/ps2_visibility.c src/ps2_sound.c src/ps2_combat.c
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
	src/ps2_triggers.c src/ps2_ai.c src/ps2_rms.c \
	src/ps2_audio.c src/ps2_live_world.c src/dc_live_play.c src/drs.c src/ps2_ui.c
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

build/engine/%.o: %.c Makefile
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 -MMD -MP -MF $@.d -c $< -o $@

build/engine_san/%.o: %.c Makefile
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) -MMD -MP -MF $@.d -c $< -o $@

build/ps2_campaign_test: $(CAMPAIGN_TEST_OBJS)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/ps2_campaign_test_san: $(patsubst build/engine/%,build/engine_san/%,$(CAMPAIGN_TEST_OBJS))
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

build/menu_layout_test: $(MENU_TEST_SRCS) src/menu_layout.h src/dc_kcet_hal.h src/ps2_ui.h src/disc_read.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $(MENU_TEST_SRCS) -o $@

test-campaign: build/ps2_campaign_test build/menu_layout_test
	./build/ps2_campaign_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF
	./build/menu_layout_test build/disc/AGE2.ELF

test-campaign-sanitize: build/ps2_campaign_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/ps2_campaign_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

build/ps2_campaign_progress_test: tests/ps2_campaign_progress_test.c src/ps2_campaign_progress.c src/ps2_campaign_progress.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 tests/ps2_campaign_progress_test.c src/ps2_campaign_progress.c -o $@

test-campaign-progress: build/ps2_campaign_progress_test
	./build/ps2_campaign_progress_test

build/movie_clock_test: tests/movie_clock_test.c src/movie_clock.c src/movie_clock.h
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -pedantic -Isrc -O2 tests/movie_clock_test.c src/movie_clock.c -o $@

test-movie-clock: build/movie_clock_test
	./build/movie_clock_test

build/ps2_tribe_test: $(TRIBE_TEST_OBJS)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/ps2_tribe_test_san: $(patsubst build/engine/%,build/engine_san/%,$(TRIBE_TEST_OBJS))
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-tribe: build/ps2_tribe_test
	./build/ps2_tribe_test

test-tribe-sanitize: build/ps2_tribe_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/ps2_tribe_test_san

build/ps2_tribe_registration_test: $(TRIBE_REGISTRATION_TEST_OBJS)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/ps2_tribe_registration_test_san: $(patsubst build/engine/%,build/engine_san/%,$(TRIBE_REGISTRATION_TEST_OBJS))
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-tribe-registration: build/ps2_tribe_registration_test
	./build/ps2_tribe_registration_test

test-tribe-registration-sanitize: build/ps2_tribe_registration_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/ps2_tribe_registration_test_san

build/ps2_group_test: $(GROUP_TEST_OBJS)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/ps2_group_test_san: $(patsubst build/engine/%,build/engine_san/%,$(GROUP_TEST_OBJS))
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-group: build/ps2_group_test
	./build/ps2_group_test

test-group-sanitize: build/ps2_group_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/ps2_group_test_san

build/ps2_spatial_delete_test: $(SPATIAL_DELETE_TEST_OBJS)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/ps2_spatial_delete_test_san: $(patsubst build/engine/%,build/engine_san/%,$(SPATIAL_DELETE_TEST_OBJS))
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-spatial-delete: build/ps2_spatial_delete_test
	./build/ps2_spatial_delete_test

test-spatial-delete-sanitize: build/ps2_spatial_delete_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/ps2_spatial_delete_test_san

build/ps2_terrain_test: $(TERRAIN_TEST_OBJS)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/ps2_terrain_test_san: $(patsubst build/engine/%,build/engine_san/%,$(TERRAIN_TEST_OBJS))
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-terrain: build/ps2_terrain_test
	./build/ps2_terrain_test

test-terrain-sanitize: build/ps2_terrain_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/ps2_terrain_test_san

build/ps2_action_test: $(ACTION_TEST_OBJS)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/ps2_action_test_san: $(patsubst build/engine/%,build/engine_san/%,$(ACTION_TEST_OBJS))
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-action: build/ps2_action_test
	./build/ps2_action_test

test-action-sanitize: build/ps2_action_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/ps2_action_test_san

build/ps2_event_test: $(EVENT_TEST_OBJS)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/ps2_event_test_san: $(patsubst build/engine/%,build/engine_san/%,$(EVENT_TEST_OBJS))
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-event: build/ps2_event_test
	./build/ps2_event_test

test-event-sanitize: build/ps2_event_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/ps2_event_test_san

build/ps2_technology_test: $(TECHNOLOGY_TEST_OBJS)
	cc $(HOST_TEST_CFLAGS) -O2 $^ -o $@

build/ps2_technology_test_san: $(patsubst build/engine/%,build/engine_san/%,$(TECHNOLOGY_TEST_OBJS))
	cc $(HOST_TEST_CFLAGS) $(HOST_SAN_FLAGS) $^ -o $@

test-technology: build/ps2_technology_test
	./build/ps2_technology_test

test-technology-sanitize: build/ps2_technology_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/ps2_technology_test_san

build/ps2_live_world_test: $(LIVE_WORLD_TEST_SRCS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $^ -lm -o $@

build/ps2_live_world_test_san: $(LIVE_WORLD_TEST_SRCS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc $(HOST_SAN_FLAGS) $^ -lm -o $@

test-live-world: build/ps2_live_world_test
	./build/ps2_live_world_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-live-world-sanitize: build/ps2_live_world_test_san
	UBSAN_OPTIONS=halt_on_error=1 ./build/ps2_live_world_test_san build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

build/ps2_ai_test: $(AI_TEST_SRCS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $^ -lm -o $@

build/ps2_rms_test: $(RMS_TEST_SRCS)
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $^ -lm -o $@

build/ps2_audio_test: tests/ps2_audio_test.c src/ps2_audio.c
	@mkdir -p $(@D)
	cc $(HOST_TEST_CFLAGS) -Isrc -O2 $^ -lm -o $@

test-audio: build/ps2_audio_test
	./build/ps2_audio_test build/disc/DATA.CAT build/disc/AGE2.ELF

test-ai: build/ps2_ai_test
	./build/ps2_ai_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

test-rms: build/ps2_rms_test
	./build/ps2_rms_test build/disc/ALL_DATA.BIN build/disc/AGE2.ELF

-include $(addsuffix .d,$(HAL_TEST_OBJS) $(HAL_TEST_SAN_OBJS) $(HOST_DECOMP_OBJS) $(HOST_DECOMP_SAN_OBJS) $(ENGINE_TEST_OBJS) $(ENGINE_TEST_SAN_OBJS))

clean:
	rm -f $(TARGET) $(OBJS) $(DECOMP_OBJS) $(DECOMP_ARCHIVE) src/aica_fw_data.h
	rm -rf build/decomp_c build/decomp_inc build/decomp_obj

.PHONY: all clean disc builder-payload test-runtime test-runtime-sanitize test-hal test-hal-sanitize test-campaign test-campaign-sanitize test-campaign-progress test-movie-clock test-tribe test-tribe-sanitize test-tribe-registration test-tribe-registration-sanitize test-group test-group-sanitize test-spatial-delete test-spatial-delete-sanitize test-terrain test-terrain-sanitize test-action test-action-sanitize test-event test-event-sanitize test-technology test-technology-sanitize test-live-world test-live-world-sanitize test-ai test-rms test-audio
