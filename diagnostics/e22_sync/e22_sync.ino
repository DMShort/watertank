/*
 * Watershed - E22 sync word search (one-off diagnostic, Heltec WiFi LoRa 32 V2)
 * ------------------------------------------------------------------------------
 * e22_probe v2 found the Waveshare SX1262 HAT (Ebyte E22, "2.4k" air rate,
 * channel 66) transmitting at 916.000 MHz with a LoRa chirp that matches
 * SF11/BW500 or SF9/BW250, 221 ms per 9-byte message. This tries every sync
 * word on both, with a long preamble setting, while the Pi runs:
 *     python3 e22_tx.py --minutes 25
 * One message arrives each second, so 1.3 s per sync word is enough.
 * Results print on the serial port (115200); use the Watershed Tank Tool's
 * serial console (Connect to the COM port by hand).
 */
#include <SPI.h>
#include <RadioLib.h>

SPIClass loraSPI(HSPI);
Module mod(18, 26, 14, 35, loraSPI);  // NSS, DIO0, RST, DIO1 (Heltec V2)
SX1276 radio(&mod);

const float FREQ = 916.000;
struct Combo { uint8_t sf; float bw; };
const Combo COMBOS[] = {{11, 500.0}, {9, 250.0}};

int rxFor(unsigned long ms) {
  int got = 0;
  unsigned long end = millis() + ms;
  uint8_t buf[256];
  while ((long)(end - millis()) > 0) {
    int16_t st = radio.receive(buf, 0);
    if (st == RADIOLIB_ERR_NONE || st == RADIOLIB_ERR_CRC_MISMATCH) {
      size_t n = radio.getPacketLength();
      if (n > sizeof(buf)) n = sizeof(buf);
      Serial.printf("    %s %u bytes, RSSI %.0f, SNR %.1f: ", st == RADIOLIB_ERR_NONE ? "RECEIVED" : "RECEIVED (bad CRC)",
                    (unsigned)n, radio.getRSSI(), radio.getSNR());
      for (size_t i = 0; i < n; i++) Serial.printf("%02X ", buf[i]);
      Serial.print(" \"");
      for (size_t i = 0; i < n; i++) Serial.print(isprint(buf[i]) ? (char)buf[i] : '.');
      Serial.println("\"");
      got++;
    }
  }
  return got;
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  loraSPI.begin(5, 19, 27, 18);
  Serial.println();
  Serial.println("=== Watershed E22 sync word search ===");
  Serial.printf("%.3f MHz - the Pi sender (e22_tx.py) must be running\n", FREQ);
  delay(2000);
  int found = 0;
  for (const Combo &c : COMBOS) {
    Serial.printf("\n--- SF%u BW%.1f, sync 0x00-0xFF (1.3 s each, ~6 min) ---\n", c.sf, c.bw);
    for (int s = 0; s < 256; s++) {
      // preamble 32 symbols to match the E22's long preamble
      int16_t st = radio.begin(FREQ, c.bw, c.sf, 5, (uint8_t)s, 10, 32);
      if (st != RADIOLIB_ERR_NONE) { Serial.printf("  begin failed: %d\n", st); continue; }
      int g = rxFor(1300);
      if (g) {
        Serial.printf("  >>> MATCH: %.3f MHz SF%u BW%.1f sync 0x%02X <<<\n", FREQ, c.sf, c.bw, s);
        Serial.println("  confirming for 6 s...");
        int g2 = rxFor(6000);
        Serial.printf("  %d more packets\n", g2);
        found++;
        break;
      }
      if (s % 32 == 31) Serial.printf("  ...tried up to 0x%02X\n", s);
    }
    if (found) break;
  }
  Serial.println(found ? "\n=== done: MATCH found ===" : "\n=== done: no sync word decoded ===");
}

void loop() {}
