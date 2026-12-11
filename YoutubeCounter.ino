#include <Adafruit_NeoPixel.h>  // Install with the library manager in the Arduino IDE - Build profile version 1.15.6
#include <HTTPClient.h>         // Included with Espressif ESP32 Core - Build profile version 3.3.12
#include <ArduinoJson.h>        // Install with the library manager in the Arduino IDE - Build profile version 7.4.3
#include <NetworkClientSecure.h>
#include <Preferences.h>        // Included with Espressif ESP32 Core - Build profile version 3.3.12
#include <SimpleRotary.h>       // Install with the library manager in the Arduino IDE - Build profile version 1.1.3
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <mutex>
#include "counterWeb.h"
#include <Arduino_GFX_Library.h> // GFX Library for Arduino - Build profile version 1.7.0
#include "mp3tf16p.h"
#include "scheduler.h"
#include "sctools_certs.h"
#include "interface.h"
#include "darth_vader_helmet.h"
#include "font/Aurebesh_Bold80pt7b.h"
#include "font/Aurebesh_Bold30pt7b.h"
#include "font/hansolov355pt7b.h"

// Neopixels
#define PIXELSPIN 12
#define PIXELSCOUNT 8
uint16_t roundPixels[] = {1, 2, 3, 4, 5, 6};
const int roundPixelsCount = 6;
const int looseSubscriberPixel = 7;
const int gainSubscriberPixel = 0;
Adafruit_NeoPixel pixels(PIXELSCOUNT, PIXELSPIN, NEO_GRB + NEO_KHZ800);

// Display
constexpr int8_t tftDc = 2;
constexpr int8_t tftCs = 15;
constexpr int8_t tftSck = 18;
constexpr int8_t tftMosi = 23;
constexpr int8_t tftMiso = 19;
constexpr int8_t tftReset = 4;
constexpr int32_t tftSpiFrequency = 27000000;
constexpr uint8_t tftRotation = 3;
Arduino_ESP32SPI displayBus(tftDc, tftCs, tftSck, tftMosi, tftMiso);
Arduino_ILI9488_18bit tft(&displayBus, tftReset, tftRotation);

// MP3 Player
#define RXPIN 16
#define TXPIN 17
MP3Player mp3(RXPIN, TXPIN);
int currentVolume = 15;
int soundGainingSubscriber[] = {2, 4, 6, 11}; //Choosen randomly for more fun!
int darthVaderBreathingSound = 12;
int soundGainingSubscriberCount = 4;
int soundLoosingSubscriber = 3;
int soundTwoPlusSubscriber = 9;
int volumeChangeFeedback = 5;

// Rotary Encoder
#define ROTARY_PIN_A 27
#define ROTARY_PIN_B 26
#define ROTARY_PUSH_BUTTON 14
SimpleRotary rotary(ROTARY_PIN_A, ROTARY_PIN_B, ROTARY_PUSH_BUTTON);

// Fonts
const GFXfont *aurebeshCounter = &hansolov355pt7b;
const GFXfont *aurebeshText = &Aurebesh_Bold30pt7b;

// Text positions are measured at the baseline of each custom font.
constexpr int16_t labelBaseline = 134;
constexpr int16_t valueBaseline = 214;
constexpr int16_t subscriberBaselineOffset = 5;

// Colors
constexpr uint16_t counterColor = RGB565_WHITE;
constexpr uint16_t labelColor = 0x7BEF;
constexpr uint16_t tacticalColor = 0x03E0;

// Youtube Statistics
int64_t currentViewCount = -1;
int currentSubscriberCount = -1;
enum Subscriber_Status
{
    NOCHANGE,
    LOOSING,
    GAINING,
};
Subscriber_Status currentSubscriberStatus = NOCHANGE;

// Interface activated by the Rotary Encoder
InterfaceMode interface;

// Task Scheduler called in the Loop function
TaskScheduler scheduler;

// Preferences to store values into non-volatile memory
Preferences prefs;
const char *volumePreference = "volume";
const char *channelIdPreference = "channel_id";
const char *apiKeyPreference = "api_key";
const char *youtubeSettingsPreference = "stats_settings";
std::mutex youtubeSettingsMutex;

YoutubeSettings loadYoutubeSettings()
{
    std::lock_guard<std::mutex> lock(youtubeSettingsMutex);
    // Devices configured before provider selection stored the channel and key separately.
    if (!prefs.isKey(youtubeSettingsPreference))
    {
        return {prefs.getString(channelIdPreference), prefs.getString(apiKeyPreference), false};
    }

    JsonDocument doc;
    if (deserializeJson(doc, prefs.getString(youtubeSettingsPreference)))
    {
        Serial.println("Could not read saved YouTube settings.");
        return {};
    }
    return {doc["channel_id"] | "", doc["api_key"] | "", doc["use_sctools"] | false};
}

bool saveYoutubeSettings(const YoutubeSettings &settings)
{
    JsonDocument doc;
    doc["channel_id"] = settings.channelId;
    doc["api_key"] = settings.apiKey;
    doc["use_sctools"] = settings.useSCTools;

    String storedSettings;
    if (doc.overflowed() || serializeJson(doc, storedSettings) != measureJson(doc))
    {
        return false;
    }

    // Keep the provider and its credentials together in one NVS entry.
    std::lock_guard<std::mutex> lock(youtubeSettingsMutex);
    return prefs.putString(youtubeSettingsPreference, storedSettings) == storedSettings.length();
}

bool isYoutubeChannelId(const String &channelId)
{
    if (channelId.length() != 24 || !channelId.startsWith("UC"))
    {
        return false;
    }
    for (size_t i = 2; i < channelId.length(); ++i)
    {
        char c = channelId[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_'))
        {
            return false;
        }
    }
    return true;
}

void setup()
{
    Serial.begin(115200);

    initPixels();
    initDisplay();
    mp3.initialize();

    prefs.begin("youtube");
    currentVolume = prefs.getInt(volumePreference, 15);

    drawCenteredText("Connect", labelBaseline, aurebeshText, labelColor);
    drawCenteredText("Wifi", valueBaseline, aurebeshText, labelColor);
    initWebServer();
    fetchYoutubeStatistics();
    playDarthVadedBreathing();

    // Scheduled tasks in milliseconds
    scheduler.addTask(showRandomRoundPixels, 10000L);
    scheduler.addTask(fetchYoutubeStatistics, 300000L);
    scheduler.addTask(playDarthVadedBreathing, 3600000L);
    scheduler.addTask(showFastRandomPixels, 950000L);

    // Browser request will be handle by a separate task
    xTaskCreatePinnedToCore(
        handleBrowserCalls,   /* Function to implement the task */
        "handleBrowserCalls", /* Name of the task */
        10000,        /* Stack size in words */
        NULL,         /* Task input parameter */
        1,            /* Priority of the task */
        NULL,         /* Task handle. */
        1);           /* Core where the task should run */
}

void loop()
{
    scheduler.runTasks();
    readInterfaceThroughRotaryEncoder();

    if (rotary.push() == 1)
    {
        // User has acknowledge the change in subscriber count
        currentSubscriberStatus = NOCHANGE;
        interface.setModeNormal();
        showCurrentSubscriberStatus();
        showSubscriberCount();
    }

    if (interface.checkReset())
    {
        showSubscriberCount();
    }
}

// Generates a true random value between minVal (inclusive) and maxVal (exclusive) using ESP32's hardware RNG.
uint32_t espRandomInRange(uint32_t minVal, uint32_t maxVal) {
    return (esp_random() % (maxVal - minVal)) + minVal;
}

// This runs on core 0 for responsiveness
void handleBrowserCalls(void * parameter)
{
    for(;;)
    {
        server.handleClient();
        delay(1); // allow other tasks to run
    }
}

// Interface functions
//

void incrementVolume()
{
    currentVolume++;
    if (currentVolume > 30)
    {
        currentVolume = 0;
    }
    prefs.putInt(volumePreference, currentVolume);
}

void decrementVolume()
{
    currentVolume--;
    if (currentVolume < 0)
    {
        currentVolume = 30;
    }
    prefs.putInt(volumePreference, currentVolume);
}

// Show the interface when the Rotary encoder is used
void readInterfaceThroughRotaryEncoder(void)
{
    int rotary_Value = rotary.rotate();
    if (rotary_Value != 0)
    {
        switch (rotary_Value)
        {
        case 1:
            interface.nextMode();
            break;
        case 2:
            interface.prevMode();
            break;
        }
        switch (interface.getMode())
        {
        case NORMAL:
            showSubscriberCount();
            break;
        case VIEWCOUNT:
            showViewCount();
            break;
        case VOLUME:
            clearScreen();
            drawTactical();
            drawCenteredText("Volume", labelBaseline, aurebeshText, labelColor);
            drawCenteredText(String(currentVolume), valueBaseline, aurebeshText, counterColor);
            while (!interface.checkReset() && rotary.push() == 0)
            {
                rotary_Value = rotary.rotate();
                switch (rotary_Value)
                {
                case 1:
                    drawCenteredText(String(currentVolume), valueBaseline, aurebeshText, RGB565_BLACK);
                    incrementVolume();
                    drawCenteredText(String(currentVolume), valueBaseline, aurebeshText, counterColor);
                    mp3.playTrackNumber(volumeChangeFeedback, currentVolume);
                    interface.resetTime();
                    break;
                case 2:
                    drawCenteredText(String(currentVolume), valueBaseline, aurebeshText, RGB565_BLACK);
                    decrementVolume();
                    drawCenteredText(String(currentVolume), valueBaseline, aurebeshText, counterColor);
                    mp3.playTrackNumber(volumeChangeFeedback, currentVolume);
                    interface.resetTime();
                    break;
                }
            }
            interface.setModeNormal();
            showSubscriberCount();
            break;
        }
    }
}

// Display Functions
//
void initDisplay(void)
{
    tft.begin(tftSpiFrequency);
    tft.setTextWrap(false);
    clearScreen();
}

void drawTactical()
{
    int lineSpacing = tft.width() / 7; // Divide by 7 to get 6 spaces
    for (int i = 1; i <= 6; i++)
    {
        tft.drawLine(i * lineSpacing, 0, i * lineSpacing, tft.height(), tacticalColor);
    }

    for (int i = 1; i <= 4; i++)
    {
        tft.drawCircle(50, tft.height() / 2, i * 50, tacticalColor); // Radius is i * 75 to get a maximum radius of 300
    }

    tft.drawEllipse(tft.width() / 4, tft.height() / 2, tft.width(), tft.height() / 2, tacticalColor);

    tft.drawEllipse(tft.width() / 4, tft.height() / 2, tft.width() / 2, tft.height() / 4, tacticalColor);
    tft.drawEllipse(tft.width() / 4, tft.height() / 2, tft.width() / 3, tft.height() / 8, tacticalColor);
}

void showViewCount(void)
{
    clearScreen();
    drawTactical();
    drawCenteredText("ViewCount", labelBaseline, aurebeshText, labelColor);
    drawCenteredText(String(currentViewCount), valueBaseline, aurebeshText, counterColor);
}

void drawHTTPIndicator(uint16_t color)
{
    int lineSpacing = tft.width() / 7; // Divide by 7 to get 6 spaces
    for (int i = 1; i <= 6; i++)
    {
        tft.fillRect((i - 1) * lineSpacing + 10, tft.height() - 10, espRandomInRange(15, 30), 10, color);
    }
}

void drawCenteredText(const String &text, int16_t baseline, const GFXfont *font, uint16_t color)
{
    Serial.println(text);
    tft.setFont(font);
    tft.setTextColor(color);

    int16_t boundsX, boundsY;
    uint16_t textWidth, textHeight;
    tft.getTextBounds(text.c_str(), 0, 0, &boundsX, &boundsY, &textWidth, &textHeight);
    tft.setCursor((tft.width() - textWidth) / 2 - boundsX, baseline);
    tft.print(text);
}

// Neopixels functions
//
void initPixels(void)
{
    pixels.begin();
    pixels.clear();
    pixels.show();
}

void clearScreen(void)
{
    tft.fillScreen(RGB565_BLACK);
}

void showSubscriberCount(void)
{
    clearScreen();
    drawTactical();

    String displayCount;

    // Format subscriber count
    if (currentSubscriberCount >= 10000) {
        float formattedCount = currentSubscriberCount / 1000.0; // Convert to thousands
        displayCount = String(formattedCount, 1) + "K"; // 1 decimal place + "K"
    } else {
        displayCount = String(currentSubscriberCount); // Use the plain number for smaller counts
    }

    drawCenteredText(displayCount, tft.height() / 2 + subscriberBaselineOffset, aurebeshCounter, counterColor);
}

void showRainbowPixels(void)
{
    for (int i = 1; i < 50; i++)
    {
        pixels.rainbow(0, i);
        pixels.show();
        delay(100);
    }
    pixels.clear();
    pixels.show();
}

void showLoosingSubscriberPixels(void)
{
    for (int i = 0; i < pixels.numPixels(); i++)
    {
        pixels.setPixelColor(i, pixels.Color(255, 165, 0));
    }
    pixels.show();

    unsigned long c = millis();

    while (millis() - c < 4000)
    {
        delay(50);
        pixels.setBrightness(espRandomInRange(0,255));
        pixels.show();
    }

    pixels.clear();
    pixels.show();
}

void showFastRandomPixels(void)
{
    unsigned long c = millis();
    while (millis() - c < 10000)
    {
        showRandomRoundPixels();
        delay(200);
    }
}

void showRandomRoundPixels(void)
{
    // Determine the number of pixels to change (up to 3)
    int numPixelsToChange = min(3, roundPixelsCount);

    // Clear all pixels in roundPixels
    for (int i = 0; i < roundPixelsCount; i++)
    {
        pixels.setPixelColor(roundPixels[i], pixels.Color(0, 0, 0));
    }

    // Show the cleared pixels
    pixels.show();

    // Change color of up to 3 random pixels
    for (int i = 0; i < numPixelsToChange; i++)
    {
        // Get a random index within the roundPixels array
        int index = espRandomInRange(0,roundPixelsCount);
        // Set the color of the pixel at the random index
        pixels.setPixelColor(roundPixels[index], pixels.Color(0, 0, 32));
    }

    // Show the newly colored pixels
    pixels.show();
    showCurrentSubscriberStatus();
}

void setColorAllRoundPixels(uint32_t color)
{
    for (int i = 0; i < roundPixelsCount; i++)
    {
        pixels.setPixelColor(roundPixels[i], color);
    }
}

void showCurrentSubscriberStatus(void)
{
    pixels.setPixelColor(gainSubscriberPixel, pixels.Color(0, 0, 0));
    pixels.setPixelColor(looseSubscriberPixel, pixels.Color(0, 0, 0));

    switch (currentSubscriberStatus)
    {
    case GAINING:
        pixels.setPixelColor(gainSubscriberPixel, pixels.Color(0, 255, 0));
        break;

    case LOOSING:
        pixels.setPixelColor(looseSubscriberPixel, pixels.Color(255, 0, 0));
        /* code */
        break;
    }
    pixels.show();
}

// MP3 Functions
//
void playDarthVadedBreathing(void)
{
    uint32_t pause;
    clearScreen();
    const uint8_t *helmet = darth_vader_helmet;
    tft.drawBitmap((tft.width() - 344) / 2, 0, helmet, 344, 320, RGB565_RED, RGB565_BLACK);

    mp3.playTrackNumber(darthVaderBreathingSound, currentVolume);
    delay(500);
    for (int i = 0; i < 2; i++)
    {
        // Inspiration
        pause = 1096 / 255;
        for (int i = 0; i <= 255; i++)
        {
            pixels.setBrightness(i);
            setColorAllRoundPixels(pixels.Color(255, 0, 0));
            pixels.setPixelColor(looseSubscriberPixel, pixels.Color(255, 0, 0));
            pixels.setPixelColor(gainSubscriberPixel, pixels.Color(255, 0, 0));
            pixels.show();
            delay(pause);
        }
        // Expiration
        pause = 1550 / 255;
        for (int i = 255; i >= 0; i--)
        {
            pixels.setBrightness(i);
            setColorAllRoundPixels(pixels.Color(255, 0, 0));
            pixels.setPixelColor(looseSubscriberPixel, pixels.Color(255, 0, 0));
            pixels.setPixelColor(gainSubscriberPixel, pixels.Color(255, 0, 0));
            pixels.show();
            delay(pause);
        }
    }
    pixels.setBrightness(255);
    pixels.clear();
    pixels.show();
    clearScreen();
    showSubscriberCount();
}

void fetchYoutubeStatistics()
{
    static String lastChannelId;
    static bool lastUsedSCTools = false;

    const YoutubeSettings settings = loadYoutubeSettings();
    if (!isYoutubeChannelId(settings.channelId))
    {
        Serial.println("Configure a valid channel ID in YouTube settings.");
        drawHTTPIndicator(RGB565_RED);
        return;
    }

    int subscriberCount;
    int64_t viewCount;
    bool useSCTools = settings.useSCTools || settings.apiKey.isEmpty();
    bool fetched = getYoutubeStatistics(settings, useSCTools, subscriberCount, viewCount);
    if (!fetched && !useSCTools)
    {
        Serial.println("YouTube Data API request failed. Trying SCTools.");
        useSCTools = true;
        fetched = getYoutubeStatistics(settings, useSCTools, subscriberCount, viewCount);
    }
    if (!fetched)
    {
        drawHTTPIndicator(RGB565_RED);
        return;
    }

    const bool viewsChanged = viewCount != currentViewCount;
    currentViewCount = viewCount;
    if (lastChannelId != settings.channelId || lastUsedSCTools != useSCTools)
    {
        // The first reading from a channel or provider establishes its notification baseline.
        lastChannelId = settings.channelId;
        lastUsedSCTools = useSCTools;
        currentSubscriberCount = subscriberCount;
        currentSubscriberStatus = NOCHANGE;
        if (interface.getMode() == NORMAL)
        {
            showSubscriberCount();
        }
    }
    else
    {
        applyNewSubscriberCount(subscriberCount);
    }
    if (viewsChanged && interface.getMode() == VIEWCOUNT)
    {
        showViewCount();
    }
    drawHTTPIndicator(RGB565_LIME);
}

void applyNewSubscriberCount(int newSubscriberCount)
{
    int sound;
    if (newSubscriberCount != currentSubscriberCount)
    {
        if (newSubscriberCount > currentSubscriberCount)
        {
            if (newSubscriberCount - currentSubscriberCount > 1 && currentSubscriberCount < 1000)
            {
                sound = soundTwoPlusSubscriber;
            }
            else
            {
                sound = soundGainingSubscriber[espRandomInRange(0,soundGainingSubscriberCount)];
            }
            currentSubscriberStatus = GAINING;
            currentSubscriberCount = newSubscriberCount;
        }
        else
        {
            sound = soundLoosingSubscriber;
            currentSubscriberStatus = LOOSING;
            currentSubscriberCount = newSubscriberCount;
        }
        mp3.playTrackNumber(sound, currentVolume);
        if (currentSubscriberStatus == GAINING)
        {
            showRainbowPixels();
        }
        else
        {
            showLoosingSubscriberPixels();
        }
        showSubscriberCount();
        showCurrentSubscriberStatus();
    }
}

bool parseYoutubeCount(JsonVariantConst value, int64_t &count)
{
    if (value.is<int64_t>())
    {
        count = value.as<int64_t>();
        return count >= 0;
    }

    // YouTube returns decimal strings, while SCTools returns JSON integers.
    const JsonString jsonDigits = value.as<JsonString>();
    const char *digits = jsonDigits.c_str();
    if (digits == nullptr || *digits < '0' || *digits > '9')
    {
        return false;
    }
    char *end = nullptr;
    errno = 0;
    count = std::strtoll(digits, &end, 10);
    return errno != ERANGE && static_cast<size_t>(end - digits) == jsonDigits.size();
}

bool getYoutubeStatistics(const YoutubeSettings &settings, bool useSCTools, int &subscriberCount, int64_t &viewCount)
{
    NetworkClientSecure sctoolsClient;
    HTTPClient http;
    bool started;
    if (useSCTools)
    {
        String url = "https://ests.sctools.org/api/get/channel/";
        url += settings.channelId;
        sctoolsClient.setCACert(sctoolsRootCertificates);
        sctoolsClient.setHandshakeTimeout(5);
        started = http.begin(sctoolsClient, url);
    }
    else
    {
        String url = "https://youtube.googleapis.com/youtube/v3/channels?part=statistics&id=";
        url += settings.channelId;
        url += "&fields=items/statistics/subscriberCount,items/statistics/viewCount&key=";
        url += settings.apiKey;
        started = http.begin(url);
    }
    if (!started)
    {
        Serial.println("Could not start the statistics request.");
        return false;
    }

    const int status = http.GET();
    if (status != HTTP_CODE_OK)
    {
        Serial.printf("Statistics request failed (HTTP %d).\n", status);
        http.end();
        return false;
    }

    JsonDocument doc;
    const DeserializationError error = deserializeJson(doc, http.getString());
    http.end();
    if (error)
    {
        Serial.printf("Could not read statistics response: %s\n", error.c_str());
        return false;
    }
    if (useSCTools && settings.channelId != (doc["info"]["id"] | ""))
    {
        Serial.println("SCTools response did not identify the requested channel.");
        return false;
    }

    const JsonObjectConst stats = useSCTools
        ? doc["stats"].as<JsonObjectConst>()
        : doc["items"][0]["statistics"].as<JsonObjectConst>();
    int64_t parsedSubscribers;
    int64_t parsedViews;
    if (!parseYoutubeCount(stats[useSCTools ? "apiCount" : "subscriberCount"], parsedSubscribers) ||
        parsedSubscribers > INT_MAX || !parseYoutubeCount(stats["viewCount"], parsedViews))
    {
        Serial.println("Statistics response did not contain valid subscriber and view counts.");
        return false;
    }

    subscriberCount = static_cast<int>(parsedSubscribers);
    viewCount = parsedViews;
    return true;
}
