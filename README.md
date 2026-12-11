<div align="center">

# Wake on Lan 🤖 ESP32 Telegram Bot

_An embedded telegram bot for ESP8266, ESP32 and M5Atom to send a WOL packet on the local network._  
_Blog post with more info: https://dan.salvagni.io/b/embedded-telegram-bot-for-wake-on-lan-pc/_

![Wake-on-Lan Telegram Bot](https://user-images.githubusercontent.com/6751621/186778280-31f02a80-b113-4bbb-a5c2-eb89dbb4cd9d.png)

</div>

## 📄 Description
This is a sketch for **ESP8266** and **ESP32** boards, including the **M5Atom**. A telegram bot is hosted on the board and listens for messages, when the `/wol` command is received a Wake-on-Lan magic packet is broadcasted on the local network in order to turn on a target device.

| Board | PlatformIO env | Status LED | Button |
|---|---|---|---|
| Generic ESP32 dev board | `esp32dev` | GPIO2 | BOOT (GPIO0) |
| ESP32-S3 DevKitC-1 | `esp32s3` | RGB LED (GPIO48) | BOOT (GPIO0) |
| Generic ESP8266 (NodeMCU, D1 mini) | `esp8266` | GPIO2, active low | FLASH (GPIO0) |
| M5Atom | `m5stack-atom` | RGB LED | front button |

On generic boards the pins can be changed with build flags (`-DLED_PIN=5 -DBUTTON_PIN=4`); set either to `-1` to disable it. Boards with an addressable RGB LED can use `-DRGB_LED_PIN=<pin>` instead (ESP32 only; DevKitC-1 v1.1 boards have it on GPIO38).

🪙 You can keep it running for about **1$** in electricity per year, the power consumption is less than half a watt.

## ⚙️ Installation

- Copy `secrets.example.h` to `secrets.h` and fill it in. `secrets.h` is gitignored, so your credentials stay out of commits.
  - `BOT_TOKEN` and `ALLOWED_ID`: create a bot with [@Botfather](https://t.me/botfather) and get your ID from [@userinfobot](https://t.me/userinfobot)
  - `WIFI_SSID` and `WIFI_PASS`: your WiFi network
  - `MAC_ADDR`: the MAC address of the PC you want to power on

```bash
cp secrets.example.h secrets.h
```

### PlatformIO (recommended)

Libraries are installed automatically. Pick the environment for your board:

```bash
pio run -e esp32dev -t upload -t monitor
pio run -e esp32s3 -t upload -t monitor
pio run -e esp8266 -t upload -t monitor
pio run -e m5stack-atom -t upload -t monitor
```

### Arduino IDE

- Install from the Library Manager:
  - [WakeOnLan](https://www.arduino.cc/reference/en/libraries/wakeonlan/): for sending the magic packet
  - [UniversalTelegramBot](https://www.arduino.cc/reference/en/libraries/universaltelegrambot/): for using the Telegram API
  - [ArduinoJson](https://arduinojson.org/) **v6.x**
  - M5Atom only: [M5Atom](https://www.arduino.cc/reference/en/libraries/m5atom/) and FastLED **3.6.0**, and add `#define BOARD_M5ATOM` at the top of the sketch
- Select your board, compile and flash

## 🔎 Usage

- Use `/start` to get a list of the available commands
- Use the `/wol` command or press the button on the board to turn on your PC
- Use the `/ping` command to check if the bot is online
- Use the `/version` command to see when the running firmware was built

## 🔄 Firmware updates over Telegram

Once the bot is running you can update it without a USB cable:

1. Build the firmware for your board, e.g. `pio run -e esp32s3`. The image is at `.pio/build/<env>/firmware.bin`.
2. Send that `.bin` to the bot **as a file**, with the caption `/update`.
3. The bot downloads it from Telegram, flashes it and reboots. Send `/version` afterwards to check the new build time.

Only `ALLOWED_ID` can update the bot. The new image is written to the spare OTA slot, so a failed or interrupted download leaves the current firmware running. Make sure you send the image built for **your board's** environment, and that the new build still has working WiFi and Telegram settings in `secrets.h`: if the new firmware can't get online, you'll need USB to recover it.

## 🌐 ESPHome + Tailscale version (ESP32-S3)

The [`esphome/`](esphome/) folder has an alternative firmware for ESP32-S3 boards with PSRAM. Instead of a Telegram bot, the board joins your [Tailscale](https://tailscale.com) tailnet with [esphome-tailscale](https://github.com/Csontikka/esphome-tailscale), and serves a password-protected web UI with a **Wake PC** button that you can open from any of your Tailscale devices. It also works with Home Assistant.

Needs an ESP32-S3 with PSRAM (configured for N16R8: 16 MB flash, 8 MB octal PSRAM) and [ESPHome](https://esphome.io) 2026.11 or newer (`pipx install esphome`). Tailnet Lock is not supported.

1. Copy `esphome/secrets.example.yaml` to `esphome/secrets.yaml` and fill it in. For `tailscale_auth_key`, generate a key in the Tailscale admin console under *Settings → Keys* with **Reusable** on, **Ephemeral** off and **Pre-approved** on.
2. Flash over USB the first time:
   ```bash
   cd esphome
   esphome run wol-bot.yaml --device /dev/cu.usbmodemXXXX
   ```
3. When the device shows up in the Tailscale admin console as `wol-bot`, open its menu and choose **Disable key expiry**, then reboot it. Otherwise it drops off the tailnet after 180 days.
4. Open `http://wol-bot/` (MagicDNS) or `http://100.x.y.z/` from any tailnet device and log in as `admin` with your `web_password`.
5. Set `tailscale_ip` in `secrets.yaml` to the device's Tailscale IP. After that, `esphome run wol-bot.yaml` (OTA) and `esphome logs wol-bot.yaml` work over the tailnet from anywhere. A new firmware has to run for about a minute before it's kept; reset it sooner and it rolls back to the previous one.
6. Optional: add it to Home Assistant with the ESPHome integration (host = LAN or Tailscale IP, key = `api_encryption_key`) to get a **Wake PC** button for dashboards and automations.

The on-board RGB LED shows the status: **pulsing white** while connecting to WiFi, **solid green** when connected, **solid red** if it isn't connected after 30 seconds (it keeps retrying), and a **blue blink** when a wake packet is sent.

Don't re-flash with web.esphome.io: it erases the stored Tailscale identity, so the device registers as a new machine with a new IP.

## ✅ TODO List

- [ ] Refactor code
- [x] Keep credentials out of the sketch (`secrets.h`)
- [ ] Store network configuration in EEPROM
- [ ] Add configuration commands to Telegram bot
- [x] Firmware updates over Telegram (`/update`)
