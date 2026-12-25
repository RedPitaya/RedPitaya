/**
 * @brief The part of the Arduino core for STM32 that the module's firmware uses, on the build host.
 *
 * Time, pins and the I2C bus are plain variables that the tests set and read.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

struct PinMap {
    int pin;
    int peripheral;
    int function;
};
#define STM_PIN_DATA(mode, pull, af) 0
enum { NC = -1, NP = 0, I2C1, I2C3, USART2, USB };
enum { PA_2 = 102, PA_3, PA_7 = 107, PA_11 = 111, PA_12, PB_4 = 204, PB_6 = 206, PB_7 };
enum { PA0, PA1, PA2, PA3, PA4, PA5, PA6, PA7, PA8, PA9, PA11 = 11, PA12, PA13, PA14, PB1 = 17, PB4 = 20, PB6 = 22, PB7 };
enum { LOW, HIGH };
enum { INPUT, OUTPUT };
enum { HEX = 16 };
#define USBCON
#define USBD_USE_CDC

inline unsigned long simMillis = 0;
inline std::map<int, int> simPins;
inline std::string simLog;

inline unsigned long millis() {
    return simMillis;
}
inline int digitalRead(int pin) {
    return simPins[pin];
}
inline void digitalWrite(int pin, int value) {
    simPins[pin] = value;
}
inline void pinMode(int, int) {}

struct Print {
    virtual ~Print() = default;
    virtual size_t write(uint8_t c) = 0;
    virtual size_t write(const uint8_t* data, size_t size) = 0;
    void print(const char* s) { write(reinterpret_cast<const uint8_t*>(s), strlen(s)); }
    void print(char c) { write(static_cast<uint8_t>(c)); }
    void print(int v, int base = 10) {
        char b[16];
        snprintf(b, sizeof(b), base == HEX ? "%X" : "%d", v);
        print(b);
    }
    void println() { print("\n"); }
    void println(const char* s) {
        print(s);
        println();
    }
    void println(int v, int base = 10) {
        print(v, base);
        println();
    }
};

struct SimSerial {
    void begin(int) {}
    void write(const uint8_t* data, size_t size) { simLog.append(reinterpret_cast<const char*>(data), size); }
};
inline SimSerial Serial;

struct TwoWire {
    TwoWire(int, int) {}
    void begin(int) {}
    void setClock(int) {}
    void onReceive(void (*f)(int)) { received = f; }
    void onRequest(void (*f)()) { requested = f; }
    int available() { return static_cast<int>(rx.size()); }
    int read() {
        if (rx.empty())
            return -1;
        const int v = rx.front();
        rx.erase(rx.begin());
        return v;
    }
    void write(const uint8_t* data, size_t size) { tx.assign(data, data + size); }

    std::vector<uint8_t> rx, tx;
    void (*received)(int) = nullptr;
    void (*requested)() = nullptr;
};
