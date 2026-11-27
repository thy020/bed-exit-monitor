#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include "HX711.h"
#include "dashboard.h"

// ==============================================
const char* AP_SSID = "BedMonitor";
const char* AP_PASSWORD = "12345678";
const int AP_CHANNEL = 6; // 1, 6, 11 (depends on n.o devices)
const char* HOSTNAME = "bedmonitor";

//                          FL  FR  BL  BR
const uint8_t DT_PINS[4] = { 18, 4, 23, 21 }; 
const uint8_t SCK_PINS[4] = { 5, 15, 22, 19 };

const char* NAMES[4] = { "FL", "FR", "BL", "BR" };

const float SPAN_X_MM = 170.0;
const float SPAN_Y_MM = 270.0; 
const float PLATE_X_MM = 203.0;
const float PLATE_Y_MM = 294.0;

const int8_t SX[4] = { -1, +1, -1, +1 };
const int8_t SY[4] = { +1, +1, -1, -1 }; // x-, y-sign at corner

const float EMA_ALPHA = 0.35; // per-cell smoothing 0..1 (lower = smoother/slower)
const float ZERO_BAND_G = 1.0;  // |total| below this shows as 0
const float COP_MIN_G = 20.0; // min load to start positioning
const int TARE_SAMPLES = 20;
const int CAL_SAMPLES = 20;
const uint32_t PRINT_INTERVAL_MS = 500;

// ======================= DETECTOR THRESHOLDS =======================
// Units: g, mm, s

// SETTLING
const float OCCUPANCY_THRESHOLD_G = 15.0f; // W above this = occupied
const unsigned long OCCUPANCY_DEBOUNCE_MS = 500;
const unsigned long OCCUPANCY_ENTRY_MS = 1000; // W must stay above threshold this long: EMPTY -> SETTLING
const float STABILITY_THRESHOLD = 15.0f; // SCoP, mm
const float LOAD_STABILITY_THRESHOLD = 5.0f; // W variance, g^2
const unsigned long SETTLING_DWELL_MS = 1000; // change back to: 3000
const int STABILITY_WINDOW_N = 20;  // samples for Eq. 21-24 (HX711 @10 Hz -> 2 s)

// WATCH (hysteresis: entry > exit), % of baseline-to-edge distance
const float MIN_EDGE_DIST = 20.0f;
const float WATCH_ENTRY_D_PCT = 40.0f; // initial: 25.0f
const float WATCH_EXIT_D_PCT = 12.0f;
const unsigned long WATCH_DEBOUNCE_MS = 1000;
const unsigned long SETTLE_DWELL_MS = 2000;

// WARNING
const float WARNING_DISPLACEMENT_PCT = 80.0f;  // % of edge_dist0 // initial: 40.0f
const unsigned long WARNING_DEBOUNCE_MS = 1500;

// FAULT
const unsigned long CHANNEL_TIMEOUT_MS = 500;   // 10 readings per 1 sec (1 every 100ms)
const long HX711_MAX = 8388607, HX711_MIN = -8388608;   // 24-bit
const uint8_t STUCK_LOW_SAMPLES = 3;   // consecutive reads with DT still LOW afterwards = channel dead

//  LEDS
const uint8_t LED_RED_PIN = 25, LED_YELLOW_PIN = 26, LED_GREEN_PIN = 27;
const unsigned long SETTLING_STEP_MS = 250;  // "loading" animation: off -> G -> G+Y -> G+Y+R, one step each


// ======================= TYPES / STATE =======================
enum SystemState { STATE_EMPTY,
                   STATE_SETTLING,
                   STATE_SAFE,
                   STATE_WATCH,
                   STATE_WARNING,
                   STATE_ALARM,
                   STATE_FAULT };
const char* STATE_NAMES[] = { "EMPTY", "SETTLING", "SAFE", "WATCH", "WARNING", "ALARM", "FAULT" };

struct Baseline {
  float x0, y0, W0, edge_dist0;
  bool valid;
};

struct Features {
  float d, d_pct, SCoP;
};

// Which conditions are currently true (shown on the dashboard as "reasons")
struct Conditions {
  bool watch, settle, warning, recover;
};

HX711 hx[4];
Preferences prefs;
WebServer server(80);

// --- calibration (LC.ino)
long offsetRaw[4] = { 0, 0, 0, 0 };
double gainGpc[4] = { 1.0 / 700, 1.0 / 700, 1.0 / 700, 1.0 / 700 };
bool calibrated = false;
double filtG[4] = { 0, 0, 0, 0 };
long lastRaw[4] = { 0, 0, 0, 0 };
bool showRaw = false, verbose = true, csvLog = false;
bool paused = false;  // 'p': stop the periodic status/CSV lines (commands still reply)
String lineBuf;

// --- live measurement
float W = 0, copX = 0, copY = 0;
bool copValid = false;

// --- detector
SystemState currentState = STATE_EMPTY;
unsigned long stateSince_ms = 0;
Baseline baseline = { 0, 0, 0, 0, false };
Features feat = {};
Conditions cond = {};
String faultReason = "";

float x_window[STABILITY_WINDOW_N], y_window[STABILITY_WINDOW_N], W_window[STABILITY_WINDOW_N];
int window_index = 0, window_count = 0;

unsigned long empty_since_ms = 0;
unsigned long occupied_since_ms = 0;
unsigned long settling_stable_since_ms = 0;
unsigned long watch_condition_since_ms = 0;
unsigned long warning_condition_since_ms = 0;
unsigned long settle_condition_since_ms = 0;
unsigned long last_sample_ms = 0;

// ================================================================ HX711 I/O
bool readAllRaw(long out[4], uint32_t timeoutMs = 400) {
  for (int i = 0; i < 4; i++) {
    if (!hx[i].wait_ready_timeout(timeoutMs)) {
      Serial.printf("!! HX711 %s not responding (check DT=%d SCK=%d, power)\n",
                    NAMES[i], DT_PINS[i], SCK_PINS[i]);
      return false;
    }
    out[i] = hx[i].read();
  }
  return true;
}

bool readAllAvg(double out[4], int n) {
  double sum[4] = { 0, 0, 0, 0 };
  long r[4];
  for (int k = 0; k < n; k++) {
    if (!readAllRaw(r)) return false;
    for (int i = 0; i < 4; i++) sum[i] += r[i];
  }
  for (int i = 0; i < 4; i++) out[i] = sum[i] / n;
  return true;
}

bool allReady() {
  for (int i = 0; i < 4; i++)
    if (!hx[i].is_ready()) return false;
  return true;
}

// ================================================================ storage
void saveCal() {
  prefs.begin("plate", false);
  for (int i = 0; i < 4; i++) prefs.putDouble(("g" + String(i)).c_str(), gainGpc[i]);
  prefs.putBool("cal", calibrated);
  prefs.end();
  Serial.println("Calibration saved to flash.");
}

void loadCal() {
  prefs.begin("plate", true);
  calibrated = prefs.getBool("cal", false);
  if (calibrated)
    for (int i = 0; i < 4; i++) gainGpc[i] = prefs.getDouble(("g" + String(i)).c_str(), gainGpc[i]);
  prefs.end();
}

// ================================================================ serial helpers
String waitLine() {  // blocking: wait for user to press Send/ENTER
  while (Serial.available()) Serial.read();
  String s;
  while (true) {
    while (Serial.available()) {
      char c = Serial.read();
      if (c == '\n' || c == '\r') {
        delay(20);
        while (Serial.available()) Serial.read();
        s.trim();
        return s;
      }
      s += c;
    }
    delay(5);
  }
}

bool askEnter(const char* msg) {  // returns false if user typed 'x' to abort
  Serial.printf("\n>> %s\n   (press ENTER when ready, or type x + ENTER to abort)\n", msg);
  String s = waitLine();
  if (s.equalsIgnoreCase("x")) {
    Serial.println("Aborted.");
    return false;
  }
  return true;
}

// ================================================================ tare / calibration (LC.ino)
bool tare() {
  Serial.println("Taring... keep plate empty and still.");
  double avg[4];
  if (!readAllAvg(avg, TARE_SAMPLES)) return false;
  for (int i = 0; i < 4; i++) {
    offsetRaw[i] = lround(avg[i]);
    filtG[i] = 0;
  }
  Serial.printf("Tare done. Offsets: FL %ld  FR %ld  BL %ld  BR %ld\n",
                offsetRaw[0], offsetRaw[1], offsetRaw[2], offsetRaw[3]);
  return true;
}

// Solve 4x4 linear system A x = b (Gaussian elimination, partial pivoting)
bool solve4(double A[4][4], double b[4], double x[4]) {
  double maxDiag = 0;
  for (int i = 0; i < 4; i++) maxDiag = max(maxDiag, fabs(A[i][i]));
  if (maxDiag == 0) return false;
  for (int c = 0; c < 4; c++) {
    int p = c;
    for (int r = c + 1; r < 4; r++)
      if (fabs(A[r][c]) > fabs(A[p][c])) p = r;
    if (fabs(A[p][c]) < 1e-9 * maxDiag) return false;
    if (p != c) {
      for (int k = 0; k < 4; k++) {
        double t = A[c][k];
        A[c][k] = A[p][k];
        A[p][k] = t;
      }
      double t = b[c];
      b[c] = b[p];
      b[p] = t;
    }
    for (int r = c + 1; r < 4; r++) {
      double f = A[r][c] / A[c][c];
      for (int k = c; k < 4; k++) A[r][k] -= f * A[c][k];
      b[r] -= f * b[c];
    }
  }
  for (int r = 3; r >= 0; r--) {
    double s = b[r];
    for (int k = r + 1; k < 4; k++) s -= A[r][k] * x[k];
    x[r] = s / A[r][r];
  }
  return true;
}

// Full calibration: known weight at 5 positions -> individual gain per load cell.
void calibrateFull(float Wcal) {
  const int NP = 5;
  const char* where[NP] = { "in the CENTRE of the plate",
                            "near the FL corner (directly above / just inside the FL cell)",
                            "near the FR corner",
                            "near the BL corner",
                            "near the BR corner" };
  double d[NP][4];

  Serial.printf("\n=== FULL CALIBRATION with %.1f g ===\n", Wcal);
  Serial.println("(dashboard is paused while calibrating)");
  if (!askEnter("Remove EVERYTHING from the plate.")) return;
  if (!tare()) return;

  for (int p = 0; p < NP; p++) {
    char msg[120];
    snprintf(msg, sizeof msg, "Step %d/%d: place the %.0f g weight %s", p + 1, NP, Wcal, where[p]);
    if (!askEnter(msg)) return;
    delay(1500);
    double avg[4];
    if (!readAllAvg(avg, CAL_SAMPLES)) return;
    for (int i = 0; i < 4; i++) d[p][i] = avg[i] - offsetRaw[i];
    Serial.printf("   deltas: FL %.0f  FR %.0f  BL %.0f  BR %.0f\n", d[p][0], d[p][1], d[p][2], d[p][3]);
  }

  double A[4][4] = { { 0 } }, b[4] = { 0 }, g[4];
  for (int p = 0; p < NP; p++)
    for (int i = 0; i < 4; i++) {
      b[i] += d[p][i] * Wcal;
      for (int j = 0; j < 4; j++) A[i][j] += d[p][i] * d[p][j];
    }

  if (!solve4(A, b, g)) {
    Serial.println("!! Could not solve (positions too similar, or a cell reads ~0).");
    Serial.println("   Falling back to one common gain from the CENTRE reading.");
    double s = d[0][0] + d[0][1] + d[0][2] + d[0][3];
    if (fabs(s) < 100) {
      Serial.println("!! Centre delta ~0 - check wiring. Calibration NOT changed.");
      return;
    }
    for (int i = 0; i < 4; i++) g[i] = Wcal / s;
  }

  for (int i = 0; i < 4; i++) gainGpc[i] = g[i];
  calibrated = true;

  Serial.println("\nResult (grams per count):");
  for (int i = 0; i < 4; i++)
    Serial.printf("   %s: %.8f  (%s%.0f counts/g)%s\n", NAMES[i], g[i], g[i] < 0 ? "-" : "",
                  fabs(1.0 / g[i]), g[i] < 0 ? "  <- reversed wiring, compensated" : "");
  Serial.println("Check (what each position now reads):");
  for (int p = 0; p < NP; p++) {
    double s = 0;
    for (int i = 0; i < 4; i++) s += g[i] * d[p][i];
    Serial.printf("   pos %d: %.2f g  (error %+.2f g)\n", p + 1, s, s - Wcal);
  }
  saveCal();
  Serial.println("Remove the weight and send 't' to tare.");
}

// Quick calibration: one weight in the centre, one common gain for all cells.
void calibrateQuick(float Wcal) {
  Serial.printf("\n=== QUICK CALIBRATION with %.1f g ===\n", Wcal);
  if (!askEnter("Remove EVERYTHING from the plate.")) return;
  if (!tare()) return;
  if (!askEnter("Place the weight in the CENTRE of the plate.")) return;
  delay(1500);
  double avg[4];
  if (!readAllAvg(avg, CAL_SAMPLES)) return;
  double s = 0;
  for (int i = 0; i < 4; i++) s += avg[i] - offsetRaw[i];
  if (fabs(s) < 100) {
    Serial.println("!! Delta ~0 - check wiring. Calibration NOT changed.");
    return;
  }
  for (int i = 0; i < 4; i++) gainGpc[i] = Wcal / s;
  calibrated = true;
  Serial.printf("Common gain: %.8f g/count\n", Wcal / s);
  Serial.println("NOTE: if cells have MIXED polarity (some deltas +, some -), quick cal is wrong - use 'c'.");
  saveCal();
}

// Reads one gain as a decimal ("0.00142") or a fraction ("1/700") and advances p past it.
bool parseGain(const char*& p, double& out) {
  char* end;
  double v = strtod(p, &end);
  if (end == p) return false;
  p = end;
  const char* q = p;
  while (*q == ' ' || *q == '\t') q++;
  if (*q == '/') {
    p = q + 1;
    double den = strtod(p, &end);
    if (end == p || den == 0) return false;
    v /= den;
    p = end;
  }
  if (*p != '\0' && *p != ' ' && *p != '\t') return false;  // junk right after the number
  out = v;
  return v != 0;
}

bool onlySpaces(const char* p) {
  while (*p == ' ' || *p == '\t') p++;
  return *p == '\0';
}

// Manual gain entry: "FL 0.00142" / "FL 1/700" (one cell) or four values in FL FR BL BR order.
void setGainManual(String args) {
  args.trim();
  const char* p = args.c_str();

  for (int i = 0; i < 4; i++) {
    if (strncasecmp(p, NAMES[i], 2) == 0 && (p[2] == ' ' || p[2] == '\t')) {
      double g;
      p += 2;
      if (!parseGain(p, g) || !onlySpaces(p)) {
        Serial.println("Usage: g FL 0.00142   or   g FL 1/700");
        return;
      }
      gainGpc[i] = g;
      calibrated = true;
      Serial.printf("%s gain set to %.8f g/count\n", NAMES[i], g);
      saveCal();
      return;
    }
  }

  double g[4];
  bool ok = true;
  for (int i = 0; i < 4 && ok; i++) ok = parseGain(p, g[i]);
  if (!ok || !onlySpaces(p)) {
    Serial.println("Usage: g <FL> <FR> <BL> <BR>   or   g <name> <gain>, e.g. g FL 0.00142 / g FL 1/700");
    return;
  }
  for (int i = 0; i < 4; i++) gainGpc[i] = g[i];
  calibrated = true;
  Serial.printf("Gains set: FL %.8f  FR %.8f  BL %.8f  BR %.8f g/count\n", g[0], g[1], g[2], g[3]);
  saveCal();
}

// ================================================================ detector helpers
void resetTimers() {
  settling_stable_since_ms = watch_condition_since_ms = warning_condition_since_ms = 0;
  settle_condition_since_ms = 0;
}

void resetWindows() {
  window_index = window_count = 0;
}

void setState(SystemState s) {
  if (s == currentState) return;
  Serial.printf("[state] %s -> %s\n", STATE_NAMES[currentState], STATE_NAMES[s]);
  currentState = s;
  stateSince_ms = millis();
  resetTimers();
}

// Start over: forget the baseline and wait for the occupant to settle again.
void resetDetector() {
  baseline.valid = false;
  resetWindows();
  feat = Features{};
  cond = Conditions{};
  SystemState next = W > OCCUPANCY_THRESHOLD_G ? STATE_SETTLING : STATE_EMPTY;
  Serial.printf("[state] %s -> %s (reset)\n", STATE_NAMES[currentState], STATE_NAMES[next]);
  currentState = next;
  stateSince_ms = millis();
  empty_since_ms = 0;
  resetTimers();
}

void pushWindow(float x, float y, float w) {
  x_window[window_index] = x;
  y_window[window_index] = y;
  W_window[window_index] = w;
  window_index = (window_index + 1) % STABILITY_WINDOW_N;
  if (window_count < STABILITY_WINDOW_N) window_count++;
}

float computeSCoP() {  // Eq. 21-24
  if (window_count < STABILITY_WINDOW_N) return 1e6f;
  float xbar = 0, ybar = 0;
  for (int i = 0; i < STABILITY_WINDOW_N; i++) {
    xbar += x_window[i];
    ybar += y_window[i];
  }
  xbar /= STABILITY_WINDOW_N;
  ybar /= STABILITY_WINDOW_N;
  float varx = 0, vary = 0;
  for (int i = 0; i < STABILITY_WINDOW_N; i++) {
    varx += sq(x_window[i] - xbar);
    vary += sq(y_window[i] - ybar);
  }
  return sqrt(varx / STABILITY_WINDOW_N + vary / STABILITY_WINDOW_N);
}

float computeWindowVariance() {
  if (window_count < STABILITY_WINDOW_N) return 1e6f;
  float mean = 0;
  for (int i = 0; i < STABILITY_WINDOW_N; i++) mean += W_window[i];
  mean /= STABILITY_WINDOW_N;
  float var = 0;
  for (int i = 0; i < STABILITY_WINDOW_N; i++) var += sq(W_window[i] - mean);
  return var / STABILITY_WINDOW_N;
}

bool stabilityConditionMet() {
  return computeSCoP() < STABILITY_THRESHOLD
         && computeWindowVariance() < LOAD_STABILITY_THRESHOLD;
}

void establishBaseline() {  // Eq. 8-10, 25-27
  float xs = 0, ys = 0, ws = 0;
  for (int i = 0; i < STABILITY_WINDOW_N; i++) {
    xs += x_window[i];
    ys += y_window[i];
    ws += W_window[i];
  }
  baseline.x0 = xs / STABILITY_WINDOW_N;
  baseline.y0 = ys / STABILITY_WINDOW_N;
  baseline.W0 = ws / STABILITY_WINDOW_N;
  float dx_edge0 = SPAN_X_MM / 2.0f - fabs(baseline.x0);
  float dy_edge0 = SPAN_Y_MM / 2.0f - fabs(baseline.y0);
  baseline.edge_dist0 = max(min(dx_edge0, dy_edge0), MIN_EDGE_DIST);
  baseline.valid = true;
  Serial.printf("[baseline] x0 %.1f  y0 %.1f  W0 %.1f g  edge %.1f mm\n",
                baseline.x0, baseline.y0, baseline.W0, baseline.edge_dist0);
}

Features computeFeatures() {
  Features f{};
  f.d = sqrt(sq(copX - baseline.x0) + sq(copY - baseline.y0));  // Eq. 11
  f.d_pct = 100.0f * f.d / baseline.edge_dist0;
  f.SCoP = computeSCoP();
  return f;
}

// Debounce helper: true once `c` has held continuously for `ms`.
bool held(bool c, unsigned long& since, unsigned long now_ms, unsigned long ms) {
  if (!c) {
    since = 0;
    return false;
  }
  if (since == 0) since = now_ms;
  return now_ms - since >= ms;
}

SystemState evaluateTransitions(SystemState state, const Features& f, unsigned long now_ms) {
  cond = Conditions{};
  // Evaluate all conditions every sample so the dashboard can show them.
  cond.watch = f.d_pct > WATCH_ENTRY_D_PCT;
  cond.settle = f.d_pct < WATCH_EXIT_D_PCT;
  cond.warning = f.d_pct > WARNING_DISPLACEMENT_PCT;
  cond.recover = f.d_pct < WATCH_EXIT_D_PCT;

  switch (state) {
    case STATE_SAFE:
      if (held(cond.watch, watch_condition_since_ms, now_ms, WATCH_DEBOUNCE_MS)) return STATE_WATCH;
      return STATE_SAFE;

    case STATE_WATCH:
      if (held(cond.settle, settle_condition_since_ms, now_ms, SETTLE_DWELL_MS)) return STATE_SAFE;
      if (held(cond.warning, warning_condition_since_ms, now_ms, WARNING_DEBOUNCE_MS)) return STATE_WARNING;
      return STATE_WATCH;

    case STATE_WARNING:
      if (held(cond.recover, settle_condition_since_ms, now_ms, SETTLE_DWELL_MS)) return STATE_WATCH;
      return STATE_WARNING;  // ALARM is entered only by leaving the bed (see detectorStep)

    case STATE_ALARM:  // latched until acknowledged from the dashboard (or Serial 'a')
    default:
      return state;
  }
}

// One detector step per new set of HX711 readings.
void detectorStep(unsigned long now_ms) {
  if (currentState == STATE_FAULT) resetDetector();  // readings are back: start over

  // EMPTY handling
  if (W <= OCCUPANCY_THRESHOLD_G) {
    occupied_since_ms = 0;
    if (currentState == STATE_ALARM) return;  // stays latched
    if (empty_since_ms == 0) empty_since_ms = now_ms;
    if (now_ms - empty_since_ms >= OCCUPANCY_DEBOUNCE_MS && currentState != STATE_EMPTY) {
      // Leaving the bed while in WARNING counts as an exit -> ALARM
      // (otherwise the EMPTY debounce would beat the ALARM debounce and silently clear it).
      if (currentState == STATE_WARNING) {
        setState(STATE_ALARM);
        return;
      }
      baseline.valid = false;
      resetWindows();
      feat = Features{};
      cond = Conditions{};
      setState(STATE_EMPTY);
    }
    return;
  }
  empty_since_ms = 0;

  pushWindow(copX, copY, W);

  if (currentState == STATE_EMPTY) {
    if (!held(true, occupied_since_ms, now_ms, OCCUPANCY_ENTRY_MS)) return;
    setState(STATE_SETTLING);
  }

  if (currentState == STATE_SETTLING) {
    if (held(stabilityConditionMet(), settling_stable_since_ms, now_ms, SETTLING_DWELL_MS)) {
      establishBaseline();
      setState(STATE_SAFE);
    }
  }

  if (baseline.valid) {
    feat = computeFeatures();
    setState(evaluateTransitions(currentState, feat, now_ms));
  }
}

// ================================================================ measurement
// Returns false (and sets faultReason) if a channel is saturated.
bool processReading(const long raw[4]) {
  for (int i = 0; i < 4; i++) {
    if (raw[i] >= HX711_MAX || raw[i] <= HX711_MIN) {
      faultReason = String("HX711 ") + NAMES[i] + " saturated";
      return false;
    }
  }
  double total = 0;
  for (int i = 0; i < 4; i++) {
    double g = (raw[i] - offsetRaw[i]) * gainGpc[i];
    filtG[i] += EMA_ALPHA * (g - filtG[i]);
    total += filtG[i];
  }
  W = fabs(total) < ZERO_BAND_G ? 0 : total;

  copValid = total > COP_MIN_G;
  if (copValid) {
    double sx = 0, sy = 0;
    for (int i = 0; i < 4; i++) {
      sx += SX[i] * filtG[i];
      sy += SY[i] * filtG[i];
    }
    copX = (SPAN_X_MM / 2.0) * sx / total;
    copY = (SPAN_Y_MM / 2.0) * sy / total;
  }
  return true;
}

void enterFault(const String& why) {
  faultReason = why;
  if (currentState != STATE_FAULT) {
    Serial.println("!! FAULT: " + why);
    setState(STATE_FAULT);
  }
}

// ================================================================ web server
void handleData() {
  char buf[900];
  unsigned long now = millis();
  snprintf(buf, sizeof buf,
           "{\"t\":%lu,\"state\":\"%s\",\"inState\":%lu,\"fault\":\"%s\",\"cal\":%s,"
           "\"W\":%.1f,\"F\":[%.1f,%.1f,%.1f,%.1f],\"cop\":%s,\"x\":%.1f,\"y\":%.1f,"
           "\"bl\":{\"valid\":%s,\"x0\":%.1f,\"y0\":%.1f,\"W0\":%.1f,\"edge\":%.1f},"
           "\"f\":{\"d\":%.1f,\"d_pct\":%.1f,\"SCoP\":%.1f},"
           "\"c\":{\"watch\":%d,\"settle\":%d,\"warning\":%d,\"recover\":%d}}",
           now, STATE_NAMES[currentState], now - stateSince_ms, faultReason.c_str(), calibrated ? "true" : "false",
           W, filtG[0], filtG[1], filtG[2], filtG[3], copValid ? "true" : "false", copX, copY,
           baseline.valid ? "true" : "false", baseline.x0, baseline.y0, baseline.W0, baseline.edge_dist0,
           feat.d, feat.d_pct, min(feat.SCoP, 99999.0f),
           cond.watch, cond.settle, cond.warning, cond.recover);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", buf);
}

void handleConfig() {
  char buf[700];
  snprintf(buf, sizeof buf,
           "{\"plateX\":%.1f,\"plateY\":%.1f,\"spanX\":%.1f,\"spanY\":%.1f,\"names\":[\"FL\",\"FR\",\"BL\",\"BR\"],"
           "\"occW\":%.1f,\"watchEntryPct\":%.1f,\"watchExitPct\":%.1f,\"warnPct\":%.1f}",
           PLATE_X_MM, PLATE_Y_MM, SPAN_X_MM, SPAN_Y_MM,
           OCCUPANCY_THRESHOLD_G, WATCH_ENTRY_D_PCT, WATCH_EXIT_D_PCT, WARNING_DISPLACEMENT_PCT);
  server.send(200, "application/json", buf);
}

void handleAck() {
  Serial.println("[dashboard] acknowledge / reset");
  resetDetector();
  server.send(200, "text/plain", "ok");
}

void handleTare() {
  Serial.println("[dashboard] tare");
  bool ok = tare();
  resetDetector();
  server.send(ok ? 200 : 500, "text/plain", ok ? "ok" : "tare failed");
}

void setupWeb() {
  server.on("/", HTTP_GET, []() {
    server.send_P(200, "text/html", DASHBOARD_HTML);
  });
  server.on("/data", HTTP_GET, handleData);
  server.on("/config", HTTP_GET, handleConfig);
  server.on("/ack", HTTP_POST, handleAck);
  server.on("/tare", HTTP_POST, handleTare);
  server.onNotFound([]() {
    server.send(404, "text/plain", "not found");
  });
  server.begin();
}

void setupWiFi() {
  WiFi.mode(WIFI_AP);
  if (WiFi.softAP(AP_SSID, AP_PASSWORD, AP_CHANNEL)) {
    Serial.printf("WiFi network \"%s\" created (password \"%s\").\n", AP_SSID, AP_PASSWORD);
    Serial.printf("Connect to it, then open: http://%s/\n", WiFi.softAPIP().toString().c_str());
  } else {
    Serial.println("!! Could not start access point (password must be >= 8 chars, or \"\").");
  }
  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);
}

// serial UI
void printHelp() {
  Serial.println(F(
    "\nCommands (send with Newline):\n"
    "  t      tare (zero) - plate must be empty\n"
    "  c 600  FULL calibration with a 600 g weight (recommended, 5 placements)\n"
    "  q 600  QUICK calibration, weight in centre only\n"
    "  g ...  set gains manually (g/count): g FL 0.00142 / g FL 1/700  or  g <FL> <FR> <BL> <BR>\n"
    "  a      acknowledge alarm / reset detector (same as dashboard button)\n"
    "  i.     show WiFi status + dashboard address\n"
    "  r.     toggle raw counts output (use for wiring checks)\n"
    "  v.     toggle per-corner values\n"
    "  l.     toggle CSV log of every sample (for test data / plots)\n"
    "  p.     pause / resume the periodic output (status + CSV)\n"
    "  s.     show settings / calibration\n"
    "  z.     erase calibration\n"
    "  h.     this help"));
}

void printSettings() {
  Serial.printf("\nCalibrated: %s\n", calibrated ? "YES" : "NO (placeholder gains!)");
  for (int i = 0; i < 4; i++)
    Serial.printf("  %s  DT=%2d SCK=%2d  offset=%9ld  gain=%.8f g/count\n",
                  NAMES[i], DT_PINS[i], SCK_PINS[i], offsetRaw[i], gainGpc[i]);
  Serial.printf("  Span X=%.0f mm  Y=%.0f mm   Plate %.0f x %.0f mm\n", SPAN_X_MM, SPAN_Y_MM, PLATE_X_MM, PLATE_Y_MM);
}

void printWiFi() {
  Serial.printf("Access point \"%s\" (password \"%s\"), %d device(s) connected.\n",
                AP_SSID, AP_PASSWORD, WiFi.softAPgetStationNum());
  Serial.printf("Dashboard: http://%s/\n", WiFi.softAPIP().toString().c_str());
}

void handleCommand(String cmd) {
  cmd.trim();
  if (cmd.length() == 0) return;
  char c = tolower(cmd[0]);
  float arg = cmd.substring(1).toFloat();
  switch (c) {
    case 't':
      tare();
      resetDetector();
      break;
    case 'c':
      if (arg > 0) calibrateFull(arg);
      else Serial.println("Usage: c <grams>, e.g. c 600");
      resetDetector();
      break;
    case 'q':
      if (arg > 0) calibrateQuick(arg);
      else Serial.println("Usage: q <grams>, e.g. q 600");
      resetDetector();
      break;
    case 'g':
      setGainManual(cmd.substring(1));
      resetDetector();
      break;
    case 'a': resetDetector(); break;
    case 'i': printWiFi(); break;
    case 'r':
      showRaw = !showRaw;
      Serial.printf("Raw: %s\n", showRaw ? "ON" : "OFF");
      break;
    case 'v': verbose = !verbose; break;
    case 'p':
      paused = !paused;
      Serial.printf("Output: %s\n", paused ? "PAUSED ('p' to resume)" : "RESUMED");
      break;
    case 'l':
      csvLog = !csvLog;
      if (csvLog) Serial.println("CSV,t_ms,state,W,FL,FR,BL,BR,x,y,x0,y0,edge0,d_pct,SCoP,varW");
      else Serial.println("CSV log OFF");
      break;
    case 's': printSettings(); break;
    case 'z':
      calibrated = false;
      for (int i = 0; i < 4; i++) gainGpc[i] = 1.0 / 700;
      saveCal();
      break;
    case 'h':
    case '?': printHelp(); break;
    default: Serial.println("Unknown command, 'h' for help.");
  }
}

void printStatus() {
  if (showRaw) {
    Serial.printf("RAW  FL %9ld  FR %9ld  BL %9ld  BR %9ld\n", lastRaw[0], lastRaw[1], lastRaw[2], lastRaw[3]);
    return;
  }
  Serial.printf("[%-8s] W %8.1f g", STATE_NAMES[currentState], W);
  if (verbose) Serial.printf("  | FL %7.1f FR %7.1f BL %7.1f BR %7.1f", filtG[0], filtG[1], filtG[2], filtG[3]);
  if (copValid) Serial.printf("  | X %+6.1f mm  Y %+6.1f mm", copX, copY);
  if (baseline.valid) Serial.printf("  | d %5.1f%%", feat.d_pct);
  if (!calibrated) Serial.print("  (UNCALIBRATED)");
  Serial.println();
}

// ================================================================ LEDs
void setupIndicators() {
  pinMode(LED_RED_PIN, OUTPUT);
  pinMode(LED_YELLOW_PIN, OUTPUT);
  pinMode(LED_GREEN_PIN, OUTPUT);
}

void setLeds(bool red, bool yellow, bool green) {
  digitalWrite(LED_RED_PIN, red);
  digitalWrite(LED_YELLOW_PIN, yellow);
  digitalWrite(LED_GREEN_PIN, green);
}

// Called every loop: outputs follow currentState, so leaving a state switches its LED off at once.
void updateIndicators() {
  unsigned long t = millis() - stateSince_ms;
  switch (currentState) {
    case STATE_EMPTY:
    case STATE_SAFE: setLeds(false, false, true); break;
    case STATE_SETTLING: {
      int step = (t / SETTLING_STEP_MS) % 4;
      setLeds(step >= 3, step >= 2, step >= 1);
      break;
    }
    case STATE_WATCH: setLeds(false, true, false); break;
    case STATE_WARNING:
    case STATE_ALARM:
    case STATE_FAULT:
    default: setLeds(true, false, false); break;
  }
}

// ================================================================ setup / loop
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n=== ESP32 bed-exit monitor ===");
  setupIndicators();

  for (int i = 0; i < 4; i++) {
    hx[i].begin(DT_PINS[i], SCK_PINS[i], 128);
    // Library leaves DT floating on ESP32; an unplugged board would then read LOW = "ready" forever.
    // With a pull-up, a disconnected DT reads HIGH = never ready -> CHANNEL_TIMEOUT_MS fault.
    pinMode(DT_PINS[i], INPUT_PULLUP);
  }
  loadCal();
  delay(500);  // HX711 warm-up

  if (!tare()) Serial.println("!! Tare failed - fix wiring, then send 't'.");
  if (!calibrated) Serial.println("!! NOT CALIBRATED - readings are rough guesses. Run 'c <grams>'.");

  setupWiFi();
  setupWeb();
  printHelp();
  stateSince_ms = last_sample_ms = millis();
}

void loop() {
  server.handleClient();

  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\n' || ch == '\r') {
      handleCommand(lineBuf);
      lineBuf = "";
    } else lineBuf += ch;
  }

  updateIndicators();  // before the early return below, so the animation keeps running between samples

  unsigned long now_ms = millis();

  // Non-blocking: only read when all four HX711s have a new conversion,
  // so the web server stays responsive in between.
  if (!allReady()) {
    if (now_ms - last_sample_ms > CHANNEL_TIMEOUT_MS) {
      for (int i = 0; i < 4; i++)
        if (!hx[i].is_ready()) {
          enterFault(String("no data from HX711 ") + NAMES[i] + " (check wiring/power)");
          break;
        }
    }
    return;
  }

  long raw[4];
  for (int i = 0; i < 4; i++) raw[i] = lastRaw[i] = hx[i].read();
  last_sample_ms = now_ms;

  // A real HX711 drives DT HIGH right after a read until its next conversion.
  // DT still LOW means nothing is driving it (board unpowered / DT shorted to GND).
  static uint8_t stuckLow[4] = { 0, 0, 0, 0 };
  int deadCh = -1;
  for (int i = 0; i < 4; i++) {
    stuckLow[i] = hx[i].is_ready() ? min(stuckLow[i] + 1, 255) : 0;
    if (stuckLow[i] >= STUCK_LOW_SAMPLES && deadCh < 0) deadCh = i;
  }

  if (deadCh >= 0) enterFault(String("HX711 ") + NAMES[deadCh] + " not responding (check wiring/power)");
  else if (!processReading(raw)) enterFault(faultReason);
  else {
    faultReason = "";
    detectorStep(now_ms);
  }

  if (csvLog && !paused) {
    Serial.printf("CSV,%lu,%s,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.2f,%.2f\n",
                  now_ms, STATE_NAMES[currentState], W, filtG[0], filtG[1], filtG[2], filtG[3],
                  copX, copY, baseline.x0, baseline.y0, baseline.edge_dist0,
                  feat.d_pct, computeSCoP(), computeWindowVariance());
  }

  static uint32_t lastPrint = 0;
  if (!paused && now_ms - lastPrint >= PRINT_INTERVAL_MS) {
    lastPrint = now_ms;
    printStatus();
  }
}
