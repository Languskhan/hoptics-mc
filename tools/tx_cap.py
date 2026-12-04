#!/usr/bin/env python3
"""Cap the radio's TX power at the board's MAX_LORA_TX_POWER, in the driver itself.

MeshCore's repeater, room server and KISS command lines take "set tx" up to the radio chip's own limit. On a board with
a power amplifier after the chip (the Station G2: 19 is the most its PA may be driven with) a higher value damages the
PA. This adds the cap where every path ends up, RadioLibWrapper::setTxPower, so no role, command line or web page can
pass it. Usage: tx_cap.py <MeshCore checkout>. Fails if the driver doesn't look as expected (never a silent no-op).
"""
import pathlib
import sys

OLD = "  _radio->setOutputPower(dbm);\n"
NEW = ("#ifdef MAX_LORA_TX_POWER\n"
       "  if (dbm > MAX_LORA_TX_POWER) dbm = MAX_LORA_TX_POWER; // Hoptics: never past what this board's PA can take\n"
       "#endif\n" + OLD)

p = pathlib.Path(sys.argv[1]) / "src/helpers/radiolib/RadioLibWrappers.cpp"
s = p.read_text()
if s.count(OLD) != 1 or "Hoptics: never past" in s:
    sys.exit(f"tx_cap: {p} isn't as expected, nothing changed")
p.write_text(s.replace(OLD, NEW))
print(f"tx_cap: TX power capped at MAX_LORA_TX_POWER in {p}")
