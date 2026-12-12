"""Turn explore.py's forms into the C decode table (tools/mperecomp/mpe_forms.inc).

For every form: opcode mask/match; the "end field" (bits that decide whether
the instruction closes its packet) with bitmaps of valid and packet-ending
values; and for every operand its bits and how they map to the printed value:
an enumerated table for small fields, a measured linear map for wide ones
(sign extension and scaling are linear mod 2^32), PC-relative when moving the
probe moves the value.

  py -I tools/oracle/gen_tables.py forms.json tools/mperecomp/mpe_forms.inc
"""
import json, os, random, re, sys
sys.path.insert(0, os.path.dirname(__file__))
import explore as x

MAXENUM = 10
NUM = re.compile(r"\$([0-9a-f]+)|(-?\d+)")

def split(t):
    return x.split_ops(t)

def num(op):
    """(template, value) when op holds exactly one number, else (None, None)."""
    ms = list(NUM.finditer(op))
    if len(ms) != 1:
        return None, None
    m = ms[0]
    fmt = "$%08x" if m.group(1) else "%d"
    v = int(m.group(1), 16) if m.group(1) else int(m.group(2))
    return op[:m.start()].replace("%", "%%") + fmt + op[m.end():].replace("%", "%%"), v & 0xFFFFFFFF

def gather(v, bits):
    return sum(((v >> b) & 1) << i for i, b in enumerate(bits))

def scatter(v, bits, idx):
    for i, b in enumerate(bits):
        v = (v & ~(1 << b)) | (((idx >> i) & 1) << b)
    return v

def enc(v, ln):
    return v.to_bytes(ln, "big")

def loose(shape):
    """Control-register fields also reach the register file and print it as
    rN: a bare rN operand counts as a name, so those values stay in the field."""
    return re.sub(r"(?<=[ ,])[rv]N(?=,|$)", "S", shape)

def sh(t):
    return loose(x.shape(t))

def build(key, f):
    name = loose(x.shape_of(key))
    # a sample printed as ??register hides its field: flips around an unknown
    # register stay unknown. Prefer one the oracle can name.
    ln = f["len"]
    sample = next((sm for sm in f["samples"] if "??" not in sm[1]), f["samples"][0])
    v0 = int(sample[0], 16)
    (t0, _, _), = x.probe([enc(v0, ln)])     # sample text at slot 0
    mn, ops0 = split(t0)
    flip = {int(b): r for b, r in f["flip"].items()}
    endbits = [b for b, r in sorted(flip.items()) if r and r[1] != f["ends"]]
    opbits = {k: [] for k in range(len(ops0))}
    dontcare = []
    # PC-relative operands: move the probe and see if the value follows
    (ta, _, _), = x.probe([enc(v0, ln)], base=x.o.BASE + 0x10000)
    pcrels = set()
    for k, op0 in enumerate(ops0):
        t0, v_ = num(op0)
        if t0 and ta and len(split(ta)[1]) > k and num(split(ta)[1][k])[1] == (v_ + 0x10000) & 0xFFFFFFFF:
            pcrels.add(k)

    def norm(ops, i):
        """operands with PC-relative values moved back to slot 0"""
        out = list(ops)
        for k in pcrels:
            if k < len(out):
                t_, v_ = num(out[k])
                if t_:
                    out[k] = t_ % ((v_ - (x.slot_addr(i) - x.o.BASE)) & 0xFFFFFFFF)
        return out
    cand = [b for b, r in sorted(flip.items()) if r is not None and b not in endbits]
    reprobe = x.probe([enc(v0 ^ (1 << b), ln) for b in cand])
    for i, (b, (t, l, e)) in enumerate(zip(cand, reprobe)):
        if t is None or sh(t) != name:
            continue
        changed = [k for k, (a, c) in enumerate(zip(ops0, norm(split(t)[1], i))) if a != c]
        for k in changed:
            opbits[k].append(b)
        if not changed:
            dontcare.append(b)
    # end field: enumerate every combination
    combos = [scatter(v0, endbits, i) for i in range(1 << len(endbits))]
    res = x.probe([enc(c, ln) for c in combos])
    valid = end = 0
    for i, (t, l, e) in enumerate(res):
        if t is not None and l == ln and sh(t) == name:
            valid |= 1 << i
            end |= (1 << i) if e else 0
    used = set(endbits) | set(dontcare) | {b for bs in opbits.values() for b in bs}
    mask = ((1 << (8 * ln)) - 1) & ~sum(1 << b for b in used)
    ops = []
    for k, op0 in enumerate(ops0):
        bits = opbits[k]
        tmpl0, val0 = num(op0)
        if not bits:
            ops.append({"kind": "const", "text": op0}); continue
        # PC-relative? move the probe and see if the value follows
        pcrel = k in pcrels
        if len(bits) <= MAXENUM or ((not tmpl0 or loose(" " + x.kind(op0)) == " S") and len(bits) <= 14):
            vs = [scatter(v0, bits, i) for i in range(1 << len(bits))]
            texts = []
            for (t, l, e) in x.probe([enc(v, ln) for v in vs]):
                texts.append(split(t)[1][k] if t and sh(t) == name and len(split(t)[1]) > k else None)
            parsed = [num(t) if t else (None, None) for t in texts]
            tm = {p[0] for p in parsed if p[0]}
            if tmpl0 and tm == {tmpl0} and all(t is None or p[0] for t, p in zip(texts, parsed)):
                vals = [None if p[1] is None else (p[1] - (x.slot_addr(i) if pcrel else 0)) & 0xFFFFFFFF
                        for i, p in enumerate(parsed)]
                ops.append({"kind": "numtab", "bits": bits, "tmpl": tmpl0, "pcrel": pcrel, "vals": vals})
            else:
                ops.append({"kind": "strtab", "bits": bits, "strs": texts})
            continue
        # wide field: linear map, verified on random combinations
        flips = [v0 ^ (1 << b) for b in bits]
        deltas = []
        for i, (t, l, e) in enumerate(x.probe([enc(v, ln) for v in flips])):
            _, vv = num(split(t)[1][k]) if t and sh(t) == name else (None, None)
            deltas.append(None if vv is None else (vv - val0 - (x.slot_addr(i) - x.o.BASE if pcrel else 0)) & 0xFFFFFFFF)
        base = (val0 - (x.o.BASE if pcrel else 0)) & 0xFFFFFFFF
        # deltas measured around the sample: remove the sample's own bits
        lin = {"kind": "linear", "bits": bits, "tmpl": tmpl0, "pcrel": pcrel}
        if None in deltas or not tmpl0:
            lin["bad"] = True; ops.append(lin); continue
        weights = [(d if not (v0 >> b) & 1 else (-d) & 0xFFFFFFFF) for b, d in zip(bits, deltas)]
        zero = (base - sum(w for b, w in zip(bits, weights) if (v0 >> b) & 1)) & 0xFFFFFFFF
        lin.update(zero=zero, weights=weights)
        rnd = random.Random(len(bits))
        tests = [scatter(v0, bits, rnd.getrandbits(len(bits))) for _ in range(32)]
        miss = 0
        for i, (v, (t, l, e)) in enumerate(zip(tests, x.probe([enc(v, ln) for v in tests]))):
            want = (zero + sum(w for b, w in zip(bits, weights) if (v >> b) & 1) + (x.slot_addr(i) if pcrel else 0)) & 0xFFFFFFFF
            got = num(split(t)[1][k])[1] if t and sh(t) == name else None
            miss += got != want
        lin["miss"] = miss
        ops.append(lin)
    return {"name": key, "mn": mn, "len": ln, "mask": mask, "match": v0 & mask,
            "endbits": endbits, "valid": valid, "end": end, "ops": ops}

def cstr(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'

def emit(forms, path):
    out = ["/* Generated by tools/oracle/gen_tables.py from black-box measurements of",
           " * the NUON SDK disassembler. Do not edit; regenerate. */", ""]
    rows = []
    for i, f in enumerate(forms):
        opdefs = []
        for j, op in enumerate(f["ops"]):
            tag = "f%d_%d" % (i, j)
            bits = op.get("bits", [])
            if bits:
                out.append("static const uint8_t %s_b[] = {%s};" % (tag, ",".join(map(str, bits))))
            if op["kind"] == "const":
                opdefs.append("{OP_CONST,0,0,%s,0,0,0,0,0}" % cstr(op["text"]))
            elif op["kind"] == "strtab":
                out.append("static const char *const %s_s[] = {%s};" % (tag, ",".join(cstr(s) if s else "0" for s in op["strs"])))
                opdefs.append("{OP_STRTAB,%d,%s_b,0,0,0,0,%s_s,0}" % (len(bits), tag, tag))
            elif op["kind"] == "numtab":
                out.append("static const int64_t %s_v[] = {%s};" % (tag, ",".join("-1" if v is None else "0x%x" % v for v in op["vals"])))
                opdefs.append("{OP_NUMTAB,%d,%s_b,%s,%d,0,0,0,%s_v}" % (len(bits), tag, cstr(op["tmpl"]), op["pcrel"], tag))
            else:
                if op.get("bad"):
                    opdefs.append("{OP_CONST,0,0,\"?\",0,0,0,0,0}")
                    continue
                out.append("static const uint32_t %s_w[] = {%s};" % (tag, ",".join("0x%x" % w for w in op["weights"])))
                opdefs.append("{OP_LINEAR,%d,%s_b,%s,%d,0x%x,%s_w,0,0}" % (len(bits), tag, cstr(op["tmpl"]), op["pcrel"], op["zero"], tag))
        eb = f["endbits"]
        words = max(1, (1 << len(eb)) // 64)
        for nm, bm in (("v", f["valid"]), ("e", f["end"])):
            out.append("static const uint64_t f%d_%s[] = {%s};" % (i, nm, ",".join(
                "0x%xull" % ((bm >> (64 * j)) & 0xFFFFFFFFFFFFFFFF) for j in range(words))))
        rows.append("{%d,0x%xull,0x%xull,%d,{%s},f%d_v,f%d_e,%s,%d,{%s}}" % (
            f["len"], f["mask"], f["match"], len(eb), ",".join(map(str, eb)) or "0",
            i, i, cstr(f["mn"]), len(f["ops"]), ",".join(opdefs) or "{0}"))
    out.append("")
    out.append("const mpe_form_t mpe_forms[] = {")
    out += ["    " + r + "," for r in rows]
    out.append("};")
    out.append("const int mpe_nforms = %d;" % len(rows))
    open(path, "w", newline="\n").write("\n".join(out) + "\n")

if __name__ == "__main__":
    forms = json.load(open(sys.argv[1]))
    built = [build(n, f) for n, f in forms.items()]
    # most specific first: longest, then most opcode bits
    built.sort(key=lambda f: (-f["len"], -bin(f["mask"]).count("1")))
    # forms explored from different seeds often measure the same layout
    uniq, seen = [], set()
    for f in built:
        sig = json.dumps([f["len"], f["mask"], f["match"], f["endbits"], f["valid"], f["end"], f["mn"], f["ops"]], sort_keys=True)
        if sig not in seen:
            seen.add(sig); uniq.append(f)
    built = uniq
    bad = [(f["name"], op) for f in built for op in f["ops"] if op.get("bad") or op.get("miss")]
    for n, op in bad:
        print("warn: %s: %s bits=%s miss=%s" % (n, op["kind"], op.get("bits"), op.get("miss")))
    emit(built, sys.argv[2])
    if len(sys.argv) > 3:      # the built table, for debugging with MPE_DEBUG
        json.dump(built, open(sys.argv[3], "w"), indent=0)
    print("%d forms -> %s" % (len(built), sys.argv[2]))
