"""Conformance harness: mperecomp's disassembly vs the SDK disassembler.

Disassembles every code-bearing section of a COFF with both, packet by packet
from the same start addresses, and counts packets whose text matches exactly.
vmdisasm stops at bytes it cannot decode; we restart it two bytes later, and
both sides are compared only on packets vmdisasm decoded.

  py -I tools/oracle/score.py build/mperecomp.exe work/app.cof [--seeds new.txt] [--show N]
                              [--linear] [--min PACKETS]

--linear compares straight-line disassembly from the section start up to the
first bytes the SDK cannot decode: the code as it executes. The default,
every-halfword corpus is the stress test.
--min fails the run only below a baseline count (a regression), per the
house conformance rule.

--seeds writes, for each packet we got wrong, its first 2/4/6/8 bytes as
seeds for explore.py (the encoding table is measured, so the gaps close by
measuring more).
"""
import argparse, re, struct, subprocess, sys, os
sys.path.insert(0, os.path.dirname(__file__))
import oracle as o

def sections(coff):
    n = struct.unpack(">H", coff[2:4])[0]
    opt = struct.unpack(">H", coff[16:18])[0]
    out = []
    for i in range(n):
        h = coff[20 + opt + 44 * i: 20 + opt + 44 * (i + 1)]
        name = h[:8].rstrip(b"\0").decode("latin-1")
        vaddr, size, off = struct.unpack(">I", h[12:16])[0], struct.unpack(">I", h[16:20])[0], struct.unpack(">I", h[20:24])[0]
        if off and size:
            out.append((name, vaddr, size, off))
    return out

def packets(lines):
    """lines 'addr\\ttext' / '\\ttext' -> {addr: [texts]}"""
    pk, cur = {}, None
    for line in lines:
        m = re.match(r"^([0-9a-f]{8})\t(.*)$", line)
        if m:
            cur = int(m.group(1), 16); pk[cur] = [m.group(2).strip()]
        # the SDK sometimes prints a dec flag line without its tab
        elif (line.startswith("\t") or re.match(r"dec rc[01]$", line)) and cur is not None:
            pk[cur].append(line.strip())
    return pk

def oracle_packets(path, vaddr, size, batch=1500):
    """The packet vmdisasm decodes at every halfword of the section. Ranges in
    one call are independent; an undecodable one prints only its address."""
    pk = {}
    for at in range(vaddr, vaddr + size, 2 * batch):
        rng = [(a, 2) for a in range(at, min(at + 2 * batch, vaddr + size), 2)]
        starts = [a for a, _ in rng]
        for i, a, t in o.run(None, rng, path=path):
            if i < 0:
                continue
            if a is not None and a == starts[i]:
                pk[a] = [t]
            elif a is None and starts[i] in pk:
                pk[starts[i]].append(t)
    return pk

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("mperecomp"); ap.add_argument("coff")
    ap.add_argument("--seeds"); ap.add_argument("--show", type=int, default=10)
    ap.add_argument("--linear", action="store_true"); ap.add_argument("--min", type=int)
    a = ap.parse_args()
    data = open(a.coff, "rb").read()
    total = ok = 0
    shown = 0
    seeds = set()
    for name, vaddr, size, off in sections(data):
        # overlays share addresses: give each section its own file so both
        # tools read the same bytes
        path = os.path.abspath("score_sect.cof")
        open(path, "wb").write(o.coff(data[off:off + size], vaddr))
        if a.linear:
            r = subprocess.run([o.vmdisasm(), path, "0x%x:%d" % (vaddr, size)], capture_output=True, text=True)
            m = re.search(r"unable to decode instruction at 0x([0-9a-f]+)", r.stdout + r.stderr)
            stop = int(m.group(1), 16) if m else vaddr + size
            ref = {k: v for k, v in packets(r.stdout.splitlines()).items() if k < stop}
            if ref and m:
                ref.pop(max(ref))          # the packet cut off by the failure
            mine = packets(subprocess.run([a.mperecomp, "dis", path, hex(vaddr), hex(stop - vaddr)],
                                          capture_output=True, text=True).stdout.splitlines())
        else:
            ref = oracle_packets(path, vaddr, size)
            mine = packets(subprocess.run([a.mperecomp, "dis", path, hex(vaddr), hex(size), "--each"],
                                          capture_output=True, text=True).stdout.splitlines())
        for addr, texts in ref.items():
            total += 1
            if mine.get(addr) == texts:
                ok += 1
                continue
            if shown < a.show:
                print("%s %08x  oracle: %s\n%s           ours:   %s" % (name, addr, " ; ".join(texts), " " * len(name), " ; ".join(mine.get(addr, ["(no packet here)"]))))
                shown += 1
            p = off + addr - vaddr
            for n in (2, 4, 6, 8):
                seeds.add(data[p:p + n].hex())
    print("score: %d / %d packets match (%.2f%%)" % (ok, total, 100.0 * ok / max(total, 1)))
    if a.seeds:
        open(a.seeds, "w").write("\n".join(sorted(seeds)))
    if a.min is not None:
        if ok < a.min:
            print("REGRESSION: %d below baseline %d" % (ok, a.min))
        return 0 if ok >= a.min else 1
    return 0 if ok == total else 1

if __name__ == "__main__":
    sys.exit(main())
