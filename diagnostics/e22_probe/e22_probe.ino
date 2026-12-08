/*
 * Watershed - E22 probe v2 (one-off diagnostic for a Heltec WiFi LoRa 32 V2)
 * --------------------------------------------------------------------------
 * Works out which radio settings the Ebyte E22 module on the Pi's HAT uses,
 * while the Pi runs:  python3 e22_tx.py --minutes 25   (sends "WSHEDnnnn" each second)
 *
 *  Phase 0  signal strength (RSSI) sweep 915.500-916.750 MHz: finds where the
 *           HAT really transmits (Ebyte and Waveshare disagree by 125 kHz),
 *           then times each transmission; the on-air time of the 9-byte
 *           message narrows down spreading factor and bandwidth.
 *  Phase 1  channel-activity detection (CAD) at each SF/BW on that frequency,
 *           scored as detections per 100 scans so wide bandwidths (which scan
 *           more often) don't win on noise.
 *  Phase 2  try to decode on the best combos with sync words 0x12 / 0x34.
 *  Phase 3  only if one combo clearly stands out: try all 256 sync words.
 *
 * Results print on the serial port (115200) - the Watershed Tank Tool's
 * serial console shows them (Connect to the COM port by hand).
 * Board: "Heltec WiFi LoRa 32(V2)". RadioLib 7.x.
 */
#include <SPI.h>
#include <RadioLib.h>
#include <math.h>

SPIClass loraSPI(HSPI);
Module mod(18, 26, 14, 35, loraSPI);  // NSS, DIO0, RST, DIO1 (Heltec V2)
SX1276 radio(&mod);

const uint8_t SFS[] = {7, 8, 9, 10, 11, 12};
const float BWS[] = {62.5, 125.0, 250.0, 500.0};
const int NSF = sizeof(SFS), NBW = sizeof(BWS) / sizeof(BWS[0]);
float freqMHz = 916.125;  // replaced by the phase-0 measurement

bool radioAt(float f, float bw, uint8_t sf, uint8_t sync) {
  int16_t st = radio.begin(f, bw, sf, 5, sync, 10, 8);
  if (st != RADIOLIB_ERR_NONE) {
    Serial.printf("  begin(%.4f MHz sf=%u bw=%.1f) failed: %d\n", f, sf, bw, st);
    return false;
  }
  return true;
}

// LoRa time on air in ms (explicit header, CRC on, CR 4/5, preamble 8)
float toaMs(uint8_t sf, float bwKHz, int payload) {
  float tsym = (float)(1 << sf) / bwKHz;  // ms
  int de = tsym > 16.0f ? 1 : 0;
  float num = 8.0f * payload - 4.0f * sf + 28 + 16;
  float nPay = 8 + fmaxf(ceilf(num / (4.0f * (sf - 2 * de))) * 5, 0);
  return (8 + 4.25f) * tsym + nPay * tsym;
}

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
      if (st == RADIOLIB_ERR_NONE) got++;
    }
  }
  return got;
}

// sample RSSI continuously; returns noise floor, peak and samples above floor+15
void rssiStats(unsigned long ms, float &floorDb, float &peakDb, int &above, int &total) {
  radio.startReceive();
  const int MAXS = 4000;
  static float s[MAXS];
  total = 0;
  unsigned long end = millis() + ms;
  while ((long)(end - millis()) > 0 && total < MAXS) {
    s[total++] = radio.getRSSI(false, true);
    delayMicroseconds(400);
  }
  // floor = 20th percentile (rough, via partial sort)
  float tmp[200];
  int step = total / 200 > 1 ? total / 200 : 1, m = 0;
  for (int i = 0; i < total && m < 200; i += step) tmp[m++] = s[i];
  for (int i = 1; i < m; i++) { float k = tmp[i]; int j = i - 1; while (j >= 0 && tmp[j] > k) { tmp[j + 1] = tmp[j]; j--; } tmp[j + 1] = k; }
  floorDb = m ? tmp[m / 5] : -120;
  peakDb = -200; above = 0;
  for (int i = 0; i < total; i++) { if (s[i] > peakDb) peakDb = s[i]; if (s[i] > floorDb + 15) above++; }
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  loraSPI.begin(5, 19, 27, 18);
  Serial.println();
  Serial.println("=== Watershed E22 probe v2 ===");
  Serial.println("start the Pi sender (e22_tx.py) if it isn't running");
  delay(3000);

  // ---------- phase 0: where is it, and how long is each transmission ----------
  Serial.println("\n--- phase 0: signal strength sweep (RX bandwidth 250 kHz, 2 s per step) ---");
  float bestF = 0; int bestAbove = -1;
  for (float f = 915.500; f <= 916.7501; f += 0.0625) {
    if (!radioAt(f, 250.0, 7, 0x12)) continue;
    float fl, pk; int ab, tot;
    rssiStats(2000, fl, pk, ab, tot);
    Serial.printf("  %.4f MHz: floor %6.1f dBm, peak %6.1f dBm, %4d/%4d samples high\n", f, fl, pk, ab, tot);
    if (ab > bestAbove) { bestAbove = ab; bestF = f; }
  }
  if (bestAbove < 10) {
    Serial.println("  >>> no transmissions seen at any frequency. Is the Pi sending? Antennas on? <<<");
  } else {
    // fine-tune with a narrow receiver bandwidth around the best step
    float fineF = bestF; int fineBest = -1;
    for (float f = bestF - 0.0625; f <= bestF + 0.06251; f += 0.03125) {
      if (!radioAt(f, 62.5, 7, 0x12)) continue;
      float fl, pk; int ab, tot;
      rssiStats(2000, fl, pk, ab, tot);
      if (ab > fineBest) { fineBest = ab; fineF = f; }
    }
    freqMHz = fineF;
    Serial.printf("  >>> HAT transmits at about %.4f MHz <<<\n", freqMHz);

    // burst timing: how long is each transmission?
    radioAt(freqMHz, 500.0, 7, 0x12);
    radio.startReceive();
    float fl = -200; { float pk; int ab, tot; rssiStats(1500, fl, pk, ab, tot); radio.startReceive(); }
    float thr = fl + 15;
    Serial.printf("  timing transmissions (threshold %.0f dBm) for 8 s...\n", thr);
    unsigned long end = millis() + 8000, start = 0, lastHigh = 0;
    bool on = false; int nb = 0; float sum = 0;
    while ((long)(end - millis()) > 0) {
      float r = radio.getRSSI(false, true);
      unsigned long now = micros();
      if (r > thr) { if (!on) { on = true; start = now; } lastHigh = now; }
      else if (on && now - lastHigh > 3000) {  // 3 ms gap ends a burst
        on = false;
        float d = (lastHigh - start) / 1000.0f;
        if (d > 5) { nb++; sum += d; Serial.printf("    burst %d: %.1f ms\n", nb, d); }
      }
      delayMicroseconds(200);
    }
    if (nb) {
      float avg = sum / nb;
      Serial.printf("  >>> average transmission %.1f ms over %d bursts <<<\n", avg, nb);
      Serial.println("  closest LoRa settings for a 9-byte message (CR 4/5):");
      for (int k = 0; k < 4; k++) {  // print the 4 nearest
        float bestErr = 1e9; int bi = -1, bj = -1;
        static bool used[NSF][NBW];
        if (k == 0) memset(used, 0, sizeof(used));
        for (int i = 0; i < NSF; i++) for (int j = 0; j < NBW; j++) {
          if (used[i][j]) continue;
          float e = fabsf(toaMs(SFS[i], BWS[j], 9) - avg);
          if (e < bestErr) { bestErr = e; bi = i; bj = j; }
        }
        used[bi][bj] = true;
        Serial.printf("    SF%u BW%.1f -> %.1f ms\n", SFS[bi], BWS[bj], toaMs(SFS[bi], BWS[bj], 9));
      }
    }
  }

  // ---------- phase 1: CAD at the measured frequency ----------
  Serial.printf("\n--- phase 1: channel activity detection at %.4f MHz (4 s per combo) ---\n", freqMHz);
  float rate[NSF][NBW];
  for (int i = 0; i < NSF; i++)
    for (int j = 0; j < NBW; j++) {
      rate[i][j] = 0;
      if (!radioAt(freqMHz, BWS[j], SFS[i], 0x12)) continue;
      int h = 0, scans = 0;
      unsigned long end = millis() + 4000;
      while ((long)(end - millis()) > 0) {
        if (radio.scanChannel() == RADIOLIB_PREAMBLE_DETECTED) h++;
        scans++;
      }
      rate[i][j] = scans ? 100.0f * h / scans : 0;
      Serial.printf("  SF%-2u BW%5.1f : %3d / %4d scans = %5.1f%%\n", SFS[i], BWS[j], h, scans, rate[i][j]);
    }
  int bi[3] = {-1, -1, -1}, bj[3] = {-1, -1, -1};
  for (int k = 0; k < 3; k++) {
    float best = 0;
    for (int i = 0; i < NSF; i++) for (int j = 0; j < NBW; j++) {
      bool used = false;
      for (int q = 0; q < k; q++) used |= (bi[q] == i && bj[q] == j);
      if (!used && rate[i][j] > best) { best = rate[i][j]; bi[k] = i; bj[k] = j; }
    }
  }
  Serial.println("\n--- strongest combos ---");
  for (int k = 0; k < 3; k++)
    if (bi[k] >= 0) Serial.printf("  #%d  SF%u BW%.1f  %.1f%%\n", k + 1, SFS[bi[k]], BWS[bj[k]], rate[bi[k]][bj[k]]);
  if (bi[0] < 0) { Serial.println("\n=== done: no LoRa preamble detected ==="); return; }

  // ---------- phase 2 ----------
  Serial.println("\n--- phase 2: decode with sync words 0x12 / 0x34 (6 s each) ---");
  int decoded = 0;
  uint8_t syncs[] = {0x12, 0x34};
  for (int k = 0; k < 3 && bi[k] >= 0; k++)
    for (uint8_t s : syncs) {
      Serial.printf("  SF%u BW%.1f sync 0x%02X\n", SFS[bi[k]], BWS[bj[k]], s);
      if (!radioAt(freqMHz, BWS[bj[k]], SFS[bi[k]], s)) continue;
      int g = rxFor(6000);
      decoded += g;
      if (g) Serial.printf("  >>> MATCH: %.4f MHz SF%u BW%.1f sync 0x%02X <<<\n", freqMHz, SFS[bi[k]], BWS[bj[k]], s);
    }

  // ---------- phase 3: only if one combo clearly stands out ----------
  bool clear = bi[1] < 0 || rate[bi[0]][bj[0]] > 3 * rate[bi[1]][bj[1]];
  if (!decoded && clear) {
    Serial.printf("\n--- phase 3: all 256 sync words on SF%u BW%.1f (2.5 s each, ~11 min) ---\n", SFS[bi[0]], BWS[bj[0]]);
    for (int s = 0; s < 256; s++) {
      if (!radioAt(freqMHz, BWS[bj[0]], SFS[bi[0]], (uint8_t)s)) continue;
      if (rxFor(2500)) {
        Serial.printf("  >>> MATCH: %.4f MHz SF%u BW%.1f sync 0x%02X <<<\n", freqMHz, SFS[bi[0]], BWS[bj[0]], s);
        decoded++;
        break;
      }
      if (s % 32 == 31) Serial.printf("  ...tried up to 0x%02X\n", s);
    }
  } else if (!decoded) {
    Serial.println("\n(no combo stands out clearly - skipping the 256 sync word search)");
  }
  Serial.println(decoded ? "\n=== done: settings found, see MATCH above ===" : "\n=== done: nothing decoded ===");
}

void loop() {}
