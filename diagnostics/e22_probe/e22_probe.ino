/*
 * Watershed - E22 probe (one-off diagnostic for a Heltec WiFi LoRa 32 V2)
 * ------------------------------------------------------------------------
 * Works out which LoRa settings the Ebyte E22 module on the Pi's HAT uses,
 * while the Pi runs:  python3 e22_tx.py --minutes 25   (sends once a second)
 *
 *  Phase 1  channel-activity detection (CAD) at every spreading factor and
 *           bandwidth. CAD hears a LoRa preamble even when the sync word
 *           doesn't match, so the combo with lots of hits is the E22's.
 *  Phase 2  on the best combos, try to receive with the common sync words.
 *  Phase 3  if nothing decoded, try all 256 sync words on the best combo.
 *
 * Open Tools > Serial Monitor at 115200 to see the results. Afterwards,
 * upload tank_node.ino again (or use the Watershed Tank Tool) - this sketch
 * doesn't touch the node's saved settings.
 *
 * Board: "Heltec WiFi LoRa 32(V2)". Needs RadioLib 7.x.
 */
#include <SPI.h>
#include <RadioLib.h>

const float FREQ_MHZ = 916.125;   // must match the HAT (channel 66)

// Heltec V2 onboard SX1276
SPIClass loraSPI(HSPI);
Module mod(18, 26, 14, 35, loraSPI);   // NSS, DIO0, RST, DIO1
SX1276 radio(&mod);

const uint8_t SFS[] = {7, 8, 9, 10, 11, 12};
const float   BWS[] = {62.5, 125.0, 250.0, 500.0};
const int NSF = sizeof(SFS), NBW = sizeof(BWS) / sizeof(BWS[0]);
int hits[NSF][NBW];

bool setup_radio(float bw, uint8_t sf, uint8_t sync) {
  int16_t st = radio.begin(FREQ_MHZ, bw, sf, 5, sync, 10, 8);
  if (st != RADIOLIB_ERR_NONE) {
    Serial.printf("  begin(sf=%u bw=%.1f) failed: %d\n", sf, bw, st);
    return false;
  }
  return true;
}

// receive for `ms`, print anything decoded; returns packets decoded
int rxFor(unsigned long ms) {
  int got = 0;
  unsigned long end = millis() + ms;
  uint8_t buf[256];
  while ((long)(end - millis()) > 0) {
    int16_t st = radio.receive(buf, 0);
    if (st == RADIOLIB_ERR_NONE || st == RADIOLIB_ERR_CRC_MISMATCH) {
      size_t n = radio.getPacketLength();
      if (n > sizeof(buf)) n = sizeof(buf);
      Serial.printf("    %s %u bytes, RSSI %.0f dBm, SNR %.1f dB: ",
                    st == RADIOLIB_ERR_NONE ? "RECEIVED" : "RECEIVED (bad CRC)", (unsigned)n,
                    radio.getRSSI(), radio.getSNR());
      for (size_t i = 0; i < n; i++) Serial.printf("%02X ", buf[i]);
      Serial.print(" \"");
      for (size_t i = 0; i < n; i++) Serial.print(isprint(buf[i]) ? (char)buf[i] : '.');
      Serial.println("\"");
      if (st == RADIOLIB_ERR_NONE) got++;
    }
  }
  return got;
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  loraSPI.begin(5, 19, 27, 18);
  Serial.println();
  Serial.println("=== Watershed E22 probe ===");
  Serial.printf("frequency %.3f MHz - start the Pi sender now (e22_tx.py)\n", FREQ_MHZ);
  delay(3000);

  // ---- phase 1: CAD sweep, twice to be sure ----
  Serial.println("\n--- phase 1: channel activity detection (3 s per combo) ---");
  memset(hits, 0, sizeof(hits));
  for (int pass = 0; pass < 2; pass++) {
    for (int i = 0; i < NSF; i++) {
      for (int j = 0; j < NBW; j++) {
        if (!setup_radio(BWS[j], SFS[i], 0x12)) continue;
        int h = 0, scans = 0;
        unsigned long end = millis() + 3000;
        while ((long)(end - millis()) > 0) {
          int16_t r = radio.scanChannel();
          scans++;
          if (r == RADIOLIB_PREAMBLE_DETECTED) h++;
        }
        hits[i][j] += h;
        Serial.printf("  pass %d  SF%-2u BW%5.1f : %3d detections / %4d scans\n", pass + 1, SFS[i], BWS[j], h, scans);
      }
    }
  }

  // rank combos
  int bi[3] = {-1, -1, -1}, bj[3] = {-1, -1, -1};
  for (int k = 0; k < 3; k++) {
    int best = 0;
    for (int i = 0; i < NSF; i++)
      for (int j = 0; j < NBW; j++) {
        bool used = false;
        for (int q = 0; q < k; q++) used |= (bi[q] == i && bj[q] == j);
        if (!used && hits[i][j] > best) { best = hits[i][j]; bi[k] = i; bj[k] = j; }
      }
  }
  Serial.println("\n--- strongest combos ---");
  for (int k = 0; k < 3; k++)
    if (bi[k] >= 0) Serial.printf("  #%d  SF%u BW%.1f  (%d detections)\n", k + 1, SFS[bi[k]], BWS[bj[k]], hits[bi[k]][bj[k]]);
  if (bi[0] < 0) {
    Serial.println("  nothing detected at all - check the Pi is sending, both antennas are on, and the frequency matches.");
    return;
  }

  // ---- phase 2: try to decode with common sync words ----
  Serial.println("\n--- phase 2: decode with sync words 0x12 / 0x34 (6 s each) ---");
  int decoded = 0;
  uint8_t syncs[] = {0x12, 0x34};
  for (int k = 0; k < 3 && bi[k] >= 0; k++)
    for (uint8_t s : syncs) {
      Serial.printf("  SF%u BW%.1f sync 0x%02X\n", SFS[bi[k]], BWS[bj[k]], s);
      if (!setup_radio(BWS[bj[k]], SFS[bi[k]], s)) continue;
      int g = rxFor(6000);
      decoded += g;
      if (g) Serial.printf("  >>> MATCH: SF%u BW%.1f sync 0x%02X decodes the E22 <<<\n", SFS[bi[k]], BWS[bj[k]], s);
    }

  // ---- phase 3: brute-force the sync word ----
  if (!decoded) {
    Serial.printf("\n--- phase 3: all 256 sync words on SF%u BW%.1f (2.5 s each, ~11 min) ---\n", SFS[bi[0]], BWS[bj[0]]);
    for (int s = 0; s < 256; s++) {
      if (!setup_radio(BWS[bj[0]], SFS[bi[0]], (uint8_t)s)) continue;
      int g = rxFor(2500);
      if (g) {
        Serial.printf("  >>> MATCH: SF%u BW%.1f sync 0x%02X decodes the E22 <<<\n", SFS[bi[0]], BWS[bj[0]], s);
        decoded += g;
        break;
      }
      if (s % 16 == 15) Serial.printf("  ...tried up to 0x%02X\n", s);
    }
  }
  Serial.println(decoded ? "\n=== done: settings found, see MATCH above ===" : "\n=== done: no settings decoded the E22 ===");
}

void loop() {}
