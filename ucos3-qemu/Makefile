# uC/OS-III CK803S playground -- build with csky-elf, run on qemu-system-cskyv2 -M dm32.
# Toolchain and QEMU are external prerequisites -- see BUILD.md. Override any of these on the
# command line or in the environment, e.g.:
#   make CSKY_PREFIX=/opt/csky-elf/bin/csky-elf- QEMU=/path/qemu-system-cskyv2 QBIOS=/path/pc-bios run
CSKY_PREFIX ?= csky-elf-                 # csky-elf-gcc etc. on PATH, or a full path prefix
CC      := $(CSKY_PREFIX)gcc
OBJCOPY := $(CSKY_PREFIX)objcopy
READELF := $(CSKY_PREFIX)readelf
QEMU    ?= qemu-system-cskyv2            # C-SKY QEMU fork (see qemu_patches/ and BUILD.md)
QBIOS   ?= pc-bios                       # the C-SKY QEMU pc-bios directory

INCLUDES := -Isrc -Isrc/port -Isrc/dmr \
            -Ivendor/uC-OS3/Source \
            -Ivendor/uC-CPU \
            -Ivendor/uC-LIB

CFLAGS  := -mcpu=ck803 -Os -g -ffreestanding -fno-builtin -nostdlib \
           -fno-stack-protector -fcommon -Wall $(INCLUDES)
#          -fcommon: uC/OS-III's OS_EXT globals are tentative definitions in os.h; GCC 10+
#          defaults to -fno-common which turns them into conflicting strong defs. Restore merging.

# DBGLINK=1 builds the INTERACTIVE image: the host (host/dbglink.py) drives the bugs over the UART
# command channel instead of the scripted AppAttackTask. (Default: self-contained scripted demo.)
ifeq ($(DBGLINK),1)
CFLAGS += -DDBGLINK
endif

# HW=1 builds for the REAL radio: adds the hardware early-init (UART baud + boot GPIO) in bsp.c.
# Clock/PLL and flash-XIP are boot-ROM-provided (the stock firmware doesn't program them either -- see
# PORT_TO_HARDWARE.md), so startup is unchanged. This image carries the stock DH_FLAG flash header and is
# meant to be flashed to the radio (attended only); `make run` on QEMU still uses the default BSP.
ifeq ($(HW),1)
CFLAGS += -DHW
endif

# HW_TX=1 additionally arms the REAL transmitter (HR-C7000 LAYER2 TX-originate key). Default OFF: a HW
# build captures/counts TX attempts but emits no RF. Only build HW_TX=1 for an attended, shielded/dummy-load
# test -- never during exploit development.
ifeq ($(HW_TX),1)
CFLAGS += -DHW_TX_ENABLE
endif

# TCP port the `-serial tcp` chardev listens on for the host tool (interactive build).
DBGPORT ?= 7420
# RFOUNDRY=1 relinks for the real radio behind the Baofeng bootloader (app base 0x0300C000, no header),
# so the image can be flashed with open25 tools/dm32_migrate.py flash. Default: stock layout (0x03001000,
# DH_FLAG header) for QEMU -M dm32.
ifeq ($(RFOUNDRY),1)
LDSCRIPT := bsp/dm32_rfoundry.ld
CFLAGS   += -DRFOUNDRY        # flashed behind the Baofeng bootloader: inherit its clock, don't re-init the PLL
else
LDSCRIPT := bsp/dm32.ld
endif
LDFLAGS := -T $(LDSCRIPT) -nostdlib -Wl,--gc-sections -Wl,-Map=app.map

# ---- sources ----
BSP_SRCS    := bsp/startup.S bsp/vectors.S bsp/bsp.c bsp/fault.S bsp/lcd.c bsp/rf.c bsp/hrc_rx.c
APP_SRCS    := src/app.c src/heap/pool_heap.c
DMR_SRCS    := src/dmr/hmem.c src/dmr/rx_shim.c src/dmr/tx_shim.c src/dmr/aprs.c src/dmr/reasm.c src/dmr/cds_task.c src/dmr/defcb.c src/dmr/shellcode.S src/dmr/dbglink.c src/dmr/hrc7000.c src/dmr/aprs_vuln.S
PORT_SRCS   := src/port/os_cpu_c.c src/port/os_cpu_a.S src/port/cpu_a.S
KERNEL_SRCS := $(wildcard vendor/uC-OS3/Source/*.c)
UCPU_SRCS   := vendor/uC-CPU/cpu_core.c
ULIB_SRCS   := vendor/uC-LIB/lib_mem.c vendor/uC-LIB/lib_str.c \
               vendor/uC-LIB/lib_ascii.c vendor/uC-LIB/lib_math.c

SRCS := $(BSP_SRCS) $(APP_SRCS) $(DMR_SRCS) $(PORT_SRCS) $(KERNEL_SRCS) $(UCPU_SRCS) $(ULIB_SRCS)

app.elf: $(SRCS) $(LDSCRIPT)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(SRCS)

app.bin: app.elf
	$(OBJCOPY) -O binary app.elf app.bin
	@ls -l app.bin

run: app.bin
	timeout 10 $(QEMU) -M dm32 -cpu ck803 -L $(QBIOS) -display none -monitor none -serial stdio -kernel app.bin

# Interactive: rebuild with DBGLINK and expose the UART as a TCP serial port for host/dbglink.py.
#   make run-dbglink              (then: python3 host/dbglink.py --port 7420 ping)
run-dbglink:
	$(MAKE) clean
	$(MAKE) DBGLINK=1 app.bin
	@echo ">> UART command channel on tcp://127.0.0.1:$(DBGPORT)  (connect host/dbglink.py)"
	$(QEMU) -M dm32 -cpu ck803 -L $(QBIOS) -display none -monitor none \
	        -serial tcp::$(DBGPORT),server,nowait -kernel app.bin

# boot with a gdbstub for debugging the context switch (connect qemu_poke.py / gdb to :1237)
debug: app.bin
	$(QEMU) -M dm32 -cpu ck803 -L $(QBIOS) -display none -monitor none -serial stdio -kernel app.bin -S -gdb tcp::1237

clean:
	rm -f app.elf app.bin app.map

.PHONY: run run-dbglink debug clean
