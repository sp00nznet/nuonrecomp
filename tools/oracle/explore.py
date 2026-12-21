"""Measure the MPE encoding by bit-flipping against the SDK disassembler.

Starting from seed encodings, flip every bit of each one and ask vmdisasm what
it decodes to. Bits that never change the mnemonic or operand shape are a
form's operand bits, the rest its opcode. Every new shape that turns up is
explored the same way, until nothing new appears.

  py -I tools/oracle/explore.py seeds.txt forms.json

seeds.txt holds one encoding per line as hex (e.g. 9a01b000), optionally
followed by the expected text; mine them with `oracle.py asm`.
"""
import json, re, struct, sys
sys.path.insert(0, __import__("os").path.dirname(__file__))
import oracle as o

SLOT = 32          # bytes per probe: up to 64-bit instruction + markers
MARK = 0xC000      # `mul rN,r0`, ends a packet: marks halfword N of the slot

def split_ops(t):
    """'rti ,rzi2' -> ('rti', ['', 'rzi2']); 'rts ' -> ('rts', ['']): the SDK
    prints an empty condition operand, and so must we."""
    mn, sp, ops = t.partition(" ")
    return mn, re.split(r",(?![^()]*\))", ops) if sp else []

def kind(op):
    """Operand shape: names (control registers, condition codes) become S,
    numbers (register numbers, immediates) become N."""
    op = re.sub(r"(?<![\w?$])(?!(?:r|v)\d+\b)[a-z_?][\w?]*", "S", op)
    return re.sub(r"\$[0-9a-f]+|\d+", "N", op)

def shape(t):
    mn, ops = split_ops(t)
    return mn + " " + ",".join(kind(x) for x in ops)

def slot_addr(i, base=None):
    return (o.BASE if base is None else base) + i * SLOT

def probe(encs, base=None):
    """Like probe1, but the length is the shortest prefix of the encoding that
    decodes with the marker straight after it: a long probe can hold several
    instructions, and a prefix instruction can swallow a marker whole."""
    out = probe1(encs, base)
    short = [(i, n) for i, e in enumerate(encs) for n in range(2, len(e), 2)]
    if not short:
        return out
    res = probe1([encs[i][:n] for i, n in short], base)
    best = {}
    for (i, n), (t, ln, ends) in zip(short, res):
        if ln == n and i not in best:
            best[i] = n
    return [(t, best.get(i, ln), e) if i not in best or best[i] >= (ln or 99) else (t, best[i], e)
            for i, (t, ln, e) in enumerate(out)]

def probe1(encs, base=None):
    """encs: list of bytes. Returns list of (text|None, length_bytes|None, ends)
    where ends says the instruction closed its packet."""
    base = o.BASE if base is None else base
    code = b""
    for e in encs:
        n = len(e) // 2
        code += e + b"".join(struct.pack(">H", MARK | i) for i in range(n, SLOT // 2))
    res = [[] for _ in encs]
    for s in range(0, len(encs), 600):
        rng = [(base + i * SLOT, SLOT) for i in range(s, min(s + 600, len(encs)))]
        for i, a, t in o.run(code, rng, base=base):
            if i >= 0:
                res[s + i].append((t, a is not None))
    out = []
    for lines in res:
        if not lines:
            out.append((None, None, None)); continue
        ln = ends = None
        # the marker must be the very next instruction, or the probe held
        # more than one instruction
        # (dec rc0/rc1 lines are flags of the instruction itself, not new ones)
        rest = [l for l in lines[1:] if not re.match(r"dec rc[01]$", l[0])]
        if rest:
            m = re.match(r"mul r(\d+),r0$", rest[0][0])
            if m:
                ln, ends = 2 * int(m.group(1)), rest[0][1]
        out.append((lines[0][0], ln, ends))
    return out

def key(t, e):
    """A form: same printed shape, same length, same head byte. (Two layouts
    of one shape are told apart by their opcode bits, which sit high.)"""
    return "%s@%d@%02x" % (shape(t), len(e), e[0])

def shape_of(k):
    return k.split("@")[0]

def explore(seeds):
    forms = {}            # shape -> {len, samples:[(hex,text)], opbits:set}
    queue = list(seeds)
    seen = set()
    while queue:
        batch, queue = queue[:600], queue[600:]
        batch = [b for b in batch if b not in seen]
        seen.update(batch)
        if not batch:
            continue
        base = probe(batch)
        flips, owners = [], []
        for e, (t, ln, ends) in zip(batch, base):
            if t is None or ln is None or ln != len(e):
                continue
            sh = key(t, e)
            f = forms.setdefault(sh, {"len": ln, "samples": [], "flip": {}, "ends": ends})
            if len(f["samples"]) < 64:
                f["samples"].append((e.hex(), t))
            if len(f["samples"]) > 1:
                continue          # one full flip scan per form is enough
            v = int.from_bytes(e, "big")
            for b in range(ln * 8):
                flips.append((v ^ (1 << b)).to_bytes(ln, "big")); owners.append((sh, b))
        for (sh, b), e, (t, ln, ends) in zip(owners, flips, probe(flips)):
            f = forms[sh]
            same = t is not None and ln == f["len"] and shape(t) == shape_of(sh)
            f["flip"][b] = [t, ends] if same else None
            if t is not None and ln == len(e) and not same and key(t, e) not in forms:
                queue.append(e)
    return forms

if __name__ == "__main__":
    seeds = [bytes.fromhex(l.split()[0]) for l in open(sys.argv[1]) if l.strip()]
    forms = explore(seeds)
    json.dump(forms, open(sys.argv[2], "w"), indent=1)
    print("%d forms" % len(forms))
