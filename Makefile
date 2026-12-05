# ledsimtool - GNU Makefile (MSYS2 UCRT64 gcc, mingw32-make)
#
#   make            build build/ledsimtool.exe
#   make test       build and run build/test_dsp.exe
#   make clean      remove build/
#
# Needs a POSIX sh, mkdir and rm on PATH (Git Bash or C:\msys64\usr\bin).

CC  := gcc
CXX := g++

BUILD  := build
OBJDIR := $(BUILD)/obj
TARGET := $(BUILD)/ledsimtool.exe
TEST   := $(BUILD)/test_dsp.exe

# ---------------------------------------------------------------- sources
DSP_SRC    := $(wildcard src/dsp/*.c)
DESIGN_SRC := $(wildcard src/dsp_design/*.c)
APP_SRC    := $(wildcard src/app/*.cpp)
APP_C_SRC  := $(wildcard src/app/*.c)
TP_SRC     := third_party/imgui/imgui.cpp \
              third_party/imgui/imgui_draw.cpp \
              third_party/imgui/imgui_tables.cpp \
              third_party/imgui/imgui_widgets.cpp \
              third_party/imgui/imgui_demo.cpp \
              third_party/imgui/backends/imgui_impl_win32.cpp \
              third_party/imgui/backends/imgui_impl_opengl3.cpp \
              third_party/implot/implot.cpp \
              third_party/implot/implot_items.cpp
TEST_SRC   := tests/test_dsp.c

obj = $(patsubst %,$(OBJDIR)/%.o,$(basename $(1)))

DSP_OBJ    := $(call obj,$(DSP_SRC))
DESIGN_OBJ := $(call obj,$(DESIGN_SRC))
APP_OBJ    := $(call obj,$(APP_SRC)) $(call obj,$(APP_C_SRC))
TP_OBJ     := $(call obj,$(TP_SRC))
TEST_OBJ   := $(call obj,$(TEST_SRC))

# ---------------------------------------------------------------- flags
OPT  := -O2
DEPS := -MMD -MP
WARN := -Wall -Wextra

# Per-frame DSP: integer only. -mgeneral-regs-only makes any float/double a
# compile error (the ESP32-C3 has no FPU). -funsigned-char matches RISC-V.
DSP_CFLAGS    := -std=c11 $(OPT) $(DEPS) $(WARN) -Wpedantic -Wconversion \
                 -mgeneral-regs-only -funsigned-char -Isrc/dsp
# Configure-time design code: float allowed (soft-float on the C3).
DESIGN_CFLAGS := -std=c11 $(OPT) $(DEPS) $(WARN) -funsigned-char -Isrc/dsp
APP_INC       := -Isrc/dsp -Isrc/app -Ithird_party/imgui \
                 -Ithird_party/imgui/backends -Ithird_party/implot \
                 -Ithird_party/miniaudio
APP_CXXFLAGS  := -std=c++17 $(OPT) $(DEPS) $(WARN) $(APP_INC) -DUNICODE -D_UNICODE
APP_CFLAGS    := -std=c11 $(OPT) $(DEPS) -w $(APP_INC)
TP_CXXFLAGS   := -std=c++17 $(OPT) $(DEPS) -w -Ithird_party/imgui \
                 -Ithird_party/imgui/backends -Ithird_party/implot
TEST_CFLAGS   := -std=c11 $(OPT) $(DEPS) $(WARN) -Isrc/dsp

LDFLAGS := -static -mwindows
LDLIBS  := -lopengl32 -lgdi32 -ldwmapi -limm32 -lole32 -lcomdlg32 -lwinmm -luuid

# ---------------------------------------------------------------- rules
.PHONY: all test clean

all: $(TARGET)

$(TARGET): $(DSP_OBJ) $(DESIGN_OBJ) $(APP_OBJ) $(TP_OBJ)
	$(CXX) $^ -o $@ $(LDFLAGS) $(LDLIBS)
	@echo "built $@"

$(TEST): $(TEST_OBJ) $(DSP_OBJ) $(DESIGN_OBJ)
	$(CC) $^ -o $@ -static -lm

test: $(TEST)
	./$(TEST)

$(OBJDIR)/src/dsp/%.o: src/dsp/%.c
	@mkdir -p $(dir $@)
	$(CC) $(DSP_CFLAGS) -c $< -o $@

$(OBJDIR)/src/dsp_design/%.o: src/dsp_design/%.c
	@mkdir -p $(dir $@)
	$(CC) $(DESIGN_CFLAGS) -c $< -o $@

$(OBJDIR)/src/app/%.o: src/app/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(APP_CXXFLAGS) -c $< -o $@

$(OBJDIR)/src/app/%.o: src/app/%.c
	@mkdir -p $(dir $@)
	$(CC) $(APP_CFLAGS) -c $< -o $@

$(OBJDIR)/third_party/%.o: third_party/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(TP_CXXFLAGS) -c $< -o $@

$(OBJDIR)/tests/%.o: tests/%.c
	@mkdir -p $(dir $@)
	$(CC) $(TEST_CFLAGS) -c $< -o $@

clean:
	rm -rf $(BUILD)

-include $(wildcard $(OBJDIR)/*/*.d $(OBJDIR)/*/*/*.d $(OBJDIR)/*/*/*/*.d $(OBJDIR)/*/*/*/*/*.d)
