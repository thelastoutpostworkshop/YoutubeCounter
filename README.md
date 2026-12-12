# Real-time YouTube Subscriber Count - Star Wars Style!

### Youtube Tutorial
https://youtu.be/-R0lFGUW06M
![Usage](https://github.com/thelastoutpostworkshop/YoutubeCounter/blob/main/images/IMG-4124.jpg)

### Install the firmware

1. Assemble the counter using the tutorial above.
2. In the `YoutubeCounter` folder, create `secrets.h` next to `YoutubeCounter.ino`. Replace the placeholders with your Wi-Fi details.

   ```cpp
   #pragma once
   const char *ssid = "YOUR_WIFI_NAME";
   const char *password = "YOUR_WIFI_PASSWORD";
   ```

3. Connect the ESP32 to your computer with a USB data cable, then follow either set of instructions below.

#### Arduino Maker Workshop extension

1. Install **Arduino Maker Workshop** in VS Code and open the `YoutubeCounter` folder. [Get the extension](https://marketplace.visualstudio.com/items?itemName=TheLastOutpostWorkshop.arduino-maker-workshop)
2. In **Arduino Home**, click **Activate** if build profiles are inactive. Select `esp32-dev` under **Compile/Build with Profile**.
3. Open **Profiles Manager**, expand `esp32-dev`, and select your ESP32's USB port under **Port Settings → Serial Port**.
4. Choose **Compile**, then **Upload**.

#### Arduino IDE

1. Install **Arduino IDE 2**. In **Preferences**, add the URL below to **Additional Boards Manager URLs**. [Get Arduino IDE](https://www.arduino.cc/en/software/) · [Espressif setup guide](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html#installing-using-arduino-ide)

   ```text
   https://espressif.github.io/arduino-esp32/package_esp32_index.json
   ```

2. In **Boards Manager**, install **esp32 by Espressif Systems** version **3.3.12**.
3. In **Library Manager**, install the versions used by this project. [Arduino Library Manager guide](https://support.arduino.cc/hc/en-us/articles/5145457742236-Install-libraries-in-the-Arduino-IDE)

   | Library | Version |
   | --- | --- |
   | Adafruit NeoPixel | 1.15.6 |
   | ArduinoJson | 7.4.3 |
   | GFX Library for Arduino | 1.7.0 |
   | SimpleRotary | 1.1.3 |

4. Open `YoutubeCounter.ino`. In **Tools**, select **ESP32 Dev Module** and your USB port. Check that **Flash Mode** is **QIO**, **Flash Frequency** is **80MHz**, **Flash Size** is **4MB (32Mb)**, and **Partition Scheme** is **Default 4MB with spiffs (1.2MB APP/1.5MB SPIFFS)**. Use the board defaults for the remaining options.
5. Click **Upload**. [Arduino upload guide](https://support.arduino.cc/hc/en-us/articles/4733418441116-Upload-a-sketch-in-Arduino-IDE)

### Open the Serial Monitor

After uploading, keep the ESP32 connected over USB and open the monitor for your tool.

- **Arduino Maker Workshop**. In VS Code, open **Terminal → New Terminal**, then select the **Serial Monitor** tab. Choose the ESP32's USB port and **115200 baud**, then click **Start Monitoring**. [Serial Monitor guide](https://marketplace.visualstudio.com/items?itemName=ms-vscode.vscode-serial-monitor)
- **Arduino IDE**. Open **Tools → Serial Monitor** and select **115200 baud**. [Arduino Serial Monitor guide](https://docs.arduino.cc/software/ide-v2/tutorials/ide-v2-serial-monitor)

Press the ESP32's reset button if you missed the startup messages. The monitor prints the configuration URL when the device connects to Wi-Fi.

### Connect your YouTube channel

1. From a phone or computer on the same network, open [youtube.local/youtube_settings](http://youtube.local/youtube_settings). If the address does not resolve, open the IP-based configuration URL printed in the Serial Monitor.
2. Paste your channel ID, which starts with `UC`. [Find your YouTube channel ID](https://support.google.com/youtube/answer/3250431?hl=en)
3. Pick a statistics source and select **Save settings**.

   - **SCTools (no API key)** is the simplest setup. It supplies both subscriber and total view counts.
   - **YouTube with SCTools fallback** tries YouTube first using the key you enter in **API key**. Leave the field blank to reuse a saved key. SCTools takes over if YouTube fails or the counter has no saved key. [Set up a YouTube Data API key](https://developers.google.com/youtube/data/guides/authentication#project-setup)

The counter refreshes shortly after you save and about every five minutes afterward. It keeps the last successful counts if a refresh fails.

### Use the counter

- Turn the rotary knob to switch between subscriber count, total views, and volume.
- On the **Volume** screen, turn the knob to adjust the volume. Press it briefly to save and return to the subscriber count. It also saves after 10 seconds of inactivity.
- Press the knob briefly to clear the subscriber-change indicator. Try the animations and sounds from the counter's web page.

### Update over Wi-Fi

1. Build `YoutubeCounter.ino.bin` with your chosen tool.

   - In **Arduino Maker Workshop**, click **Compile** with `esp32-dev` active. The default output folder is `build/build_esp32-dev/`. [Build output location](https://github.com/thelastoutpostworkshop/arduino-maker-workshop#build-output-directory)
   - In **Arduino IDE**, choose **Sketch → Export Compiled Binary**. Open **Sketch → Show Sketch Folder** and look in `build/esp32.esp32.esp32/`. [ESP32 binary export guide](https://docs.espressif.com/projects/arduino-esp32/en/latest/ota_web_update.html#implementation)

2. Open **Upload code** on the counter's web page and select `YoutubeCounter.ino.bin`.
3. Hold the rotary button for **1.5 seconds**. Enter the eight-digit code shown on the display within **60 seconds**, then select **Update**. The counter restarts after a successful upload.
