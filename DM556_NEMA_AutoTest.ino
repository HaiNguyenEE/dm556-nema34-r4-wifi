/*
 * ============================================================================
 *  Bipolar Stepper (ISL MOT-I-81618) + DM556 driver + Arduino UNO R4 WiFi
 *  STEP/DIR AUTO-TEST  --  nap vao la motor tu quay, de kiem tra phan cung.
 * ============================================================================
 *
 *  Neu motor quay 1 vong thuan roi 1 vong nghich lap lai -> phan cung OK.
 *  Neu chi rung/kêu ma khong quay  -> doi CHO 2 day cua MOT cuon (A- va A+),
 *                                     hoac kiem tra dong dien DIP tren DM556.
 *
 *  ----------------------------------------------------------------------------
 *  WIRING  (Arduino UNO R4 WiFi  ->  DM556)   [common-cathode, tin hieu 5V]
 *    D3 (STEP) -> PUL+
 *    D4 (DIR)  -> DIR+
 *    D5 (ENA)  -> ENA+        (co the bo trong = luon bat)
 *    GND       -> PUL- , DIR- , ENA-   (noi chung xuong GND)
 *
 *  DM556  ->  MOTOR (MOT-I-81618, mau day theo datasheet):
 *    A+ -> RED (do)      A- -> WHT (trang)     [cuon A]
 *    B+ -> YEL (vang)    B- -> GRN (xanh la)   [cuon B]
 *
 *  DM556  ->  NGUON:
 *    +V (VCC) -> +36..48V (khuyen dung cho NEMA 34; 24V chay yeu hon, <=50V)
 *    GND      -> 0V cua nguon
 *    >>> DM556 co CACH LY QUANG (opto): KHONG can noi GND Arduino voi GND nguon. <<<
 *
 *  DIP SWITCH tren DM556:
 *    - Dat DONG DIEN = 3.0 A RMS (~4.2 A peak) = dong dinh muc cua motor.
 *    - Dat VI BUOC (SW5-8) = 1/16 -> 3200 xung/vong  (khop MICROSTEP ben duoi).
 * ============================================================================
 */

const uint8_t STEP_PIN = 3;
const uint8_t DIR_PIN  = 4;
const uint8_t ENA_PIN  = 5;

const long FULL_STEPS_PER_REV = 200;   // motor 1.8 do/buoc
const int  MICROSTEP          = 16;    // PHAI khop DIP switch tren DM556
const long STEPS_PER_REV      = FULL_STEPS_PER_REV * MICROSTEP;  // 3200

const int  STEP_HIGH_US   = 5;    // do rong xung (DM556 can >= 2.5us)
const int  STEP_PERIOD_US = 300;  // thoi gian giua cac buoc; nho hon = quay nhanh hon
const int  DIR_SETUP_US   = 20;   // thoi gian on dinh sau khi doi chieu

void enableDriver()  { digitalWrite(ENA_PIN, LOW);  }  // LOW = bat driver
void disableDriver() { digitalWrite(ENA_PIN, HIGH); }  // HIGH = tha (mat luc giu)

// Quay 'steps' buoc; cw = true (thuan) / false (nghich)
void spin(long steps, bool cw) {
  digitalWrite(DIR_PIN, cw ? HIGH : LOW);
  delayMicroseconds(DIR_SETUP_US);
  for (long i = 0; i < steps; i++) {
    digitalWrite(STEP_PIN, HIGH);
    delayMicroseconds(STEP_HIGH_US);
    digitalWrite(STEP_PIN, LOW);
    delayMicroseconds(STEP_PERIOD_US);
  }
}

void setup() {
  pinMode(STEP_PIN, OUTPUT);
  pinMode(DIR_PIN,  OUTPUT);
  pinMode(ENA_PIN,  OUTPUT);
  digitalWrite(STEP_PIN, LOW);
  enableDriver();

  Serial.begin(115200);
  Serial.println("DM556 STEP/DIR AUTO-TEST bat dau...");
  Serial.print("Xung/vong = "); Serial.println(STEPS_PER_REV);
}

void loop() {
  Serial.println("1 vong THUAN (CW)");
  spin(STEPS_PER_REV, true);
  delay(600);

  Serial.println("1 vong NGHICH (CCW)");
  spin(STEPS_PER_REV, false);
  delay(600);
}
