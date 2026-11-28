# PlatformIO sensor test

This firmware reads the sensors, updates the 16×2 LCD, serves a live page on
your local Wi-Fi network, and supports OTA firmware uploads after the first USB
flash. It can also test the RTC, SD card, rain gauge, and servo.

The Firebase Hosting dashboard is in `firebase_dashboard/`. The ESP32 publishes
public and developer readings over verified HTTPS, polls for the developer
servo-test command, and acknowledges its status. The local ESP32 dashboard also
remains available on the station's Wi-Fi network.

The hosted dashboard is live at
[hirusha-weatherstation.web.app](https://hirusha-weatherstation.web.app). Live
readings still require valid device account credentials and the updated ESP32
firmware to be uploaded.

Firebase device credentials belong in the ignored
`include/firebase_device_secrets.h` file. Use the dedicated device account whose
UID matches `FIREBASE_EXPECTED_DEVICE_UID` and the deployed Realtime Database
rules. Never commit or paste the device password. Firmware publishes every five
seconds and checks for a servo command every three seconds. Update
`include/firebase_ca_roots.h` contains Google's GTS R1–R4 and GlobalSign R4
root certificates for HTTPS validation; refresh this set if the Firebase TLS
chain changes.

## Set Wi-Fi credentials

Edit `include/wifi_secrets.h` and set `WIFI_SSID` and `WIFI_PASSWORD` to your
2.4 GHz Wi-Fi network credentials. This file is excluded from Git so credentials
stay local to your computer.

Set `DEV_MODE_PASSWORD` in the same file to a private password of at least 8
characters. The dashboard opens in **User view**. Select **Developer sign in**
to reveal detailed Wind and Rainfall sensor readings and developer tools.
Developer sessions expire after one hour. The public dashboard shows
environment readings and a compact **Wind & Rainfall** summary: Hall sensor,
LM393 rain detector, and daily gauge total. The MT6701 card is temporarily
hidden from that public summary; its firmware read and developer details remain.
The public `/api/readings` endpoint provides dashboard fields;
`/api/dev/readings` and the servo test require a signed-in session.

The dashboard uses plain HTTP on the local network, so this password and its
session are not protected by transport encryption. Use it only on a trusted
private network; do not expose the ESP32 web server to the public internet.

Weather Underground uploads stay disabled until `WU_STATION_ID` and
`WU_STATION_KEY` are filled in in that same file. The WU request follows its
[personal weather station upload protocol](https://support.weather.com/s/article/PWS-Upload-Protocol?subcategory=General_Website_FAQ).

## Upload and view readings

1. Open this `WeatherStation` folder in VS Code with PlatformIO installed.
2. Connect the ESP32 by USB, then run **PlatformIO: Upload**.
3. Open **PlatformIO: Monitor** at 115200 baud once after upload to see the IP
   address. Close the monitor afterward if you need to free the serial port.
4. Connect your phone to the same Wi-Fi network and open `http://<ESP32-IP>/`.
   Raw JSON readings are at `http://<ESP32-IP>/api/readings`.

On the live page, click **Start Excel CSV recording** to capture the readings
shown by the browser, then click **Stop & download CSV**. The downloaded
Excel-compatible CSV contains one row per new sensor sample (about every two
seconds, based on the page refresh). Keep the page open while recording; open the downloaded `.csv` in
Excel, or use **Save As** in Excel to make an `.xlsx` workbook. The ESP32 also
keeps the once-per-minute backup log on the MicroSD card.

The 16×2 LCD rotates through four pages about every three seconds: temperature
and humidity, pressure and VOC index, wind speed and rain state, then daily
rainfall and battery voltage. It does not show the MT6701 angle. Battery
voltage sampling averages 16 ADC readings; the dashboard percentage uses a
2-percentage-point display hysteresis to reduce small fluctuations. It remains
an estimate based on the configured 100 kΩ/100 kΩ divider and 1S Li-ion pack.

## Module checks

- **BMP280:** firmware probes address `0x77`.
- **DS3231:** connected to sensor I²C GPIO 21/22 at `0x68`; Wi-Fi NTP sync sets
  the RTC to Sri Lanka local time (UTC+05:30). If its backup battery was lost,
  it starts at firmware compile time until NTP corrects it.
- **MT6701:** firmware reads the angle register at I²C address `0x06` on the
  sensor bus at GPIO 21/22. The sensor bus is configured for 400 kHz. The angle
  card is currently hidden in User view while it is being checked.
- **LCD:** firmware configures its second I²C controller on dedicated SDA
  GPIO 26 and SCL GPIO 14, and scans common PCF8574 backpack addresses at boot.
  This operates completely independently of the MicroSD SPI bus. See
  `docs/wiring_and_pin_mapping.md`.
- **MicroSD:** uses SPI SCK 18, MISO 19, MOSI 23, CS 5. Format the card FAT32;
  firmware appends one row per minute to `/weather_log.csv`.
- **Rain gauge:** reports ToF distance, ToF-based rain depth, load-cell mass,
  mass-based rain depth, a combined estimate, and today's accumulated depth.
  Funnel diameter is assumed to be 100 mm and collector inside diameter 46 mm
  from the project model. The ToF empty-distance baseline is measured at boot,
  so start with an empty collector. The HX711 factor is still provisional and
  needs calibration with a known mass. The daily total is held in RAM and starts
  over after a reboot.
- **Servo:** no automatic drain movement occurs. With the drain mechanism clear
  and the servo powered from the external 5 V rail, send `s` in Serial Monitor
  or sign in and press **Test servo motor** on the local webpage to run a one-time
  0° → 45° → 90° → 0° movement test.
- **Weather Underground:** once credentials are set, readings upload every
  minute. The station ID/key are sent using the WU upload URL; use this only on
  a trusted network. The user dashboard is available on the local network;
  developer readings and servo test require the developer session. OTA itself
  has no password, so keep the ESP32 on a trusted network.

## Upload later over Wi-Fi (OTA)

The firmware starts an unauthenticated OTA service named `weather-station` when
it connects to Wi-Fi. Use OTA only on a trusted private network. For PlatformIO:

1. Find the ESP32's current IP in the router or phone hotspot's connected-device
   list.
2. In `platformio.ini`, change `upload_port` under `[env:esp32dev_ota]` from the
   example address to the ESP32's current IP.
3. Keep the computer and ESP32 on the same local network. In VS Code's
   PlatformIO project tasks, select the `esp32dev_ota` environment and run
   **Upload**, or use `pio run -e esp32dev_ota -t upload` in the project
   terminal.

The regular `esp32dev` environment continues to upload over USB. OTA is not
available until this firmware has first been uploaded by USB and connected to
Wi-Fi. Some phone hotspots block device-to-device traffic; in that case use a
Wi-Fi router or USB upload.

If the station cannot connect, it retries every 15 seconds. Check the SSID and
password, confirm the network is 2.4 GHz, and verify that the phone can reach
devices on the same local network. The User view page is available without a
login; Developer APIs require the configured password. OTA has no password.
Keep the ESP32 on a trusted local network.
