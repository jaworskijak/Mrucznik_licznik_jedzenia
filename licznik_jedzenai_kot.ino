#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Preferences.h>
#include "driver/rtc_io.h"

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// Piny (D14 i D27)
#define PIN_LEFT 14
#define PIN_RIGHT 27 
// Maska dla wybudzania (bit 14 i 27)
#define BUTTON_PIN_BITMASK 0x8004000 

int targetMeals;
int currentMeals;
bool isSetupMode;
unsigned long lastActivity = 0;
unsigned long fullTimeStart = 0; 
const unsigned long SLEEP_TIMEOUT = 30000;      // 30 sekund bezczynności -> sen
const unsigned long CONFIRM_TIMEOUT = 10000;    // 10 sekund na akceptację w menu
const unsigned long RESET_PAWS_TIMEOUT = 10000; // 10 sekund pełnych łapek -> reset

// Zmienne stanów przycisków (dla debouncingu)
bool lastLeftState = LOW;
bool lastRightState = LOW;

Preferences preferences;

// --- GRAFIKI ---
const unsigned char cat_face_pixel[] PROGMEM = {
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 
	0x01, 0xc0, 0x07, 0xf0, 0x00, 0x00, 0x0f, 0xc0, 0x07, 0xf8, 0x00, 0x00, 0x1f, 0xc0, 0x07, 0xfc, 
	0x00, 0x00, 0x3f, 0xc0, 0x07, 0xff, 0x00, 0x00, 0xff, 0xc0, 0x03, 0xff, 0xe0, 0x03, 0xff, 0xc0, 
	0x03, 0xff, 0xfb, 0xff, 0xff, 0x80, 0x03, 0xff, 0xff, 0xff, 0xff, 0x80, 0x01, 0x7f, 0xff, 0xff, 
	0xed, 0x80, 0x01, 0xff, 0xff, 0xff, 0xff, 0x80, 0x01, 0xff, 0xff, 0xff, 0xff, 0x00, 0x01, 0xff, 
	0xff, 0xff, 0xff, 0x00, 0x01, 0xff, 0xff, 0xff, 0xf7, 0x80, 0x01, 0xfc, 0xff, 0xff, 0x7f, 0x80, 
	0x03, 0xfc, 0x3f, 0xfc, 0x3f, 0x80, 0x01, 0xff, 0xff, 0xff, 0xff, 0x80, 0x03, 0xff, 0xff, 0xff, 
	0xff, 0x80, 0x01, 0xff, 0xff, 0xff, 0xff, 0x00, 0x00, 0xff, 0xfe, 0xff, 0xfe, 0x00, 0x00, 0x7f, 
	0xfa, 0x3f, 0xfc, 0x00, 0x00, 0x3f, 0xff, 0xff, 0xf8, 0x00, 0x00, 0x0f, 0xff, 0xff, 0xb0, 0x00, 
	0x00, 0x07, 0xff, 0xff, 0x80, 0x00, 0x00, 0x00, 0xff, 0xfe, 0x00, 0x00, 0x00, 0x00, 0x1f, 0xf8, 
	0x00, 0x00, 0x00, 0x00, 0x02, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

const unsigned char paw_empty[] PROGMEM = {
	0x0c, 0x30, 0x12, 0x48, 0x11, 0x48, 0x11, 0x88, 0x11, 0x58, 0x6e, 0x76, 0xb4, 0x0d, 0x93, 0xc9, 
	0x92, 0x49, 0x74, 0x2a, 0x0c, 0x34, 0x18, 0x10, 0x10, 0x08, 0x20, 0x08, 0x11, 0x88, 0x1f, 0xf8
};

const unsigned char paw_full[] PROGMEM = {
	0x00, 0x00, 0x00, 0x00, 0x0e, 0x70, 0x0f, 0xf0, 0x0e, 0x70, 0x06, 0x74, 0x71, 0x8e, 0x73, 0xce, 
	0x73, 0xce, 0x37, 0xec, 0x0f, 0xf0, 0x1f, 0xf8, 0x1f, 0xf8, 0x0f, 0xf0, 0x00, 0x00, 0x00, 0x00
};

void goToSleep() {
  display.clearDisplay();
  display.display();

  // Konfiguracja dla przycisków podłączonych do 3.3V
  // Wymuszamy stan niski (GND) wewnątrz procesora, gdy przycisk nie jest wciśnięty
  rtc_gpio_pulldown_en((gpio_num_t)PIN_LEFT);
  rtc_gpio_pulldown_en((gpio_num_t)PIN_RIGHT);
  rtc_gpio_pullup_dis((gpio_num_t)PIN_LEFT);
  rtc_gpio_pullup_dis((gpio_num_t)PIN_RIGHT);

  // Budzenie: Jeśli KTÓRYKOLWIEK (ANY_HIGH) pin dostanie 3.3V
  esp_sleep_enable_ext1_wakeup(BUTTON_PIN_BITMASK, ESP_EXT1_WAKEUP_ANY_HIGH);
  esp_deep_sleep_start();
}

void setup() {
  // Ważne: INPUT_PULLDOWN, bo przyciski zwierają do 3.3V
  pinMode(PIN_LEFT, INPUT_PULLDOWN);
  pinMode(PIN_RIGHT, INPUT_PULLDOWN);

  // Wyłączamy sterowanie RTC, wracamy do normalnego GPIO
  rtc_gpio_deinit((gpio_num_t)PIN_LEFT);
  rtc_gpio_deinit((gpio_num_t)PIN_RIGHT);

  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) { for(;;); }

  preferences.begin("cat-feeder", false);
  targetMeals = preferences.getInt("target", 3);
  currentMeals = preferences.getInt("current", 0);
  isSetupMode = preferences.getBool("setup", true);

  // --- LOGIKA TYLKO WYBUDZENIA ---
  // Jeśli obudziliśmy się przyciskiem, czekamy aż go puścisz
  // Dzięki temu ekran się zapali, ale NIE doda jedzenia.
  if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1) {
    while(digitalRead(PIN_LEFT) == HIGH || digitalRead(PIN_RIGHT) == HIGH) {
      delay(10); 
    }
    // Mały delay po puszczeniu dla pewności
    delay(100); 
  }

  // Stan początkowy (przyciski puszczone = LOW)
  lastLeftState = LOW;
  lastRightState = LOW;

  lastActivity = millis();
  display.setTextColor(WHITE);
}

void loop() {
  // Odczyt (wciśnięty = HIGH)
  bool currentLeft = digitalRead(PIN_LEFT);
  bool currentRight = digitalRead(PIN_RIGHT);
  
  // Wykrycie zbocza (moment kliknięcia)
  bool clickLeft = (lastLeftState == LOW && currentLeft == HIGH);
  bool clickRight = (lastRightState == LOW && currentRight == HIGH);

  if (clickLeft || clickRight) {
    lastActivity = millis();
    delay(50); // Debounce
  }

  // Reset (oba wciśnięte)
  if (currentLeft == HIGH && currentRight == HIGH) {
    delay(500); 
    if (digitalRead(PIN_LEFT) == HIGH && digitalRead(PIN_RIGHT) == HIGH) { 
      isSetupMode = true;
      currentMeals = 0;
      preferences.putBool("setup", true);
      preferences.putInt("current", 0);
      lastActivity = millis();
      // Czekaj na puszczenie
      while(digitalRead(PIN_LEFT) == HIGH || digitalRead(PIN_RIGHT) == HIGH) delay(10);
    }
  }

  if (isSetupMode) {
    handleSetup(clickLeft, clickRight);
  } else {
    handleMain(clickLeft, clickRight);
  }

  // Zapamiętaj stan
  lastLeftState = currentLeft;
  lastRightState = currentRight;

  // Uśpij
  if (millis() - lastActivity > SLEEP_TIMEOUT && currentMeals < targetMeals) {
    goToSleep();
  }
}

void handleSetup(bool clickLeft, bool clickRight) {
  if (clickLeft) { if (targetMeals > 1) targetMeals--; }
  if (clickRight) { if (targetMeals < 6) targetMeals++; }

  if (millis() - lastActivity > CONFIRM_TIMEOUT) {
    isSetupMode = false;
    preferences.putInt("target", targetMeals);
    preferences.putBool("setup", false);
  }

  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(25, 0); display.print("Ile posilkow?");
  display.setTextSize(3);
  display.setCursor(55, 25); display.print(targetMeals);
  display.setTextSize(2);
  display.setCursor(5, 30); display.print("-");
  display.setCursor(110, 30); display.print("+");
  
  int barWidth = map(millis() - lastActivity, 0, CONFIRM_TIMEOUT, 128, 0);
  display.fillRect(0, 60, barWidth, 4, WHITE);
  display.display();
}

void handleMain(bool clickLeft, bool clickRight) {
  if (clickLeft) { 
    if (currentMeals > 0) { 
      currentMeals--; 
      preferences.putInt("current", currentMeals); 
    } 
  }
  if (clickRight) { 
    if (currentMeals < targetMeals) { 
      currentMeals++; 
      preferences.putInt("current", currentMeals); 
    } 
  }

  if (currentMeals == targetMeals) {
    if (fullTimeStart == 0) fullTimeStart = millis();
    if (millis() - fullTimeStart > RESET_PAWS_TIMEOUT) {
      currentMeals = 0;
      fullTimeStart = 0;
      preferences.putInt("current", 0);
    }
  } else {
    fullTimeStart = 0;
  }

  display.clearDisplay();
  
  // Rysowanie kota
  display.drawBitmap(40, 5, cat_face_pixel, 48, 32, WHITE);

  int spacing = 18; 
  int startX = (128 - (targetMeals * spacing)) / 2;
  int pawY = 45; 
  
  for (int i = 0; i < targetMeals; i++) {
    int x = startX + i * spacing;
    if (i < currentMeals) {
      display.drawBitmap(x, pawY, paw_full, 16, 16, WHITE);
    } else {
      display.drawBitmap(x, pawY, paw_empty, 16, 16, WHITE);
    }
  }

  if (fullTimeStart > 0) {
    int resBar = map(millis() - fullTimeStart, 0, RESET_PAWS_TIMEOUT, 128, 0);
    display.fillRect(0, 62, resBar, 2, WHITE);
  }

  display.display();
}