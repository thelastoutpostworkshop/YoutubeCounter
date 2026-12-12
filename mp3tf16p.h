#pragma once

#include <Arduino.h>

class MP3Player
{
public:
    MP3Player(int rxPin, int txPin) : rxPin(rxPin), txPin(txPin)
    {
    }

    void initialize()
    {
        Serial2.begin(9600, SERIAL_8N1, rxPin, txPin);
        waitStartedAt = millis();
        minimumWaitMs = mediaStartupMs;
        resetPending = true;
        Serial.println(Serial2 ? F("DFPlayer UART configured.") : F("DFPlayer UART configuration failed."));
    }

    void playTrackNumber(int trackNumber, int volume)
    {
        if (!Serial2 || trackNumber < 0 || trackNumber > UINT16_MAX)
        {
            return;
        }

        if (resetPending)
        {
            // The ESP32 reset button can leave the DFPlayer powered.
            sendCommand(setVolumeCommand, 0);
            sendCommand(resetModuleCommand, 0);
            minimumWaitMs = mediaStartupMs;
            resetPending = false;
            Serial.println(F("DFPlayer reset requested before first playback."));
        }

        sendCommand(setVolumeCommand, constrain(volume, 0, 30));
        sendCommand(playTrackCommand, static_cast<uint16_t>(trackNumber));
    }

private:
    // Give the module time to scan its media after power-on or a reset.
    static constexpr uint32_t mediaStartupMs = 3000;
    static constexpr uint32_t commandGapMs = 50;
    static constexpr uint8_t setVolumeCommand = 0x06;
    static constexpr uint8_t resetModuleCommand = 0x0C;
    static constexpr uint8_t playTrackCommand = 0x03;

    int rxPin;
    int txPin;
    uint32_t waitStartedAt = 0;
    uint32_t minimumWaitMs = mediaStartupMs;
    bool resetPending = true;

    void sendCommand(uint8_t command, uint16_t value)
    {
        const uint32_t elapsed = static_cast<uint32_t>(millis()) - waitStartedAt;
        if (elapsed < minimumWaitMs)
        {
            delay(minimumWaitMs - elapsed);
        }

        // The feedback byte is zero, so sending a command requires no reply.
        uint8_t frame[] = {
            0x7E, 0xFF, 0x06, command, 0x00,
            static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value),
            0, 0, 0xEF
        };

        // The checksum is the negated sum from the version through the parameter.
        uint16_t checksum = 0;
        for (size_t i = 1; i < 7; ++i)
        {
            checksum -= frame[i];
        }
        frame[7] = static_cast<uint8_t>(checksum >> 8);
        frame[8] = static_cast<uint8_t>(checksum);
        Serial2.write(frame, sizeof(frame));
        Serial2.flush(true); // Measure the gap from the end of the transmitted frame.

        waitStartedAt = millis();
        minimumWaitMs = commandGapMs;
    }
};
