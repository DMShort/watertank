# Waveshare SX1262 LoRa HAT (Ebyte E22-900T22S): what's on the air

Measured on 2026-12-08 with the Heltec (SX1276) diagnostics in `diagnostics/`,
while the Pi sent "WSHEDnnnn" once a second with `bridge/e22_tx.py`.

HAT settings during the test: channel 66, air rate "2.4k" (default), 10 dBm,
transparent mode, address 0x0000, NETID 0, no encryption key.
Register bytes: `00 00 00 62 03 42 03`.

## Radio settings (receive and decode 100% at 1-3 m, SNR about +10 dB)

| Setting | Value |
|---|---|
| Frequency | **916.125 MHz** = 850.125 + channel (Ebyte's formula; 916.150 equally good) |
| Modulation | LoRa, **SF11**, **BW 500 kHz**, CR 4/5 (explicit header) |
| Sync word | **0x14** (as set on an SX127x with RadioLib `setSyncWord(0x14)`) |
| Low data rate optimisation | **on** (must be forced; RadioLib's auto setting leaves it off for SF11/500) |
| Preamble | long, about 32 symbols (receiving with 32 works) |
| CRC | on |
| On-air time | about 221 ms for a 9-byte message |

## Packet format

A 9-byte message from the HAT arrives as 17 bytes:

```
2C 42 X Y 00 00 00 09 | d0^0x12 d1^0x12 ... d8^0x12
```

- `2C`: fixed in all packets seen
- `42`: the channel (66)
- `Y` = (d0 ^ d1 ^ ... ^ dn) ^ 0x01, i.e. the XOR of the raw data bytes, then XOR 0x01
- `X` = `Y` ^ 0xA1
- `00 00 00`: presumably address high, address low and NETID (all 0 here)
- `09`: data length
- data: each byte XOR 0x12

Checked examples:

| Message | Header |
|---|---|
| WSHED0002 | `2C 42 EF 4E 00 00 00 09` |
| WSHED0129 | `2C 42 E7 46 00 00 00 09` |
| WSHED0130 | `2C 42 EF 4E 00 00 00 09` |
| WSHED0133 | `2C 42 EC 4D 00 00 00 09` |

## Sending to the HAT (node to Pi), measured 2026-12-09

The tank node's `RADIO SWEEP` sent a 9-byte message with every SX127x sync word,
preamble 32 and 8, and LDRO on and off. The HAT passed messages to the Pi only for:

- sync word **0x50-0x5F, except 0x55** (on the SX1276 with RadioLib). 0x14, which
  receives the HAT's own messages, is **not** accepted in this direction
- **LDRO on** (off: nothing got through)
- either preamble length

The node now sends with sync 0x5A. The exact capture replayed with sync 0x14 was
not received, so the header format above is right; only the sync word differed.
RSSI at about 1 m: -35 dBm.

## Not yet confirmed

- Whether `2C`, `0x01` and `0xA1` change with message length, address, NETID,
  channel or air rate. Next test: send messages of other lengths from the Pi
  and compare.
- Sending in the other direction: the tank node (SX1276) builds this frame
  and the HAT outputs the data on its serial port.
