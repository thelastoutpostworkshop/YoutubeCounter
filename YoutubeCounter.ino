#include <Adafruit_NeoPixel.h>  // Install with the library manager in the Arduino IDE - Build profile version 1.15.6
#include <HTTPClient.h>         // Included with Espressif ESP32 Core - Build profile version 3.3.12
#include <ArduinoJson.h>        // Install with the library manager in the Arduino IDE - Build profile version 7.4.3
#include <NetworkClientSecure.h>
#include <Preferences.h>        // Included with Espressif ESP32 Core - Build profile version 3.3.12
#include <SimpleRotary.h>       // Install with the library manager in the Arduino IDE - Build profile version 1.1.3
#include <atomic>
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
int savedVolume = 15;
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

struct YoutubeStatistics
{
    char channelId[25];
    int subscriberCount;
    int64_t viewCount;
    uint32_t settingsRevision;
    bool useSCTools;
    bool available;
};

QueueHandle_t youtubeStatisticsQueue = nullptr;
std::atomic<uint32_t> youtubeSettingsRevision{0};
uint16_t httpIndicatorColor = RGB565_RED;

enum class PixelEffect { None, Rainbow, Loss, FastRandom, Breathing };
PixelEffect pixelEffect = PixelEffect::None;
uint32_t pixelEffectStartedAt = 0;
uint32_t pixelFramePeriod = 0;
uint32_t pixelEffectDuration = 0;
uint32_t lastPixelFrame = UINT32_MAX;
constexpr uint32_t breathingIntroMs = 500;
constexpr uint32_t inhaleMs = 1096;
constexpr uint32_t exhaleMs = 1550;

void startPixelEffect(PixelEffect effect, uint32_t framePeriod, uint32_t duration);
void fetchYoutubeStatistics(YoutubeStatistics &result);

bool firmwareCodeVisible = false;
uint32_t firmwareCodeShownAt = 0;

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
    if (prefs.putString(youtubeSettingsPreference, storedSettings) != storedSettings.length())
    {
        return false;
    }
    ++youtubeSettingsRevision;
    return true;
}

bool isUrlSafeToken(const String &token)
{
    for (size_t i = 0; i < token.length(); ++i)
    {
        const char c = token[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_'))
        {
            return false;
        }
    }
    return true;
}

bool isYoutubeChannelId(const String &channelId)
{
    return channelId.length() == 24 && channelId.startsWith("UC") && isUrlSafeToken(channelId);
}

bool isYoutubeApiKey(const String &apiKey)
{
    return !apiKey.isEmpty() && apiKey.length() <= 128 && isUrlSafeToken(apiKey);
}

void setup()
{
    Serial.begin(115200);
    Serial.println("Starting YouTube Counter.");

    Serial.println("Initializing LEDs and display...");
    initPixels();
    initDisplay();
    Serial.println("Initializing audio...");
    mp3.initialize();

    Serial.println("Loading saved settings...");
    if (!prefs.begin("youtube"))
    {
        Serial.println("Could not open saved settings.");
    }
    const int storedVolume = prefs.getInt(volumePreference, 15);
    savedVolume = currentVolume = constrain(storedVolume, 0, 30);

    initWebServer();
    if (xTaskCreate(handleBrowserCalls, "Web server", 10000, nullptr, 1, nullptr) != pdPASS)
    {
        Serial.println("Could not start the web server task.");
    }

    youtubeStatisticsQueue = xQueueCreate(1, sizeof(YoutubeStatistics));
    if (youtubeStatisticsQueue == nullptr ||
        xTaskCreate(pollYoutubeStatistics, "YouTube stats", 10240, nullptr, 1, nullptr) != pdPASS)
    {
        Serial.println("Could not start the statistics task.");
    }

    playDarthVadedBreathing();

    // Scheduled tasks in milliseconds
    scheduler.addTask(showRandomRoundPixels, 10000L);
    scheduler.addTask(playDarthVadedBreathing, 3600000L);
    scheduler.addTask(showFastRandomPixels, 950000L);
}

void loop()
{
    updatePixelEffect();
    applyPendingYoutubeStatistics();
    scheduler.runTasks();
    readInterfaceThroughRotaryEncoder();
    if (pixelEffect == PixelEffect::None)
    {
        runPendingWebCommand();
    }

    const uint8_t button = rotary.pushType(1500);
    if (button != 0)
    {
        saveVolume();
        interface.setModeNormal();
        currentSubscriberStatus = NOCHANGE;
        showCurrentSubscriberStatus();
        firmwareCodeVisible = false;
        if (button == 2)
        {
            showFirmwareUploadCode();
        }
        else
        {
            showCurrentScreen();
        }
    }
    else if (interface.checkReset())
    {
        saveVolume();
        showCurrentScreen();
    }
    if (firmwareCodeVisible && millis() - firmwareCodeShownAt >= firmwareUploadCodeLifetime)
    {
        firmwareCodeVisible = false;
        showCurrentScreen();
    }
    delay(1);
}

// Generates a true random value between minVal (inclusive) and maxVal (exclusive) using ESP32's hardware RNG.
uint32_t espRandomInRange(uint32_t minVal, uint32_t maxVal) {
    return (esp_random() % (maxVal - minVal)) + minVal;
}

// Network handlers enqueue hardware actions for the Arduino loop.
void handleBrowserCalls(void * parameter)
{
    for(;;)
    {
        serviceWebServer();
        delay(1);
    }
}

// Interface functions
//

void saveVolume()
{
    if (currentVolume != savedVolume)
    {
        if (prefs.putInt(volumePreference, currentVolume) == sizeof(int32_t))
        {
            savedVolume = currentVolume;
        }
        else
        {
            Serial.println("Could not save the volume.");
        }
    }
}

void readInterfaceThroughRotaryEncoder(void)
{
    const uint8_t rotation = rotary.rotate();
    if (rotation != 1 && rotation != 2)
    {
        return;
    }

    firmwareCodeVisible = false;
    if (interface.getMode() == VOLUME)
    {
        currentVolume = (currentVolume + (rotation == 1 ? 1 : 30)) % 31;
        interface.resetTime();
        showCurrentScreen();
        mp3.playTrackNumber(volumeChangeFeedback, currentVolume);
        return;
    }
    if (rotation == 1)
    {
        interface.nextMode();
    }
    else
    {
        interface.prevMode();
    }
    showCurrentScreen();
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
    drawCenteredText(currentViewCount < 0 ? String("--") : String(currentViewCount),
                     valueBaseline, aurebeshText, counterColor);
}

void drawHTTPIndicator()
{
    const int lineSpacing = tft.width() / 7;
    for (int i = 1; i <= 6; i++)
    {
        tft.fillRect((i - 1) * lineSpacing + 10, tft.height() - 10, 24, 10, httpIndicatorColor);
    }
}

void drawCenteredText(const String &text, int16_t baseline, const GFXfont *font, uint16_t color)
{
    tft.setFont(font);
    tft.setTextSize(1);
    tft.setTextColor(color);

    int16_t boundsX, boundsY;
    uint16_t textWidth, textHeight;
    tft.getTextBounds(text.c_str(), 0, 0, &boundsX, &boundsY, &textWidth, &textHeight);
    if (textWidth > tft.width())
    {
        tft.setFont();
        tft.setTextSize(3);
        tft.getTextBounds(text.c_str(), 0, 0, &boundsX, &boundsY, &textWidth, &textHeight);
        baseline -= textHeight;
    }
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

    if (currentSubscriberCount < 0)
    {
        displayCount = "--";
    }
    else if (currentSubscriberCount >= 1000000000)
    {
        displayCount = String(currentSubscriberCount / 1000000000.0, 1) + "B";
    }
    else if (currentSubscriberCount >= 1000000)
    {
        displayCount = String(currentSubscriberCount / 1000000.0, 1) + "M";
    }
    else if (currentSubscriberCount >= 10000)
    {
        displayCount = String(currentSubscriberCount / 1000.0, 1) + "K";
    }
    else
    {
        displayCount = String(currentSubscriberCount);
    }

    drawCenteredText(displayCount, tft.height() / 2 + subscriberBaselineOffset, aurebeshCounter, counterColor);
}

void showCurrentScreen()
{
    if (firmwareCodeVisible)
    {
        return;
    }
    switch (interface.getMode())
    {
    case VOLUME:
        clearScreen();
        drawTactical();
        drawCenteredText("Volume", labelBaseline, aurebeshText, labelColor);
        drawCenteredText(String(currentVolume), valueBaseline, aurebeshText, counterColor);
        break;
    case VIEWCOUNT:
        showViewCount();
        break;
    default:
        showSubscriberCount();
        break;
    }
    drawHTTPIndicator();
}

void showFirmwareUploadCode()
{
    char code[9];
    snprintf(code, sizeof(code), "%08lu", static_cast<unsigned long>(createFirmwareUploadCode()));
    firmwareCodeShownAt = millis();
    firmwareCodeVisible = true;
    clearScreen();
    drawCenteredText("Update Code", labelBaseline, aurebeshText, labelColor);
    drawCenteredText(code, valueBaseline, aurebeshText, counterColor);
}

void startPixelEffect(PixelEffect effect, uint32_t framePeriod, uint32_t duration)
{
    pixelEffect = effect;
    pixelEffectStartedAt = millis();
    pixelFramePeriod = framePeriod;
    pixelEffectDuration = duration;
    lastPixelFrame = UINT32_MAX;
}

void showRainbowPixels(void)
{
    startPixelEffect(PixelEffect::Rainbow, 100, 4900);
}

void showFastRandomPixels(void)
{
    if (pixelEffect == PixelEffect::None)
    {
        startPixelEffect(PixelEffect::FastRandom, 200, 10000);
    }
}

void setSubscriberStatusPixels()
{
    pixels.setPixelColor(gainSubscriberPixel, currentSubscriberStatus == GAINING ? pixels.Color(0, 255, 0) : 0);
    pixels.setPixelColor(looseSubscriberPixel, currentSubscriberStatus == LOOSING ? pixels.Color(255, 0, 0) : 0);
}

void renderRandomRoundPixels()
{
    pixels.clear();
    for (int i = 0; i < 3; ++i)
    {
        pixels.setPixelColor(roundPixels[espRandomInRange(0, roundPixelsCount)], pixels.Color(0, 0, 32));
    }
    setSubscriberStatusPixels();
    pixels.show();
}

void showRandomRoundPixels(void)
{
    if (pixelEffect == PixelEffect::None)
    {
        renderRandomRoundPixels();
    }
}

void showCurrentSubscriberStatus(void)
{
    if (pixelEffect == PixelEffect::None)
    {
        setSubscriberStatusPixels();
        pixels.show();
    }
}

void updatePixelEffect()
{
    if (pixelEffect == PixelEffect::None)
    {
        return;
    }
    const uint32_t elapsed = millis() - pixelEffectStartedAt;
    if (elapsed >= pixelEffectDuration)
    {
        const bool restoreScreen = pixelEffect == PixelEffect::Breathing;
        pixelEffect = PixelEffect::None;
        pixels.clear();
        showCurrentSubscriberStatus();
        if (restoreScreen)
        {
            showCurrentScreen();
        }
        return;
    }

    const uint32_t frame = elapsed / pixelFramePeriod;
    if (frame == lastPixelFrame)
    {
        return;
    }
    lastPixelFrame = frame;
    switch (pixelEffect)
    {
    case PixelEffect::Rainbow:
        pixels.rainbow(0, frame + 1);
        break;
    case PixelEffect::Loss:
    {
        const uint32_t level = frame == 0 ? 255 : espRandomInRange(0, 256);
        pixels.fill(pixels.Color(level, 165 * level / 255, 0));
        break;
    }
    case PixelEffect::FastRandom:
        renderRandomRoundPixels();
        return;
    case PixelEffect::Breathing:
    {
        const uint32_t cycle = elapsed < breathingIntroMs ? 0 : (elapsed - breathingIntroMs) % (inhaleMs + exhaleMs);
        const uint32_t level = cycle < inhaleMs ? cycle * 255 / inhaleMs : (inhaleMs + exhaleMs - cycle) * 255 / exhaleMs;
        pixels.fill(pixels.Color(level, 0, 0));
        break;
    }
    default:
        return;
    }
    pixels.show();
}

void playDarthVadedBreathing(void)
{
    if (pixelEffect != PixelEffect::None)
    {
        return;
    }
    if (!firmwareCodeVisible)
    {
        clearScreen();
        tft.drawBitmap((tft.width() - 344) / 2, 0, darth_vader_helmet, 344, 320, RGB565_RED, RGB565_BLACK);
    }
    mp3.playTrackNumber(darthVaderBreathingSound, currentVolume);
    startPixelEffect(PixelEffect::Breathing, 8, breathingIntroMs + 2 * (inhaleMs + exhaleMs));
}

void pollYoutubeStatistics(void *parameter)
{
    constexpr uint32_t refreshInterval = 300000;
    uint32_t lastPoll = 0;
    uint32_t lastSettingsRevision = 0;
    bool wasConnected = false;
    for (;;)
    {
        const bool connected = WiFi.status() == WL_CONNECTED;
        const uint32_t revision = youtubeSettingsRevision.load();
        if (connected && (!wasConnected || revision != lastSettingsRevision || millis() - lastPoll >= refreshInterval))
        {
            YoutubeStatistics result{};
            result.settingsRevision = revision;
            fetchYoutubeStatistics(result);
            xQueueOverwrite(youtubeStatisticsQueue, &result);
            lastPoll = millis();
            lastSettingsRevision = revision;
        }
        else if (!connected && wasConnected)
        {
            YoutubeStatistics unavailable{};
            unavailable.settingsRevision = revision;
            xQueueOverwrite(youtubeStatisticsQueue, &unavailable);
        }
        wasConnected = connected;
        delay(250);
    }
}

void fetchYoutubeStatistics(YoutubeStatistics &result)
{
    const YoutubeSettings settings = loadYoutubeSettings();
    if (!isYoutubeChannelId(settings.channelId))
    {
        Serial.println("Configure a valid channel ID in YouTube settings.");
        return;
    }

    bool useSCTools = settings.useSCTools || !isYoutubeApiKey(settings.apiKey);
    result.available = getYoutubeStatistics(settings, useSCTools, result.subscriberCount, result.viewCount);
    if (!result.available && !useSCTools)
    {
        Serial.println("YouTube Data API request failed. Trying SCTools.");
        useSCTools = true;
        result.available = getYoutubeStatistics(settings, useSCTools, result.subscriberCount, result.viewCount);
    }
    result.useSCTools = useSCTools;
    settings.channelId.toCharArray(result.channelId, sizeof(result.channelId));
}

void applyPendingYoutubeStatistics()
{
    static String lastChannelId;
    static bool lastUsedSCTools = false;

    YoutubeStatistics result;
    if (youtubeStatisticsQueue == nullptr || xQueueReceive(youtubeStatisticsQueue, &result, 0) != pdTRUE ||
        result.settingsRevision != youtubeSettingsRevision.load())
    {
        return;
    }

    httpIndicatorColor = result.available ? RGB565_LIME : RGB565_RED;
    if (result.available)
    {
        const bool viewsChanged = result.viewCount != currentViewCount;
        currentViewCount = result.viewCount;
        if (lastChannelId != result.channelId || lastUsedSCTools != result.useSCTools)
        {
            // Establish a silent baseline for a new channel or provider.
            lastChannelId = result.channelId;
            lastUsedSCTools = result.useSCTools;
            currentSubscriberCount = result.subscriberCount;
            currentSubscriberStatus = NOCHANGE;
            showCurrentSubscriberStatus();
            if (interface.getMode() == NORMAL && pixelEffect != PixelEffect::Breathing)
            {
                showCurrentScreen();
            }
        }
        else
        {
            applyNewSubscriberCount(result.subscriberCount);
        }
        if (viewsChanged && interface.getMode() == VIEWCOUNT)
        {
            showCurrentScreen();
        }
    }
    if (!firmwareCodeVisible)
    {
        drawHTTPIndicator();
    }
}

void playSubscriberEffect(bool gain, bool multiple)
{
    int sound = soundLoosingSubscriber;
    if (gain)
    {
        sound = multiple
            ? soundTwoPlusSubscriber
            : soundGainingSubscriber[espRandomInRange(0, soundGainingSubscriberCount)];
        showRainbowPixels();
    }
    else
    {
        startPixelEffect(PixelEffect::Loss, 50, 4000);
    }
    mp3.playTrackNumber(sound, currentVolume);
}

void playSubscriberDemo(int delta)
{
    playSubscriberEffect(delta > 0, delta > 1 && currentSubscriberCount < 1000);
}

void applyNewSubscriberCount(int newSubscriberCount)
{
    if (newSubscriberCount == currentSubscriberCount)
    {
        return;
    }
    const bool gain = newSubscriberCount > currentSubscriberCount;
    const bool multiple = gain && currentSubscriberCount < 1000 &&
                          static_cast<int64_t>(newSubscriberCount) - currentSubscriberCount > 1;
    currentSubscriberCount = newSubscriberCount;
    currentSubscriberStatus = gain ? GAINING : LOOSING;
    playSubscriberEffect(gain, multiple);
    if (interface.getMode() == NORMAL)
    {
        showCurrentScreen();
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
    NetworkClientSecure client;
    client.setCACert(useSCTools ? sctoolsRootCertificates : youtubeRootCertificates);
    client.setHandshakeTimeout(5);

    HTTPClient http;
    http.setConnectTimeout(5000);
    http.setTimeout(5000);
    // A direct stream on an HTTP/1.0 connection avoids buffering the whole reply.
    http.useHTTP10(true);

    String url;
    if (useSCTools)
    {
        url = "https://ests.sctools.org/api/get/channel/";
        url += settings.channelId;
    }
    else
    {
        url = "https://youtube.googleapis.com/youtube/v3/channels?part=statistics&id=";
        url += settings.channelId;
        url += "&fields=items/statistics/subscriberCount,items/statistics/viewCount";
    }
    if (!http.begin(client, url))
    {
        Serial.println("Could not start the statistics request.");
        return false;
    }
    if (!useSCTools)
    {
        http.addHeader("X-Goog-Api-Key", settings.apiKey);
    }

    const int status = http.GET();
    if (status != HTTP_CODE_OK)
    {
        Serial.printf("Statistics request failed (HTTP %d).\n", status);
        http.end();
        return false;
    }

    JsonDocument filter;
    if (useSCTools)
    {
        filter["info"]["id"] = true;
        filter["stats"]["apiCount"] = true;
        filter["stats"]["viewCount"] = true;
    }
    else
    {
        filter["items"][0]["statistics"]["subscriberCount"] = true;
        filter["items"][0]["statistics"]["viewCount"] = true;
    }
    JsonDocument doc;
    const DeserializationError error = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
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
