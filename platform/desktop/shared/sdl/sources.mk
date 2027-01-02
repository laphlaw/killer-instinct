# Native SDL host shared by Windows and Linux. Startup, system services and persistence are target-specific.
SDL_HOST := $(ROOT)/platform/desktop/shared/sdl
CPPFLAGS += -DKI_SDL_HOST -DKI_PRESENTATION_ROW_CLIP=1 $(DESKTOP_INCLUDES)
include $(ROOT)/warnings.mk
include $(ROOT)/tools/assets/portrait_timing.mk
$(OBJ)/session.o: $(PORTRAIT_TIMING)
CFLAGS += -std=gnu11 -O2 -g -ffp-contract=off -frounding-math $(KI_C_WARNINGS)
CXXFLAGS += -std=c++17 -O2 -g -ffp-contract=off $(KI_CXX_WARNINGS)
# The vendored DCS decoder keeps the warnings it was written for.
DCS_CXXFLAGS := -std=c++17 -O2 -g -ffp-contract=off -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation
OBJECTS := $(addprefix $(OBJ)/,$(addsuffix .o,$(CORE_NAMES) $(DESKTOP_C) $(DESKTOP_CXX) $(SDL_PLATFORM_OBJECTS) main runtime menu title_break controls ui_canvas sdl_host app_options records_store files timing audio_device settings diagnostics DCSDecoder DCSDecoderNative))

$(OBJ):
	mkdir -p "$@"
$(OBJECTS): $(SDL_HOST)/sources.mk
$(addprefix $(OBJ)/,$(addsuffix .o,$(CORE_NAMES))): $(OBJ)/%.o: %.c | $(OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c "$<" -o "$@"
$(OBJ)/arcade_ai.o: CFLAGS += -I$(ROOT)/core
$(OBJ)/arcade_ai.o: $(ROOT)/build/generated/audio_data.h
$(addprefix $(OBJ)/,$(addsuffix .o,$(DESKTOP_C))): $(OBJ)/%.o: %.c | $(OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c "$<" -o "$@"
$(addprefix $(OBJ)/,$(addsuffix .o,$(DESKTOP_CXX))): $(OBJ)/%.o: %.cpp | $(OBJ)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(DESKTOP_AUDIO_INCLUDES) -MMD -MP -c "$<" -o "$@"
$(OBJ)/records_store.o $(OBJ)/files.o: $(OBJ)/%.o: $(SDL_HOST)/%.c | $(OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c "$<" -o "$@"
$(OBJ)/runtime.o $(OBJ)/app_options.o $(OBJ)/menu.o: $(OBJ)/%.o: $(ROOT)/platform/desktop/shared/%.m | $(OBJ)
	$(CC) -x c $(CPPFLAGS) $(CFLAGS) -MMD -MP -c "$<" -o "$@"
$(OBJ)/audio_device.o $(OBJ)/settings.o: $(OBJ)/%.o: $(SDL_HOST)/%.cpp | $(OBJ)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c "$<" -o "$@"
$(OBJ)/DCSDecoder.o $(OBJ)/DCSDecoderNative.o: $(OBJ)/%.o: $(ROOT)/third_party/dcs/%.cpp | $(OBJ)
	$(CXX) $(CPPFLAGS) $(DCS_CXXFLAGS) -MMD -MP -c "$<" -o "$@"

$(OBJ)/sdl_host.o: $(SDL_HOST)/host.c | $(OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c "$<" -o "$@"

$(OBJ)/title_break.o $(OBJ)/controls.o $(OBJ)/ui_canvas.o: $(OBJ)/%.o: $(ROOT)/platform/desktop/shared/%.c | $(OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c "$<" -o "$@"
