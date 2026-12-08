/*
 * Watershed - E22 fine tuning v2 (one-off diagnostic, Heltec WiFi LoRa 32 V2)
 * ----------------------------------------------------------------------------
 * Known so far for the Waveshare SX1262 HAT (Ebyte E22, "2.4k", channel 66):
 * SF11, BW500, sync 0x14, LDRO on, around 916.000-916.060 MHz. A clean packet
 * is an 8-byte Ebyte header then the data XOR 0x12.
 * This steps 916.000-916.150 MHz (25 kHz) for 15 s each with LDRO on, counts
 * clean packets, and prints every clean one with the header split out and
 * the data decoded, while the Pi runs:  python3 e22_tx.py --minutes 25
 * Results print on the serial port (115200).
 */
#include <SPI.h>
#include <RadioLib.h>

SPIClass loraSPI(HSPI);
Module mod(18, 26, 14, 35, loraSPI);  // NSS, DIO0, RST, DIO1 (Heltec V2)
SX1276 radio(&mod);

void setup() {
  Serial.begin(115200);
  delay(1500);
  loraSPI.begin(5, 19, 27, 18);
  Serial.println();
  Serial.println("=== Watershed E22 fine tuning v2: SF11 BW500 sync 0x14 LDRO on ===");
  Serial.println("the Pi sender (e22_tx.py) must be running");
  delay(2000);

  int bestGood = -1; float bestF = 0;
  for (int k = 0; k <= 6; k++) {
    float f = 916.000f + 0.025f * k;
    if (radio.begin(f, 500.0, 11, 5, 0x14, 10, 32) != RADIOLIB_ERR_NONE) { Serial.println("  begin failed"); continue; }
    radio.forceLDRO(true);
    int good = 0, bad = 0; float snr = 0;
    unsigned long end = millis() + 15000;
    uint8_t b[256];
    while ((long)(end - millis()) > 0) {
      int16_t st = radio.receive(b, 0);
      if (st != RADIOLIB_ERR_NONE && st != RADIOLIB_ERR_CRC_MISMATCH) continue;
      size_t n = radio.getPacketLength();
      if (n > sizeof(b)) n = sizeof(b);
      snr += radio.getSNR();
      if (st != RADIOLIB_ERR_NONE) { bad++; continue; }
      good++;
      Serial.printf("    clean %u B, SNR %4.1f  hdr ", (unsigned)n, radio.getSNR());
      for (size_t i = 0; i < n && i < 8; i++) Serial.printf("%02X ", b[i]);
      Serial.print(" data \"");
      for (size_t i = 8; i < n; i++) { char c = b[i] ^ 0x12; Serial.print(isprint(c) ? c : '.'); }
      Serial.println("\"");
    }
    int tot = good + bad;
    Serial.printf("  %.3f MHz: %2d clean, %2d bad CRC, avg SNR %5.1f dB\n", f, good, bad, tot ? snr / tot : 0.0f);
    if (good > bestGood) { bestGood = good; bestF = f; }
  }
  Serial.printf("\n>>> BEST: %.3f MHz (%d clean packets in 15 s; the Pi sends 15) <<<\n", bestF, bestGood);
  Serial.println("=== done ===");
}

void loop() {}
