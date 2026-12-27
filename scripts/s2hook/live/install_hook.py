#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""install_hook.py -- live install of the 29696 AP hook through the LK copy door.
Steps: fresh keyless LK -> route ap=0x57 -> stage hook@0x58000 -> stage ap.img (slot patched)
       -> route dsp=0x06 -> trigger flash hook.img as dsp -> capture ttyS5.
HOOK_IMG overrides the extension module image (default: img/hook.img; the camera kit uses its own)."""
import os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
DOOR = os.path.abspath(os.path.join(HERE, "..", "..", "s2door"))
sys.path.insert(0, DOOR)
import doordrv as D
IMG = os.path.join(HERE, "img")
LIVE = os.path.join(D.DIR, "live")


def capfile(name):
    return open(os.path.join(LIVE, name), "rb").read()


def wr(addr, hexdata, cn="inst_wr"):
    out = os.path.join(LIVE, cn + ".img")
    D.door("write", "--addr", hex(addr), "--data", hexdata, "--out", out)
    rc, sout, chunks = D.flash_images([out], capname=cn)
    cap = capfile(cn + "0.bin")
    ok = rc == 0 and b"Verify success" in cap
    print(f"wr 0x{addr:x} <- {hexdata}: rc={rc} {'OK' if ok else 'FAIL'}  {cap[-80:]!r}")
    return ok


def rd(addr, n, cn="inst_rd"):
    prefix = os.path.join(LIVE, cn)
    D.door("read", "--addr", hex(addr), "--len", str(n), "--out-prefix", prefix)
    k = (n + 31) // 32
    rc, sout, chunks = D.flash_images([f"{prefix}{i}.img" for i in range(k)], capname=cn)
    data = b"".join(chunks)[:n]
    print(f"rd 0x{addr:x}+{n}: {data.hex(' ')}")
    return data


def flash(path, part, ms=300, cn="inst_stage"):
    rc, sout, chunks = D.flash_images([path], part=part, capname=cn, ms=ms)
    cap = capfile(cn + "0.bin")
    ok = b"Verify success" in cap
    print(f"flash {os.path.basename(path)} as {part}: rc={rc} {'Verify OK' if ok else 'NO VERIFY'}  tail={cap[-140:]!r}")
    return rc, cap


def flash_dev(part, devpath, ms=800, cn="inst_dev"):
    out = f"{D.DEV}/{cn}0.bin"
    rc, outtxt = D.s2ctl([f"fbcap {part} {devpath} {out} {ms}"])
    cap = D.adb(["shell", f"cat {out}"]).stdout
    open(os.path.join(LIVE, cn + "0.bin"), "wb").write(cap)
    ok = b"Verify success" in cap
    print(f"flash {part} <- {devpath}: rc={rc} {'Verify OK' if ok else 'NO VERIFY'} tail={cap[-160:]!r}")
    return rc, cap


def fresh_lk():
    rc, out = D.s2ctl(["agent 0", "reset",
                       "brload /vendor/modem_firmware/sparrow2/bootarea.img",
                       "fb", "fbcmd getvar:version"])
    print("fresh_lk rc", rc, "\n".join(out.strip().splitlines()[-4:]))
    return rc == 0


def main():
    steps = sys.argv[1:] or ["all"]
    def want(s): return "all" in steps or s in steps
    if want("fresh"):
        fresh_lk()
    if want("routes"):
        assert wr(0x6110bca4, "21575757")      # ap: 0x06 -> 0x57 (no jump after layout)
        rd(0x6110bca4, 12, "inst_route")
    if want("hook"):
        flash(os.environ.get("HOOK_IMG", os.path.join(IMG, "hook.img")), "modem-sparrow-dsp", 300)
        rd(0x58000, 32, "inst_hookchk")
    if want("ap"):
        flash(os.path.join(IMG, "ap.img"), "modem-sparrow-ap", 400)
        rd(0x898, 8, "inst_slot")
    if want("stage_all"):
        VD = "/vendor/modem_firmware/sparrow2"
        for name, part in (("scp.img", "modem-sparrow-scp"),):
            flash(os.path.join(IMG, name), part, 500)
        for part, fname in ((("modem-sparrow-info", "share_info.bin"),) if "noinfo" not in steps else ()) + (("modem-sparrow-amt", "amt.bin"),
                            ("modem-sparrow-pwr", "pwr.bin"), ("modem-sparrow-cpnvram", "cp_nvram.bin"),
                            ("modem-sparrow-rfnvram", "rf_nvram.bin"), ("modem-sparrow-ipc", "ipc.bin")):
            flash_dev(part, f"{VD}/{fname}", 600)
        for name, part in (("dsp.img", "modem-sparrow-dsp"), ("l1c.img", "modem-sparrow-l1c"),
                           ("cp.img", "modem-sparrow-cp"), ("ap.img", "modem-sparrow-ap")):
            flash(os.path.join(IMG, name), part, 800)
        rd(0x898, 8, "inst_slot2")
    if want("extra"):
        for name, part in (("l1c.img", "modem-sparrow-l1c"), ("cp.img", "modem-sparrow-cp"),
                           ("scp.img", "modem-sparrow-scp"), ("dsp.img", "modem-sparrow-dsp")):
            flash(os.path.join(IMG, name), part, 600)
    if want("routeinfo"):
        # keyless write: info route byte (0x6110bcad) 0x57 -> 0x06; the write image is named dsp and
        # flashed as modem-sparrow-dsp, whose own route byte (0x6110bcac) is still 0x57 -> no trigger.
        out = os.path.join(LIVE, "inst_info_arm.img")
        D.door("write", "--addr", "0x6110bcac", "--data", "5706574b", "--out", out)
        rc, cap = flash(out, "modem-sparrow-dsp", 300, cn="inst_armi")
        rd(0x6110bca4, 12, "inst_route3")
    if want("routedsp"):
        # keyless: write dsp route byte (0x6110bcac) 0x57 -> 0x06 using an l1c-named image (route l1c=0x35,
        # the release path; no boot). Later a genuine dsp.img flash (mode 2) hits this route -> boot AP.
        out = os.path.join(LIVE, "inst_dsp_arm.img")
        D.door("write", "--addr", "0x6110bcac", "--data", "0657574b", "--out", out, "--name", "ap")
        rc, cap = flash(out, "modem-sparrow-ap", 300, cn="inst_armd")
        rd(0x6110bca4, 12, "inst_route4")
    if want("pubkey"):
        flash_dev("modem-pub_key", "/vendor/modem_firmware/sparrow2/bootarea.img", 1500, cn="inst_pubkey")
    if want("trigdsp"):
        rc, cap = flash_dev("modem-sparrow-dsp", "/vendor/modem_firmware/sparrow2/dsp.img", 6000, cn="inst_trig")
        open(os.path.join(LIVE, "inst_trig0.bin"), "wb").write(cap)
        print("trigdsp capture", len(cap))
    if want("triginfo"):
        rc, cap = flash_dev("modem-sparrow-info", "/vendor/modem_firmware/sparrow2/share_info.bin", 6000, cn="inst_trig")
        open(os.path.join(LIVE, "inst_trig0.bin"), "wb").write(cap)
        print("triginfo capture", len(cap))
    if want("armtrig"):
        # build the door write image for dsp route 0x6110bcac: 57 -> 06; flashing it both
        # performs the write (during verify) and, in the same flash, hits the tbb route -> boot AP.
        out = os.path.join(LIVE, "inst_arm.img")
        D.door("write", "--addr", "0x6110bcac", "--data", "0657574b", "--out", out)
        rc, cap = flash(out, "modem-sparrow-dsp", 6000, cn="inst_trig")
        outp = os.path.join(LIVE, "inst_trig0.bin")
        open(outp, "wb").write(cap)
        print(f"trigger capture {len(cap)} bytes -> {outp}")
        txt = cap.decode("latin1", "replace")
        print(txt)


if __name__ == "__main__":
    main()
