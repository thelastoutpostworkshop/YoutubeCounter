// Web server Functions
//
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <freertos/queue.h>
#include <mutex>
#include <esp_random.h>
#include "secrets.h"

WebServer server(80);

// Web server host name
const char *hostName = "youtube";

// CSS for the web application
const char *css = "<style>\
                          .column {\
                            width: 50%;\
                            padding: 10px;\
                            box-sizing: border-box;\
                          }\
                          .separator {\
                            width: 2px;\
                            background: #ddd;\
                            height: 100%;\
                            position: absolute;\
                            left: 50%;\
                            top: 0;\
                          }\
                          .left { float: left; }\
                          .right { float: right; }\
                          h1 { text-align: center; }\
                    .label {\
                      font-weight: bold;\
                      font-size: 25px;\
                    }\
                    input[type=\"text\"], input[type=\"password\"], select {\
                      background-color: #f3f3f3;\
                      border: 1px solid #ccc;\
                      padding: 10px;\
                      width: 50%;\
                      box-sizing: border-box;\
                      font-size: 25px;\
                    }\
                    input[type=\"submit\"] {\
                      background-color: #008800;\
                      color: white;\
                      border: none;\
                      padding: 10px;\
                      text-transform: uppercase;\
                      cursor: pointer;\
                      font-size: 25px;\
                      margin-top: 10px;\
                      width: 50%;\
                    }\
                    input[type=\"submit\"]:hover {\
                      background-color: #006600;\
                    }\
                          button {\
                            font-size: 40px;\
                            padding: 15px;\
                            width: 90%;\
                            box-sizing: border-box;\
                            margin: 20px 5%;\
                            border-radius: 25px;\
                            transition: background-color 0.3s, transform 0.3s;\
                          }\
                          button:hover {\
                            background-color: #ddd;\
                          }\
                          button:active {\
                            transform: scale(0.95);\
                          }\
                          </style>";

const char *uploadEndpoint = "/upload";
const char *uploadCodeHeader = "X-Upload-Code";
const char *youtubeSettingsEndpoint = "/youtube_settings";
const char *saveYoutubeSettingsEndpoint = "/save_youtube_settings";

using WebCommand = void (*)();
constexpr size_t webCommandCapacity = 4;
StaticQueue_t webCommandQueueState;
uint8_t webCommandItems[webCommandCapacity * sizeof(WebCommand)];
QueueHandle_t webCommandQueue = nullptr;

void showRainbowPixels();
void playDarthVadedBreathing();
void showFastRandomPixels();
void playSubscriberDemo(int delta);

struct YoutubeSettings
{
    String channelId;
    String apiKey;
    bool useSCTools = false;
};

YoutubeSettings loadYoutubeSettings();
bool saveYoutubeSettings(const YoutubeSettings &settings);
bool isYoutubeChannelId(const String &channelId);
bool isYoutubeApiKey(const String &apiKey);

struct Command
{
    const char *name;
    const char *endpoint;
    WebCommand handler;
};

const Command webCommands[] = {
    {"Rainbow", "/show_rainbow", showRainbowPixels},
    {"Fast Random", "/show_fastrandom", showFastRandomPixels},
    {"Darth Vader Breathing", "/darth_vader", playDarthVadedBreathing},
    {"Demo Add 1 Subscriber", "/demo_plus_one_subscriber", [] { playSubscriberDemo(1); }},
    {"Demo Remove 1 Subscriber", "/demo_minus_one_subscriber", [] { playSubscriberDemo(-1); }},
    {"Demo Add 2 Subscribers", "/demo_plus_two_subscriber", [] { playSubscriberDemo(2); }},
};

bool allowWebMutation()
{
    if (server.header("Sec-Fetch-Site") == "cross-site")
    {
        return false;
    }
    const String origin = server.header("Origin");
    if (origin.isEmpty())
    {
        return true;
    }
    const String host = server.hostHeader();
    return !host.isEmpty() && origin.equalsIgnoreCase(String("http://") + host);
}

void queueWebCommand(WebCommand command)
{
    if (!allowWebMutation())
    {
        server.send(403, "text/plain", "Open the counter's local web page to send commands.");
        return;
    }
    if (webCommandQueue == nullptr || xQueueSend(webCommandQueue, &command, 0) != pdTRUE)
    {
        server.send(503, "text/plain", "The counter is busy. Try again shortly.");
        return;
    }
    server.send(202, "text/plain", "Command queued.");
}

void runPendingWebCommand()
{
    WebCommand command;
    if (webCommandQueue != nullptr && xQueueReceive(webCommandQueue, &command, 0) == pdTRUE)
    {
        command();
    }
}

String escapeHtml(String value)
{
    value.replace("&", "&amp;");
    value.replace("<", "&lt;");
    value.replace(">", "&gt;");
    value.replace("'", "&#39;");
    value.replace("\"", "&quot;");
    return value;
}

void handleHello()
{
    String html = css;
    html += "<div style='border: 2px solid #008800; background-color: #e6f7e6; padding: 10px; border-radius: 10px; margin: 10px; font-size: 24px;'>URL ";
    html += hostName;
    html += ".local<br>IP address ";
    html += WiFi.localIP().toString();
    html += "<br>Connected to ";
    html += escapeHtml(WiFi.SSID());
    html += "</div><div class='separator'></div><div class='column left'>"
            "<h1>Commands</h1><p id='command-status' role='status'></p>";
    for (const Command &command : webCommands)
    {
        html += "<button type='button' data-command='";
        html += command.endpoint;
        html += "'>";
        html += command.name;
        html += "</button><br>";
    }
    html += "</div><div class='column right'><h1>Settings</h1>"
            "<form action='/update'><button>Upload code</button></form>"
            "<form action='";
    html += youtubeSettingsEndpoint;
    html += "'><button>YouTube settings</button></form></div>"
            "<script>"
            "const statusText = document.getElementById('command-status');"
            "document.querySelectorAll('[data-command]').forEach(button => {"
            "  button.addEventListener('click', async () => {"
            "    button.disabled = true;"
            "    try {"
            "      const response = await fetch(button.dataset.command, {method: 'POST'});"
            "      statusText.textContent = await response.text();"
            "    } catch {"
            "      statusText.textContent = 'Could not send the command.';"
            "    } finally {"
            "      button.disabled = false;"
            "    }"
            "  });"
            "});"
            "</script>";
    server.send(200, "text/html", html);
}

void handleConfigureYoutubeSettings(void)
{
    server.sendHeader("Connection", "close");

    const YoutubeSettings settings = loadYoutubeSettings();
    String html = css;
    html += "<form action='";
    html += saveYoutubeSettingsEndpoint;
    html += "' method='post'>"
            "<label class='label' for='provider'>Statistics source</label><br>"
            "<select id='provider' name='provider'>"
            "<option value='youtube'";
    html += settings.useSCTools ? "" : " selected";
    html += ">YouTube with SCTools fallback</option><option value='sctools'";
    html += settings.useSCTools ? " selected" : "";
    html += ">SCTools (no API key)</option></select><br>"
            "<label class='label' for='channel_id'>Channel ID</label><br>"
            "<input type='text' id='channel_id' name='channel_id' value='";
    html += escapeHtml(settings.channelId);
    html += "' required><br><div id='api-key-setting'";
    html += settings.useSCTools ? " hidden" : "";
    html += "><label class='label' for='api_key'>API key</label><br>"
            "<input type='password' id='api_key' name='api_key' autocomplete='new-password'";
    html += settings.useSCTools ? " disabled" : "";
    html += "><br><small>Leave blank to keep your saved key. The counter uses SCTools if no key is saved.</small></div>"
            "<input type='submit' value='Save settings'></form>"
            "<script>"
            "const provider = document.getElementById('provider');"
            "provider.addEventListener('change', () => {"
            "    const keyless = provider.value === 'sctools';"
            "    document.getElementById('api-key-setting').hidden = keyless;"
            "    document.getElementById('api_key').disabled = keyless;"
            "});"
            "</script>";
    server.send(200, "text/html", html);
}

constexpr uint32_t firmwareUploadCodeLifetime = 60000;
std::mutex firmwareUploadCodeMutex;
uint32_t firmwareUploadCode = 0;
uint32_t firmwareUploadCodeCreated = 0;

uint32_t createFirmwareUploadCode()
{
    std::lock_guard<std::mutex> lock(firmwareUploadCodeMutex);
    firmwareUploadCode = 10000000 + esp_random() % 90000000;
    firmwareUploadCodeCreated = millis();
    return firmwareUploadCode;
}

bool consumeFirmwareUploadCode(const String &code)
{
    std::lock_guard<std::mutex> lock(firmwareUploadCodeMutex);
    if (firmwareUploadCode == 0 || millis() - firmwareUploadCodeCreated >= firmwareUploadCodeLifetime ||
        code != String(firmwareUploadCode))
    {
        return false;
    }
    firmwareUploadCode = 0;
    return true;
}

void handleUpdate()
{
    String html = css;
    html += "<p>Hold the counter button for 1.5 seconds to display a one-time upload code.</p>"
            "<form id='upload-form' method='post' enctype='multipart/form-data' action='";
    html += uploadEndpoint;
    html += "'><label for='firmware'>Firmware file</label><br>"
            "<input id='firmware' type='file' name='update' accept='.bin' required><br>"
            "<label for='upload-code'>Code from the counter</label><br>"
            "<input id='upload-code' type='password' inputmode='numeric' autocomplete='off' "
            "pattern='[0-9]{8}' maxlength='8' required><br>"
            "<input id='upload-submit' type='submit' value='Update'></form>"
            "<progress id='upload-progress' value='0' max='100'></progress>"
            "<p id='upload-status' role='status'></p>"
            "<script>"
            "const form = document.getElementById('upload-form');"
            "const submit = document.getElementById('upload-submit');"
            "const code = document.getElementById('upload-code');"
            "const progress = document.getElementById('upload-progress');"
            "const statusText = document.getElementById('upload-status');"
            "form.addEventListener('submit', event => {"
            "  event.preventDefault();"
            "  submit.disabled = true;"
            "  progress.value = 0;"
            "  statusText.textContent = 'Uploading firmware...';"
            "  const xhr = new XMLHttpRequest();"
            "  xhr.upload.addEventListener('progress', event => {"
            "    if (event.lengthComputable) progress.value = 100 * event.loaded / event.total;"
            "  });"
            "  xhr.addEventListener('load', () => {"
            "    statusText.textContent = xhr.responseText;"
            "    if (xhr.status === 200) progress.value = 100;"
            "    else submit.disabled = false;"
            "  });"
            "  const failed = () => {"
            "    statusText.textContent = 'Upload interrupted. Generate a new code before retrying.';"
            "    submit.disabled = false;"
            "  };"
            "  xhr.addEventListener('error', failed);"
            "  xhr.addEventListener('abort', failed);"
            "  xhr.open('POST', form.action);"
            "  xhr.setRequestHeader('";
    html += uploadCodeHeader;
    html += "', code.value);"
            "  xhr.send(new FormData(form));"
            "  code.value = '';"
            "});"
            "</script>";
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "text/html", html);
}

enum class FirmwareUploadState : uint8_t
{
    Idle,
    Rejected,
    Receiving,
    Complete,
    Failed
};

FirmwareUploadState firmwareUploadState = FirmwareUploadState::Idle;

void resetFirmwareUpload()
{
    if (Update.isRunning())
    {
        Update.abort();
    }
    firmwareUploadState = FirmwareUploadState::Idle;
}

void writeFirmwareUpload()
{
    HTTPUpload &upload = server.upload();
    switch (upload.status)
    {
    case UPLOAD_FILE_START:
        if (firmwareUploadState != FirmwareUploadState::Idle || upload.name != "update")
        {
            resetFirmwareUpload();
            firmwareUploadState = FirmwareUploadState::Failed;
        }
        else if (!allowWebMutation() || !consumeFirmwareUploadCode(server.header(uploadCodeHeader)))
        {
            firmwareUploadState = FirmwareUploadState::Rejected;
        }
        else if (Update.begin(UPDATE_SIZE_UNKNOWN))
        {
            firmwareUploadState = FirmwareUploadState::Receiving;
        }
        else
        {
            firmwareUploadState = FirmwareUploadState::Failed;
            Update.printError(Serial);
        }
        break;

    case UPLOAD_FILE_WRITE:
        if (firmwareUploadState == FirmwareUploadState::Receiving &&
            Update.write(upload.buf, upload.currentSize) != upload.currentSize)
        {
            Update.printError(Serial);
            resetFirmwareUpload();
            firmwareUploadState = FirmwareUploadState::Failed;
        }
        break;

    case UPLOAD_FILE_END:
        if (firmwareUploadState == FirmwareUploadState::Receiving && upload.totalSize > 0)
        {
            firmwareUploadState = FirmwareUploadState::Complete;
        }
        break;

    case UPLOAD_FILE_ABORTED:
        resetFirmwareUpload();
        break;
    }
}

void finishFirmwareUpload()
{
    server.sendHeader("Connection", "close");
    if (!allowWebMutation() || firmwareUploadState == FirmwareUploadState::Rejected)
    {
        resetFirmwareUpload();
        server.send(403, "text/plain", "Generate a new upload code on the counter and try again.");
        return;
    }
    if (firmwareUploadState != FirmwareUploadState::Complete)
    {
        resetFirmwareUpload();
        server.send(400, "text/plain", "Firmware upload failed. Check the file and generate a new code.");
        return;
    }
    if (!Update.end(true))
    {
        Update.printError(Serial);
        resetFirmwareUpload();
        server.send(500, "text/plain", "The firmware failed validation. The counter will keep running.");
        return;
    }
    firmwareUploadState = FirmwareUploadState::Idle;
    server.send(200, "text/plain", "Firmware installed. The counter is restarting.");
    delay(100);
    ESP.restart();
}

void handleSaveYoutubeSettings()
{
    if (!allowWebMutation())
    {
        server.send(403, "text/plain", "Open the counter's local web page to change settings.");
        return;
    }

    const String provider = server.hasArg("provider") ? server.arg("provider") : String("youtube");
    if (provider != "youtube" && provider != "sctools")
    {
        server.send(400, "text/plain", "Choose a valid statistics source.");
        return;
    }

    YoutubeSettings settings = loadYoutubeSettings();
    settings.channelId = server.arg("channel_id");
    settings.channelId.trim();
    if (!isYoutubeChannelId(settings.channelId))
    {
        server.send(400, "text/plain", "Enter a valid YouTube channel ID starting with UC.");
        return;
    }

    settings.useSCTools = provider == "sctools";
    if (!settings.useSCTools)
    {
        String apiKey = server.arg("api_key");
        apiKey.trim();
        if (!apiKey.isEmpty())
        {
            if (!isYoutubeApiKey(apiKey))
            {
                server.send(400, "text/plain", "Enter a valid YouTube API key.");
                return;
            }
            settings.apiKey = apiKey;
        }
    }

    if (!saveYoutubeSettings(settings))
    {
        server.send(500, "text/plain", "Could not save the YouTube settings.");
        return;
    }

    server.send(200, "text/plain", "Settings saved. The counter will refresh shortly.");
}

void initWebServer()
{
    webCommandQueue = xQueueCreateStatic(webCommandCapacity, sizeof(WebCommand), webCommandItems, &webCommandQueueState);
    const char *headers[] = {"Origin", "Sec-Fetch-Site", uploadCodeHeader};
    server.collectHeaders(headers, sizeof(headers) / sizeof(headers[0]));
    server.on("/", HTTP_GET, handleHello);
    server.on("/update", HTTP_GET, handleUpdate);
    server.on(youtubeSettingsEndpoint, HTTP_GET, handleConfigureYoutubeSettings);
    for (const Command &command : webCommands)
    {
        server.on(command.endpoint, HTTP_POST, [handler = command.handler] { queueWebCommand(handler); });
    }
    server.on(uploadEndpoint, HTTP_POST, finishFirmwareUpload, writeFirmwareUpload);
    server.on(saveYoutubeSettingsEndpoint, HTTP_POST, handleSaveYoutubeSettings);
    server.onNotFound([] { server.send(404, "text/plain", "Command not found."); });

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    Serial.println("Connecting to Wi-Fi...");
    WiFi.begin(ssid, password);
}

void serviceWebServer()
{
    static bool serverRunning = false;
    static bool mdnsRunning = false;
    if (WiFi.status() != WL_CONNECTED)
    {
        if (serverRunning)
        {
            server.stop();
            if (mdnsRunning)
            {
                MDNS.end();
                mdnsRunning = false;
            }
            serverRunning = false;
            Serial.println("Wi-Fi disconnected. Waiting to reconnect...");
        }
        return;
    }

    if (!serverRunning)
    {
        mdnsRunning = MDNS.begin(hostName);
        server.begin();
        serverRunning = true;
        Serial.println("Wi-Fi connected. Open YouTube settings in a browser on the same network.");
        if (mdnsRunning)
        {
            Serial.printf("http://%s.local%s\n", hostName, youtubeSettingsEndpoint);
        }
        Serial.printf("http://%s%s\n", WiFi.localIP().toString().c_str(), youtubeSettingsEndpoint);
    }

    server.handleClient();
    if (firmwareUploadState != FirmwareUploadState::Idle)
    {
        // A multipart request can disconnect before its completion handler is called.
        resetFirmwareUpload();
    }
}
