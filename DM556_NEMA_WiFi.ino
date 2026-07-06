/*
 * ============================================================================
 *  Bipolar Stepper (ISL MOT-I-81618, NEMA 34) + DM556 + Arduino UNO R4 WiFi
 *  WiFi WEB CONTROL, STEP/DIR, with ACCEL/DECEL RAMP  (smoother + faster).
 * ============================================================================
 *
 *  What changed vs the first version:
 *   - Trapezoidal acceleration/deceleration (no more hard jump to speed = quieter,
 *     no missed steps, can reach a much higher top RPM).
 *   - Phase-accumulator stepping in the timer ISR (smooth, no rate quantization).
 *   - Smooth start/stop and smooth direction reversal.
 *
 *  ----------------------------------------------------------------------------
 *  WIRING  (Arduino UNO R4 WiFi -> DM556)   [5V, common-cathode]
 *    D3 (STEP) -> PUL+        D4 (DIR) -> DIR+
 *    GND       -> PUL- and DIR-        (ENA+ / ENA- left EMPTY = always enabled)
 *
 *  DM556 -> MOTOR (colors per datasheet):
 *    A+ -> RED   A- -> WHITE   |   B+ -> YELLOW   B- -> GREEN
 *  DM556 -> POWER:  +V -> 36..48V   GND -> supply 0V   (opto-isolated: keep
 *                   Arduino GND separate from supply 0V)
 *
 *  DM556 DIP (this motor): current ~3.2A (SW1 off,SW2 off,SW3 on), SW4 off,
 *    microstep 3200 pulses/rev = 1/16  (SW5 on,SW6 on,SW7 off,SW8 on)
 *    -> keep STEPS_PER_REV = 3200 below to match.
 *
 *  NOTE: this local copy holds real WiFi credentials -- strip before sharing.
 * ============================================================================
 */

#include <WiFiS3.h>
#include "FspTimer.h"

// ============================ USER SETTINGS =================================
const char* WIFI_SSID = "YOUR_WIFI_NAME";
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";

const uint8_t STEP_PIN = 3, DIR_PIN = 4, ENA_PIN = 5;   // ENA optional

const long  FULL_STEPS_PER_REV = 200;      // 1.8 deg motor
const int   MICROSTEP          = 16;       // match DM556 DIP
const long  STEPS_PER_REV      = FULL_STEPS_PER_REV * MICROSTEP;  // 3200

const float DEFAULT_RPM      = 60.0;
const float MAX_RPM          = 400.0;      // NEMA 34 practical-ish top (use 48V)
const float MIN_RPM          = 1.0;
const bool  INVERT_DIRECTION = false;

// Motion feel:
float       ACCEL_SPS2       = 8000.0;     // acceleration, steps/sec^2 (higher = snappier)
const float MIN_RUN_SPS      = 120.0;      // crawl floor so finite moves land on target

const uint32_t TICK_HZ = 25000;            // timer ISR rate (lower = less CPU vs WiFi)
// ===========================================================================

WiFiServer server(80);
FspTimer   stepTimer;
bool       timerRunning = false;

// -------- Motion state (shared with ISR -> volatile) --------
volatile long   currentPos   = 0;
volatile long   targetPos    = 0;
volatile bool   continuous   = false;
volatile int    contDir      = +1;
volatile int    runDir       = +1;         // direction currently moving in
volatile float  targetSPS    = 0.0f;       // commanded cruise speed (steps/sec)
volatile float  curSPS       = 0.0f;       // current (ramped) speed
volatile float  phaseAcc     = 0.0f;       // step phase accumulator
volatile bool   pulseHigh    = false;
volatile uint8_t dirPinState = 0xFF;

float           rpm          = DEFAULT_RPM;

// ---------------------------- Driver enable --------------------------------
void enableDriver()  { digitalWrite(ENA_PIN, LOW);  }   // (only matters if ENA wired)
void disableDriver() { digitalWrite(ENA_PIN, HIGH); }

void setRpm(float v) {
  if (v < MIN_RPM) v = MIN_RPM;
  if (v > MAX_RPM) v = MAX_RPM;
  rpm = v;
  targetSPS = (rpm * STEPS_PER_REV) / 60.0f;
}

// ------------------------------ TIMER ISR ----------------------------------
// Runs at TICK_HZ. Ramps speed with accel, emits STEP pulses via a phase
// accumulator. Handles smooth start/stop/decel and direction reversal.
void onTick(timer_callback_args_t * /*p*/) {
  if (pulseHigh) { digitalWrite(STEP_PIN, LOW); pulseHigh = false; }

  int   wantDir = runDir;
  float desired = 0.0f;
  bool  moving  = false;

  if (continuous) {
    wantDir = contDir; moving = true; desired = targetSPS;
  } else {
    long rem = targetPos - currentPos;
    if (rem != 0) {
      moving  = true;
      wantDir = (rem > 0) ? +1 : -1;
      long  remAbs   = (rem < 0) ? -rem : rem;
      float stopDist = (curSPS * curSPS) / (2.0f * ACCEL_SPS2);   // steps to stop
      desired = ((float)remAbs <= stopDist) ? 0.0f : targetSPS;   // start decel near end
    }
  }

  // Reverse only after braking to ~0
  bool reversing = (moving && wantDir != runDir && curSPS > 1.0f);
  if (reversing) desired = 0.0f;
  else if (curSPS <= 1.0f) runDir = wantDir;

  // Don't stall short of a finite target: keep a crawl floor while still moving
  if (moving && !reversing && desired < MIN_RUN_SPS) desired = MIN_RUN_SPS;

  // Ramp current speed toward desired
  float dv = ACCEL_SPS2 / (float)TICK_HZ;
  if      (curSPS < desired) { curSPS += dv; if (curSPS > desired) curSPS = desired; }
  else if (curSPS > desired) { curSPS -= dv; if (curSPS < desired) curSPS = desired; }

  if (curSPS <= 0.0f) { curSPS = 0.0f; phaseAcc = 0.0f; return; }

  // Set DIR; give it one tick to settle on a change
  int     phys = INVERT_DIRECTION ? -runDir : runDir;
  uint8_t want = (phys > 0) ? HIGH : LOW;
  if (want != dirPinState) { dirPinState = want; digitalWrite(DIR_PIN, want); phaseAcc = 0.0f; return; }

  // Emit a step when the accumulator rolls over
  phaseAcc += curSPS / (float)TICK_HZ;
  if (phaseAcc >= 1.0f) {
    phaseAcc -= 1.0f;
    digitalWrite(STEP_PIN, HIGH); pulseHigh = true;
    currentPos += runDir;
  }
}

bool startStepTimer() {
  uint8_t type;
  int8_t ch = FspTimer::get_available_timer(type);
  if (ch < 0) ch = FspTimer::get_available_timer(type, true);
  if (ch < 0) return false;
  FspTimer::force_use_of_pwm_reserved_timer();
  if (!stepTimer.begin(TIMER_MODE_PERIODIC, type, ch, (float)TICK_HZ, 0.0f, onTick)) return false;
  if (!stepTimer.setup_overflow_irq()) return false;
  if (!stepTimer.open())  return false;
  if (!stepTimer.start()) return false;
  return true;
}

// ---------------------------- Motion commands ------------------------------
void cmdRun(int dir)  { noInterrupts(); continuous = true; contDir = dir; interrupts(); }
void cmdStop() {                                   // smooth ramp-down to a stop
  noInterrupts();
  continuous = false;
  long sd = (long)((curSPS * curSPS) / (2.0f * ACCEL_SPS2)) + 1;   // decel distance
  targetPos = currentPos + (long)runDir * sd;
  interrupts();
}
void cmdZero() { noInterrupts(); currentPos = 0; targetPos = 0; interrupts(); }
void moveDegrees(float d) {
  long steps = lround((d / 360.0) * STEPS_PER_REV);
  if (steps == 0) return;
  noInterrupts(); continuous = false; targetPos = currentPos + steps; interrupts();
}
void setAccel(float a) { if (a < 200) a = 200; if (a > 60000) a = 60000; ACCEL_SPS2 = a; }

// ------------------------------ Status -------------------------------------
String modeStr() {
  if (curSPS > 1.0f) {
    if (continuous) return runDir > 0 ? "run cw" : "run ccw";
    return "moving";
  }
  return "idle";
}
String statusJson() {
  long pos = currentPos;
  float deg = (pos * 360.0) / STEPS_PER_REV;
  float rpmNow = (curSPS * 60.0f) / STEPS_PER_REV;
  String s = "{";
  s += "\"pos\":"    + String(pos)      + ",";
  s += "\"deg\":"    + String(deg, 2)   + ",";
  s += "\"rpm\":"    + String(rpm, 0)   + ",";
  s += "\"now\":"    + String(rpmNow,0) + ",";
  s += "\"mode\":\"" + modeStr()        + "\"}";
  return s;
}

// ------------------------------ Web page -----------------------------------
const char PAGE_HTML[] =
"<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
"<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
"<title>DM556 Stepper Control</title><style>"
"body{font-family:system-ui,Arial,sans-serif;background:#0f1220;color:#e8eaf0;"
"margin:0;padding:18px;max-width:520px;margin:auto;}"
"h1{font-size:1.15rem;text-align:center;}"
".card{background:#191d31;border-radius:14px;padding:16px;margin:12px 0;}"
"button{font-size:1rem;padding:14px;border:0;border-radius:12px;background:#2a2f4a;"
"color:#fff;cursor:pointer;}button:active{transform:scale(.97);}"
".row{display:flex;gap:10px;}.row>button{flex:1;}"
".stop{background:#c0392b;}.go{background:#2e7d54;}"
"input[type=number]{width:100%;padding:12px;border-radius:10px;border:1px solid #333;"
"background:#10131f;color:#fff;font-size:1rem;box-sizing:border-box;}"
"input[type=range]{width:100%;}"
".stat{font-family:monospace;font-size:.95rem;line-height:1.7;}"
"label{font-size:.85rem;color:#9aa0b5;}</style></head><body>"
"<h1>Bipolar Stepper &mdash; DM556 / UNO R4 WiFi</h1>"
"<div class=\"card\"><div class=\"row\">"
"<button onclick=\"cmd('runccw')\">&#9664; Run CCW</button>"
"<button class=\"stop\" onclick=\"cmd('stop')\">&#9632; STOP</button>"
"<button onclick=\"cmd('runcw')\">Run CW &#9654;</button></div></div>"
"<div class=\"card\"><label>Move by angle (degrees)</label>"
"<input id=\"ang\" type=\"number\" value=\"90\" step=\"1\">"
"<div class=\"row\" style=\"margin-top:10px;\">"
"<button class=\"go\" onclick=\"mv('ccw')\">&#9664; Go CCW</button>"
"<button class=\"go\" onclick=\"mv('cw')\">Go CW &#9654;</button></div>"
"<div class=\"row\" style=\"margin-top:10px;\">"
"<button onclick=\"jog('ccw',10)\">-10&deg;</button>"
"<button onclick=\"jog('cw',10)\">+10&deg;</button>"
"<button onclick=\"jog('ccw',90)\">-90&deg;</button>"
"<button onclick=\"jog('cw',90)\">+90&deg;</button></div></div>"
"<div class=\"card\"><label>Speed: <span id=\"rv\">60</span> RPM</label>"
"<input id=\"rpm\" type=\"range\" min=\"1\" max=\"400\" value=\"60\" oninput=\"srpm(this.value)\">"
"<label style=\"margin-top:10px;display:block;\">Acceleration: <span id=\"av\">8000</span> steps/s&sup2;</label>"
"<input id=\"acc\" type=\"range\" min=\"1000\" max=\"30000\" step=\"500\" value=\"8000\" oninput=\"sacc(this.value)\">"
"<div class=\"row\" style=\"margin-top:10px;\">"
"<button onclick=\"cmd('zero')\">Set Zero</button></div></div>"
"<div class=\"card stat\" id=\"stat\">connecting&hellip;</div>"
"<script>"
"var busy=false;"
"function api(q){busy=true;return fetch('/cmd?'+q).then(r=>r.json()).then(render).catch(()=>{}).finally(function(){busy=false;});}"
"function cmd(a){return api('a='+a);}"
"function mv(d){return api('a='+d+'&v='+(+document.getElementById('ang').value||0));}"
"function jog(d,v){return api('a='+d+'&v='+v);}"
"function srpm(v){document.getElementById('rv').textContent=v;return api('a=rpm&v='+v);}"
"function sacc(v){document.getElementById('av').textContent=v;return api('a=acc&v='+v);}"
"function render(s){document.getElementById('stat').innerHTML="
"'position: '+s.deg.toFixed(1)+'&deg;  ('+s.pos+' steps)<br>'+"
"'set: '+s.rpm+' RPM &nbsp; now: '+s.now+' RPM<br>'+'mode: '+s.mode;}"
"function poll(){if(busy)return;busy=true;fetch('/status').then(r=>r.json()).then(render).catch(()=>{}).finally(function(){busy=false;});}"
"setInterval(poll,1500);poll();"
"</script></body></html>";

// --------------------------- HTTP utilities --------------------------------
String getParam(const String& query, const String& key) {
  int k = query.indexOf(key + "=");
  if (k < 0) return "";
  k += key.length() + 1;
  int amp = query.indexOf('&', k);
  return (amp < 0) ? query.substring(k) : query.substring(k, amp);
}
void sendJson(WiFiClient& c, const String& body) {
  c.println(F("HTTP/1.1 200 OK"));
  c.println(F("Content-Type: application/json"));
  c.println(F("Connection: close"));
  c.print(F("Content-Length: ")); c.println(body.length());
  c.println();
  c.print(body);
}
void sendHtml(WiFiClient& c) {
  c.println(F("HTTP/1.1 200 OK"));
  c.println(F("Content-Type: text/html; charset=utf-8"));
  c.println(F("Connection: close"));
  c.print(F("Content-Length: ")); c.println((unsigned)strlen(PAGE_HTML));
  c.println();
  c.print(PAGE_HTML);
}
void send404(WiFiClient& c) {
  c.println(F("HTTP/1.1 404 Not Found"));
  c.println(F("Connection: close"));
  c.println();
}
void handleCmd(const String& query) {
  String a = getParam(query, "a");
  float  v = getParam(query, "v").toFloat();
  if      (a == "runcw")  cmdRun(+1);
  else if (a == "runccw") cmdRun(-1);
  else if (a == "stop")   cmdStop();
  else if (a == "zero")   cmdZero();
  else if (a == "cw")     moveDegrees(+v);
  else if (a == "ccw")    moveDegrees(-v);
  else if (a == "rev")    moveDegrees(v * 360.0);
  else if (a == "rpm")    setRpm(v);
  else if (a == "acc")    setAccel(v);
}

// ------------------------------- WiFi --------------------------------------
bool hasValidIP() {
  IPAddress ip = WiFi.localIP();
  return (WiFi.status() == WL_CONNECTED) && (ip != IPAddress(0, 0, 0, 0));
}
void connectWiFi() {
  if (WiFi.status() == WL_NO_MODULE) {
    Serial.println(F("ERROR: WiFi module not found (update R4 firmware)."));
    while (true) { delay(1000); }
  }
  int attempt = 0;
  while (!hasValidIP()) {
    attempt++;
    Serial.print(F("Connecting to \"")); Serial.print(WIFI_SSID);
    Serial.print(F("\"  (attempt ")); Serial.print(attempt); Serial.println(F(") ..."));
    WiFi.disconnect();
    delay(300);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    unsigned long t0 = millis();
    while (millis() - t0 < 15000) { if (hasValidIP()) break; delay(100); }
    if (!hasValidIP()) {
      Serial.print(F("  no IP yet (status=")); Serial.print(WiFi.status());
      Serial.print(F(", ip=")); Serial.print(WiFi.localIP());
      Serial.println(F("). Retrying... [check password / 2.4GHz / router DHCP]"));
    }
  }
  Serial.println(F("\nWiFi connected!"));
  Serial.print(F("   RSSI : ")); Serial.print(WiFi.RSSI()); Serial.println(F(" dBm"));
  Serial.print(F(">>> Open  http://")); Serial.print(WiFi.localIP()); Serial.println(F("/  in your browser"));
}

// ------------------------------- Arduino -----------------------------------
void setup() {
  pinMode(STEP_PIN, OUTPUT);
  pinMode(DIR_PIN,  OUTPUT);
  pinMode(ENA_PIN,  OUTPUT);
  digitalWrite(STEP_PIN, LOW);
  enableDriver();

  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 2000) {}

  setRpm(DEFAULT_RPM);
  timerRunning = startStepTimer();
  Serial.println(timerRunning ? F("Stepping: hardware timer ISR + accel ramp")
                              : F("ERROR: timer unavailable"));

  connectWiFi();
  server.begin();
}

void loop() {
  WiFiClient client = server.available();
  if (!client) return;

  // Read ONLY the request line, then respond immediately (don't wait for
  // headers / a blank line). This keeps each request fast so they don't queue.
  String reqLine, cur;
  unsigned long t0 = millis();
  while (client.connected() && (millis() - t0 < 600)) {
    if (client.available()) {
      char ch = client.read();
      if (ch == '\r') continue;
      if (ch == '\n') { reqLine = cur; break; }   // got "GET /path ..." -> done
      cur += ch;
      if (cur.length() > 200) cur = cur.substring(cur.length() - 200);
    }
  }

  int s1 = reqLine.indexOf(' ');
  int s2 = reqLine.indexOf(' ', s1 + 1);
  String url = (s1 >= 0 && s2 > s1) ? reqLine.substring(s1 + 1, s2) : "/";
  String path = url, query = "";
  int q = url.indexOf('?');
  if (q >= 0) { path = url.substring(0, q); query = url.substring(q + 1); }

  if (path == "/")            sendHtml(client);
  else if (path == "/status") sendJson(client, statusJson());
  else if (path == "/cmd")  { handleCmd(query); sendJson(client, statusJson()); }
  else                        send404(client);

  client.flush();
  client.stop();
}
