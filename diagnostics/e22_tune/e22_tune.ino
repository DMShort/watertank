/*
 * Watershed - E22 fine tuning (one-off diagnostic, Heltec WiFi LoRa 32 V2)
 * --------------------------------------------------------------------------
 * The sync word search locked on to the Waveshare SX1262 HAT (Ebyte E22,
 * "2.4k", channel 66) at 916.000 MHz, SF11, BW500, sync 0x14 - but every
 * packet failed its CRC with scattered bit errors and a poor SNR. This tries
 * the settings most likely to differ: low data rate optimisation (LDRO)
 * on/off, and small frequency offsets. 10 s each, counting clean packets,
 * while the Pi runs:  python3 e22_tx.py --minutes 25
 * Results print on the serial port (115200).
 */
#include <SPI.h>
#include <RadioLib.h>

SPIClass loraSPI(HSPI);
Module mod(18, 26, 14, 35, loraSPI);  // NSS, DIO0, RST, DIO1 (Heltec V2)
SX1276 radio(&mod);

const float BASE = 916.000;
const float OFFSETS_KHZ[] = {0, -30, 30, -60, 60};

void printPkt(const uint8_t *b, size_t n) {
  for (size_t i = 0; i < n; i++) Serial.printf("%02X ", b[i]);
  Serial.print(" \"");
  for (size_t i = 0; i < n; i++) Serial.print(isprint(b[i]) ? (char)b[i] : '.');
  Serial.println("\"");
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  loraSPI.begin(5, 19, 27, 18);
  Serial.println();
  Serial.println("=== Watershed E22 fine tuning: SF11 BW500 sync 0x14 ===");
  Serial.println("the Pi sender (e22_tx.py) must be running");
  delay(2000);

  int bestGood = 0; float bestF = 0; bool bestL = false;
  for (int ldro = 0; ldro < 2; ldro++) {
    for (float off : OFFSETS_KHZ) {
      float f = BASE + off / 1000.0f;
      if (radio.begin(f, 500.0, 11, 5, 0x14, 10, 32) != RADIOLIB_ERR_NONE) { Serial.println("  begin failed"); continue; }
      if (ldro) radio.forceLDRO(true); else radio.autoLDRO();
      int good = 0, bad = 0; float snr = 0;
      bool shown = false;
      unsigned long end = millis() + 10000;
      uint8_t buf[256];
      while ((long)(end - millis()) > 0) {
        int16_t st = radio.receive(buf, 0);
        if (st == RADIOLIB_ERR_NONE || st == RADIOLIB_ERR_CRC_MISMATCH) {
          size_t n = radio.getPacketLength();
          if (n > sizeof(buf)) n = sizeof(buf);
          snr += radio.getSNR();
          if (st == RADIOLIB_ERR_NONE) {
            good++;
            if (!shown) { Serial.printf("    clean %u bytes: ", (unsigned)n); printPkt(buf, n); shown = true; }
          } else bad++;
        }
      }
      int tot = good + bad;
      Serial.printf("  %.3f MHz LDRO %-4s: %2d clean, %2d bad CRC, avg SNR %5.1f dB\n", f, ldro ? "on" : "auto",
                    good, bad, tot ? snr / tot : 0.0f);
      if (good > bestGood) { bestGood = good; bestF = f; bestL = ldro; }
    }
  }
  if (bestGood)
    Serial.printf("\n>>> BEST: %.3f MHz SF11 BW500 sync 0x14 LDRO %s (%d clean packets) <<<\n", bestF, bestL ? "on" : "auto", bestGood);
  else
    Serial.println("\n>>> no clean packets with any of these settings <<<");
  Serial.println("=== done ===");
}

void loop() {}
