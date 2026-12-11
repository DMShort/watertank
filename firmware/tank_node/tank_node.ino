/*
 * Watershed - tank node bench test firmware
 * -------------------------------------------
 * Stage 1 of build phase 1 ("bench-test one node on USB power"):
 * reads the JSN-SR04T level, DS18B20 temperature, and battery/rail
 * voltage, shows them on the OLED + serial monitor, and now also
 * transmits each reading over LoRa. Still no deep sleep - that gets
 * added once the base station side is confirmed receiving.
 *
 * v0.3 adds tank geometry (shape + dimensions, stored per node in NVS),
 * water height and volume in litres, a 15-byte v2 LoRa packet, a
 * median-of-5 distance read, a RADIO TX ON/OFF switch, and machine-
 * readable "@" lines for the Windows Watershed Tank Tool:
 *   @ID  {...}   reply to "ID"
 *   @CFG {...}   current config (after any change, and on "CAL SHOW")
 *   @R   {...}   one line per reading
 *   @ERR text    a command was rejected
 *
 * v0.5 adds "E22 mode" (the default): transmits so the Pi's Waveshare SX1262
 * LoRa HAT (Ebyte E22-900T22S) receives it - 916.125 MHz (channel 66),
 * SF11, BW500, sync 0x5A when sending (0x14 when listening to the HAT),
 * LDRO on, 32-symbol preamble, and Ebyte's packet
 * framing (see basestation/E22_PROTOCOL.md). Readings still update every
 * 2 s on the screen/serial; LoRa sends every 60 s by default (RADIO TX EVERY).
 * "RAW" mode keeps the old plain RadioLib settings (RADIO SET ...).
 *
 * Boards: Heltec WiFi LoRa 32 V2 (original ESP32 + SX1276) - the default -
 * or Heltec WiFi LoRa 32 V4 (ESP32-S3 + SX1262 with a front-end amplifier),
 * built with -DWATERSHED_BOARD_V4. Pins for each board are in the block
 * below; everything else is shared.
 *
 * The comments that follow describe the V2.
 * Sensor pin assignments match the Watershed wiring spec:
 *   I2C SDA/SCL (OLED) ....... GPIO21 / GPIO22
 *   DS18B20 data .............. GPIO4   (4.7k pull-up to 3V3)
 *   JSN-SR04T Trig ............ GPIO25
 *   JSN-SR04T Echo ............ GPIO32  (via 1k/2k divider, see Fig.5)
 *   Battery / rail sense ...... GPIO34  (ADC1, via its own divider)
 *
 * LoRa pins are fixed on this board (onboard traces to the SX1276,
 * not something you wire yourself):
 *   SCK=5  MISO=19  MOSI=27  NSS=18  RST=14  DIO0=26
 */

#include <Wire.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <RadioLib.h>
#include <Preferences.h>

// ================================================================
//  board pins
// ================================================================
#if defined(WATERSHED_BOARD_V4)
// Heltec WiFi LoRa 32 V4 (standard ESP32-S3R2 version, not the R8).
// Free header pins used: 47/48 (JSN), 6 (DS18B20), 4 (battery, ADC1),
// 38 (pump), 39 (flow). 38-42 belong to the optional GNSS port, unused here.
#define BOARD_NAME    "heltec-v4"
#define PIN_I2C_SDA   17     // onboard OLED (no external OLED on the V4)
#define PIN_I2C_SCL   18
#define PIN_OLED_RST  21
#define PIN_VEXT      36     // LOW = Vext rail on (powers the onboard OLED)
#define PIN_DS18B20   6
#define PIN_TRIG      47
#define PIN_ECHO      48
#define PIN_VBAT      4      // 12 V sense divider (390k/100k), ADC1_CH3
#define PIN_PUMP      38     // reserved: pump switch box TRIG
#define PIN_FLOW      39     // reserved: flow meter pulses
// LoRa SX1262 (onboard)
#define LORA_SCK      9
#define LORA_MISO     11
#define LORA_MOSI     10
#define LORA_NSS      8
#define LORA_RST      12
#define LORA_BUSY     13
#define LORA_DIO1     14
// front end (LoRa amplifier): VFEM supply, chip enable, and TX control.
// V4.3 boards (KCT8103L) use GPIO5 for TX, V4.2 boards (GC1109) GPIO46, so
// both are driven together: HIGH while transmitting, LOW otherwise.
#define FEM_POWER     7
#define FEM_ENABLE    2
#define FEM_TX_A      5
#define FEM_TX_B      46
// the amplifier adds gain after the SX1262. Not yet measured on our board:
// RADIO POWER sets the wanted output and the chip is driven this much lower.
const int8_t FEM_GAIN_DB = 10;
const int8_t TX_POWER_MAX = 27;   // AU 915-928 MHz: 30 dBm EIRP incl. the antenna
#else
// Heltec WiFi LoRa 32 V2
#define BOARD_NAME    "heltec-v2"
#define PIN_I2C_SDA   21
#define PIN_I2C_SCL   22
#define PIN_OLED_RST  -1
#define PIN_DS18B20   4
#define PIN_TRIG      25
#define PIN_ECHO      32
// battery sense on GPIO36 (ADC1, input only). Not GPIO34: on the Heltec V2
// that pin is wired to the SX1276's DIO line, which upsets the reading.
#define PIN_VBAT      36
#define PIN_PUMP      23     // reserved: pump switch box TRIG
#define PIN_FLOW      17     // reserved: flow meter pulses
// LoRa SX1276 (onboard)
#define LORA_SCK      5
#define LORA_MISO     19
#define LORA_MOSI     27
#define LORA_NSS      18
#define LORA_RST      14
#define LORA_DIO0     26
const int8_t TX_POWER_MAX = 20;
#endif

// ---- OLED ----
#define OLED_WIDTH    128
#define OLED_HEIGHT   64
#define OLED_ADDR     0x3C   // most 0.96" SSD1306 modules; try 0x3D if this doesn't show up
Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, PIN_OLED_RST);

// ---- DS18B20 ----
OneWire oneWire(PIN_DS18B20);
DallasTemperature ds18b20(&oneWire);

// ---- LoRa ----
const uint8_t RAW_SYNC_WORD = 0x12;     // LoRa "private" sync, RadioLib's default
const float DEFAULT_FREQ_MHZ = 868.125; // channel 18 on the Pi's E22-900T22S (850.125 + CH*1)

// best-guess match for the E22's factory-default "2.4kbps" air rate,
// back-calculated from the LoRa bitrate formula - not yet confirmed.
// now runtime-adjustable over serial for a fast sweep, no reflash needed.
const uint8_t DEFAULT_SF = 7;
const float   DEFAULT_BW = 125.0;
const uint8_t DEFAULT_CR = 7;

#if defined(WATERSHED_BOARD_V4)
SPIClass loraSPI(FSPI);
Module loraModule(LORA_NSS, LORA_DIO1, LORA_RST, LORA_BUSY, loraSPI);
SX1262 radio(&loraModule);
// the front end's TX line follows the radio: RadioLib switches it
static const uint32_t femPins[] = {FEM_TX_A, FEM_TX_B, RADIOLIB_NC, RADIOLIB_NC, RADIOLIB_NC};
static const Module::RfSwitchMode_t femTable[] = {
  {Module::MODE_IDLE, {LOW, LOW}},
  {Module::MODE_RX,   {LOW, LOW}},
  {Module::MODE_TX,   {HIGH, HIGH}},
  END_OF_MODE_TABLE,
};
#else
SPIClass loraSPI(HSPI);
Module loraModule(LORA_NSS, LORA_DIO0, LORA_RST, RADIOLIB_NC, loraSPI);
SX1276 radio(&loraModule);
#endif
bool radioOk = false;
float loraFreqMhz;
uint8_t loraSf;
float loraBw;
uint8_t loraCr;

// packet format v2 (15 bytes, little-endian, packed):
//   node_id(u8) msg_type(u8) level_pct(u8) temp_c_x10(i16) batt_mv(u16)
//   seq(u16) level_mm(u16) volume_l(u32)
// msg_type 0x02 marks this layout (v1 was 0x01, 9 bytes, no height/volume).
// sentinels: level_pct=255 / level_mm=0xFFFF / volume_l=0xFFFFFFFF = no echo,
//            temp_c_x10=-32768 = no temperature sensor
#define MSG_TYPE_READING_V2 0x02
uint16_t txSeq = 0;

#pragma pack(push, 1)
struct TankPacket {
  uint8_t  nodeId;
  uint8_t  msgType;
  uint8_t  levelPct;
  int16_t  tempCx10;
  uint16_t battMv;
  uint16_t seq;
  uint16_t levelMm;
  uint32_t volumeL;
};

// chip power for a wanted output power (the V4's amplifier adds gain)
int8_t chipPower(int8_t outDbm) {
#if defined(WATERSHED_BOARD_V4)
  int p = outDbm - FEM_GAIN_DB;
  return (int8_t)(p < -9 ? -9 : (p > 22 ? 22 : p));
#else
  return outDbm;
#endif
}

// one begin() for both radios: the SX1262 needs its TCXO voltage
int16_t radioBegin(float freq, float bw, uint8_t sf, uint8_t cr, uint8_t sync, int8_t outDbm, uint16_t preamble) {
#if defined(WATERSHED_BOARD_V4)
  int16_t st = radio.begin(freq, bw, sf, cr, sync, chipPower(outDbm), preamble, 1.8, false);
  if (st == RADIOLIB_ERR_NONE) st = radio.setDio2AsRfSwitch(true);
  return st;
#else
  return radio.begin(freq, bw, sf, cr, sync, outDbm, preamble);
#endif
}

#pragma pack(pop)
static_assert(sizeof(TankPacket) == 15, "TankPacket must be 15 bytes");

#define FW_VERSION "0.5"

// ---- per-node config, stored in flash (NVS) so one firmware image ----
// ---- works for every tank - set once per node over serial, no reflash ----
Preferences prefs;
uint8_t nodeId;
float calEmptyCm;   // distance reading when the tank is empty
float calFullCm;    // distance reading when the tank is full
const float DEFAULT_EMPTY_CM = 200.0;
const float DEFAULT_FULL_CM  = 20.0;
const uint8_t DEFAULT_NODE_ID = 1;

// ---- tank geometry ----
// VERT  = round tank standing upright        -> uses diameter
// HORIZ = round tank lying on its side        -> uses diameter + length
// RECT  = rectangular / slimline tank         -> uses length + width
// Height of water is measured from the "empty" calibration point, so set
// CAL EMPTY at the tank floor (or the outlet, for usable water only).
enum TankShape : uint8_t { SHAPE_VERT = 0, SHAPE_HORIZ = 1, SHAPE_RECT = 2 };
uint8_t tankShape;
float tankDiamCm;
float tankLenCm;
float tankWidthCm;
const float DEFAULT_DIAM_CM  = 300.0;
const float DEFAULT_LEN_CM   = 300.0;
const float DEFAULT_WIDTH_CM = 100.0;

bool txEnabled = true;  // RADIO TX OFF for local tests with no base station

// ---- radio mode ----
// E22 = talk to the Pi's Ebyte E22 HAT (default); RAW = plain RadioLib LoRa
enum RadioMode : uint8_t { MODE_E22 = 0, MODE_RAW = 1 };
uint8_t radioMode;
const uint8_t E22_TX_SYNC = 0x5A;
bool e22Compact = false;           // RADIO FORMAT COMPACT|FULL (FULL = "WS"+15 bytes, default)
uint8_t e22Channel;          // 850.125 + channel MHz; 66 = 916.125
int8_t  txPowerDbm;
uint16_t txEverySec;         // how often to send over LoRa
const uint8_t  DEFAULT_E22_CHANNEL = 66;
const int8_t   DEFAULT_TX_POWER = 17;
const uint16_t DEFAULT_TX_EVERY_S = 60;
unsigned long lastTx = 0;
bool txNow = true;           // send on the first reading after boot
char tankName[21] = "";      // TANK SET NAME, shown by the base station
bool nameDue = true;         // send the name after the next reading
uint8_t sendsSinceName = 0;
const char* lastTxResult = "NONE";

// payload magic so the base station can pick tank packets out of the HAT's
// serial stream ("WS")
const uint8_t PAYLOAD_MAGIC0 = 0x57, PAYLOAD_MAGIC1 = 0x53;

float e22FreqMhz() { return 850.125f + e22Channel; }

String serialLine;

// ---- battery/rail divider ----
// TODO: set this to match whatever divider resistors end up on GPIO34.
// ratio = (R1 + R2) / R2, i.e. how much the real voltage is scaled down.
// 2.0 is a placeholder (e.g. two equal resistors) - measure with a
// multimeter against a known voltage and adjust until vbat_mv matches.
// battery sense divider (R1+R2)/R2: 2.0 = 100k/100k for a 3.7 V Li-ion cell,
// 4.9 = 390k/100k for a 12 V battery. Set with BATT SET RATIO or POWER SET.
const float VBAT_DIVIDER_RATIO = 2.0;
float vbatRatio = VBAT_DIVIDER_RATIO;
const float ADC_REF_MV = 3300.0;
const int   ADC_MAX    = 4095;

unsigned long lastRead = 0;
const unsigned long READ_INTERVAL_MS = 2000;

float readDistanceCm() {
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);

  // 30ms timeout ~ 5m range, comfortably past the JSN-SR04T's spec
  unsigned long durationUs = pulseIn(PIN_ECHO, HIGH, 30000UL);
  if (durationUs == 0) {
    return -1.0; // no echo heard - out of range, or a wiring problem
  }
  return durationUs / 58.0; // standard us-to-cm conversion for this sensor family
}

// Median of n pings - one stray echo off a ladder rung or a ripple can't
// throw the reading. The JSN-SR04T needs ~60ms between pings to settle.
float readDistanceMedianCm(int n) {
  float v[9];
  if (n > 9) n = 9;
  int got = 0;
  for (int i = 0; i < n; i++) {
    float d = readDistanceCm();
    if (d > 0) v[got++] = d;
    if (i < n - 1) delay(60);
  }
  if (got == 0) return -1.0;
  // insertion sort, tiny array
  for (int i = 1; i < got; i++) {
    float k = v[i]; int j = i - 1;
    while (j >= 0 && v[j] > k) { v[j + 1] = v[j]; j--; }
    v[j + 1] = k;
  }
  return v[got / 2];
}

// highest water level the geometry allows, in cm above the empty point
float maxHeightCm() {
  float h = calEmptyCm - calFullCm;
  return h > 0 ? h : 0;
}

// water height above the empty point, clamped to 0..full; -1 = no echo
float waterHeightCm(float distanceCm) {
  if (distanceCm < 0) return -1.0;
  return constrain(calEmptyCm - distanceCm, 0.0f, maxHeightCm());
}

// litres held at a given water height for the configured shape
float volumeAtHeightL(float hCm) {
  if (hCm <= 0) return 0;
  switch (tankShape) {
    case SHAPE_HORIZ: {
      float r = tankDiamCm / 2.0;
      if (hCm > tankDiamCm) hCm = tankDiamCm;
      // circular-segment area x length
      float area = r * r * acosf((r - hCm) / r) - (r - hCm) * sqrtf(2 * r * hCm - hCm * hCm);
      return area * tankLenCm / 1000.0;
    }
    case SHAPE_RECT:
      return tankLenCm * tankWidthCm * hCm / 1000.0;
    case SHAPE_VERT:
    default: {
      float r = tankDiamCm / 2.0;
      return PI * r * r * hCm / 1000.0;
    }
  }
}

float capacityL() { return volumeAtHeightL(maxHeightCm()); }

// percent full by VOLUME (not height), so a horizontal tank reads true
float levelPctFromHeight(float hCm) {
  if (hCm < 0) return -1.0;
  float cap = capacityL();
  if (cap <= 0) return 0;
  return constrain(volumeAtHeightL(hCm) / cap * 100.0f, 0.0f, 100.0f);
}

const char* shapeName(uint8_t s) {
  switch (s) {
    case SHAPE_HORIZ: return "HORIZ";
    case SHAPE_RECT:  return "RECT";
    default:          return "VERT";
  }
}

uint16_t readBatteryMv() {
  // factory-calibrated millivolts, averaged (the raw ADC is non-linear near the top)
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) sum += analogReadMilliVolts(PIN_VBAT);
  float pinMv = sum / 8.0f;
  if (pinMv < 150) return 0;   // nothing on the battery sense pin: no battery fitted
  float v = pinMv * vbatRatio;
  return v > 65000 ? 65000 : (uint16_t)v;
}

// ---- per-node config (NVS) ----
void loadConfig() {
  prefs.begin("watershed", false);
  nodeId    = prefs.getUChar("nodeId", DEFAULT_NODE_ID);
  vbatRatio = prefs.getFloat("vbatRatio", VBAT_DIVIDER_RATIO);
  prefs.getString("name", tankName, sizeof(tankName));
  calEmptyCm = prefs.getFloat("emptyCm", DEFAULT_EMPTY_CM);
  calFullCm  = prefs.getFloat("fullCm", DEFAULT_FULL_CM);
  loraFreqMhz = prefs.getFloat("freqMhz", DEFAULT_FREQ_MHZ);
  loraSf = prefs.getUChar("sf", DEFAULT_SF);
  loraBw = prefs.getFloat("bw", DEFAULT_BW);
  loraCr = prefs.getUChar("cr", DEFAULT_CR);
  tankShape   = prefs.getUChar("shape", SHAPE_VERT);
  tankDiamCm  = prefs.getFloat("diamCm", DEFAULT_DIAM_CM);
  tankLenCm   = prefs.getFloat("lenCm", DEFAULT_LEN_CM);
  tankWidthCm = prefs.getFloat("widthCm", DEFAULT_WIDTH_CM);
  txEnabled   = prefs.getBool("txOn", true);
  radioMode   = prefs.getUChar("radioMode", MODE_E22);
  e22Compact  = prefs.getBool("e22Compact", false);
  e22Channel  = prefs.getUChar("e22Ch", DEFAULT_E22_CHANNEL);
  txPowerDbm  = (int8_t)prefs.getChar("txPower", DEFAULT_TX_POWER);
  txEverySec  = prefs.getUShort("txEvery", DEFAULT_TX_EVERY_S);
}

// start the radio for the current mode; returns true if OK
bool radioStart() {
  int16_t st;
  if (radioMode == MODE_E22) {
    // freq, bw, sf, cr(4/5), sync, power, preamble
    // sync 0x5A: the HAT only accepted 0x50-0x5F (not 0x55) in the 2026-12-09
    // RADIO SWEEP, and only with LDRO on; 0x14 is what it sends with
    st = radioBegin(e22FreqMhz(), 500.0, 11, 5, E22_TX_SYNC, txPowerDbm, 32);
    if (st == RADIOLIB_ERR_NONE) st = radio.forceLDRO(true);
  } else {
    st = radioBegin(loraFreqMhz, loraBw, loraSf, loraCr, RAW_SYNC_WORD, txPowerDbm, 8);
  }
  radioOk = (st == RADIOLIB_ERR_NONE);
  Serial.printf("LoRa radio %s: mode %s, %.3f MHz, power %d dBm, code %d\n", radioOk ? "OK" : "FAILED",
                radioMode == MODE_E22 ? "E22" : "RAW", radioMode == MODE_E22 ? e22FreqMhz() : loraFreqMhz,
                txPowerDbm, st);
  return radioOk;
}

// Ebyte E22 air frame: 2C <channel> X Y 00 00 00 <len> then data XOR 0x12,
// Y = XOR(data) ^ 0x01, X = Y ^ 0xA1 (measured - basestation/E22_PROTOCOL.md)
size_t e22Frame(const uint8_t* data, size_t n, uint8_t* out) {
  uint8_t x = 0;
  for (size_t i = 0; i < n; i++) x ^= data[i];
  uint8_t y = x ^ 0x01;
  out[0] = 0x2C; out[1] = e22Channel; out[2] = y ^ 0xA1; out[3] = y;
  out[4] = 0x00; out[5] = 0x00; out[6] = 0x00; out[7] = (uint8_t)n;
  for (size_t i = 0; i < n; i++) out[8 + i] = data[i] ^ 0x12;
  return 8 + n;
}

// Compact 9-byte reading for the E22 HAT (optional; the full 17-byte reading
// works too once the sync word is right). Layout:
//   C9 node seq mmLo mmHi volLo volHi pct temp(x2, int8)
const uint8_t COMPACT_MAGIC = 0xC9;

size_t compactPayload(const TankPacket& p, uint8_t* o) {
  uint32_t vol = p.volumeL == 0xFFFFFFFFUL ? 0xFFFF : (p.volumeL > 0xFFFE ? 0xFFFE : p.volumeL);
  int t2 = (p.tempCx10 == -32768) ? -128 : (int)lroundf(p.tempCx10 / 5.0f);  // 0.5 C steps
  if (t2 != -128) t2 = t2 < -127 ? -127 : (t2 > 127 ? 127 : t2);
  o[0] = COMPACT_MAGIC; o[1] = p.nodeId; o[2] = (uint8_t)p.seq;
  o[3] = p.levelMm & 0xFF; o[4] = p.levelMm >> 8;
  o[5] = vol & 0xFF; o[6] = (vol >> 8) & 0xFF;
  o[7] = p.levelPct; o[8] = (uint8_t)(int8_t)t2;
  return 9;
}

static int hexNib(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// the node's name: 'W' 'N' node len name... (E22 framed in E22 mode)
void sendName() {
  if (!radioOk || !txEnabled) return;
  // 'W' 'N' node len name... vlen version...  (the version lets the base
  // station say when newer firmware is out)
  uint8_t p[4 + 20 + 1 + 16], f[8 + sizeof(p)];
  size_t n = strlen(tankName), vn = strlen(FW_VERSION);
  if (vn > 16) vn = 16;
  p[0] = 'W'; p[1] = 'N'; p[2] = nodeId; p[3] = (uint8_t)n;
  memcpy(p + 4, tankName, n);
  p[4 + n] = (uint8_t)vn;
  memcpy(p + 5 + n, FW_VERSION, vn);
  size_t len = 5 + n + vn;
  if (radioMode == MODE_E22) radio.transmit(f, e22Frame(p, len, f));
  else radio.transmit(p, len);
}

// send one reading over LoRa in the current mode
int16_t sendPacket(const TankPacket& pkt) {
  if (radioMode == MODE_E22 && e22Compact) {
    uint8_t payload[9], frame[8 + 9];
    size_t n = e22Frame(payload, compactPayload(pkt, payload), frame);
    return radio.transmit(frame, n);
  }
  if (radioMode == MODE_E22) {
    uint8_t payload[2 + sizeof(TankPacket)];
    payload[0] = PAYLOAD_MAGIC0; payload[1] = PAYLOAD_MAGIC1;
    memcpy(payload + 2, &pkt, sizeof(pkt));
    uint8_t frame[8 + sizeof(payload)];
    size_t n = e22Frame(payload, sizeof(payload), frame);
    return radio.transmit(frame, n);
  }
  return radio.transmit((uint8_t*)&pkt, sizeof(pkt));
}

void printConfigJson() {
  Serial.printf("@CFG {\"node_id\":%u,\"shape\":\"%s\",\"diam_cm\":%.1f,\"len_cm\":%.1f,"
                "\"width_cm\":%.1f,\"empty_cm\":%.1f,\"full_cm\":%.1f,\"capacity_l\":%.0f,"
                "\"freq_mhz\":%.3f,\"sf\":%u,\"bw\":%.1f,\"cr\":%u,\"tx_on\":%s,\"radio_ok\":%s,"
                "\"radio_mode\":\"%s\",\"e22_channel\":%u,\"tx_power\":%d,\"tx_every_s\":%u,\"name\":\"%s\",\"vbat_ratio\":%.2f}\n",
                nodeId, shapeName(tankShape), tankDiamCm, tankLenCm, tankWidthCm,
                calEmptyCm, calFullCm, capacityL(),
                radioMode == MODE_E22 ? e22FreqMhz() : loraFreqMhz,
                radioMode == MODE_E22 ? 11 : loraSf, radioMode == MODE_E22 ? 500.0f : loraBw,
                radioMode == MODE_E22 ? 5 : loraCr,
                txEnabled ? "true" : "false", radioOk ? "true" : "false",
                radioMode == MODE_E22 ? "E22" : "RAW", e22Channel, txPowerDbm, txEverySec, tankName, vbatRatio);
}

void printConfig() {
  Serial.print("config: node_id=");
  Serial.print(nodeId);
  Serial.print("  empty_cm=");
  Serial.print(calEmptyCm, 1);
  Serial.print("  full_cm=");
  Serial.print(calFullCm, 1);
  Serial.print("  freq_mhz=");
  Serial.print(loraFreqMhz, 3);
  Serial.print("  sf=");
  Serial.print(loraSf);
  Serial.print("  bw=");
  Serial.print(loraBw, 1);
  Serial.print("  cr=");
  Serial.println(loraCr);
  Serial.print("tank: shape=");
  Serial.print(shapeName(tankShape));
  Serial.print("  diam_cm=");
  Serial.print(tankDiamCm, 1);
  Serial.print("  len_cm=");
  Serial.print(tankLenCm, 1);
  Serial.print("  width_cm=");
  Serial.print(tankWidthCm, 1);
  Serial.print("  capacity_l=");
  Serial.print(capacityL(), 0);
  Serial.print("  radio_tx=");
  Serial.println(txEnabled ? "ON" : "OFF");
  printConfigJson();
}

void printHelp() {
  Serial.println("commands:");
  Serial.println("  CAL LEVEL <cm>     - tank has water: enter today's depth, works out sensor-to-floor");
  Serial.println("  CAL EMPTY          - capture a live reading now, save as the empty point (keeps height)");
  Serial.println("  CAL FULL           - capture a live reading now, save as the full point");
  Serial.println("  CAL SET EMPTY <cm> - set the empty point directly");
  Serial.println("  CAL SET FULL <cm>  - set the full point directly");
  Serial.println("  CAL SHOW           - print current config");
  Serial.println("  NODE SET <id>      - set this node's id (1-255), matches its LoRa/MQTT identity");
  Serial.println("  TANK SET NAME <text>   - name shown on the base station (20 max, blank clears)");
  Serial.println("  POWER SET LIION|12V    - battery sense divider: 100k/100k cell or 390k/100k 12 V");
  Serial.println("  BATT SET RATIO <x>     - battery sense divider ratio (R1+R2)/R2, 1-20");
  Serial.println("  TANK SET SHAPE <VERT|HORIZ|RECT> - upright round / lying round / rectangular");
  Serial.println("  TANK SET DIAM <cm>   - inside diameter (VERT, HORIZ)");
  Serial.println("  TANK SET HEIGHT <cm> - water height when full, floor to overflow");
  Serial.println("  TANK SET LEN <cm>    - inside length (HORIZ, RECT)");
  Serial.println("  TANK SET WIDTH <cm>  - inside width (RECT)");
  Serial.println("  RADIO TX ON|OFF      - enable/disable LoRa transmit (saved)");
  Serial.println("  RADIO TX EVERY <s>   - send interval, 5-3600 s (default 60)");
  Serial.println("  RADIO TX NOW         - send a reading straight away");
  Serial.println("  RADIO MODE E22|RAW   - E22 = talk to the Pi's E22 HAT (default), RAW = RADIO SET settings");
  Serial.println("  RADIO CHANNEL <n>    - E22 channel, 850.125 + n MHz (66 = 916.125; AU band is 65-77)");
  Serial.printf("  RADIO POWER <dBm>    - transmit power 2-%d dBm (default 17)\n", TX_POWER_MAX);
  Serial.println("  RADIO FORMAT COMPACT|FULL - E22 message: 17 bytes (default) or 9 bytes");
  Serial.println("  RADIO RAW <hex>      - test: send these exact bytes on the air");
  Serial.println("  RADIO SWEEP          - test: send with every sync word/preamble/LDRO (5 min)");
  Serial.println("  ID                 - identify (used by the Windows tank tool)");
  Serial.println("  RADIO SET FREQ <mhz> - set LoRa frequency and restart");
  Serial.println("  RADIO SET SF <7-12>  - set spreading factor and restart");
  Serial.println("  RADIO SET BW <khz>   - set bandwidth (e.g. 125, 62.5, 250, 500) and restart");
  Serial.println("  RADIO SET CR <5-8>   - set coding rate denominator (4/CR) and restart");
  Serial.println("  RADIO SWEEP          - cycle through candidate SF/BW/CR combos, ~45s, sending a marker on each");
  Serial.println("  RADIO LISTEN         - reverse test: listen across the same combos, ~40s, have the Pi transmit");
  Serial.println("  HELP               - this list");
}

// non-blocking: call every loop(); dispatches a command once a full line arrives
void handleSerialCommands() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (serialLine.length() == 0) continue;
      serialLine.trim();
      String rawLine = serialLine;   // original case, for TANK SET NAME
      serialLine.toUpperCase();

      if (serialLine == "HELP") {
        printHelp();
      } else if (serialLine == "CAL SHOW") {
        printConfig();
      } else if (serialLine == "ID") {
        Serial.printf("@ID {\"fw\":\"watershed-node\",\"ver\":\"%s\",\"board\":\"" BOARD_NAME "\",\"node_id\":%u}\n",
                      FW_VERSION, nodeId);
        printConfigJson();
      } else if (serialLine.startsWith("TANK SET SHAPE ")) {
        String s = serialLine.substring(15);
        s.trim();
        if (s == "VERT")       tankShape = SHAPE_VERT;
        else if (s == "HORIZ") tankShape = SHAPE_HORIZ;
        else if (s == "RECT")  tankShape = SHAPE_RECT;
        else { Serial.println("@ERR shape must be VERT, HORIZ or RECT"); serialLine = ""; continue; }
        prefs.putUChar("shape", tankShape);
        printConfig();
      } else if (serialLine.startsWith("TANK SET DIAM ") || serialLine.startsWith("TANK SET LEN ") ||
                 serialLine.startsWith("TANK SET WIDTH ")) {
        int sp = serialLine.lastIndexOf(' ');
        float v = serialLine.substring(sp + 1).toFloat();
        if (v <= 0 || v > 5000) {
          Serial.println("@ERR dimension must be 0-5000 cm");
        } else if (serialLine.startsWith("TANK SET DIAM ")) {
          tankDiamCm = v;  prefs.putFloat("diamCm", v);  printConfig();
        } else if (serialLine.startsWith("TANK SET LEN ")) {
          tankLenCm = v;   prefs.putFloat("lenCm", v);   printConfig();
        } else {
          tankWidthCm = v; prefs.putFloat("widthCm", v); printConfig();
        }
      } else if (serialLine.startsWith("RADIO TX EVERY ")) {
        int v = serialLine.substring(15).toInt();
        if (v < 5 || v > 3600) Serial.println("@ERR send interval must be 5-3600 s");
        else { txEverySec = v; prefs.putUShort("txEvery", txEverySec); printConfig(); }
      } else if (serialLine == "RADIO TX NOW") {
        txNow = true;
        Serial.println("sending on the next reading");
      } else if (serialLine == "RADIO MODE E22" || serialLine == "RADIO MODE RAW") {
        radioMode = (serialLine == "RADIO MODE E22") ? MODE_E22 : MODE_RAW;
        prefs.putUChar("radioMode", radioMode);
        radioStart();
        printConfig();
      } else if (serialLine.startsWith("RADIO CHANNEL ")) {
        int v = serialLine.substring(14).toInt();
        if (v < 0 || v > 79) Serial.println("@ERR channel must be 0-79 (850.125-929.125 MHz)");
        else { e22Channel = v; prefs.putUChar("e22Ch", e22Channel); radioStart(); printConfig(); }
      } else if (serialLine.startsWith("RADIO POWER ")) {
        int v = serialLine.substring(12).toInt();
        if (v < 2 || v > TX_POWER_MAX) Serial.printf("@ERR power must be 2-%d dBm\n", TX_POWER_MAX);
        else { txPowerDbm = v; prefs.putChar("txPower", txPowerDbm); radioStart(); printConfig(); }
      } else if (serialLine == "RADIO FORMAT COMPACT" || serialLine == "RADIO FORMAT FULL") {
        e22Compact = (serialLine == "RADIO FORMAT COMPACT");
        prefs.putBool("e22Compact", e22Compact);
        Serial.printf("E22 message format: %s\n", e22Compact ? "COMPACT (9 bytes)" : "FULL (17 bytes)");
      } else if (serialLine.startsWith("RADIO RAW ")) {
        // test aid: put these exact bytes on the air, e.g. RADIO RAW 2C42EF4E00000009...
        String h = serialLine.substring(10); h.replace(" ", "");
        uint8_t buf[64]; size_t n = 0; bool ok = (h.length() % 2 == 0) && h.length() > 0 && h.length() <= 128;
        for (size_t i = 0; ok && i < h.length(); i += 2) {
          int a = hexNib(h.c_str()[i]), b = hexNib(h.c_str()[i + 1]);
          if (a < 0 || b < 0) ok = false; else buf[n++] = (uint8_t)(a * 16 + b);
        }
        if (!ok || !radioOk) Serial.println(radioOk ? "@ERR give 1-64 bytes as hex" : "@ERR radio not working");
        else { int16_t st = radio.transmit(buf, n); Serial.printf("raw send of %u bytes: %s (%d)\n", (unsigned)n, st == RADIOLIB_ERR_NONE ? "OK" : "ERR", st); }
      } else if (serialLine == "RADIO SWEEP") {
        // test aid for the E22 link: sends a 9-byte reading with every sync
        // word, two preamble lengths and LDRO on/off. Each message carries
        // seq = sync word and temp byte = variant, so the receiver shows
        // which combination got through. Takes about 5 minutes.
        if (!radioOk || radioMode != MODE_E22) { Serial.println("@ERR needs the radio in E22 mode"); }
        else {
          const uint16_t pres[2] = {32, 8};
          for (int v = 0; v < 4; v++) {
            uint16_t pre = pres[v / 2]; bool ldro = (v % 2 == 0);
            radio.setPreambleLength(pre); radio.forceLDRO(ldro);
            Serial.printf("sweep variant %d: preamble %u, LDRO %s\n", v, pre, ldro ? "on" : "off");
            for (int sw = 0; sw < 256; sw++) {
              radio.setSyncWord((uint8_t)sw);
              uint8_t p[9] = {COMPACT_MAGIC, nodeId, (uint8_t)sw, 0, 0, 0, 0, 0, (uint8_t)v};
              uint8_t f[17]; size_t n = e22Frame(p, 9, f);
              radio.transmit(f, n);
              delay(60);
            }
          }
          radioStart();
          Serial.println("sweep done");
        }
      } else if (serialLine == "RADIO TX ON" || serialLine == "RADIO TX OFF") {
        txEnabled = (serialLine == "RADIO TX ON");
        prefs.putBool("txOn", txEnabled);
        printConfig();
      } else if (serialLine == "CAL EMPTY" || serialLine == "CAL FULL") {
        float d = readDistanceMedianCm(7);
        if (d < 0) {
          Serial.println("@ERR no echo heard - point the sensor at the target and try again");
        } else {
          // keep the tank's full height, so the full line moves with the floor
          if (serialLine == "CAL EMPTY") { float h = maxHeightCm(); calEmptyCm = d; calFullCm = d - h;
                                           prefs.putFloat("emptyCm", calEmptyCm); prefs.putFloat("fullCm", calFullCm); }
          else                           { calFullCm  = d; prefs.putFloat("fullCm", calFullCm); }
          Serial.print("captured ");
          Serial.print(d, 1);
          Serial.println(" cm, saved");
          printConfig();
        }
      } else if (serialLine.startsWith("CAL LEVEL ")) {
        // tank already has water in it: the user measures today's depth and
        // we work out the sensor-to-floor distance, keeping the full height
        String arg = serialLine.substring(10); arg.trim();
        float depth = arg.toFloat();
        float d = readDistanceMedianCm(7);
        if (arg.length() == 0 || !(isdigit(arg.c_str()[0]) || arg.c_str()[0] == '.') || depth > 5000) {
          Serial.println("@ERR depth must be 0-5000 cm");
        } else if (d < 0) {
          Serial.println("@ERR no echo heard - check the sensor and try again");
        } else {
          float h = maxHeightCm();
          calEmptyCm = d + depth; calFullCm = calEmptyCm - h;
          prefs.putFloat("emptyCm", calEmptyCm); prefs.putFloat("fullCm", calFullCm);
          Serial.printf("water at %.1f cm + %.1f cm deep = %.1f cm to the floor, saved\n", d, depth, calEmptyCm);
          printConfig();
        }
      } else if (serialLine.startsWith("TANK SET HEIGHT ")) {
        float v = serialLine.substring(16).toFloat();
        if (v <= 0 || v > 5000) Serial.println("@ERR height must be 0-5000 cm");
        else { calFullCm = calEmptyCm - v; prefs.putFloat("fullCm", calFullCm); printConfig(); }
      } else if (serialLine.startsWith("CAL SET EMPTY ")) {
        calEmptyCm = serialLine.substring(14).toFloat();
        prefs.putFloat("emptyCm", calEmptyCm);
        printConfig();
      } else if (serialLine.startsWith("CAL SET FULL ")) {
        calFullCm = serialLine.substring(13).toFloat();
        prefs.putFloat("fullCm", calFullCm);
        printConfig();
      } else if (serialLine.startsWith("RADIO SET FREQ ")) {
        loraFreqMhz = serialLine.substring(15).toFloat();
        prefs.putFloat("freqMhz", loraFreqMhz);
        Serial.println("freq set, restarting...");
        delay(200);
        ESP.restart();
      } else if (serialLine.startsWith("RADIO SET SF ")) {
        loraSf = (uint8_t)serialLine.substring(13).toInt();
        prefs.putUChar("sf", loraSf);
        Serial.println("sf set, restarting...");
        delay(200);
        ESP.restart();
      } else if (serialLine.startsWith("RADIO SET BW ")) {
        loraBw = serialLine.substring(13).toFloat();
        prefs.putFloat("bw", loraBw);
        Serial.println("bw set, restarting...");
        delay(200);
        ESP.restart();
      } else if (serialLine.startsWith("RADIO SET CR ")) {
        loraCr = (uint8_t)serialLine.substring(13).toInt();
        prefs.putUChar("cr", loraCr);
        Serial.println("cr set, restarting...");
        delay(200);
        ESP.restart();
      } else if (serialLine == "RADIO SWEEP") {
        runRadioSweep();
      } else if (serialLine == "RADIO LISTEN") {
        runRadioListen();
      } else if (serialLine.startsWith("BATT SET RATIO ")) {
        float r = serialLine.substring(15).toFloat();
        if (r < 1.0f || r > 20.0f) Serial.println("@ERR ratio must be 1-20");
        else { vbatRatio = r; prefs.putFloat("vbatRatio", vbatRatio); printConfig(); }
      } else if (serialLine == "POWER SET LIION" || serialLine == "POWER SET 12V") {
        vbatRatio = (serialLine == "POWER SET 12V") ? 4.9f : 2.0f;   // 390k/100k or 100k/100k
        prefs.putFloat("vbatRatio", vbatRatio);
        printConfig();
      } else if (serialLine.startsWith("TANK SET NAME")) {
        // letters, digits, space . _ - (what the tool's command line allows), 20 max
        String nm = rawLine.length() > 14 ? rawLine.substring(14) : String("");
        nm.trim();
        bool ok = nm.length() <= 20;
        for (size_t i = 0; ok && i < (size_t)nm.length(); i++) {
          char c = nm.c_str()[i];
          ok = isalnum((unsigned char)c) || c == ' ' || c == '.' || c == '_' || c == '-';
        }
        if (!ok) Serial.println("@ERR name: up to 20 letters, digits, spaces, . _ -");
        else {
          strncpy(tankName, nm.c_str(), sizeof(tankName) - 1); tankName[sizeof(tankName) - 1] = 0;
          prefs.putString("name", tankName);
          nameDue = true;
          printConfig();
        }
      } else if (serialLine.startsWith("NODE SET ")) {
        int id = serialLine.substring(9).toInt();
        if (id < 1 || id > 255) {
          Serial.println("@ERR node id must be 1-255");
        } else {
          nodeId = (uint8_t)id;
          prefs.putUChar("nodeId", nodeId);
          nameDue = true;
          printConfig();
        }
      } else {
        Serial.println("@ERR unrecognised command - try HELP");
      }

      serialLine = "";
    } else {
      serialLine += c;
    }
  }
}

// candidate (SF, BW, CR) combos to try, roughly ordered by how close they
// compute to Ebyte's "2.4kbps" default via the LoRa bitrate formula
struct SweepCombo { uint8_t sf; float bw; uint8_t cr; };
SweepCombo sweepList[] = {
  {7,  125.0, 7},
  {9,  125.0, 7},
  {7,  125.0, 5},
  {8,  125.0, 7},
  {8,  125.0, 5},
  {7,  62.5,  5},
  {7,  62.5,  7},
  {9,  125.0, 5},
  {10, 125.0, 5},
  {7,  250.0, 5},
  {8,  62.5,  5},
  {6,  125.0, 5},
};

void runRadioSweep() {
  Serial.println("=== radio sweep starting - Pi should be listening now ===");
  for (unsigned int i = 0; i < sizeof(sweepList) / sizeof(sweepList[0]); i++) {
    SweepCombo c = sweepList[i];
    int16_t st = radioBegin(loraFreqMhz, c.bw, c.sf, c.cr, RAW_SYNC_WORD, 20, 8);
    Serial.print("[");
    Serial.print(i);
    Serial.print("] sf=");
    Serial.print(c.sf);
    Serial.print(" bw=");
    Serial.print(c.bw, 1);
    Serial.print(" cr=");
    Serial.print(c.cr);
    Serial.print("  init=");
    Serial.println(st == RADIOLIB_ERR_NONE ? "OK" : String(st));
    if (st != RADIOLIB_ERR_NONE) continue;

    for (int rep = 0; rep < 3; rep++) {
      const char* marker = "WSHEDSWEEP";
      int16_t txState = radio.transmit((uint8_t*)marker, strlen(marker));
      Serial.print("  tx rep ");
      Serial.print(rep);
      Serial.print(" result=");
      Serial.println(txState == RADIOLIB_ERR_NONE ? "OK" : String(txState));
      delay(1200);
    }
  }
  Serial.println("=== sweep done - restoring saved config ===");
  radioStart();
}

// Reverse-direction test: listen for anything at all across the same combo
// list, so the Pi's module can be the transmitter instead. Also reports
// raw RSSI/noise floor readings even when nothing decodes, since that
// alone tells us whether the antenna path is picking up anything.
void runRadioListen() {
  Serial.println("=== radio listen starting - have the Pi transmit now ===");
  for (unsigned int i = 0; i < sizeof(sweepList) / sizeof(sweepList[0]); i++) {
    SweepCombo c = sweepList[i];
    int16_t st = radioBegin(loraFreqMhz, c.bw, c.sf, c.cr, RAW_SYNC_WORD, txPowerDbm, 8);
    Serial.print("[");
    Serial.print(i);
    Serial.print("] sf=");
    Serial.print(c.sf);
    Serial.print(" bw=");
    Serial.print(c.bw, 1);
    Serial.print(" cr=");
    Serial.print(c.cr);
    Serial.print("  init=");
    Serial.println(st == RADIOLIB_ERR_NONE ? "OK" : String(st));
    if (st != RADIOLIB_ERR_NONE) continue;

    unsigned long windowEnd = millis() + 3000;
    while (millis() < windowEnd) {
      String rxStr;
      int16_t rxState = radio.receive(rxStr, 0);
      if (rxState == RADIOLIB_ERR_NONE) {
        Serial.print("  *** RECEIVED: \"");
        Serial.print(rxStr);
        Serial.print("\"  rssi=");
        Serial.print(radio.getRSSI());
        Serial.print(" snr=");
        Serial.println(radio.getSNR());
      } else if (rxState != RADIOLIB_ERR_RX_TIMEOUT) {
        Serial.print("  rx error: ");
        Serial.println(rxState);
      }
    }
    Serial.print("  ambient rssi=");
    Serial.println(radio.getRSSI());
  }
  Serial.println("=== listen done - restoring saved config ===");
  radioStart();
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("Watershed tank node - bench test");

  loadConfig();
  printConfig();
  printHelp();

  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
  digitalWrite(PIN_TRIG, LOW);

  analogReadResolution(12); // ADC_MAX above assumes 12-bit (0-4095)

#if defined(WATERSHED_BOARD_V4)
  pinMode(PIN_VEXT, OUTPUT);              // Vext on: powers the onboard OLED
  digitalWrite(PIN_VEXT, LOW);
  pinMode(FEM_POWER, OUTPUT);             // LoRa front end: supply and enable
  digitalWrite(FEM_POWER, HIGH);
  pinMode(FEM_ENABLE, OUTPUT);
  digitalWrite(FEM_ENABLE, HIGH);
  delay(50);
#endif
  pinMode(PIN_PUMP, OUTPUT);              // pump switch box: always off until told
  digitalWrite(PIN_PUMP, LOW);
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println("OLED not found at 0x3C - check wiring/address (try 0x3D)");
  } else {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.println("Watershed");
    display.println("bench test starting...");
    display.display();
  }

  ds18b20.begin();
  Serial.print("DS18B20 devices found: ");
  Serial.println(ds18b20.getDeviceCount());

  loraSPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_NSS);
#if defined(WATERSHED_BOARD_V4)
  radio.setRfSwitchTable(femPins, femTable);
#endif
  radioStart();
  // announce ourselves so the Windows tool can identify the port after a reset
  Serial.printf("@ID {\"fw\":\"watershed-node\",\"ver\":\"%s\",\"board\":\"" BOARD_NAME "\",\"node_id\":%u}\n",
                FW_VERSION, nodeId);
  printConfigJson();
}

void loop() {
  handleSerialCommands();

  if (millis() - lastRead < READ_INTERVAL_MS) return;
  lastRead = millis();

  float distanceCm = readDistanceMedianCm(5);
  float heightCm = waterHeightCm(distanceCm);
  float levelPct = levelPctFromHeight(heightCm);
  float volL     = (heightCm < 0) ? -1.0 : volumeAtHeightL(heightCm);

  ds18b20.requestTemperatures();
  float tempC = ds18b20.getTempCByIndex(0);
  bool tempOk = (tempC != DEVICE_DISCONNECTED_C);

  uint16_t battMv = readBatteryMv();

  // ---- LoRa TX ----
  const char* txResult = "OFF";
  int16_t txState = 0;
  TankPacket pkt;
  pkt.nodeId   = nodeId;
  pkt.msgType  = MSG_TYPE_READING_V2;
  pkt.levelPct = (levelPct < 0) ? 255 : (uint8_t)(levelPct + 0.5f);
  pkt.tempCx10 = tempOk ? (int16_t)lroundf(tempC * 10) : -32768;
  pkt.battMv   = battMv;
  pkt.seq      = txSeq;
  pkt.levelMm  = (heightCm < 0) ? 0xFFFF : (uint16_t)lroundf(heightCm * 10);
  pkt.volumeL  = (volL < 0) ? 0xFFFFFFFFUL : (uint32_t)lroundf(volL);

  bool due = txNow || (millis() - lastTx >= (unsigned long)txEverySec * 1000UL);
  if (!radioOk) {
    txResult = "NO_RADIO";
  } else if (!txEnabled) {
    txResult = "OFF";
  } else if (due) {
    txState = sendPacket(pkt);
    txSeq++;
    txResult = (txState == RADIOLIB_ERR_NONE) ? "OK" : "ERR";
    lastTxResult = txResult;
    lastTx = millis();
    txNow = false;
    if (++sendsSinceName >= 10) nameDue = true;
  } else {
    txResult = "WAIT";
    // the name goes in its own message a few seconds after a reading
    if (nameDue && millis() - lastTx > 3000) {
      sendName();
      nameDue = false;
      sendsSinceName = 0;
    }
  }
  long txNextS = (!txEnabled || !radioOk) ? -1
               : (long)txEverySec - (long)((millis() - lastTx) / 1000UL);
  if (txNextS < 0 && txEnabled && radioOk) txNextS = 0;

  // ---- serial: human-readable line ----
  Serial.print("distance_cm=");
  if (distanceCm < 0) Serial.print("---"); else Serial.print(distanceCm, 1);
  Serial.print("  height_cm=");
  if (heightCm < 0) Serial.print("---"); else Serial.print(heightCm, 1);
  Serial.print("  level_pct=");
  if (levelPct < 0) Serial.print("---"); else Serial.print(levelPct, 1);
  Serial.print("  volume_l=");
  if (volL < 0) Serial.print("---"); else Serial.print(volL, 0);
  Serial.print("  temp_c=");
  if (tempOk) Serial.print(tempC, 1); else Serial.print("---");
  Serial.print("  batt_mv=");
  Serial.print(battMv);
  Serial.print("  lora_tx=");
  Serial.print(txResult);
  if (txState != 0) { Serial.print(" code="); Serial.print(txState); }
  Serial.println();

  // ---- serial: machine-readable line for the Windows tool ----
  // missing values are sent as null
  Serial.print("@R {\"seq\":");
  Serial.print(pkt.seq);
  Serial.print(",\"distance_cm\":");
  if (distanceCm < 0) Serial.print("null"); else Serial.print(distanceCm, 1);
  Serial.print(",\"height_cm\":");
  if (heightCm < 0) Serial.print("null"); else Serial.print(heightCm, 1);
  Serial.print(",\"level_pct\":");
  if (levelPct < 0) Serial.print("null"); else Serial.print(levelPct, 1);
  Serial.print(",\"volume_l\":");
  if (volL < 0) Serial.print("null"); else Serial.print(volL, 0);
  Serial.print(",\"capacity_l\":");
  Serial.print(capacityL(), 0);
  Serial.print(",\"temp_c\":");
  if (tempOk) Serial.print(tempC, 2); else Serial.print("null");
  Serial.print(",\"batt_mv\":");
  Serial.print(battMv);
  Serial.print(",\"ds18b20_count\":");
  Serial.print(ds18b20.getDeviceCount());
  Serial.print(",\"tx\":\"");
  Serial.print(txResult);
  Serial.print("\",\"tx_next_s\":");
  Serial.print(txNextS);
  Serial.print(",\"tx_last\":\"");
  Serial.print(lastTxResult);
  Serial.print("\",\"radio_mode\":\"");
  Serial.print(radioMode == MODE_E22 ? "E22" : "RAW");
  Serial.print("\",\"uptime_s\":");
  Serial.print(millis() / 1000);
  Serial.println("}");

  // ---- OLED ----
  display.clearDisplay();
  display.setCursor(0, 0);
  display.setTextSize(1);
  display.print("Watershed  node ");
  display.println(nodeId);
  display.drawLine(0, 10, 128, 10, SSD1306_WHITE);

  display.setCursor(0, 14);
  display.print("Level: ");
  if (levelPct < 0) display.println("no echo");
  else { display.print(levelPct, 0); display.println(" %"); }

  display.setCursor(0, 25);
  display.print("Vol:   ");
  if (volL < 0) display.println("---");
  else { display.print(volL, 0); display.println(" L"); }

  display.setCursor(0, 36);
  display.print("Temp:  ");
  if (tempOk) { display.print(tempC, 1); display.println(" C"); }
  else display.println("no sensor");

  display.setCursor(0, 47);
  display.print("Supply ");
  display.print(battMv / 1000.0, 2);
  display.print("V  TX ");
  if (strcmp(txResult, "WAIT") == 0) { display.print(txNextS); display.println("s"); }
  else display.println(txResult);

  display.setCursor(0, 56);
  display.print("h ");
  if (heightCm < 0) display.print("---"); else display.print(heightCm, 0);
  display.print("cm  ");
  display.print(shapeName(tankShape));

  display.display();
}
