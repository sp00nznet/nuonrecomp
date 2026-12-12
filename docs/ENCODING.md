# MPE instruction encoding (measured)

The NUON architecture manual describes what each instruction does, not how it
is encoded. The encoding is measured: `tools/oracle/oracle.py` writes chosen
bit patterns into a COFF and asks the SDK's `vmdisasm.exe` (run as a black box)
what they decode to. Our decoder will be scored against the same oracle.

Status: **first sweep only.** Facts below are observations; anything marked
*hypothesis* still needs a targeted probe.

## Packets

- An MPE executes *packets* of 1-5 instructions (one per unit: ECU, MEM, RCU,
  ALU, MUL), 16 to 128 bits, halfword aligned, big-endian.
- `vmdisasm` prints an address only at the start of a packet; the other
  instructions of the packet follow on lines without one.

## Leading halfword, all 65,536 values

| Head | Width | Contents |
|---|---|---|
| `0x0000-0x3FFF` | 16 | ALU short forms: `add/sub/cmp/and/or/eor/copy/add_sv` reg/imm, `asl/asr/lsr/btst #n` |
| `0x4000-0x7FFF` | 16 | MUL/MEM/RCU/ECU short forms (`mul`, `ld_s/st_s`, `mv_s/mv_v`, `push/pop`, `rts`, `halt`); **does not end the packet** |
| `0x8000-0x8FFF` | 16 | `nop` and forms not yet classified |
| `0x9000-0x9FFF` | 32 | long ECU/ALU forms (`lbra cc,#addr`, 3-operand ALU) |
| `0xA000-0xBFFF` | - | prefix of a longer (48/64-bit) form; undecodable alone |
| `0xC000-0xFFFF` | 16 | same as `0x4000-0x7FFF` **and ends the packet** |

So bit 15 is an end-of-packet flag for the `0x4000` group. 14,464 of 65,536
heads decode to nothing on their own (mostly in `0x6000-0x7FFF` and the `0xA/B`
prefix range).

## Open questions (next probes)

- Packet end for the ALU group and for 32/48/64-bit forms (*hypothesis:* a
  bit in the last halfword).
- Operand fields of every group: sweep each group's free bits with fixed
  context and diff the printed operands.
- The `0xA000-0xBFFF` prefix: sweep the second and third halfwords.
- `dec rc0/rc1` bit-fields riding on RCU instructions.
