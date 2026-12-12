"""Black-box oracle: the NUON SDK's own disassembler, fed bit patterns we choose.

We never read or ship SDK source. We write a COFF holding probe bytes, run the
SDK's vmdisasm.exe on it, and record what it prints. That is how the MPE
encoding in docs/ENCODING.md is measured, and later how our decoder is scored.

  set NUON_SDK=<folder holding vmdisasm.exe>   (the public SDK2's vmlabs/bin)
  py -I tools/oracle/oracle.py dis 9780b28f8100        # one probe
  py -I tools/oracle/oracle.py sweep16 out.json [fill]  # every 16-bit head
"""
import json, os, re, struct, subprocess, sys

BASE = 0x80010000

def vmdisasm():
    exe = os.path.join(os.environ.get("NUON_SDK", ""), "vmdisasm.exe")
    if not os.path.isfile(exe):
        sys.exit("oracle: set NUON_SDK to the SDK's vmlabs/bin folder (vmdisasm.exe not found)")
    return exe

def coff(code, base=BASE):
    """Minimal one-section MPE COFF (layout in docs/FORMATS.md)."""
    hdr = 20 + 4 + 44
    end = hdr + len(code)
    return (struct.pack(">HHIIIHH", 0x0120, 1, 0, end, 0, 4, 0x4006) + struct.pack(">I", base)
            + b"sysram\0\0" + struct.pack(">9I", base, base, len(code), hdr, end, end, 0, 0, 0x20) + code)

def run(code, ranges, path="oracle_probe.cof"):
    """Disassemble each (addr, size) range; yields (range_index, addr|None, text)."""
    open(path, "wb").write(coff(code))
    out = subprocess.run([vmdisasm(), path] + ["0x%x:%d" % r for r in ranges],
                         capture_output=True, text=True).stdout
    idx = -1
    starts = {a: i for i, (a, _) in enumerate(ranges)}
    for line in out.splitlines():
        if not line.strip():
            continue
        # an undecodable probe prints only its address, with no newline, so
        # several addresses can be glued in front of the next real line
        m = re.match(r"^((?:[0-9a-f]{8})+)(?:\t(.*))?$", line)
        if m and m.group(2) is None:
            continue
        if m:
            a = int(m.group(1)[-8:], 16)
            idx = starts.get(a, idx)
            yield idx, a, m.group(2)
        else:
            yield idx, None, line.strip()

def sweep16(out_path, fill=b"\x81\x00", slot=16):
    """Every 16-bit leading halfword in its own slot, padded with `fill`."""
    code = b"".join(struct.pack(">H", w) + fill * ((slot - 2) // len(fill)) for w in range(65536))
    res = {}
    for s in range(0, 65536, 1200):    # command-line length limit
        ws = range(s, min(s + 1200, 65536))
        for i, a, t in run(code, [(BASE + w * slot, 2) for w in ws]):
            if i >= 0:
                res.setdefault(ws[i], []).append(t if a is None else "%+d %s" % (a - BASE - ws[i] * slot, t))
    json.dump(res, open(out_path, "w"), indent=0)
    print("%d of 65536 heads decoded -> %s" % (len(res), out_path))

if __name__ == "__main__":
    if len(sys.argv) >= 3 and sys.argv[1] == "dis":
        code = bytes.fromhex(sys.argv[2])
        for _, a, t in run(code, [(BASE, len(code))]):
            print("%s  %s" % ("%08x" % a if a is not None else " " * 8, t))
    elif len(sys.argv) >= 3 and sys.argv[1] == "sweep16":
        sweep16(sys.argv[2], bytes.fromhex(sys.argv[3]) if len(sys.argv) > 3 else b"\x81\x00")
    else:
        sys.exit(__doc__)
