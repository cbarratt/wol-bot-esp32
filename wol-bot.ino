// Wake-on-LAN Telegram bot for ESP8266, ESP32 and M5Atom.
//
// Board selection happens at compile time:
//   - BOARD_M5ATOM defined   -> M5Atom (RGB LED + front button via the M5Atom library)
//   - ESP32 otherwise        -> generic ESP32 dev board (single LED + BOOT button)
//   - ESP8266                -> generic ESP8266 board, e.g. NodeMCU / Wemos D1 mini
// The PlatformIO environments in platformio.ini set this up for you.

#if defined(BOARD_M5ATOM)
  #include "M5Atom.h"
#endif

#if defined(ESP8266)
  #include <ESP8266WiFi.h>
  #include <ESP8266WiFiMulti.h>
  #include <WiFiClientSecure.h>
#elif defined(ESP32)
  #include <WiFi.h>
  #include <WiFiMulti.h>
  #include <WiFiClientSecure.h>
#else
  #error "This sketch supports ESP8266 and ESP32 boards only."
#endif

#include <WiFiUdp.h>
#include <WakeOnLan.h>
#include <UniversalTelegramBot.h>
#include <ArduinoJson.h>

// Bot token, allowed user, WiFi and target MAC address live in secrets.h,
// which is gitignored. Copy secrets.example.h to secrets.h to get started.
#if __has_include("secrets.h")
  #include "secrets.h"
#else
  #error "secrets.h not found: copy secrets.example.h to secrets.h and fill in your values."
#endif


/* ============================ BOARD CONFIGURATION ============================ */
// On generic boards these can be overridden with build flags, e.g. -DLED_PIN=5.
// Set LED_PIN or BUTTON_PIN to -1 to disable it.
// Boards with an addressable RGB LED (e.g. ESP32-S3 DevKit) can set
// -DRGB_LED_PIN=48 instead to get the same colours as the M5Atom (ESP32 only).

#if defined(RGB_LED_PIN) && defined(ESP8266)
  #error "RGB_LED_PIN is only supported on ESP32 boards."
#endif

#if !defined(BOARD_M5ATOM)
  #if defined(RGB_LED_PIN) && !defined(LED_PIN)
    #define LED_PIN -1           // the RGB LED replaces the plain LED
  #endif
  #ifndef LED_PIN
    #define LED_PIN 2            // on-board LED on most ESP32 DevKits and ESP8266 modules
  #endif
  #ifndef LED_ACTIVE_LOW
    #if defined(ESP8266)
      #define LED_ACTIVE_LOW 1   // ESP-12 on-board LED lights when the pin is LOW
    #else
      #define LED_ACTIVE_LOW 0
    #endif
  #endif
  #ifndef BUTTON_PIN
    #define BUTTON_PIN 0         // BOOT (ESP32) / FLASH (NodeMCU) button, pulls to GND
  #endif
#endif


/* ============================ STATUS LED / BUTTON ============================ */
// One set of states for every board. The M5Atom shows them as colours; a plain
// LED shows "ready" as on, "sending" as a short off-blink and the rest as off.

enum LedState { LED_BOOT, LED_WIFI_OK, LED_READY, LED_SENDING, LED_OFF };

#if defined(BOARD_M5ATOM)

void boardBegin() {
  // Serial at 115200, no I2C, LED matrix on.
  M5.begin(true, false, true);
  delay(25);
}

void setLed(LedState state) {
  switch (state) {
    case LED_BOOT:    M5.dis.drawpix(0, 0x800000); break; // red
    case LED_WIFI_OK: M5.dis.drawpix(0, 0x008000); break; // green
    case LED_READY:   M5.dis.drawpix(0, 0xFF4000); break; // amber
    case LED_SENDING: M5.dis.drawpix(0, 0xFFFFFF); break; // white
    case LED_OFF:     M5.dis.drawpix(0, 0x000000); break;
  }
}

bool buttonPressed() {
  M5.update();
  return M5.Btn.wasPressed();
}

#else

void writeLed(bool on) {
  if (LED_PIN < 0) return;
  digitalWrite(LED_PIN, (on != (bool)LED_ACTIVE_LOW) ? HIGH : LOW);
}

void boardBegin() {
  Serial.begin(115200);
  delay(25);
  if (LED_PIN >= 0) pinMode(LED_PIN, OUTPUT);
  if (BUTTON_PIN >= 0) pinMode(BUTTON_PIN, INPUT_PULLUP);
}

void setLed(LedState state) {
#if defined(RGB_LED_PIN)
  // Kept dim: these pixels are very bright at full power.
  switch (state) {
    case LED_BOOT:    neopixelWrite(RGB_LED_PIN, 32, 0, 0);   break; // red
    case LED_WIFI_OK: neopixelWrite(RGB_LED_PIN, 0, 32, 0);   break; // green
    case LED_READY:   neopixelWrite(RGB_LED_PIN, 32, 8, 0);   break; // amber
    case LED_SENDING: neopixelWrite(RGB_LED_PIN, 32, 32, 32); break; // white
    case LED_OFF:     neopixelWrite(RGB_LED_PIN, 0, 0, 0);    break;
  }
#endif
  writeLed(state == LED_READY || state == LED_BOOT);
}

// Returns true once per press: debounced falling edge on an active-low button.
bool buttonPressed() {
  if (BUTTON_PIN < 0) return false;
  static bool lastStable = HIGH;
  static bool lastRead = HIGH;
  static unsigned long lastChange = 0;

  bool reading = digitalRead(BUTTON_PIN);
  if (reading != lastRead) {
    lastRead = reading;
    lastChange = millis();
  }
  if (millis() - lastChange > 30 && reading != lastStable) {
    lastStable = reading;
    return lastStable == LOW;
  }
  return false;
}

#endif


/* ================================== GLOBALS ================================== */

#if defined(ESP8266)
ESP8266WiFiMulti wifiMulti;
X509List telegramCert(TELEGRAM_CERTIFICATE_ROOT);
#else
WiFiMulti wifiMulti;
#endif

WiFiClientSecure secured_client;
WiFiUDP UDP;
WakeOnLan WOL(UDP);

const unsigned long BOT_MTBS = 1000; // mean time between scan messages
UniversalTelegramBot bot(BOT_TOKEN, secured_client);
unsigned long bot_lasttime; // last time messages' scan has been done


void sendWOL() {
  setLed(LED_SENDING);
  WOL.sendMagicPacket(MAC_ADDR); // send WOL on default port (9)
  delay(300);
  setLed(LED_READY);
}


void handleNewMessages(int numNewMessages) {
  Serial.print("handleNewMessages ");
  Serial.println(numNewMessages);

  for (int i = 0; i < numNewMessages; i++) {
    Serial.println(bot.messages[i].from_id);
    if (bot.messages[i].from_id != ALLOWED_ID) continue;

    String chat_id = bot.messages[i].chat_id;
    String text = bot.messages[i].text;

    String from_name = bot.messages[i].from_name;
    if (from_name == "") from_name = "Guest";

    if (text == "/wol") {
      sendWOL();
      bot.sendMessage(chat_id, "Magic Packet sent!", "");
    } else if (text == "/ledon") {
      setLed(LED_READY);
      bot.sendMessage(chat_id, "Led is ON.", "");
    } else if (text == "/ledoff") {
      setLed(LED_OFF);
      bot.sendMessage(chat_id, "Led is OFF.", "");
    } else if (text == "/ping") {
      bot.sendMessage(chat_id, "Pong.", "");
    } else if (text == "/start") {
      String welcome = "Welcome to **WoL Bot**, " + from_name + ".\n";
      welcome += "Use is restricted to the bot owner.\n\n";
      welcome += "/ledon : Switch the Led ON\n";
      welcome += "/ledoff : Switch the Led OFF\n";
      welcome += "/wol : Send the Magic Packet\n";
      welcome += "/ping : Check the bot status\n";
      bot.sendMessage(chat_id, welcome, "Markdown");
    }
  }
}


/* =================================== SETUP =================================== */

void setup() {
  boardBegin();
  setLed(LED_BOOT);
  delay(100);

  WiFi.mode(WIFI_STA);
  wifiMulti.addAP(WIFI_SSID, WIFI_PASS);

  // Add root certificate for api.telegram.org
#if defined(ESP8266)
  secured_client.setTrustAnchors(&telegramCert);
#else
  secured_client.setCACert(TELEGRAM_CERTIFICATE_ROOT);
#endif

  Serial.print("Connecting to WiFi...");
  while (wifiMulti.run() != WL_CONNECTED) { // wait for WiFi connection
    delay(500);
    Serial.print(".");
  }
  Serial.println("OK");
  Serial.print("IP: ");
  Serial.print(WiFi.localIP());
  Serial.print("  RSSI: ");
  Serial.print(WiFi.RSSI());
  Serial.println(" dBm"); // above -70 is fine, below -80 is unreliable

  // Attention: 255.255.255.255 is denied in some networks
  WOL.calculateBroadcastAddress(WiFi.localIP(), WiFi.subnetMask());

  setLed(LED_WIFI_OK);
  delay(100);

  // TLS certificate validation needs the correct time.
  Serial.print("Retrieving time...");
  configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com"); // UTC via NTP
  time_t now = time(nullptr);
  unsigned long ntpStart = millis();
  while (now < 24 * 3600) {
    if (millis() - ntpStart > 30000) {
      Serial.println(" timed out, restarting");
      delay(1000);
      ESP.restart();
    }
    Serial.print(".");
    delay(500);
    now = time(nullptr);
  }
  Serial.println(now);

  setLed(LED_READY);
}


/* =================================== LOOP ==================================== */

void loop() {
  // Send WoL on button press
  if (buttonPressed()) sendWOL();

  if (millis() - bot_lasttime > BOT_MTBS) {
    int numNewMessages = bot.getUpdates(bot.last_message_received + 1);
    while (numNewMessages) {
      Serial.println("Response received");
      handleNewMessages(numNewMessages);
      numNewMessages = bot.getUpdates(bot.last_message_received + 1);
    }
    bot_lasttime = millis();
  }

  delay(10);
}
