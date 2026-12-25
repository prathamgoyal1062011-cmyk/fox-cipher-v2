#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// FOX CIPHER — PHANTOM FOX SAFE EDITION
// Standalone offline interface and hardware diagnostics for ESP32 DOIT DevKit V1.
// No Wi-Fi attack, credential capture, RFID emulation, or remote-shell features.

namespace Pins {
constexpr uint8_t SDA = 21;
constexpr uint8_t SCL = 22;
constexpr uint8_t UP = 33;
constexpr uint8_t DOWN = 32;
constexpr uint8_t SELECT = 25;
constexpr uint8_t BACK = 26; // This standalone build uses GPIO26 for Back.
}

namespace DisplayConfig {
constexpr int16_t WIDTH = 128;
constexpr int16_t HEIGHT = 64;
constexpr uint8_t OLED_ADDRESS_PRIMARY = 0x3C;
constexpr uint8_t OLED_ADDRESS_FALLBACK = 0x3D;
}

Adafruit_SSD1306 oled(DisplayConfig::WIDTH, DisplayConfig::HEIGHT, &Wire, -1);

// Common PCF8574 I2C LCD backpack wiring:
// P0=RS, P1=RW, P2=EN, P3=Backlight, P4..P7=D4..D7.
class Pcf8574Lcd {
public:
    bool begin(uint8_t address) {
        address_ = address;
        if (!probe(address_)) return false;
        delay(50);
        write4Bits(0x30);
        delay(5);
        write4Bits(0x30);
        delayMicroseconds(150);
        write4Bits(0x30);
        write4Bits(0x20);
        command(0x28); // 4-bit, 2-line, 5x8 font
        command(0x08); // display off
        command(0x01); // clear
        delay(2);
        command(0x06); // entry mode
        command(0x0C); // display on, cursor off
        backlight_ = 0x08;
        expanderWrite(backlight_);
        clear();
        ready_ = true;
        return true;
    }

    bool ready() const { return ready_; }
    uint8_t address() const { return address_; }

    void clear() {
        if (!ready_) return;
        command(0x01);
        delay(2);
    }

    void setCursor(uint8_t column, uint8_t row) {
        if (!ready_) return;
        static constexpr uint8_t rowOffsets[] = {0x00, 0x40};
        if (row > 1) row = 1;
        if (column > 15) column = 15;
        command(static_cast<uint8_t>(0x80 | (column + rowOffsets[row])));
    }

    void printLine(uint8_t row, const String &text) {
        if (!ready_) return;
        String line = text;
        if (line.length() > 16) line.remove(16);
        while (line.length() < 16) line += ' ';
        setCursor(0, row);
        for (size_t i = 0; i < 16; ++i) writeChar(line[i]);
    }

private:
    uint8_t address_ = 0;
    uint8_t backlight_ = 0x08;
    bool ready_ = false;

    static bool probe(uint8_t address) {
        Wire.beginTransmission(address);
        return Wire.endTransmission() == 0;
    }

    void expanderWrite(uint8_t value) {
        Wire.beginTransmission(address_);
        Wire.write(static_cast<uint8_t>(value | backlight_));
        Wire.endTransmission();
    }

    void pulseEnable(uint8_t value) {
        expanderWrite(static_cast<uint8_t>(value | 0x04));
        delayMicroseconds(1);
        expanderWrite(static_cast<uint8_t>(value & static_cast<uint8_t>(~0x04)));
        delayMicroseconds(50);
    }

    void write4Bits(uint8_t value) {
        const uint8_t v = static_cast<uint8_t>((value & 0xF0) | backlight_);
        expanderWrite(v);
        pulseEnable(v);
    }

    void send(uint8_t value, uint8_t mode) {
        const uint8_t high = static_cast<uint8_t>((value & 0xF0) | mode | backlight_);
        const uint8_t low = static_cast<uint8_t>(((value << 4) & 0xF0) | mode | backlight_);
        expanderWrite(high);
        pulseEnable(high);
        expanderWrite(low);
        pulseEnable(low);
    }

    void command(uint8_t value) { send(value, 0x00); }
    void writeChar(char value) { send(static_cast<uint8_t>(value), 0x01); }
};

Pcf8574Lcd lcd;
uint8_t lcdAddress = 0;
uint8_t oledAddress = DisplayConfig::OLED_ADDRESS_PRIMARY;
bool oledReady = false;
bool lcdReady = false;

struct Button {
    explicit Button(uint8_t assignedPin)
        : pin(assignedPin), lastRaw(HIGH), stable(HIGH), lastChange(0) {}

    uint8_t pin;
    bool lastRaw;
    bool stable;
    uint32_t lastChange;

    void begin() {
        pinMode(pin, INPUT_PULLUP);
        lastRaw = digitalRead(pin);
        stable = lastRaw;
        lastChange = millis();
    }

    bool pressedEvent() {
        const bool raw = digitalRead(pin);
        const uint32_t now = millis();
        if (raw != lastRaw) {
            lastRaw = raw;
            lastChange = now;
        }
        if ((now - lastChange) >= 30 && raw != stable) {
            stable = raw;
            return stable == LOW;
        }
        return false;
    }
};

Button buttonUp{Pins::UP};
Button buttonDown{Pins::DOWN};
Button buttonSelect{Pins::SELECT};
Button buttonBack{Pins::BACK};

enum class Screen : uint8_t { Dashboard, Menu, Diagnostics, I2CScan, DisplayTest, About };
Screen screen = Screen::Dashboard;
constexpr const char *menuItems[] = {"Diagnostics", "I2C scan", "Display test", "About"};
constexpr uint8_t MENU_COUNT = sizeof(menuItems) / sizeof(menuItems[0]);
uint8_t menuIndex = 0;

bool bootActive = true;
uint8_t bootStage = 0;
uint32_t bootStageAt = 0;
uint32_t lastDashboardRefresh = 0;
uint8_t i2cDevices[16];
uint8_t i2cDeviceCount = 0;

void drawFox(int16_t cx, int16_t cy, uint8_t eyeHeight) {
    // Angular fox emblem, deliberately monochrome for SSD1306.
    oled.drawLine(cx - 22, cy - 7, cx - 18, cy - 25, SSD1306_WHITE);
    oled.drawLine(cx - 18, cy - 25, cx - 4, cy - 15, SSD1306_WHITE);
    oled.drawLine(cx - 4, cy - 15, cx, cy - 12, SSD1306_WHITE);
    oled.drawLine(cx, cy - 12, cx + 4, cy - 15, SSD1306_WHITE);
    oled.drawLine(cx + 4, cy - 15, cx + 18, cy - 25, SSD1306_WHITE);
    oled.drawLine(cx + 18, cy - 25, cx + 22, cy - 7, SSD1306_WHITE);
    oled.drawLine(cx - 22, cy - 7, cx - 13, cy + 13, SSD1306_WHITE);
    oled.drawLine(cx - 13, cy + 13, cx, cy + 21, SSD1306_WHITE);
    oled.drawLine(cx, cy + 21, cx + 13, cy + 13, SSD1306_WHITE);
    oled.drawLine(cx + 13, cy + 13, cx + 22, cy - 7, SSD1306_WHITE);
    oled.drawLine(cx - 13, cy - 5, cx - 3, cy - 1, SSD1306_WHITE);
    oled.drawLine(cx + 13, cy - 5, cx + 3, cy - 1, SSD1306_WHITE);
    if (eyeHeight > 0) {
        oled.fillRect(cx - 12, cy - 4, 7, eyeHeight, SSD1306_WHITE);
        oled.fillRect(cx + 5, cy - 4, 7, eyeHeight, SSD1306_WHITE);
    }
    oled.drawLine(cx - 3, cy + 8, cx, cy + 11, SSD1306_WHITE);
    oled.drawLine(cx, cy + 11, cx + 3, cy + 8, SSD1306_WHITE);
}

void header(const char *title) {
    oled.setTextSize(1);
    oled.setTextColor(SSD1306_WHITE);
    oled.setCursor(0, 0);
    oled.print("FOX CIPHER");
    oled.setCursor(80, 0);
    oled.print(title);
    oled.drawFastHLine(0, 10, 128, SSD1306_WHITE);
}

String uptimeText() {
    const uint32_t totalSeconds = millis() / 1000UL;
    const uint32_t hours = totalSeconds / 3600UL;
    const uint32_t minutes = (totalSeconds / 60UL) % 60UL;
    const uint32_t seconds = totalSeconds % 60UL;
    char buffer[20];
    snprintf(buffer, sizeof(buffer), "%02lu:%02lu:%02lu",
             static_cast<unsigned long>(hours),
             static_cast<unsigned long>(minutes),
             static_cast<unsigned long>(seconds));
    return String(buffer);
}

void updateLcdForScreen() {
    if (!lcdReady) return;
    switch (screen) {
        case Screen::Dashboard:
            lcd.printLine(0, "FOX CIPHER V2");
            lcd.printLine(1, String("OLED:") + (oledReady ? "OK " : "FAIL") + " LCD:OK");
            break;
        case Screen::Menu:
            lcd.printLine(0, "PHANTOM MENU");
            lcd.printLine(1, String("> ") + menuItems[menuIndex]);
            break;
        case Screen::Diagnostics:
            lcd.printLine(0, "OFFLINE STATUS");
            lcd.printLine(1, String("HEAP ") + String(ESP.getFreeHeap() / 1024) + " KB");
            break;
        case Screen::I2CScan:
            lcd.printLine(0, "I2C DIAGNOSTICS");
            lcd.printLine(1, String("DEVICES: ") + String(i2cDeviceCount));
            break;
        case Screen::DisplayTest:
            lcd.printLine(0, "DISPLAY TEST");
            lcd.printLine(1, String("OLED ") + (oledReady ? "READY" : "NOT FOUND"));
            break;
        case Screen::About:
            lcd.printLine(0, "PHANTOM FOX");
            lcd.printLine(1, "OFFLINE EDITION");
            break;
    }
}

void renderDashboard() {
    if (!oledReady) return;
    oled.clearDisplay();
    drawFox(64, 33, 3);
    oled.setTextSize(1);
    oled.setTextColor(SSD1306_WHITE);
    oled.setCursor(0, 0);
    oled.print("FOX CIPHER V2");
    oled.setCursor(0, 55);
    oled.print("SELECT: MENU");
    oled.setCursor(88, 55);
    oled.print("READY");
    oled.display();
    updateLcdForScreen();
}

void renderMenu() {
    if (!oledReady) return;
    oled.clearDisplay();
    header("MENU");
    for (uint8_t i = 0; i < MENU_COUNT; ++i) {
        const int16_t y = 15 + static_cast<int16_t>(i) * 12;
        if (i == menuIndex) {
            oled.fillRoundRect(2, y - 1, 124, 11, 2, SSD1306_WHITE);
            oled.setTextColor(SSD1306_BLACK);
        } else {
            oled.setTextColor(SSD1306_WHITE);
        }
        oled.setCursor(8, y);
        oled.print(menuItems[i]);
    }
    oled.setTextColor(SSD1306_WHITE);
    oled.display();
    updateLcdForScreen();
}

void renderDiagnostics() {
    if (!oledReady) return;
    oled.clearDisplay();
    header("STATUS");
    oled.setCursor(0, 16);
    oled.print("CHIP: "); oled.println(ESP.getChipModel());
    oled.print("CPU:  "); oled.print(ESP.getCpuFreqMHz()); oled.println(" MHz");
    oled.print("FLASH:"); oled.print(ESP.getFlashChipSize() / (1024UL * 1024UL)); oled.println(" MB");
    oled.print("HEAP: "); oled.print(ESP.getFreeHeap() / 1024); oled.println(" KB");
    oled.print("OLED: "); oled.println(oledReady ? "READY" : "MISSING");
    oled.print("LCD:  "); oled.println(lcdReady ? "READY" : "NOT FOUND");
    oled.display();
    updateLcdForScreen();
}

void scanI2cBus() {
    i2cDeviceCount = 0;
    for (uint8_t address = 1; address < 127; ++address) {
        Wire.beginTransmission(address);
        if (Wire.endTransmission() == 0 && i2cDeviceCount < sizeof(i2cDevices)) {
            i2cDevices[i2cDeviceCount++] = address;
        }
    }
}

void renderI2CScan() {
    if (!oledReady) return;
    oled.clearDisplay();
    header("I2C BUS");
    oled.setCursor(0, 15);
    oled.print("Devices found: "); oled.println(i2cDeviceCount);
    for (uint8_t i = 0; i < i2cDeviceCount && i < 6; ++i) {
        oled.print("0x");
        if (i2cDevices[i] < 16) oled.print('0');
        oled.print(i2cDevices[i], HEX);
        oled.print("  ");
        if (i2cDevices[i] == oledAddress) oled.println("OLED");
        else if (lcdReady && i2cDevices[i] == lcdAddress) oled.println("LCD");
        else oled.println("DEVICE");
    }
    if (i2cDeviceCount == 0) oled.println("No I2C devices");
    oled.display();
    updateLcdForScreen();
}

void renderDisplayTest() {
    if (!oledReady) return;
    oled.clearDisplay();
    header("DISPLAY");
    oled.drawRect(4, 16, 120, 42, SSD1306_WHITE);
    oled.drawLine(4, 16, 124, 58, SSD1306_WHITE);
    oled.drawLine(124, 16, 4, 58, SSD1306_WHITE);
    oled.drawCircle(64, 37, 15, SSD1306_WHITE);
    oled.setCursor(47, 33);
    oled.print("FOX");
    oled.display();
    updateLcdForScreen();
}

void renderAbout() {
    if (!oledReady) return;
    oled.clearDisplay();
    header("ABOUT");
    oled.setCursor(0, 18);
    oled.println("PHANTOM FOX SAFE");
    oled.println("ESP32 DOIT V1");
    oled.println("Offline UI + tests");
    oled.println("OLED / I2C LCD");
    oled.println("No network tools");
    oled.display();
    updateLcdForScreen();
}

void renderScreen() {
    switch (screen) {
        case Screen::Dashboard: renderDashboard(); break;
        case Screen::Menu: renderMenu(); break;
        case Screen::Diagnostics: renderDiagnostics(); break;
        case Screen::I2CScan: renderI2CScan(); break;
        case Screen::DisplayTest: renderDisplayTest(); break;
        case Screen::About: renderAbout(); break;
    }
}

void drawBootStage(uint8_t stage) {
    if (!oledReady) return;
    oled.clearDisplay();
    if (stage < 3) drawFox(64, 31, stage == 1 ? 1 : 3);
    oled.setTextColor(SSD1306_WHITE);
    oled.setTextSize(1);
    oled.setCursor(17, 51);
    if (stage < 3) oled.print("PHANTOM INITIALIZING");
    else oled.print("SYSTEM READY");
    oled.drawRect(18, 43, 92, 4, SSD1306_WHITE);
    oled.fillRect(20, 45, static_cast<int16_t>(stage * 28), 1, SSD1306_WHITE);
    oled.display();
}

void enterMenu() {
    screen = Screen::Menu;
    renderScreen();
}

void handleSelect() {
    if (screen == Screen::Dashboard) {
        enterMenu();
        return;
    }
    if (screen == Screen::Menu) {
        switch (menuIndex) {
            case 0: screen = Screen::Diagnostics; break;
            case 1: scanI2cBus(); screen = Screen::I2CScan; break;
            case 2: screen = Screen::DisplayTest; break;
            case 3: screen = Screen::About; break;
            default: screen = Screen::Dashboard; break;
        }
    }
    renderScreen();
}

void handleBack() {
    if (screen == Screen::Dashboard) return;
    if (screen == Screen::Menu) screen = Screen::Dashboard;
    else screen = Screen::Menu;
    renderScreen();
}

uint8_t detectLcdAddress() {
    constexpr uint8_t preferred[] = {0x27, 0x3F};
    for (uint8_t address : preferred) {
        Wire.beginTransmission(address);
        if (Wire.endTransmission() == 0) return address;
    }
    for (uint8_t address = 0x20; address <= 0x27; ++address) {
        Wire.beginTransmission(address);
        if (Wire.endTransmission() == 0) return address;
    }
    for (uint8_t address = 0x38; address <= 0x3F; ++address) {
        if (address == DisplayConfig::OLED_ADDRESS_PRIMARY || address == DisplayConfig::OLED_ADDRESS_FALLBACK) continue;
        Wire.beginTransmission(address);
        if (Wire.endTransmission() == 0) return address;
    }
    return 0;
}

void setup() {
    Serial.begin(115200);
    delay(50);
    buttonUp.begin();
    buttonDown.begin();
    buttonSelect.begin();
    buttonBack.begin();

    Wire.begin(Pins::SDA, Pins::SCL);
    Wire.setClock(100000);

    oledReady = oled.begin(SSD1306_SWITCHCAPVCC, DisplayConfig::OLED_ADDRESS_PRIMARY);
    if (!oledReady) {
        oledAddress = DisplayConfig::OLED_ADDRESS_FALLBACK;
        oledReady = oled.begin(SSD1306_SWITCHCAPVCC, DisplayConfig::OLED_ADDRESS_FALLBACK);
    }

    lcdAddress = detectLcdAddress();
    if (lcdAddress != 0) lcdReady = lcd.begin(lcdAddress);

    bootActive = oledReady;
    bootStage = 0;
    bootStageAt = millis();
    if (bootActive) drawBootStage(bootStage);
    else {
        screen = Screen::Dashboard;
        if (lcdReady) {
            lcd.printLine(0, "FOX CIPHER V2");
            lcd.printLine(1, "OLED NOT FOUND");
        }
    }
    Serial.println("FOX CIPHER PHANTOM FOX SAFE EDITION");
    Serial.printf("OLED: %s, LCD: %s\n", oledReady ? "ready" : "not found", lcdReady ? "ready" : "not found");
}

void loop() {
    const uint32_t now = millis();
    const bool up = buttonUp.pressedEvent();
    const bool down = buttonDown.pressedEvent();
    const bool select = buttonSelect.pressedEvent();
    const bool back = buttonBack.pressedEvent();

    if (bootActive) {
        if (up || down || select || back) {
            bootActive = false;
            screen = Screen::Dashboard;
            renderScreen();
        } else if (now - bootStageAt >= 180) {
            bootStageAt = now;
            if (++bootStage >= 4) {
                bootActive = false;
                screen = Screen::Dashboard;
                renderScreen();
            } else {
                drawBootStage(bootStage);
            }
        }
        delay(2);
        return;
    }

    if (back) {
        handleBack();
    } else if (select) {
        handleSelect();
    } else if (screen == Screen::Menu && up) {
        menuIndex = (menuIndex == 0) ? MENU_COUNT - 1 : menuIndex - 1;
        renderScreen();
    } else if (screen == Screen::Menu && down) {
        menuIndex = (menuIndex + 1) % MENU_COUNT;
        renderScreen();
    } else if (screen == Screen::Dashboard && (up || down)) {
        enterMenu();
    }

    if (screen == Screen::Dashboard && now - lastDashboardRefresh >= 1000) {
        lastDashboardRefresh = now;
        renderDashboard();
    }
    delay(2);
}
