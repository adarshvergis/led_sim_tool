# ledsimtool - GNU Makefile (MSYS2 UCRT64 gcc, mingw32-make)
#
#   make            build build/ledsimtool.exe
#   make test       build and run every test binary:
#                     build/test_dsp.exe   DSP accuracy and regression checks (C)
#                     build/unit_dsp.exe   white-box + property tests, src/dsp and src/dsp_design
#                     build/unit_app.exe   white-box + property tests, src/app (headless GUI)
#   make coverage   build the tests with gcov in build/cov, run them and list
#                   every project function that no test executed
#   make clean      remove build/
#
# Needs a POSIX sh, mkdir and rm on PATH (Git Bash or C:\msys64\usr\bin).

CC  := gcc
CXX := g++

BUILD  := build
OBJDIR := $(BUILD)/obj
TARGET := $(BUILD)/ledsimtool.exe
TEST   := $(BUILD)/test_dsp.exe
UNIT_DSP := $(BUILD)/unit_dsp.exe
UNIT_APP := $(BUILD)/unit_app.exe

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

# Unit-test frameworks: GoogleTest, and RapidCheck for property-based tests.
GTEST_DIR := third_party/googletest
RC_DIR    := third_party/rapidcheck
FW_SRC    := $(GTEST_DIR)/src/gtest-all.cc $(GTEST_DIR)/src/gtest_main.cc \
             $(wildcard $(RC_DIR)/src/*.cpp $(RC_DIR)/src/*/*.cpp $(RC_DIR)/src/*/*/*.cpp)
FW_INC    := -I$(GTEST_DIR)/include -I$(RC_DIR)/include -I$(RC_DIR)/extras/gtest/include

# White-box shims: each includes one src/dsp* file to reach its static functions.
WB_DSP_SRC    := $(filter-out tests/wb/wb_pipeline_configure.c,$(wildcard tests/wb/*.c))
WB_DESIGN_SRC := tests/wb/wb_pipeline_configure.c
UNIT_DSP_SRC  := $(wildcard tests/unit/dsp/*.cpp)
UNIT_APP_SRC  := $(wildcard tests/unit/app/*.cpp) tests/support/wav_file.cpp \
                 tests/support/imgui_harness.cpp

# The app tests drive the real GUI code headlessly. ImGui is rebuilt for them
# with IMGUI_ENABLE_TEST_ENGINE, whose item hooks let a test find and click a
# widget; the hooks change ImGuiContext, so every TU of that binary needs it.
TE_OBJDIR := $(BUILD)/obj_te

# ---------------------------------------------------------------- flags
OPT  := -O2
DEPS := -MMD -MP
WARN := -Wall -Wextra

# make coverage sets COV=1: gcov instrumentation, no optimisation.
ifeq ($(COV),1)
OPT       := -O0 --coverage
COV_LINK  := --coverage
NOFLOAT_ALLOW := |__gcov_.*|atexit
endif

# Per-frame DSP: integer only, because the ESP32-C3 has no FPU.
#  -DDSP_NO_FLOAT        poisons the float/double keywords (compile error)
#  -mgeneral-regs-only   no FPU/SSE registers: any float that slips through
#                        becomes a soft-float libgcc call, as on the C3, and the
#                        symbol check below rejects it
#  -funsigned-char       plain char is unsigned on RISC-V
DSP_CFLAGS    := -std=c11 $(OPT) $(DEPS) $(WARN) -Wpedantic -Wconversion \
                 -DDSP_NO_FLOAT -mgeneral-regs-only -funsigned-char -Isrc/dsp
# Configure-time design code: float allowed (soft-float on the C3).
DESIGN_CFLAGS := -std=c11 $(OPT) $(DEPS) $(WARN) -funsigned-char -Isrc/dsp
APP_INC       := -Isrc/dsp -Isrc/app -Ithird_party/imgui \
                 -Ithird_party/imgui/backends -Ithird_party/implot \
                 -Ithird_party/miniaudio
APP_CXXFLAGS  := -std=c++17 $(OPT) $(DEPS) $(WARN) $(APP_INC) -DUNICODE -D_UNICODE
# Third-party code (miniaudio_impl.c is only miniaudio) is never instrumented.
APP_CFLAGS    := -std=c11 -O2 $(DEPS) -w $(APP_INC)
TP_CXXFLAGS   := -std=c++17 -O2 $(DEPS) -w -Ithird_party/imgui \
                 -Ithird_party/imgui/backends -Ithird_party/implot
TEST_CFLAGS   := -std=c11 $(OPT) $(DEPS) $(WARN) -Isrc/dsp

# Frameworks are third-party code: no warnings, always optimised.
FW_CXXFLAGS   := -std=c++17 -O2 $(DEPS) -w $(FW_INC) -I$(GTEST_DIR)
UNIT_CXXFLAGS := -std=c++17 $(OPT) $(DEPS) $(WARN) $(FW_INC) -Isrc/dsp -Itests/support -Itests/wb
UNIT_APP_CXXFLAGS := $(UNIT_CXXFLAGS) $(APP_INC) -Isrc/app -DUNICODE -D_UNICODE \
                     -DIMGUI_ENABLE_TEST_ENGINE
TE_CXXFLAGS   := $(TP_CXXFLAGS) -DIMGUI_ENABLE_TEST_ENGINE

FW_OBJ         := $(call obj,$(FW_SRC))
WB_DSP_OBJ     := $(call obj,$(WB_DSP_SRC))
WB_DESIGN_OBJ  := $(call obj,$(WB_DESIGN_SRC))
UNIT_DSP_OBJ   := $(call obj,$(UNIT_DSP_SRC))
UNIT_APP_OBJ   := $(patsubst %,$(TE_OBJDIR)/%.o,$(basename $(UNIT_APP_SRC)))
TE_TP_OBJ      := $(patsubst %,$(TE_OBJDIR)/%.o,$(basename $(TP_SRC)))
# gui.cpp and main.cpp are #included by their tests (to reach file-local
# helpers), so only the other app objects are linked.
APP_LIB_OBJ    := $(call obj,src/app/audio_io.cpp src/app/dsp_thread.cpp src/app/miniaudio_impl.c)

LDFLAGS := -static -mwindows
LDLIBS  := -lopengl32 -lgdi32 -ldwmapi -limm32 -lole32 -lcomdlg32 -lshell32 -lwinmm -luuid

# ---------------------------------------------------------------- rules
.PHONY: all test unit clean coverage

all: $(TARGET)

NOFLOAT_OK := $(BUILD)/dsp_nofloat.ok

$(TARGET): $(DSP_OBJ) $(DESIGN_OBJ) $(APP_OBJ) $(TP_OBJ) | $(NOFLOAT_OK)
	$(CXX) $^ -o $@ $(LDFLAGS) $(LDLIBS) $(COV_LINK)
	@echo "built $@"

$(TEST): $(TEST_OBJ) $(DSP_OBJ) $(DESIGN_OBJ) | $(NOFLOAT_OK)
	$(CC) $^ -o $@ -static -lm $(COV_LINK)

$(UNIT_DSP): $(UNIT_DSP_OBJ) $(WB_DSP_OBJ) $(WB_DESIGN_OBJ) $(DSP_OBJ) $(DESIGN_OBJ) $(FW_OBJ) | $(NOFLOAT_OK)
	$(CXX) $^ -o $@ -static $(COV_LINK)

$(UNIT_APP): $(UNIT_APP_OBJ) $(TE_TP_OBJ) $(APP_LIB_OBJ) $(DSP_OBJ) $(DESIGN_OBJ) $(FW_OBJ) | $(NOFLOAT_OK)
	$(CXX) $^ -o $@ -static $(COV_LINK) $(LDLIBS)

# Hardware-fidelity check: the per-frame DSP objects may only reference each
# other and memcpy/memmove/memset. Any soft-float helper (__mulsf3,
# __floatsisf, ...) or libm call (sqrt, cos, ...) fails the build.
$(NOFLOAT_OK): $(DSP_OBJ)
	@nm -u $^ | awk 'NF==2 && $$1=="U" {print $$2}' | sort -u > $(BUILD)/dsp_undef.txt
	@nm --defined-only $^ | awk 'NF==3 {print $$3}' | sort -u > $(BUILD)/dsp_def.txt
	@bad=$$(comm -23 $(BUILD)/dsp_undef.txt $(BUILD)/dsp_def.txt | grep -vxE 'memcpy|memmove|memset$(NOFLOAT_ALLOW)'); \
	 if [ -n "$$bad" ]; then \
	   echo "error: src/dsp uses float or external code (the ESP32-C3 has no FPU):"; \
	   echo "$$bad"; exit 1; \
	 fi
	@touch $@
	@echo "src/dsp no-float check passed"

test: $(TEST) $(UNIT_DSP) $(UNIT_APP)
	./$(TEST)
	./$(UNIT_DSP)
	./$(UNIT_APP)

# Only the GoogleTest/RapidCheck suites.
unit: $(UNIT_DSP) $(UNIT_APP)
	./$(UNIT_DSP)
	./$(UNIT_APP)

# Instrumented build in build/cov, then a per-function report of src/.
coverage:
	@mkdir -p $(BUILD)/cov
	@find $(BUILD)/cov -name '*.gcda' -delete
	$(MAKE) BUILD=$(BUILD)/cov COV=1 $(BUILD)/cov/test_dsp.exe $(BUILD)/cov/unit_dsp.exe $(BUILD)/cov/unit_app.exe
	./$(BUILD)/cov/test_dsp.exe > $(BUILD)/cov/test_dsp.log
	./$(BUILD)/cov/unit_dsp.exe
	./$(BUILD)/cov/unit_app.exe
	python scripts/coverage.py $(BUILD)/cov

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

# White-box shims are compiled exactly like the file they include.
$(OBJDIR)/tests/wb/%.o: tests/wb/%.c
	@mkdir -p $(dir $@)
	$(CC) $(DSP_CFLAGS) -c $< -o $@

$(WB_DESIGN_OBJ): $(WB_DESIGN_SRC)
	@mkdir -p $(dir $@)
	$(CC) $(DESIGN_CFLAGS) -c $< -o $@

$(OBJDIR)/tests/%.o: tests/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(UNIT_CXXFLAGS) -c $< -o $@

$(TE_OBJDIR)/tests/%.o: tests/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(UNIT_APP_CXXFLAGS) -c $< -o $@

$(TE_OBJDIR)/third_party/%.o: third_party/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(TE_CXXFLAGS) -c $< -o $@

$(OBJDIR)/third_party/googletest/%.o: third_party/googletest/%.cc
	@mkdir -p $(dir $@)
	$(CXX) $(FW_CXXFLAGS) -c $< -o $@

$(OBJDIR)/third_party/rapidcheck/%.o: third_party/rapidcheck/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(FW_CXXFLAGS) -c $< -o $@

clean:
	rm -rf $(BUILD)

-include $(wildcard $(OBJDIR)/*/*.d $(OBJDIR)/*/*/*.d $(OBJDIR)/*/*/*/*.d $(OBJDIR)/*/*/*/*/*.d \
                     $(OBJDIR)/*/*/*/*/*/*.d $(TE_OBJDIR)/*/*/*.d $(TE_OBJDIR)/*/*/*/*.d \
                     $(TE_OBJDIR)/*/*/*/*/*.d)
