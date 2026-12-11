#!/usr/bin/env python3
# flash_self.py -- reflash the uC/OS port AT WILL over serial: no PTT+SK1 keys, no power toggle.
#
# The running port (our dbglink) loads Open25's universal flash stub into free RAM and JUMPs to it; the stub
# owns the radio, then stubtool.py attaches to it and writes the new app (changed sectors only) and resets
# into it. Reuses the proven stub + its LCSFC flash logic -- we add no flash driver of our own. The Baofeng
# bootloader (0x03000000..0x0300BFFF) is never touched.
#
# Prereq: the port currently on the radio must have the dbglink JUMP command (DBG_CMD_JUMP). Deploy that once
# via the update-mode route (host/FLASHING.md); after that every reflash is this script, no keys.
#
# Usage:  host/flash_self.py ucos_port_rfoundry.bin [--dev /dev/cu.usbserial-83120]
import sys, os, subprocess, time, argparse

HERE = os.path.dirname(os.path.abspath(__file__))
UP = os.environ.get("OPEN25_UPSTREAM", os.path.join(HERE, "..", "..", "open25", "build", "upstream"))  # set OPEN25_UPSTREAM to your RadioFoundry/Open25 checkout
STUBDIR = os.path.join(UP, "stub")
sys.path.insert(0, HERE); sys.path.insert(0, UP); sys.path.insert(0, STUBDIR)
import dbglink as DL          # noqa: E402
import stubtool               # noqa: E402

STUB_LOAD = 0x44000           # free RAM above our port's 0x43A00 cap; the universal stub copies itself to its run addr
DEFCB_FN  = 0x0003e174        # g_defcb.slot[0].fn (pinned); the svc drain task CALLS it -> our jump-to-stub
DEFCB_ARG = 0x0003e178        # g_defcb.slot[0].arg


def main():
    ap = argparse.ArgumentParser(description="reflash the uC/OS port at will over serial")
    ap.add_argument("image")
    ap.add_argument("--dev", default="/dev/cu.usbserial-83120")
    ap.add_argument("--board", default="dm32")
    ap.add_argument("--load", type=lambda x: int(x, 0), default=STUB_LOAD)
    a = ap.parse_args()

    img = open(a.image, "rb").read()
    print("image %s: %d bytes" % (a.image, len(img)))

    stub = stubtool.univ_for_board(stubtool.stub_univ_image(), stubtool.C7_BOARDS.get(a.board))
    stubtool.check_univ_load(stub, a.load)
    print("universal stub: %d bytes -> load 0x%x" % (len(stub), a.load))

    # 1) our running port loads the stub + jumps to it
    d = DL.DbgLink.serial(a.dev)
    st, ver = d.ping()
    print("port ping: %s %r" % (DL.ST.get(st, st), ver))
    if ver != "UCOS-DBG1":
        print("!! the port's dbglink did not answer -- is it running and does it have DBG_CMD_JUMP?")
        return 1
    print("poking the stub to 0x%x ..." % a.load)
    if d.poke_chunked(a.load, stub) != 0:
        print("!! poke failed"); return 1
    print("jumping to the stub (the port hands the CPU over) ...")
    import struct as _s
    jst = d.jump(a.load)
    if jst not in (0, None):
        # port without DBG_CMD_JUMP: use the defcb fn-ptr sink -- the svc drain task calls it (our hijack = the jump)
        print("  (no JUMP cmd; jumping via the defcb fn-ptr at 0x%x)" % DEFCB_FN)
        d.poke(DEFCB_ARG, _s.pack("<I", 0))
        d.poke(DEFCB_FN,  _s.pack("<I", a.load))
    d.close()
    time.sleep(1.0)        # let the stub come up (copy to its run addr, wait for HELLO)

    # 2) stubtool attaches to the now-running stub, writes the app, resets into it
    cmd = [sys.executable, os.path.join(STUBDIR, "stubtool.py"), a.dev,
           "--attach", "--board", a.board, "--write-app", a.image, "--boot", "reset"]
    print("running:", " ".join(cmd))
    return subprocess.call(cmd)


if __name__ == "__main__":
    sys.exit(main())
