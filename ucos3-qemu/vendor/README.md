# Third-party RTOS sources (NOT redistributed here)

This playground compiles against Micrium / Weston Embedded **uC/OS-III** and its
support libraries. They are **not** included in this repository (clean no-blob
posture). Drop them in here so the tree looks like:

```
vendor/
  uC-OS3/Source/*.c     # uC/OS-III kernel (os_core.c, os_task.c, os_tmr.c, ...)
  uC-CPU/cpu_core.c     # uC-CPU
  uC-LIB/lib_mem.c lib_str.c lib_ascii.c lib_math.c   # uC-LIB
```

Obtain them from the official open-source release:
<https://github.com/weston-embedded/uC-OS3> (kernel),
plus uC-CPU and uC-LIB from the same organization. Use the CK803S / generic
port headers already provided under `src/port/`.

Why uC/OS-III and not FreeRTOS: the real Baofeng DM-32 ".032" firmware runs
uC/OS-III, so this proxy is RTOS-accurate to the device the exploit targets.
(The open RadioFoundry/Open25 firmware uses FreeRTOS -- that is the `freertos-patch/`
half of this repo, which proves the *write primitive*; this half proves the
weaponized *control-flow hijack / RCE* on the matching RTOS.)
