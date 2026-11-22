# ==============================================================================
# Makefile for Raspberry Pi 3 Bare-Metal PS1 Firmware (kernel7.img)
# Target Architecture: ARMv7-A (Cortex-A53 32-bit with NEON SIMD)
# ==============================================================================

CROSS_COMPILE ?= arm-none-eabi-

CC      = $(CROSS_COMPILE)gcc
CXX     = $(CROSS_COMPILE)g++
AS      = $(CROSS_COMPILE)as
OBJCOPY = $(CROSS_COMPILE)objcopy
OBJDUMP = $(CROSS_COMPILE)objdump

# Optimization & Architecture Flags for BCM2837 Cortex-A53
ARCH_FLAGS = -mcpu=cortex-a53 -mfpu=neon-vfpv4 -mfloat-abi=hard
COMMON_FLAGS = $(ARCH_FLAGS) -O2 -Wall -Wextra -nostdlib -nostartfiles -ffreestanding -fno-exceptions -fno-rtti -fno-tree-loop-distribute-patterns

CFLAGS   = $(COMMON_FLAGS) -std=gnu11
CXXFLAGS = $(COMMON_FLAGS) -std=gnu++17
ASFLAGS  = $(ARCH_FLAGS)

SRCS_C   = 
SRCS_CXX = src/main.cpp \
           src/platform/runtime.cpp \
           src/platform/mmu.cpp \
           src/platform/mailbox.cpp \
           src/platform/framebuffer.cpp \
           src/platform/timer.cpp \
           src/platform/uart.cpp \
           src/memory/bus.cpp \
           src/gpu/ps1_gpu.cpp \
           src/gpu/gpu_raster.cpp \
           src/mips/mips_core.cpp \
           src/irq/ps1_irq.cpp \
           src/timers/ps1_timers.cpp \
           src/dma/ps1_dma.cpp \
           src/pad/ps1_pad.cpp \
           src/pad/ps1_memcard.cpp \
           src/pad/gpio_pad.cpp \
           src/cdrom/ps1_cdrom.cpp \
           src/cdrom/iso_reader.cpp \
           src/spu/ps1_spu.cpp \
           src/spu/audio_driver.cpp \
           src/gte/ps1_gte.cpp \
           src/mdec/ps1_mdec.cpp \
           src/storage/sd_driver.cpp \
           src/storage/fat32.cpp \
           src/ui/menu.cpp

SRCS_ASM = src/boot.S \
           src/bios_rom.S

OBJS = $(SRCS_ASM:.S=.o) $(SRCS_C:.c=.o) $(SRCS_CXX:.cpp=.o)

TARGET_ELF = kernel7.elf
TARGET_IMG = kernel7.img

HOST_CXX  ?= g++
HOST_FLAGS = -O2 -Wall -Wextra -std=gnu++17 -DHOST_TEST
HOST_SRCS  = src/platform/mmu.cpp \
             src/platform/framebuffer.cpp \
             src/memory/bus.cpp \
             src/gpu/ps1_gpu.cpp \
             src/gpu/gpu_raster.cpp \
             src/dma/ps1_dma.cpp \
             src/irq/ps1_irq.cpp \
             src/timers/ps1_timers.cpp \
             src/cdrom/ps1_cdrom.cpp \
             src/cdrom/iso_reader.cpp \
             src/spu/ps1_spu.cpp \
             src/spu/audio_driver.cpp \
             src/mdec/ps1_mdec.cpp \
             src/pad/ps1_pad.cpp \
             src/pad/ps1_memcard.cpp \
             src/pad/gpio_pad.cpp \
             src/storage/sd_driver.cpp \
             src/storage/fat32.cpp \
             src/ui/menu.cpp \
             src/gte/ps1_gte.cpp \
             src/mips/mips_core.cpp

.PHONY: all clean test

all: $(TARGET_IMG)

test: build/test_ps1_core build/test_fase4_subsystems build/test_bios_boot
	./build/test_ps1_core
	./build/test_fase4_subsystems
	./build/test_bios_boot

build/test_ps1_core: tests/test_ps1_core.cpp $(HOST_SRCS)
	mkdir -p build
	$(HOST_CXX) $(HOST_FLAGS) $< $(HOST_SRCS) -o $@

build/test_fase4_subsystems: tests/test_fase4_subsystems.cpp $(HOST_SRCS)
	mkdir -p build
	$(HOST_CXX) $(HOST_FLAGS) $< $(HOST_SRCS) -o $@

build/test_bios_boot: tests/test_bios_boot.cpp $(HOST_SRCS)
	mkdir -p build
	$(HOST_CXX) $(HOST_FLAGS) $< $(HOST_SRCS) -o $@

%.o: %.S
	$(AS) $(ASFLAGS) -c $< -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TARGET_ELF): $(OBJS) linker.ld
	$(CXX) $(COMMON_FLAGS) -T linker.ld -o $@ $(OBJS)

$(TARGET_IMG): $(TARGET_ELF)
	$(OBJCOPY) $< -O binary $@
	@echo "=========================================================="
	@echo " Build Success: $(TARGET_IMG) ready for Raspberry Pi 3!"
	@echo "=========================================================="

clean:
	rm -f $(OBJS) $(TARGET_ELF) $(TARGET_IMG)
