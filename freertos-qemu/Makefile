# FreeRTOS CK803S full-chain parity harness -- csky-elf + qemu-system-cskyv2 -M dm32.
#
# Toolchain and QEMU are located via env vars so the tree carries no absolute paths:
#   CSKY_GCC   path to csky-elf-gcc        (default: csky-elf-gcc on PATH)
#   QEMU       path to qemu-system-cskyv2  (default: qemu-system-cskyv2 on PATH)
#   QBIOS      -L bios dir for QEMU        (optional)
# e.g.  make CSKY_GCC=~/opt/csky-elf/bin/csky-elf-gcc QEMU=~/qemu/build/qemu-system-cskyv2 run

CSKY_GCC ?= csky-elf-gcc
QEMU     ?= qemu-system-cskyv2
CC      := $(CSKY_GCC)
OBJCOPY := $(patsubst %gcc,%objcopy,$(CSKY_GCC))
QBIOS_FLAG := $(if $(QBIOS),-L $(QBIOS),)

INCLUDES := -Isrc -Isrc/dmr -Ibsp -Ivendor/port -Ivendor/freertos-kernel/include

# CONFIG_VULN_DEMO_REASSEMBLER=1 restores the stock DM-32 bug in the REAL reassembler;
# VULN=0 builds the shipping code (bounds guard present) -- the same attack is rejected.
VULN ?= 1
ifeq ($(VULN),1)
CFLAGS_VULN := -DCONFIG_VULN_DEMO_REASSEMBLER=1
endif

# EPC=1: the overflow writes an ARBITRARY attacker PC onto the hijacked fn-ptr;
# the dispatch task's call faults there and the fault oracle proves EPC == injected.
EPC ?= 0
ifeq ($(EPC),1)
CFLAGS_VULN += -DEPC_PROOF=1
endif

CFLAGS  := -mcpu=ck803 -Os -g -ffreestanding -fno-builtin -nostdlib \
           -fno-stack-protector -fcommon -Wall -Wno-unused-function \
           $(INCLUDES) $(CFLAGS_VULN)

LDSCRIPT := bsp/dm32.ld
LIBGCC   := $(shell $(CC) -mcpu=ck803 -print-libgcc-file-name)
LDFLAGS  := -T $(LDSCRIPT) -nostdlib -Wl,--gc-sections -Wl,-Map=app.map

BSP_SRCS    := bsp/startup.S bsp/vectors.S bsp/bsp.c bsp/lib.c
PORT_SRCS   := vendor/port/port.c vendor/port/portasm.S
KERNEL_SRCS := vendor/freertos-kernel/tasks.c vendor/freertos-kernel/list.c \
               vendor/freertos-kernel/queue.c vendor/freertos-kernel/timers.c \
               vendor/freertos-kernel/portable/heap_4.c
APP_SRCS    := src/main.c src/dmr/dmrData.c
SRCS := $(BSP_SRCS) $(PORT_SRCS) $(KERNEL_SRCS) $(APP_SRCS)

app.elf: $(SRCS) $(LDSCRIPT)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(SRCS) $(LIBGCC)

app.bin: app.elf
	$(OBJCOPY) -O binary app.elf app.bin
	@ls -l app.bin

run: app.bin
	timeout 12 $(QEMU) -M dm32 -cpu ck803 $(QBIOS_FLAG) -display none -monitor none -serial stdio -kernel app.bin

clean:
	rm -f app.elf app.bin app.map

.PHONY: run clean
