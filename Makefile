# RK0  –  QEMU and STM32 build system (ARMv6/7M)

RK_ARCH_EXPLICIT :=
ifdef ARCH
RK_ARCH_EXPLICIT := yes
endif
ifdef arch
RK_ARCH_EXPLICIT := yes
endif
ARCH ?= armv7m
ifdef arch
ARCH := $(arch)
endif
PLATFORM ?=
ifdef platform
PLATFORM := $(platform)
endif
ifneq ($(filter qemu QEMU,$(PLATFORM)),)
override PLATFORM := qemu
else ifneq ($(filter stm32f103rb STM32F103RB,$(PLATFORM)),)
override PLATFORM := stm32f103rb
else ifneq ($(filter stm32f401re STM32F401RE stm32f4014re STM32F4014RE,$(PLATFORM)),)
override PLATFORM := stm32f401re
else ifneq ($(filter stm32f030r8 STM32F030R8,$(PLATFORM)),)
override PLATFORM := stm32f030r8
endif
RK_IMAGE_ACTION_GOALS := run flash qemu qemu-debug
RK_CLI_IMAGE_GOALS :=
ifneq ($(filter $(RK_IMAGE_ACTION_GOALS),$(MAKECMDGOALS)),)
RK_CLI_IMAGE_GOALS := $(filter %.elf %.bin %.hex %/%,$(MAKECMDGOALS))
ifneq ($(words $(RK_CLI_IMAGE_GOALS)),0)
ifneq ($(words $(RK_CLI_IMAGE_GOALS)),1)
$(error Pass only one image path: $(RK_CLI_IMAGE_GOALS))
endif
ifneq ($(strip $(IMAGE)),)
$(error Use IMAGE=$(IMAGE) or positional image $(RK_CLI_IMAGE_GOALS), not both)
endif
override IMAGE := $(firstword $(RK_CLI_IMAGE_GOALS))
endif
endif
KCONFIG := core/inc/kconfig.h
DOCBOOK_SOURCE := docbook/docbook.adoc
DOCBOOK_THEME := docbook/rk0-freebsd.css
DOCBOOK_BUILD_DIR ?= build/docbook
DOCBOOK_HTML := $(DOCBOOK_BUILD_DIR)/index.html
RK_NO_PLATFORM_GOALS := clean help FORCE jlink-check cppcheck cppcheck-arch \
	cppcheck-report cppcheck-report-arch \
	docbook-html \
	thread-metric-f103rb-benches thread-metric-f401re-benches \
	run-thread-metric-f103rb run-thread-metric-f401re \
	flash-thread-metric-basic-processing \
	flash-thread-metric-cooperative-scheduling \
	flash-thread-metric-preemptive-scheduling \
	flash-thread-metric-interrupt-processing \
	flash-thread-metric-interrupt-preemption-processing \
	flash-thread-metric-message-processing \
	flash-thread-metric-synchronization-processing \
	flash-thread-metric-memory-allocation
ifeq ($(strip $(MAKECMDGOALS)),)
RK_PLATFORM_GOALS := __default__
else
RK_PLATFORM_GOALS := $(filter-out $(RK_NO_PLATFORM_GOALS),$(MAKECMDGOALS))
endif
ifeq ($(strip $(PLATFORM)),)
ifneq ($(strip $(RK_PLATFORM_GOALS)),)
$(error PLATFORM is required; use PLATFORM=qemu, PLATFORM=stm32f030r8, PLATFORM=stm32f103rb, or PLATFORM=stm32f401re)
endif
	PLATFORM := qemu
endif

BUILD ?= DEBUG

ifeq ($(PLATFORM),stm32f103rb)
ifneq ($(ARCH),armv7m)
ifneq ($(RK_ARCH_EXPLICIT),)
$(error PLATFORM=stm32f103rb is an armv7m board; do not pass ARCH=$(ARCH))
else
override ARCH := armv7m
endif
endif
endif
ifeq ($(PLATFORM),stm32f401re)
ifneq ($(ARCH),armv7m)
ifneq ($(RK_ARCH_EXPLICIT),)
$(error PLATFORM=stm32f401re is an armv7m board; do not pass ARCH=$(ARCH))
else
override ARCH := armv7m
endif
endif
endif
ifeq ($(PLATFORM),stm32f030r8)
ifneq ($(ARCH),armv6m)
ifneq ($(RK_ARCH_EXPLICIT),)
$(error PLATFORM=stm32f030r8 is an armv6m board; do not pass ARCH=$(ARCH))
else
override ARCH := armv6m
endif
endif
endif

RK_SYSCORECLK_OVERRIDE :=
ifdef SYSCORECLK
RK_SYSCORECLK_OVERRIDE := $(SYSCORECLK)
endif
ifdef CONF_SYSCORECLK
RK_SYSCORECLK_OVERRIDE := $(CONF_SYSCORECLK)
endif
ifdef RK_CONF_SYSCORECLK
RK_SYSCORECLK_OVERRIDE := $(RK_CONF_SYSCORECLK)
endif

F103RB_SYSCORECLK ?= $(RK_SYSCORECLK_OVERRIDE)
F103RB_SYSTICK_DIV ?=
F103RB_HSECLK ?= 8000000UL
F103RB_HSE_BYPASS ?= ON
F103RB_HSE_DIV2 ?= OFF
F401RE_SYSCORECLK ?= $(RK_SYSCORECLK_OVERRIDE)
F401RE_SYSTICK_DIV ?=
F030R8_SYSCORECLK ?= $(RK_SYSCORECLK_OVERRIDE)
F030R8_SYSTICK_DIV ?=
QEMU_SYSCORECLK ?= $(RK_SYSCORECLK_OVERRIDE)
QEMU_SYSTICK_DIV ?=
F103RB_SYSTICK_DIV_DEF := $(if $(strip $(F103RB_SYSTICK_DIV)),-DRK_CONF_SYSTICK_DIV=$(F103RB_SYSTICK_DIV))
F401RE_SYSTICK_DIV_DEF := $(if $(strip $(F401RE_SYSTICK_DIV)),-DRK_CONF_SYSTICK_DIV=$(F401RE_SYSTICK_DIV))
F030R8_SYSTICK_DIV_DEF := $(if $(strip $(F030R8_SYSTICK_DIV)),-DRK_CONF_SYSTICK_DIV=$(F030R8_SYSTICK_DIV))
QEMU_SYSTICK_DIV_DEF := $(if $(strip $(QEMU_SYSTICK_DIV)),-DRK_CONF_SYSTICK_DIV=$(QEMU_SYSTICK_DIV))

# Override kconfig.h only when a clock is supplied on the make command line
# or through the environment. The core resolves zero to the platform default.
syscoreclk_def = $(if $(strip $(1)),-DRK_CONF_SYSCORECLK='$(strip $(1))')

# Per-arch/platform settings: CPU, ABI, linker script and board/emulator defs.
ifeq ($(ARCH),armv7m)
FLOAT := soft
ifeq ($(PLATFORM),qemu)
CPU   := cortex-m3
QEMU_MACHINE := lm3s6965evb
QEMU_EXTRA_FLAGS :=
QEMU_MACHINE_DEF := -DQEMU_MACHINE_LM3S6965EVB $(call syscoreclk_def,$(QEMU_SYSCORECLK)) $(QEMU_SYSTICK_DIV_DEF)
BOARD_UNDEFS := -USTM32F103xB -URK_MCU_F103RB -URK_CONF_STM32F103_HSECLK -URK_CONF_STM32F103_HSE_BYPASS -URK_CONF_STM32F103_HSE_DIV2 -USTM32F401xE -URK_MCU_F401RE
TRACE_SUPPORT_DEF :=
LINKER_SCRIPT ?= arch/armv7m/linker.ld
else ifeq ($(PLATFORM),stm32f103rb)
CPU   := cortex-m3
QEMU_MACHINE :=
QEMU_EXTRA_FLAGS :=
QEMU_MACHINE_DEF := -DSTM32F103xB -DRK_MCU_F103RB -D__NVIC_PRIO_BITS=4 $(call syscoreclk_def,$(F103RB_SYSCORECLK)) $(F103RB_SYSTICK_DIV_DEF) -DRK_CONF_STM32F103_HSECLK=$(F103RB_HSECLK) -DRK_CONF_STM32F103_HSE_BYPASS=$(F103RB_HSE_BYPASS) -DRK_CONF_STM32F103_HSE_DIV2=$(F103RB_HSE_DIV2)
BOARD_UNDEFS := -USTM32F401xE -URK_MCU_F401RE
TRACE_SUPPORT_DEF :=
LINKER_SCRIPT ?= arch/armv7m/linker-stm32f103rb.ld
else ifeq ($(PLATFORM),stm32f401re)
CPU   := cortex-m4
QEMU_MACHINE :=
QEMU_EXTRA_FLAGS :=
QEMU_MACHINE_DEF := -DSTM32F401xE -DRK_MCU_F401RE -D__NVIC_PRIO_BITS=4 $(call syscoreclk_def,$(F401RE_SYSCORECLK)) $(F401RE_SYSTICK_DIV_DEF)
BOARD_UNDEFS := -USTM32F103xB -URK_MCU_F103RB -URK_CONF_STM32F103_HSECLK -URK_CONF_STM32F103_HSE_BYPASS -URK_CONF_STM32F103_HSE_DIV2
TRACE_SUPPORT_DEF :=
LINKER_SCRIPT ?= arch/armv7m/linker-stm32f401re.ld
else
$(error "Unsupported PLATFORM=$(PLATFORM) for ARCH=armv7m. Use PLATFORM=qemu, PLATFORM=stm32f103rb, or PLATFORM=stm32f401re.")
endif
else ifeq ($(ARCH),armv6m)
CPU   := cortex-m0
FLOAT := soft
ifeq ($(PLATFORM),qemu)
QEMU_MACHINE := microbit
QEMU_EXTRA_FLAGS :=
QEMU_MACHINE_DEF := -DQEMU_MACHINE_MICROBIT $(call syscoreclk_def,$(QEMU_SYSCORECLK)) $(QEMU_SYSTICK_DIV_DEF)
BOARD_UNDEFS := -USTM32F103xB -URK_MCU_F103RB -URK_CONF_STM32F103_HSECLK -URK_CONF_STM32F103_HSE_BYPASS -URK_CONF_STM32F103_HSE_DIV2 -USTM32F401xE -URK_MCU_F401RE
TRACE_SUPPORT_DEF := -URK_CONF_TRACE_SUPPORTED -DRK_CONF_TRACE_SUPPORTED=OFF
LINKER_SCRIPT ?= arch/armv6m/linker.ld
else ifeq ($(PLATFORM),stm32f030r8)
QEMU_MACHINE :=
QEMU_EXTRA_FLAGS :=
QEMU_MACHINE_DEF := -DSTM32F030x8 -DRK_MCU_F030R8 -D__NVIC_PRIO_BITS=2 $(call syscoreclk_def,$(F030R8_SYSCORECLK)) -DRK_CONF_N_USRTASKS_MAX=3U $(F030R8_SYSTICK_DIV_DEF)
BOARD_UNDEFS := -UQEMU_MACHINE_MICROBIT -USTM32F103xB -URK_MCU_F103RB -URK_CONF_STM32F103_HSECLK -URK_CONF_STM32F103_HSE_BYPASS -URK_CONF_STM32F103_HSE_DIV2 -USTM32F401xE -URK_MCU_F401RE
TRACE_SUPPORT_DEF := -URK_CONF_TRACE_SUPPORTED -DRK_CONF_TRACE_SUPPORTED=OFF
LINKER_SCRIPT ?= arch/armv6m/linker-stm32f030r8.ld
else
$(error "Unsupported PLATFORM=$(PLATFORM) for ARCH=armv6m. Use PLATFORM=qemu or PLATFORM=stm32f030r8.")
endif
else
$(error "Only ARCH=armv7m or ARCH=armv6m.")
endif

MCU_FLAGS := -mcpu=$(CPU) -mfloat-abi=$(FLOAT) -mthumb
EXTRA_DEFS ?=

# PROJECT LAYOUT
ARCH_DIR   := arch/$(ARCH)/kernel
CORE_DIR   := core
APP_DIR    := app
LINKER_DIR := arch/$(ARCH)

INC_DIRS := -I$(ARCH_DIR)/inc -I$(CORE_DIR)/inc -I$(APP_DIR)/inc -Idevices/inc
APP_MAIN ?= $(APP_DIR)/src/application.c
ifneq ($(strip $(APP)),)
ifneq ($(filter /%,$(APP)),)
$(error APP must be a repository-relative path; absolute APP=$(APP) is not supported)
endif
override APP_MAIN := $(APP)
endif
ifneq ($(filter /%,$(APP_MAIN)),)
$(error APP_MAIN must be a repository-relative path; absolute APP_MAIN=$(APP_MAIN) is not supported)
endif

BROADCAST_MESG_APP := $(APP_DIR)/examples/24_broadcast_mesg.c
ifeq ($(PLATFORM),qemu)
ifeq ($(patsubst ./%,%,$(APP_MAIN)),$(BROADCAST_MESG_APP))
# Keep the regression's objects separate from ordinary app builds.
BUILD_DIR ?= build/$(ARCH)/$(PLATFORM)/$(BUILD)/broadcast_mesg
ifeq ($(filter -DRK_CONF_BROADCAST_MESG -DRK_CONF_BROADCAST_MESG=%,$(EXTRA_DEFS)),)
override EXTRA_DEFS += -DRK_CONF_BROADCAST_MESG=ON
endif
# Negative cases must return errors from intentionally invalid calls.
ifeq ($(filter -DRK_CONF_FAULT -DRK_CONF_FAULT=%,$(EXTRA_DEFS)),)
override EXTRA_DEFS += -DRK_CONF_FAULT=OFF
endif
endif
endif
BUILD_DIR ?= build/$(ARCH)/$(PLATFORM)/$(BUILD)
APP_SUPPORT_SRCS := $(filter-out $(APP_DIR)/src/application.c,$(wildcard $(APP_DIR)/src/*.c))

# FOOLCHAIN
CC       := arm-none-eabi-gcc
AS       := arm-none-eabi-gcc
LD       := arm-none-eabi-gcc
OBJCOPY  := arm-none-eabi-objcopy
SIZE     := arm-none-eabi-size
GDB      := arm-none-eabi-gdb # or gdb-multiarch
QEMU_ARM := qemu-system-arm
SHELL	 := /bin/bash

ifneq ($(strip $(TOOL)),)
ifeq ($(PLATFORM),qemu)
ifneq ($(filter qemu QEMU,$(TOOL)),)
else
override QEMU_ARM := $(TOOL)
endif
endif
endif

# LINKER SCRIPT
LINKER_SCRIPT ?= $(LINKER_DIR)/linker.ld

# OUTPUT
TARGET ?= rk0_demo

ELF    := $(BUILD_DIR)/$(TARGET).elf
BIN    := $(BUILD_DIR)/$(TARGET).bin
HEX    := $(BUILD_DIR)/$(TARGET).hex
MAP    := $(ELF:.elf=.map)
RK_IMAGE_ARG := $(strip $(IMAGE))
RK_RUN_IMAGE := $(if $(RK_IMAGE_ARG),$(RK_IMAGE_ARG),$(ELF))
RK_FLASH_BIN_IMAGE := $(if $(RK_IMAGE_ARG),$(RK_IMAGE_ARG),$(BIN))
RK_FLASH_ELF_IMAGE := $(if $(RK_IMAGE_ARG),$(RK_IMAGE_ARG),$(ELF))
RK_OPENOCD_PROGRAM_ARGS = $(RK_FLASH_ELF_IMAGE)$(if $(filter .bin,$(suffix $(RK_FLASH_ELF_IMAGE))), $(FLASH_ADDR))
RK_RUN_PREREQS := $(if $(RK_IMAGE_ARG),,$(ELF))
RK_FLASH_PREREQS := $(if $(RK_IMAGE_ARG),,$(ELF) $(BIN))

# SOURCES
C_SRCS   := $(wildcard $(CORE_DIR)/src/*.c) \
            $(wildcard $(ARCH_DIR)/src/*.c) \
            $(wildcard devices/src/*.c) \
            $(wildcard devices/$(PLATFORM)/*.c) \
            $(APP_SUPPORT_SRCS) \
            $(APP_MAIN)

ASM_SRCS := $(wildcard $(ARCH_DIR)/src/*.S)

OBJS := $(patsubst %.c,$(BUILD_DIR)/%.o,$(C_SRCS)) \
        $(patsubst %.S,$(BUILD_DIR)/%.o,$(ASM_SRCS))

# QEMU
QEMU_FLAGS       := -machine $(QEMU_MACHINE) -nographic $(QEMU_EXTRA_FLAGS)
QEMU_DEBUG_FLAGS := $(QEMU_FLAGS) -S -gdb tcp::1234
QEMU_TIMEOUT ?= timeout
QEMU_BENCH_TIMEOUT ?= 8
QEMU_BENCH_LOG_DIR ?= build/$(ARCH)/qemu-public-benches

# STM32 flashing
FLASH_ADDR ?= 0x08000000
ifeq ($(PLATFORM),stm32f103rb)
FLASH_TOOL ?= jlink
else
FLASH_TOOL ?= st-flash
endif
ifneq ($(strip $(TOOL)),)
ifneq ($(PLATFORM),qemu)
override FLASH_TOOL := $(TOOL)
endif
endif
ST_FLASH_FLAGS ?= --connect-under-reset --reset
OPENOCD_INTERFACE ?= interface/stlink.cfg
ifeq ($(PLATFORM),stm32f401re)
OPENOCD_TARGET ?= target/stm32f4x.cfg
else ifeq ($(PLATFORM),stm32f030r8)
OPENOCD_TARGET ?= target/stm32f0x.cfg
else
OPENOCD_TARGET ?= target/stm32f1x.cfg
endif
OPENOCD_TRANSPORT ?=
OPENOCD_ADAPTER_SPEED ?=
STM32_PROGRAMMER_CLI ?= STM32_Programmer_CLI
JLINK ?= JLinkExe
ifeq ($(strip $(JLINK)),)
JLINK := JLinkExe
endif
ifeq ($(PLATFORM),stm32f401re)
JLINK_DEVICE ?= STM32F401RE
else ifeq ($(PLATFORM),stm32f030r8)
JLINK_DEVICE ?= STM32F030R8
else
JLINK_DEVICE ?= STM32F103RB
endif
JLINK_IF ?= SWD
JLINK_SPEED ?= 4000
JLINK_SCRIPT := $(BUILD_DIR)/flash.jlink

RK_IMAGE_SUFFIX := $(suffix $(RK_IMAGE_ARG))
ifneq ($(strip $(RK_IMAGE_ARG)),)
ifeq ($(PLATFORM),qemu)
ifneq ($(RK_IMAGE_SUFFIX),.elf)
$(error PLATFORM=qemu requires an .elf IMAGE; got '$(RK_IMAGE_ARG)')
endif
else ifneq ($(filter stm32f030r8 stm32f103rb stm32f401re,$(PLATFORM)),)
ifeq ($(FLASH_TOOL),openocd)
ifeq ($(filter .elf .hex .bin,$(RK_IMAGE_SUFFIX)),)
$(error FLASH_TOOL=openocd requires .elf, .hex, or .bin IMAGE; got '$(RK_IMAGE_ARG)')
endif
else ifeq ($(FLASH_TOOL),st-flash)
ifneq ($(RK_IMAGE_SUFFIX),.bin)
$(error FLASH_TOOL=st-flash requires a .bin IMAGE; got '$(RK_IMAGE_ARG)')
endif
else ifneq ($(filter jlink JLINK JLink J-Link j-link,$(FLASH_TOOL)),)
ifneq ($(RK_IMAGE_SUFFIX),.bin)
$(error FLASH_TOOL=$(FLASH_TOOL) requires a .bin IMAGE; got '$(RK_IMAGE_ARG)')
endif
else ifeq ($(FLASH_TOOL),stm32programmer)
ifneq ($(RK_IMAGE_SUFFIX),.bin)
$(error FLASH_TOOL=stm32programmer requires a .bin IMAGE; got '$(RK_IMAGE_ARG)')
endif
endif
endif
endif

CPPCHECK ?= cppcheck
CPPCHECK_ARCHES ?= armv7m armv6m
CPPCHECK_SUPPRESSIONS := cppcheck.suppressions
CPPCHECK_REPORT_DIR ?= build/cppcheck
CPPCHECK_REPORT := $(CPPCHECK_REPORT_DIR)/cppcheck-$(ARCH).txt
CPPCHECK_FLAGS := --quiet --enable=all --check-level=exhaustive \
                  --std=c99 --language=c --inline-suppr \
                  --suppressions-list=$(CPPCHECK_SUPPRESSIONS) \
                  --error-exitcode=1 --platform=unix32
CPPCHECK_DEFS := -D__GNUC__ -D'__has_builtin(x)=0' $(QEMU_MACHINE_DEF) $(TRACE_SUPPORT_DEF)

ifeq ($(ARCH),armv7m)
CPPCHECK_ARCH_DEF := -D__ARM_ARCH_7M__
else ifeq ($(ARCH),armv6m)
CPPCHECK_ARCH_DEF := -D__ARM_ARCH_6M__
endif



ifeq ($(BUILD),RELEASE)
	OPT     := -Os
	CFLAGS  := -std=gnu99 $(MCU_FLAGS)  -DNDEBUG  -Wall -Wextra -Wsign-compare -Wsign-conversion -pedantic -Werror -ffunction-sections -fdata-sections $(OPT) $(INC_DIRS) $(QEMU_MACHINE_DEF) $(EXTRA_DEFS) $(TRACE_SUPPORT_DEF) $(BOARD_UNDEFS)
	ASFLAGS := $(MCU_FLAGS) -DNDEBUG -x assembler-with-cpp -Wall -ffunction-sections -fdata-sections $(QEMU_MACHINE_DEF) $(EXTRA_DEFS) $(TRACE_SUPPORT_DEF) $(BOARD_UNDEFS)
	LDFLAGS := -nostartfiles -T $(LINKER_SCRIPT) $(MCU_FLAGS) \
	               -Wl,-Map=$(MAP),--cref -Wl,--gc-sections \
	           -specs=nano.specs -lc
else ifeq ($(BUILD),PROFILE)
	OPT     := -O2
	CFLAGS  := -std=gnu99 $(MCU_FLAGS)  -DNDEBUG  -Wall -Wextra -Wsign-compare -Wsign-conversion -pedantic -Werror -ffunction-sections -fdata-sections $(OPT) $(INC_DIRS) $(QEMU_MACHINE_DEF) $(EXTRA_DEFS) $(TRACE_SUPPORT_DEF) $(BOARD_UNDEFS)
	ASFLAGS := $(MCU_FLAGS) -DNDEBUG -x assembler-with-cpp -Wall -ffunction-sections -fdata-sections $(QEMU_MACHINE_DEF) $(EXTRA_DEFS) $(TRACE_SUPPORT_DEF) $(BOARD_UNDEFS)
	LDFLAGS := -nostartfiles -T $(LINKER_SCRIPT) $(MCU_FLAGS) \
	               -Wl,-Map=$(MAP),--cref -Wl,--gc-sections \
	           -specs=nano.specs -lc
else
# Use this for debug
	OPT     := -O0
	CFLAGS  := -std=gnu99 $(MCU_FLAGS) $(QEMU_MACHINE_DEF) -Wall -Wextra -Wsign-compare -Wsign-conversion -pedantic -Werror  -ffunction-sections -fdata-sections -fstack-usage -g $(OPT) $(INC_DIRS) $(EXTRA_DEFS) $(TRACE_SUPPORT_DEF) $(BOARD_UNDEFS)
	ASFLAGS := $(MCU_FLAGS) -D__KDEF_STACKOVFLW -x assembler-with-cpp -Wall -ffunction-sections -fdata-sections -g $(QEMU_MACHINE_DEF) $(EXTRA_DEFS) $(TRACE_SUPPORT_DEF) $(BOARD_UNDEFS)
	LDFLAGS := -nostartfiles -T $(LINKER_SCRIPT) $(MCU_FLAGS) \
	               -Wl,-Map=$(MAP),--cref -Wl,--gc-sections \
	           -specs=nano.specs -lc
endif

# TARGETS
all: $(BIN) $(HEX) sizes

image: all

PROFILE_PREEMPT_APP := app/examples/05_profile_preempt.c
PROFILE_PREEMPT_TARGET := rk0_profile_preempt

ifneq ($(strip $(RK_CLI_IMAGE_GOALS)),)
$(RK_CLI_IMAGE_GOALS):
	@:
endif

profile-preempt-same-space:
	$(MAKE) -B ARCH=$(ARCH) PLATFORM=$(PLATFORM) QEMU_SYSCORECLK="$(QEMU_SYSCORECLK)" \
		BUILD=PROFILE \
		APP_MAIN=$(PROFILE_PREEMPT_APP) \
		TARGET=$(PROFILE_PREEMPT_TARGET) \
		EXTRA_DEFS='$(EXTRA_DEFS)'

-include Makefile.local

transitive-priority-inheritance-mutexes:
	$(MAKE) ARCH=$(ARCH) PLATFORM=$(PLATFORM) QEMU_SYSCORECLK="$(QEMU_SYSCORECLK)" \
		APP_MAIN=app/examples/06_transitive_priority_inheritance.c \
		TARGET=rk0_mutex_transitive_pi

immediate-priority-ceiling-mutexes:
	$(MAKE) -B ARCH=$(ARCH) PLATFORM=$(PLATFORM) QEMU_SYSCORECLK="$(QEMU_SYSCORECLK)" \
		BUILD_DIR=build/$(ARCH)_mutex_ipcp \
		APP_MAIN=app/examples/13_immediate_priority_ceiling.c \
		TARGET=rk0_mutex_ipcp \
		EXTRA_DEFS='$(EXTRA_DEFS) -DRK_QEMU_UNIT_TEST -DRK_CONF_N_USRTASKS_MAX=2U -DRK_CONF_MUTEX=ON'

wait-queue-repriority-regression:
	$(MAKE) ARCH=$(ARCH) PLATFORM=$(PLATFORM) QEMU_SYSCORECLK="$(QEMU_SYSCORECLK)" \
		APP_MAIN=app/examples/07_wait_queue_repriority.c \
		TARGET=rk0_wait_queue_repriority

async-ceiling-wait-regression:
	$(MAKE) -B ARCH=$(ARCH) PLATFORM=$(PLATFORM) QEMU_SYSCORECLK="$(QEMU_SYSCORECLK)" \
		BUILD_DIR=build/$(ARCH)_async_ceiling_wait \
		APP_MAIN=app/examples/08_async_ceiling_wait.c \
		TARGET=rk0_async_ceiling_wait \
		EXTRA_DEFS='$(EXTRA_DEFS) -DRK_QEMU_UNIT_TEST -DRK_CONF_MUTEX=ON'

ready-queue-repriority-regression:
	$(MAKE) ARCH=$(ARCH) PLATFORM=$(PLATFORM) QEMU_SYSCORECLK="$(QEMU_SYSCORECLK)" \
		APP_MAIN=app/examples/09_ready_queue_repriority.c \
		TARGET=rk0_ready_queue_repriority \
		EXTRA_DEFS='$(EXTRA_DEFS) -DRK_CONF_N_USRTASKS_MAX=4U -DRK_CONF_MUTEX=ON -DRK_CONF_SEMAPHORE=ON'

extended-rendezvous-priority-regression:
	$(MAKE) ARCH=$(ARCH) PLATFORM=$(PLATFORM) QEMU_SYSCORECLK="$(QEMU_SYSCORECLK)" \
		APP_MAIN=app/examples/10_extended_rendezvous_priority.c \
		TARGET=rk0_extended_rendezvous_priority \
		EXTRA_DEFS='$(EXTRA_DEFS) -DRK_CONF_N_USRTASKS_MAX=3U -DRK_CONF_SYNCH_MESG=ON'

GATEKEEPER_CEILING_PI_DEFS := -DRK_QEMU_UNIT_TEST -DRK_CONF_N_USRTASKS_MAX=3U -DRK_CONF_MUTEX=ON -DRK_CONF_ASYNCH_MESG=ON -DRK_CONF_SLEEP_RELEASE=ON
MESG_ALLOC_RELEASE_DEFS := -DRK_CONF_N_USRTASKS_MAX=4U -DRK_CONF_ASYNCH_MESG=ON

gatekeeper-ceiling-pi-regression:
	$(MAKE) -B ARCH=$(ARCH) PLATFORM=$(PLATFORM) QEMU_SYSCORECLK="$(QEMU_SYSCORECLK)" \
		BUILD_DIR=build/$(ARCH)_gatekeeper_ceiling_pi \
		APP_MAIN=app/examples/11_gatekeeper_ceiling_pi.c \
		TARGET=rk0_gatekeeper_ceiling_pi \
		EXTRA_DEFS='$(EXTRA_DEFS) $(GATEKEEPER_CEILING_PI_DEFS)'

mesg-alloc-release-regression:
	$(MAKE) -B ARCH=$(ARCH) PLATFORM=$(PLATFORM) QEMU_SYSCORECLK="$(QEMU_SYSCORECLK)" \
		BUILD=RELEASE BUILD_DIR=build/$(ARCH)_mesg_alloc_release \
		APP_MAIN=app/examples/12_mesg_alloc_release.c \
		TARGET=rk0_mesg_alloc_release \
		EXTRA_DEFS='$(EXTRA_DEFS) $(MESG_ALLOC_RELEASE_DEFS)'

timeout-budget-regression:
	$(MAKE) -B ARCH=$(ARCH) PLATFORM=$(PLATFORM) QEMU_SYSCORECLK="$(QEMU_SYSCORECLK)" \
		BUILD_DIR=build/$(ARCH)_timeout_budget \
		APP_MAIN=app/examples/21_timeout_budget.c TARGET=rk0_timeout_budget \
		EXTRA_DEFS='$(EXTRA_DEFS) -DRK_QEMU_UNIT_TEST -DRK_CONF_FAULT=OFF'

define RUN_PUBLIC_QEMU_BENCH
	@mkdir -p "$(QEMU_BENCH_LOG_DIR)"
	@log="$(QEMU_BENCH_LOG_DIR)/$(1).log"; \
	echo "Run $(1) ($(ARCH))"; \
	set +e; \
	$(MAKE) --no-print-directory -B \
		ARCH=$(ARCH) PLATFORM=qemu QEMU_SYSCORECLK="$(QEMU_SYSCORECLK)" BUILD="$(if $(strip $(7)),$(7),DEBUG)" BUILD_DIR="$(2)" APP_MAIN="$(3)" TARGET="$(4)" \
		EXTRA_DEFS="$(5)" "$(2)/$(4).elf" > "$$log" 2>&1; \
	build_rc=$$?; \
	if [ "$$build_rc" -ne 0 ]; then \
		cat "$$log"; \
		exit "$$build_rc"; \
	fi; \
	$(QEMU_TIMEOUT) "$(QEMU_BENCH_TIMEOUT)s" $(MAKE) --no-print-directory \
		ARCH=$(ARCH) PLATFORM=qemu QEMU_SYSCORECLK="$(QEMU_SYSCORECLK)" IMAGE="$(2)/$(4).elf" \
		qemu </dev/null >> "$$log" 2>&1; \
	rc=$$?; \
	set -e; \
	if grep -Eq '(^|[[:space:]])(FAIL|ERR|FAULT|ASSERT|HardFault)' "$$log"; then \
		cat "$$log"; \
		exit 1; \
	fi; \
	if ! grep -Fq "$(6)" "$$log"; then \
		cat "$$log"; \
		echo "missing PASS marker: $(6)"; \
		exit 1; \
	fi; \
	if [ "$$rc" -ne 0 ] && [ "$$rc" -ne 124 ]; then \
		cat "$$log"; \
		exit "$$rc"; \
	fi; \
	echo "$(1): PASS ($(ARCH))"
endef

TRACE_DEMO ?= samples
TRACE_DEMO_DEFS := -DRK_CONF_TRACE=ON \
	-DRK_CONF_TRACE_TASK_PRIO_HISTORY=ON \
	-DRK_CONF_MUTEX=ON
TRACE_DEMO_RECORD_DEPTH := 4U
TRACE_DEMO_STACKSIZE := 480U
TRACE_DEMO_OVERFLOW_BACKLOG := 16U
TRACE_DEMO_FRAME_STDOUT := OFF

ifeq ($(TRACE_DEMO),transitive-pip)
TRACE_DEMO_APP := app/examples/06_transitive_priority_inheritance.c
TRACE_DEMO_TARGET := rk0_trace_pip
TRACE_DEMO_DIR := trace_pip
TRACE_DEMO_LOG := trace-pip
TRACE_DEMO_PASS := PI PASS transitive priority inheritance
TRACE_DEMO_DEFS += -DRK_PIP_TRACE_DEMO -DRK_CONF_N_USRTASKS_MAX=5U
TRACE_DEMO_BUFFER_DEPTH := 32U
else ifeq ($(TRACE_DEMO),call-timeout)
TRACE_DEMO_APP := app/examples/29_trace_call_timeout.c
TRACE_DEMO_TARGET := rk0_trace_call_timeout
TRACE_DEMO_DIR := trace_call_timeout
TRACE_DEMO_LOG := trace-call-timeout
TRACE_DEMO_PASS := TRACE CALL PASS
TRACE_DEMO_DEFS += -DRK_CONF_N_USRTASKS_MAX=3U -DRK_CONF_SYNCH_MESG=ON -DRK_CONF_CALLOUT_TIMER=ON
TRACE_DEMO_RECORD_DEPTH := 8U
TRACE_DEMO_BUFFER_DEPTH := 8U
else ifeq ($(TRACE_DEMO),services)
TRACE_DEMO_APP := app/examples/31_trace_services.c
TRACE_DEMO_TARGET := rk0_trace_services
TRACE_DEMO_DIR := trace_services
TRACE_DEMO_LOG := trace-services
TRACE_DEMO_PASS := TRACE SERVICES PASS
TRACE_DEMO_DEFS += -DRK_CONF_N_USRTASKS_MAX=4U -DRK_CONF_MRM=ON \
	-DRK_CONF_BARRIER=ON -DRK_CONF_SLEEP_QUEUE=ON -DRK_CONF_SLEEP_UNTIL=ON \
	-DRK_CONF_BROADCAST_MESG=ON -DRK_CONF_CALLOUT_TIMER=ON \
	-DRK_CONF_TRACE_MAX_OBJECTS=18U -DRK_CONF_DYNAMIC_OBJECTS=OFF
TRACE_DEMO_RECORD_DEPTH := 24U
TRACE_DEMO_BUFFER_DEPTH := 8U
ifeq ($(ARCH),armv6m)
TRACE_DEMO_RECORD_DEPTH := 8U
TRACE_DEMO_STACKSIZE := 320U
TRACE_DEMO_BUFFER_DEPTH := 0U
TRACE_DEMO_FRAME_STDOUT := ON
endif
ifeq ($(PLATFORM),stm32f103rb)
TRACE_DEMO_DEFS += -DRK_TRACE_SERVICES_STACK_WORDS=176U
TRACE_DEMO_RECORD_DEPTH := 13U
TRACE_DEMO_STACKSIZE := 384U
TRACE_DEMO_OVERFLOW_BACKLOG := 12U
TRACE_DEMO_BUFFER_DEPTH := 16U
endif
TRACE_DEMO_CAPTURE_ARGS := --snapshot 'list kipc' --snapshot 'list kobjects' \
	--snapshot 'list kmesg' --snapshot 'list ksema' --snapshot 'list kmem' \
	--snapshot 'list ksleepq' --snapshot 'list kmrm' --snapshot 'list ktimers' \
	--snapshot 'list ktimerq'
else
TRACE_DEMO_APP := app/examples/28_trace_demo.c
TRACE_DEMO_TARGET := rk0_trace_demo
TRACE_DEMO_DIR := trace_demo
TRACE_DEMO_LOG := trace-demo
TRACE_DEMO_PASS := TRACE DEMO PASS
TRACE_DEMO_DEFS += -DRK_CONF_N_USRTASKS_MAX=3U -DRK_CONF_SEMAPHORE=ON -DRK_CONF_SLEEP_UNTIL=ON
TRACE_DEMO_BUFFER_DEPTH := 96U
endif
TRACE_DEMO_DEFS += -DRK_CONF_TRACE_RECORD_DEPTH=$(TRACE_DEMO_RECORD_DEPTH) \
	-DRK_CONF_TRACE_STACKSIZE=$(TRACE_DEMO_STACKSIZE) \
	-DRK_CONF_TRACE_OVERFLOW_BACKLOG=$(TRACE_DEMO_OVERFLOW_BACKLOG)
TRACE_DEMO_BUFFER_DEFS := $(TRACE_DEMO_DEFS) -DRK_CONF_TRACE_FRAME_STDOUT=$(TRACE_DEMO_FRAME_STDOUT) \
	-DRK_CONF_TRACE_FRAME_BUFFER_DEPTH=$(TRACE_DEMO_BUFFER_DEPTH)

.PHONY: run-trace-demo
ifneq ($(filter run-trace-demo trace-demo-image,$(MAKECMDGOALS)),)
ifeq ($(filter samples transitive-pip call-timeout services,$(TRACE_DEMO)),)
$(error TRACE_DEMO must be samples, transitive-pip, call-timeout, or services)
endif
endif
ifeq ($(PLATFORM),stm32f103rb)
TRACE_DEMO_BOARD_ARGS := PLATFORM=$(PLATFORM) BUILD=$(BUILD) \
	BUILD_DIR=build/$(ARCH)/$(PLATFORM)/$(BUILD)/$(TRACE_DEMO_DIR) \
	APP=$(TRACE_DEMO_APP) TARGET=$(TRACE_DEMO_TARGET) \
	EXTRA_DEFS="$(TRACE_DEMO_BUFFER_DEFS)"

.PHONY: trace-demo-image
trace-demo-image:
	$(MAKE) --no-print-directory -B $(TRACE_DEMO_BOARD_ARGS) image

run-trace-demo:
	$(MAKE) --no-print-directory -B $(TRACE_DEMO_BOARD_ARGS) IMAGE= flash
else ifeq ($(PLATFORM),qemu)
TRACE_DEMO_QEMU_DIR := build/$(ARCH)_$(TRACE_DEMO_DIR)
ifneq ($(filter transitive-pip call-timeout services,$(TRACE_DEMO)),)
TRACE_DEMO_QEMU_ELF := $(TRACE_DEMO_QEMU_DIR)/$(TRACE_DEMO_TARGET).elf
run-trace-demo:
	$(MAKE) --no-print-directory -B BUILD_DIR="$(TRACE_DEMO_QEMU_DIR)" \
		APP="$(TRACE_DEMO_APP)" TARGET="$(TRACE_DEMO_TARGET)" \
		EXTRA_DEFS="$(TRACE_DEMO_BUFFER_DEFS)" "$(TRACE_DEMO_QEMU_ELF)"
	python3 app/examples/capture_trace_demo.py $(TRACE_DEMO_CAPTURE_ARGS) "$(QEMU_BENCH_TIMEOUT)" "$(TRACE_DEMO_PASS)" \
		"$(QEMU_BENCH_LOG_DIR)/$(TRACE_DEMO_LOG).log" \
		$(QEMU_ARM) $(QEMU_FLAGS) -kernel "$(TRACE_DEMO_QEMU_ELF)"
else
TRACE_DEMO_QEMU_DEFS := $(TRACE_DEMO_DEFS) -DRK_CONF_TRACE_FRAME_STDOUT=ON -DRK_CONF_TRACE_FRAME_BUFFER_DEPTH=0U
run-trace-demo:
	$(call RUN_PUBLIC_QEMU_BENCH,$(TRACE_DEMO_LOG),$(TRACE_DEMO_QEMU_DIR),$(TRACE_DEMO_APP),$(TRACE_DEMO_TARGET),$(TRACE_DEMO_QEMU_DEFS),$(TRACE_DEMO_PASS))
	@grep -q '^KTRACE_FRAME ' "$(QEMU_BENCH_LOG_DIR)/$(TRACE_DEMO_LOG).log" || { echo "No trace frames in capture"; exit 1; }
	@echo "Capture $(QEMU_BENCH_LOG_DIR)/$(TRACE_DEMO_LOG).log"
endif
else
run-trace-demo:
	$(error run-trace-demo requires PLATFORM=qemu or PLATFORM=stm32f103rb)
endif

run-transitive-priority-inheritance-mutexes:
	$(call RUN_PUBLIC_QEMU_BENCH,transitive-priority-inheritance-mutexes,build/$(ARCH)_mutex_transitive_pi,app/examples/06_transitive_priority_inheritance.c,rk0_mutex_transitive_pi,-DRK_QEMU_UNIT_TEST -DRK_CONF_N_USRTASKS_MAX=5U -DRK_CONF_MUTEX=ON,PI PASS transitive priority inheritance)
	@sed -n '/^PI[ :]/p' "$(QEMU_BENCH_LOG_DIR)/$(@:run-%=%).log"

run-immediate-priority-ceiling-mutexes:
	$(call RUN_PUBLIC_QEMU_BENCH,immediate-priority-ceiling-mutexes,build/$(ARCH)_mutex_ipcp,app/examples/13_immediate_priority_ceiling.c,rk0_mutex_ipcp,-DRK_QEMU_UNIT_TEST -DRK_CONF_N_USRTASKS_MAX=2U -DRK_CONF_MUTEX=ON,PC PASS immediate priority ceiling)

run-wait-queue-repriority-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,wait-queue-repriority-regression,build/$(ARCH)_wait_queue_repriority,app/examples/07_wait_queue_repriority.c,rk0_wait_queue_repriority,-DRK_QEMU_UNIT_TEST -DRK_CONF_N_USRTASKS_MAX=3U -DRK_CONF_MUTEX=ON -DRK_CONF_CALLOUT_TIMER=ON,WQ PASS wait queue repriority)

run-fifo-wait-queue-inheritance-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,fifo-wait-queue-inheritance-regression,build/$(ARCH)_fifo_wait_queue_inheritance,app/examples/07_wait_queue_repriority.c,rk0_fifo_wait_queue_inheritance,-DRK_QEMU_UNIT_TEST -DRK_WQ_TEST_FIFO -DRK_CONF_N_USRTASKS_MAX=3U,WQ PASS FIFO wait queue inheritance)

# Negative validation cases must return instead of invoking the fatal handler.
WAIT_QUEUE_ORDER_DEFS := -DRK_QEMU_UNIT_TEST -DRK_CONF_N_USRTASKS_MAX=3U -DRK_CONF_SEMAPHORE=ON -DRK_CONF_SLEEP_QUEUE=ON -DRK_CONF_MUTEX=ON -DRK_CONF_DYNAMIC_OBJECTS=ON -DRK_CONF_FAULT=OFF

run-wait-queue-order-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,wait-queue-order-regression,build/$(ARCH)_wait_queue_order,app/examples/15_wait_queue_order.c,rk0_wait_queue_order,$(WAIT_QUEUE_ORDER_DEFS),WO PASS semaphore and sleep queue order)

run-wait-queue-order-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,wait-queue-order-release-regression,build/$(ARCH)_wait_queue_order_release,app/examples/15_wait_queue_order.c,rk0_wait_queue_order,$(WAIT_QUEUE_ORDER_DEFS),WO PASS semaphore and sleep queue order,RELEASE)

run-async-ceiling-wait-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,async-ceiling-wait-regression,build/$(ARCH)_async_ceiling_wait,app/examples/08_async_ceiling_wait.c,rk0_async_ceiling_wait,-DRK_QEMU_UNIT_TEST -DRK_CONF_N_USRTASKS_MAX=4U -DRK_CONF_CALLOUT_TIMER=ON -DRK_CONF_ASYNCH_MESG=ON -DRK_CONF_MUTEX=ON,AC PASS async ceiling waiters and send transfer)

PRIORITY_WITHDRAWAL_DEFS := -DRK_CONF_N_USRTASKS_MAX=5U -DRK_CONF_MUTEX=ON -DRK_CONF_SEMAPHORE=ON -DRK_CONF_ASYNCH_MESG=ON

run-priority-withdrawal-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,priority-withdrawal-regression,build/$(ARCH)_priority_withdrawal,app/examples/26_priority_withdrawal.c,rk0_priority_withdrawal,$(PRIORITY_WITHDRAWAL_DEFS),IW PASS independent priority withdrawal and scheduling)

run-priority-withdrawal-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,priority-withdrawal-release-regression,build/$(ARCH)_priority_withdrawal_release,app/examples/26_priority_withdrawal.c,rk0_priority_withdrawal,$(PRIORITY_WITHDRAWAL_DEFS),IW PASS independent priority withdrawal and scheduling,RELEASE)

MRM_OWNER_DEFS := -DRK_CONF_N_USRTASKS_MAX=2U -DRK_CONF_MRM=ON -DRK_CONF_SEMAPHORE=ON -DRK_CONF_DYNAMIC_OBJECTS=ON -DRK_CONF_DYNAMIC_MRMS_MAX=1U -DRK_CONF_FAULT=OFF

run-mrm-owner-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,mrm-owner-regression,build/$(ARCH)_mrm_owner,app/examples/27_mrm_owner.c,rk0_mrm_owner,$(MRM_OWNER_DEFS),MO PASS fixed MRM owner lifecycle)

run-mrm-owner-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,mrm-owner-release-regression,build/$(ARCH)_mrm_owner_release,app/examples/27_mrm_owner.c,rk0_mrm_owner,$(MRM_OWNER_DEFS),MO PASS fixed MRM owner lifecycle,RELEASE)

run-ready-queue-repriority-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,ready-queue-repriority-regression,build/$(ARCH)_ready_queue_repriority,app/examples/09_ready_queue_repriority.c,rk0_ready_queue_repriority,-DRK_QEMU_UNIT_TEST -DRK_CONF_N_USRTASKS_MAX=4U -DRK_CONF_MUTEX=ON -DRK_CONF_SEMAPHORE=ON,RQ PASS ready queue repriority)

run-extended-rendezvous-priority-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,extended-rendezvous-priority-regression,build/$(ARCH)_extended_rendezvous_priority,app/examples/10_extended_rendezvous_priority.c,rk0_extended_rendezvous_priority,-DRK_QEMU_UNIT_TEST -DRK_CONF_N_USRTASKS_MAX=3U -DRK_CONF_SYNCH_MESG=ON,XR PASS extended rendezvous priority adoption)

FIFO_PIPE_DEFS := -DRK_CONF_N_USRTASKS_MAX=2U -DRK_CONF_MUTEX=ON -DRK_CONF_SLEEP_QUEUE=ON -DRK_CONF_CONDVAR=ON

run-fifo-pipe-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,fifo-pipe-regression,build/$(ARCH)_fifo_pipe,app/examples/32_fifo_pipe.c,rk0_fifo_pipe,$(FIFO_PIPE_DEFS),FP PASS byte FIFO and blocking pipe)

run-fifo-pipe-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,fifo-pipe-release-regression,build/$(ARCH)_fifo_pipe_release,app/examples/32_fifo_pipe.c,rk0_fifo_pipe,$(FIFO_PIPE_DEFS),FP PASS byte FIFO and blocking pipe,RELEASE)

.PHONY: run-fifo-pipe-regression run-fifo-pipe-release-regression
public-qemu-benches: run-fifo-pipe-regression run-fifo-pipe-release-regression

MAILBOX_DEFS := -DRK_QEMU_UNIT_TEST -DRK_CONF_FAULT=OFF
MAILBOX_RELEASE_DEFS := -DRK_CONF_DYNAMIC_TASK=ON -DRK_CONF_N_USRTASKS_MAX=4U -DRK_CONF_ERR_CHECK=OFF -DRK_CONF_FAULT=OFF
MAILBOX_DYNAMIC_DEFS := -DRK_CONF_DYNAMIC_OBJECTS=ON -DRK_CONF_DYNAMIC_MAILBOXES_MAX=2U

run-mailbox-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,mailbox-regression,build/$(ARCH)_mailbox,app/examples/33_mailbox.c,rk0_mailbox,$(MAILBOX_DEFS) $(MAILBOX_DYNAMIC_DEFS),MB PASS mailbox delivery and transitive priority inheritance)

run-mailbox-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,mailbox-release-regression,build/$(ARCH)_mailbox_release,app/examples/33_mailbox.c,rk0_mailbox,$(MAILBOX_RELEASE_DEFS) $(MAILBOX_DYNAMIC_DEFS),MB PASS mailbox delivery and transitive priority inheritance,RELEASE)

.PHONY: run-mailbox-regression run-mailbox-release-regression
public-qemu-benches: run-mailbox-regression run-mailbox-release-regression

run-mailbox-callbacks-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,mailbox-callbacks-regression,build/$(ARCH)_mailbox_callbacks,app/examples/34_mailbox_callbacks.c,rk0_mailbox_callbacks,$(MAILBOX_DEFS),MC PASS mailbox callbacks and event selection)

run-mailbox-callbacks-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,mailbox-callbacks-release-regression,build/$(ARCH)_mailbox_callbacks_release,app/examples/34_mailbox_callbacks.c,rk0_mailbox_callbacks,$(MAILBOX_RELEASE_DEFS),MC PASS mailbox callbacks and event selection,RELEASE)

.PHONY: run-mailbox-callbacks-regression run-mailbox-callbacks-release-regression
public-qemu-benches: run-mailbox-callbacks-regression run-mailbox-callbacks-release-regression

QUERY_INFO_DEFS := -DRK_CONF_N_USRTASKS_MAX=1U -DRK_CONF_FAULT=OFF

run-query-info-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,query-info-regression,build/$(ARCH)_query_info,app/examples/35_query_info.c,rk0_query_info,$(QUERY_INFO_DEFS),QI PASS common query snapshots)

run-query-info-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,query-info-release-regression,build/$(ARCH)_query_info_release,app/examples/35_query_info.c,rk0_query_info,$(QUERY_INFO_DEFS),QI PASS common query snapshots,RELEASE)

.PHONY: run-query-info-regression run-query-info-release-regression
public-qemu-benches: run-query-info-regression run-query-info-release-regression

DEVICE_DRIVER_DEFS := -DRK_CONF_N_USRTASKS_MAX=1U -DRK_CONF_FAULT=OFF

run-device-drivers-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,device-drivers-regression,build/$(ARCH)_device_drivers,app/examples/36_device_drivers.c,rk0_device_drivers,$(DEVICE_DRIVER_DEFS),DD PASS device drivers)

run-device-drivers-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,device-drivers-release-regression,build/$(ARCH)_device_drivers_release,app/examples/36_device_drivers.c,rk0_device_drivers,$(DEVICE_DRIVER_DEFS),DD PASS device drivers,RELEASE)

.PHONY: run-device-drivers-regression run-device-drivers-release-regression
public-qemu-benches: run-device-drivers-regression run-device-drivers-release-regression

CHANNEL_MODES_DEFS := -DRK_CONF_N_USRTASKS_MAX=4U -DRK_CONF_SYNCH_MESG=ON -DRK_CONF_DYNAMIC_TASK=ON -DRK_CONF_FAULT=OFF

run-channel-modes-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,channel-modes-regression,build/$(ARCH)_channel_modes,app/examples/16_channel_modes.c,rk0_channel_modes,$(CHANNEL_MODES_DEFS),CH PASS channel modes)

run-channel-modes-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,channel-modes-release-regression,build/$(ARCH)_channel_modes_release,app/examples/16_channel_modes.c,rk0_channel_modes,$(CHANNEL_MODES_DEFS),CH PASS channel modes,RELEASE)

MESG_ENDPOINT_DEFS := -DRK_CONF_N_USRTASKS_MAX=3U -DRK_CONF_ASYNCH_MESG=ON -DRK_CONF_DYNAMIC_TASK=ON -DRK_CONF_FAULT=OFF

run-mesg-endpoint-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,mesg-endpoint-regression,build/$(ARCH)_mesg_endpoint,app/examples/17_mesg_endpoint.c,rk0_mesg_endpoint,$(MESG_ENDPOINT_DEFS),ME PASS external message endpoint lifecycle)

run-mesg-endpoint-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,mesg-endpoint-release-regression,build/$(ARCH)_mesg_endpoint_release,app/examples/17_mesg_endpoint.c,rk0_mesg_endpoint,$(MESG_ENDPOINT_DEFS),ME PASS external message endpoint lifecycle,RELEASE)

run-gatekeeper-ceiling-pi-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,gatekeeper-ceiling-pi-regression,build/$(ARCH)_gatekeeper_ceiling_pi,app/examples/11_gatekeeper_ceiling_pi.c,rk0_gatekeeper_ceiling_pi,$(GATEKEEPER_CEILING_PI_DEFS),GC PASS gatekeeper ceiling through mutex PI)

run-mesg-alloc-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,mesg-alloc-release-regression,build/$(ARCH)_mesg_alloc_release,app/examples/12_mesg_alloc_release.c,rk0_mesg_alloc_release,$(MESG_ALLOC_RELEASE_DEFS),MA PASS release message allocation timeout,RELEASE)

BROADCAST_FANOUT_DEFS := -DRK_QEMU_UNIT_TEST -DRK_CONF_FAULT=OFF

run-broadcast-fanout-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,broadcast-fanout-regression,build/$(ARCH)_broadcast_fanout,app/examples/23_broadcast_fanout.c,rk0_broadcast_fanout,$(BROADCAST_FANOUT_DEFS),BF PASS BroadcastMesg fanout)

run-broadcast-fanout-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,broadcast-fanout-release-regression,build/$(ARCH)_broadcast_fanout_release,app/examples/23_broadcast_fanout.c,rk0_broadcast_fanout,$(BROADCAST_FANOUT_DEFS),BF PASS BroadcastMesg fanout,RELEASE)

.PHONY: run-broadcast-fanout-regression run-broadcast-fanout-release-regression
public-qemu-benches: run-broadcast-fanout-regression run-broadcast-fanout-release-regression

BROADCAST_MESG_DEFS := -DRK_CONF_DYNAMIC_TASK=ON -DRK_CONF_N_USRTASKS_MAX=4U -DRK_CONF_BROADCAST_MESG=ON -DRK_CONF_DYNAMIC_OBJECTS=ON -DRK_CONF_DYNAMIC_BROADCAST_MESGS_MAX=2U -DRK_CONF_TRACE=OFF -DRK_CONF_FAULT=OFF

run-broadcast-mesg-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,broadcast-mesg-regression,build/$(ARCH)_broadcast_mesg,$(BROADCAST_MESG_APP),rk0_broadcast_mesg,$(BROADCAST_MESG_DEFS),BM PASS BroadcastMesg ceiling)

run-broadcast-mesg-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,broadcast-mesg-release-regression,build/$(ARCH)_broadcast_mesg_release,$(BROADCAST_MESG_APP),rk0_broadcast_mesg,$(BROADCAST_MESG_DEFS),BM PASS BroadcastMesg ceiling,RELEASE)

.PHONY: run-broadcast-mesg-regression run-broadcast-mesg-release-regression
public-qemu-benches: run-broadcast-mesg-regression run-broadcast-mesg-release-regression

LOGGER_RING_DEFS := -DCONF_LOGGER=1 -DCONF_LOG_ERROR=OFF -DRK_CONF_N_USRTASKS_MAX=4U -DRK_CONF_ASYNCH_MESG=OFF -DRK_CONF_SYNCH_MESG=OFF -DRK_CONF_BROADCAST_MESG=OFF -DRK_CONF_TRACE=OFF
LOGGER_RING_CHECK = python3 app/examples/check_logger_ring.py

run-logger-ring-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,logger-ring-regression,build/$(ARCH)_logger_ring,app/examples/25_logger_ring.c,rk0_logger_ring,$(LOGGER_RING_DEFS),LR PASS pointer ring)
	$(LOGGER_RING_CHECK) "$(QEMU_BENCH_LOG_DIR)/logger-ring-regression.log"

run-logger-ring-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,logger-ring-release-regression,build/$(ARCH)_logger_ring_release,app/examples/25_logger_ring.c,rk0_logger_ring,$(LOGGER_RING_DEFS),LR PASS pointer ring,RELEASE)
	$(LOGGER_RING_CHECK) "$(QEMU_BENCH_LOG_DIR)/logger-ring-release-regression.log"

run-logger-disabled-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,logger-disabled-regression,build/$(ARCH)_logger_disabled,app/examples/25_logger_ring.c,rk0_logger_disabled,$(filter-out -DCONF_LOGGER=1,$(LOGGER_RING_DEFS)) -DCONF_LOGGER=0,LR PASS disabled logger)
	python3 app/examples/check_logger_ring.py --disabled "$(QEMU_BENCH_LOG_DIR)/logger-disabled-regression.log"

.PHONY: run-logger-ring-regression run-logger-ring-release-regression run-logger-disabled-regression
public-qemu-benches: run-logger-ring-regression run-logger-ring-release-regression run-logger-disabled-regression

# Previous regression command names remain convenient aliases.
.PHONY: run-mbox-broadcast-ceiling-regression run-mbox-broadcast-ceiling-release-regression
run-mbox-broadcast-ceiling-regression: run-broadcast-mesg-regression
run-mbox-broadcast-ceiling-release-regression: run-broadcast-mesg-release-regression

run-timeout-budget-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,timeout-budget-regression,build/$(ARCH)_timeout_budget,app/examples/21_timeout_budget.c,rk0_timeout_budget,-DRK_QEMU_UNIT_TEST -DRK_CONF_FAULT=OFF,TB PASS finite timeout budgets)

run-timeout-budget-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,timeout-budget-release-regression,build/$(ARCH)_timeout_budget_release,app/examples/21_timeout_budget.c,rk0_timeout_budget,-DRK_QEMU_UNIT_TEST -DRK_CONF_FAULT=OFF,TB PASS finite timeout budgets,RELEASE)

SLEEP_RELEASE_POLICY_DEFS := -DRK_CONF_N_USRTASKS_MAX=2U -DRK_CONF_DYNAMIC_TASK=ON -DRK_CONF_SLEEP_RELEASE=ON -DRK_CONF_SLEEP_UNTIL=ON -DRK_CONF_FAULT=OFF

run-sleep-release-policy-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,sleep-release-policy-regression,build/$(ARCH)_sleep_release_policy,app/examples/22_sleep_release_policy.c,rk0_sleep_release_policy,$(SLEEP_RELEASE_POLICY_DEFS),SR PASS static-only sleep release)

run-sleep-release-policy-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,sleep-release-policy-release-regression,build/$(ARCH)_sleep_release_policy_release,app/examples/22_sleep_release_policy.c,rk0_sleep_release_policy,$(SLEEP_RELEASE_POLICY_DEFS),SR PASS static-only sleep release,RELEASE)

.PHONY: run-sleep-release-policy-regression run-sleep-release-policy-release-regression
public-qemu-benches: run-sleep-release-policy-regression run-sleep-release-policy-release-regression

public-qemu-benches: run-timeout-budget-regression run-timeout-budget-release-regression

public-qemu-benches: run-transitive-priority-inheritance-mutexes run-immediate-priority-ceiling-mutexes run-wait-queue-repriority-regression run-fifo-wait-queue-inheritance-regression run-wait-queue-order-regression run-wait-queue-order-release-regression run-async-ceiling-wait-regression run-priority-withdrawal-regression run-priority-withdrawal-release-regression run-ready-queue-repriority-regression run-extended-rendezvous-priority-regression run-channel-modes-regression run-channel-modes-release-regression run-mesg-endpoint-regression run-mesg-endpoint-release-regression run-gatekeeper-ceiling-pi-regression run-mesg-alloc-release-regression

$(ELF): $(OBJS)
	@echo "Linking $(notdir $@)"
	$(LD) $(LDFLAGS) -o $@ $^
	$(SIZE) $@

# C objects
$(BUILD_DIR)/%.o: %.c Makefile $(KCONFIG)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@ -MMD -MP -MF $(@:.o=.d)

# ASM objects
$(BUILD_DIR)/%.o: %.S Makefile $(KCONFIG)
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) -c $< -o $@

# Binary / Hex
$(BIN): $(ELF) ; $(OBJCOPY) -O binary -S $< $@
$(HEX): $(ELF) ; $(OBJCOPY) -O ihex   -S $< $@

# QEMU run / debug
ifeq ($(PLATFORM),qemu)
qemu: $(RK_RUN_PREREQS)
	@test -f "$(RK_RUN_IMAGE)" || { echo "error: image not found: $(RK_RUN_IMAGE)"; exit 1; }
	$(QEMU_ARM) $(QEMU_FLAGS) -kernel "$(RK_RUN_IMAGE)"

qemu-debug: $(RK_RUN_PREREQS)
	@test -f "$(RK_RUN_IMAGE)" || { echo "error: image not found: $(RK_RUN_IMAGE)"; exit 1; }
	$(QEMU_ARM) $(QEMU_DEBUG_FLAGS) -kernel "$(RK_RUN_IMAGE)"
else
qemu:
	$(error qemu requires PLATFORM=qemu)

qemu-debug:
	$(error qemu-debug requires PLATFORM=qemu)
endif

ifeq ($(PLATFORM),qemu)
run: qemu
else ifneq ($(filter stm32f030r8 stm32f103rb stm32f401re,$(PLATFORM)),)
run: flash
else
run:
	$(error run requires PLATFORM=qemu, PLATFORM=stm32f030r8, PLATFORM=stm32f103rb, or PLATFORM=stm32f401re)
endif

f030r8:
	$(MAKE) -B ARCH=armv6m PLATFORM=stm32f030r8

f103rb:
	$(MAKE) -B ARCH=armv7m PLATFORM=stm32f103rb

f401re:
	$(MAKE) -B ARCH=armv7m PLATFORM=stm32f401re

flash-f103rb:
	$(MAKE) -B ARCH=armv7m PLATFORM=stm32f103rb flash

flash-f401re:
	$(MAKE) -B ARCH=armv7m PLATFORM=stm32f401re flash

flash-f030r8:
	$(MAKE) -B ARCH=armv6m PLATFORM=stm32f030r8 flash

flash-jlink-f103rb:
	$(MAKE) -B ARCH=armv7m PLATFORM=stm32f103rb FLASH_TOOL=jlink flash

flash-jlink-f401re:
	$(MAKE) -B ARCH=armv7m PLATFORM=stm32f401re FLASH_TOOL=jlink flash

flash-jlink-f030r8:
	$(MAKE) -B ARCH=armv6m PLATFORM=stm32f030r8 FLASH_TOOL=jlink flash

jlink-check:
	@command -v "$(JLINK)" >/dev/null 2>&1 || { \
		echo "error: J-Link Commander not found: $(JLINK)"; \
		echo "Install SEGGER J-Link tools, add JLinkExe to PATH, or pass JLINK=/path/to/JLinkExe."; \
		exit 127; \
	}

$(JLINK_SCRIPT): FORCE $(RK_FLASH_PREREQS)
	@mkdir -p $(dir $@)
	@printf "r\nh\nloadbin %s %s\nverifybin %s %s\nr\ng\nq\n" "$(RK_FLASH_BIN_IMAGE)" "$(FLASH_ADDR)" "$(RK_FLASH_BIN_IMAGE)" "$(FLASH_ADDR)" > $@

ifneq ($(filter stm32f030r8 stm32f103rb stm32f401re,$(PLATFORM)),)
flash: $(RK_FLASH_PREREQS)
ifeq ($(FLASH_TOOL),st-flash)
	@test -f "$(RK_FLASH_BIN_IMAGE)" || { echo "error: image not found: $(RK_FLASH_BIN_IMAGE)"; exit 1; }
	st-flash $(ST_FLASH_FLAGS) write "$(RK_FLASH_BIN_IMAGE)" $(FLASH_ADDR)
else ifeq ($(FLASH_TOOL),openocd)
	@test -f "$(RK_FLASH_ELF_IMAGE)" || { echo "error: image not found: $(RK_FLASH_ELF_IMAGE)"; exit 1; }
	openocd -f $(OPENOCD_INTERFACE) $(OPENOCD_TRANSPORT) -f $(OPENOCD_TARGET) $(if $(OPENOCD_ADAPTER_SPEED),-c "adapter speed $(OPENOCD_ADAPTER_SPEED)") -c "program $(RK_OPENOCD_PROGRAM_ARGS) verify reset exit"
else ifneq ($(filter jlink JLINK JLink J-Link j-link,$(FLASH_TOOL)),)
	@test -f "$(RK_FLASH_BIN_IMAGE)" || { echo "error: image not found: $(RK_FLASH_BIN_IMAGE)"; exit 1; }
	$(MAKE) --no-print-directory jlink-check
	@mkdir -p $(dir $(JLINK_SCRIPT))
	@printf "r\nh\nloadbin %s %s\nverifybin %s %s\nr\ng\nq\n" "$(RK_FLASH_BIN_IMAGE)" "$(FLASH_ADDR)" "$(RK_FLASH_BIN_IMAGE)" "$(FLASH_ADDR)" > $(JLINK_SCRIPT)
	"$(JLINK)" -device $(JLINK_DEVICE) -if $(JLINK_IF) -speed $(JLINK_SPEED) -AutoConnect 1 -CommanderScript $(JLINK_SCRIPT)
else ifeq ($(FLASH_TOOL),stm32programmer)
	@test -f "$(RK_FLASH_BIN_IMAGE)" || { echo "error: image not found: $(RK_FLASH_BIN_IMAGE)"; exit 1; }
	$(STM32_PROGRAMMER_CLI) -c port=SWD -w "$(RK_FLASH_BIN_IMAGE)" $(FLASH_ADDR) -v -rst
else
	$(error Unsupported FLASH_TOOL '$(FLASH_TOOL)')
endif
else
flash:
	$(error flash requires PLATFORM=stm32f030r8, PLATFORM=stm32f103rb, or PLATFORM=stm32f401re)
endif

clean:
	rm -rf build

FORCE:

cppcheck:
	@for arch in $(CPPCHECK_ARCHES); do \
		echo "Cppcheck $$arch"; \
		$(MAKE) --no-print-directory ARCH=$$arch cppcheck-arch; \
	done

cppcheck-arch:
	@$(CPPCHECK) $(CPPCHECK_FLAGS) $(CPPCHECK_DEFS) $(CPPCHECK_ARCH_DEF) $(INC_DIRS) $(C_SRCS)

cppcheck-report:
	@mkdir -p $(CPPCHECK_REPORT_DIR)
	@status=0; \
	for arch in $(CPPCHECK_ARCHES); do \
		echo "Cppcheck report $$arch -> $(CPPCHECK_REPORT_DIR)/cppcheck-$$arch.txt"; \
		if ! $(MAKE) --no-print-directory ARCH=$$arch cppcheck-report-arch; then \
			status=1; \
		fi; \
	done; \
	exit $$status

cppcheck-report-arch:
	@mkdir -p $(CPPCHECK_REPORT_DIR)
	@{ \
		echo "Cppcheck report"; \
		echo "ARCH=$(ARCH)"; \
		echo "Generated: $$(date -u '+%Y-%m-%dT%H:%M:%SZ')"; \
		echo; \
	} > $(CPPCHECK_REPORT)
	@if $(CPPCHECK) $(CPPCHECK_FLAGS) $(CPPCHECK_DEFS) $(CPPCHECK_ARCH_DEF) $(INC_DIRS) $(C_SRCS) >> $(CPPCHECK_REPORT) 2>&1; then \
		echo "Result: PASS (no unsuppressed cppcheck findings)" >> $(CPPCHECK_REPORT); \
	else \
		rc=$$?; \
		echo "Result: FAIL (cppcheck exit code $$rc)" >> $(CPPCHECK_REPORT); \
		exit $$rc; \
	fi

sizes:
	@for f in $(OBJS); do \
			if [ -f $$f ]; then \
				set -- $$($(SIZE) $$f | awk 'NR==2'); \
				TEXT=$$1; DATA=$$2; BSS=$$3; TOTAL=$$4; \
				OBJNAME=$$(basename $$f); \
				echo "$$OBJNAME: TEXT=$$TEXT DATA=$$DATA BSS=$$BSS TOTAL=$$TOTAL"; \
			else \
				echo "Missing: $$f"; \
			fi; \
		done

docbook-html:
	@mkdir -p $(DOCBOOK_BUILD_DIR)
	@asciidoctor -o $(DOCBOOK_HTML) $(DOCBOOK_SOURCE)
	@cp $(DOCBOOK_THEME) $(DOCBOOK_BUILD_DIR)/rk0-freebsd.css
	@echo "Generated $(DOCBOOK_HTML)"

-include $(OBJS:.o=.d)

help:
	@echo "RK0 build"
	@echo
	@echo "Usage:"
	@echo "  make PLATFORM=<platform> [ARCH=<arch>] [BUILD=<build>]"
	@echo "  make image PLATFORM=<platform> APP=<source.c> [TARGET=<name>]"
	@echo "  make run   PLATFORM=<platform> [IMAGE=<image>]"
	@echo "  make flash PLATFORM=<board>    [FLASH_TOOL=<tool>]"
	@echo
	@echo "Platforms:"
	@echo "  qemu          ARCH=armv7m (Cortex-M3) or armv6m (Cortex-M0)"
	@echo "  stm32f030r8   NUCLEO-F030R8, Cortex-M0"
	@echo "  stm32f103rb   NUCLEO-F103RB, Cortex-M3"
	@echo "  stm32f401re   NUCLEO-F401RE, Cortex-M4"
	@echo
	@echo "Options:"
	@echo "  BUILD         DEBUG (default), PROFILE, or RELEASE"
	@echo "  FLASH_TOOL    st-flash (default), openocd, jlink, or stm32programmer"
	@echo "  IMAGE         Existing .elf for QEMU; .elf/.hex/.bin as tool permits"
	@echo
	@echo "Other targets:"
	@echo "  qemu-debug    Start QEMU with GDB server on port 1234"
	@echo "  run-trace-demo  Capture in QEMU or flash the Nucleo-F103RB trace demo"
	@echo "  trace-demo-image  Build the Nucleo-F103RB trace demo image"
	@echo "  sizes         Show per-object memory usage"
	@echo "  cppcheck      Run static analysis"
	@echo "  docbook-html  Build themed documentation in build/docbook"
	@echo "  clean         Remove build output"

.PHONY: all image clean sizes qemu qemu-debug run f030r8 f103rb f401re flash-f030r8 flash-f103rb flash-f401re flash-jlink-f030r8 flash-jlink-f103rb flash-jlink-f401re flash jlink-check FORCE profile-preempt-same-space transitive-priority-inheritance-mutexes immediate-priority-ceiling-mutexes wait-queue-repriority-regression async-ceiling-wait-regression ready-queue-repriority-regression extended-rendezvous-priority-regression gatekeeper-ceiling-pi-regression mesg-alloc-release-regression  run-transitive-priority-inheritance-mutexes run-immediate-priority-ceiling-mutexes run-wait-queue-repriority-regression run-async-ceiling-wait-regression run-ready-queue-repriority-regression run-extended-rendezvous-priority-regression run-gatekeeper-ceiling-pi-regression run-mesg-alloc-release-regression  public-qemu-benches cppcheck cppcheck-arch cppcheck-report cppcheck-report-arch docbook-html help
.PHONY: run-fifo-wait-queue-inheritance-regression run-wait-queue-order-regression run-wait-queue-order-release-regression
.PHONY: run-channel-modes-regression run-channel-modes-release-regression
.PHONY: run-mesg-endpoint-regression run-mesg-endpoint-release-regression
.PHONY: run-priority-withdrawal-regression run-priority-withdrawal-release-regression
.PHONY: run-mrm-owner-regression run-mrm-owner-release-regression
public-qemu-benches: run-mrm-owner-regression run-mrm-owner-release-regression

PARTITION_DEFS := -DRK_CONF_DYNAMIC_OBJECTS=ON -DRK_CONF_MUTEX=ON -DRK_CONF_SLEEP_QUEUE=ON -DRK_CONF_BROADCAST_MESG=ON -DRK_CONF_CALLOUT_TIMER=ON -DRK_CONF_MRM=ON -DRK_CONF_FAULT=OFF -DRK_CONF_N_USRTASKS_MAX=2U

run-partition-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,partition-regression,build/$(ARCH)_partition,app/examples/38_partition.c,rk0_partition,$(PARTITION_DEFS) -DRK_CONF_ERR_CHECK=ON,MP PASS partitions and dynamic objects)

run-partition-release-regression:
	$(call RUN_PUBLIC_QEMU_BENCH,partition-release-regression,build/$(ARCH)_partition_release,app/examples/38_partition.c,rk0_partition,$(PARTITION_DEFS) -DRK_CONF_ERR_CHECK=OFF,MP PASS partitions and dynamic objects,RELEASE)

.PHONY: run-partition-regression run-partition-release-regression
public-qemu-benches: run-partition-regression run-partition-release-regression
.PHONY: timeout-budget-regression run-timeout-budget-regression run-timeout-budget-release-regression
