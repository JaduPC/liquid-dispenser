/**
 * ================================================================
 * Liquid Vending Machine - Container Firmware (ESP32) by JaduPc
 * ================================================================
 *
 * This firmware is designed for a single liquid container unit in a
 * multi-container liquid vending system.
 *
 * Default configuration targets **Container 1**, but the same codebase
 * can be reused for additional containers by simply modifying:
 *
 *      #define CONTAINER_ID <N>
 *
 * Each container operates independently and communicates with a
 * central printer/controller using ESP-NOW.
 *
 *
 * CORE FEATURES:
 *
 * - Touchscreen UI (TFT + XPT2046)
 *   • Home screen with preset volume options (e.g. 100ml, 500ml)
 *   • Processing screen during dispensing
 *   • Done screen after completion
 *
 * - Automated Liquid Dispensing
 *   • Pump controlled via calibrated flow rate (PUMP_FR)
 *   • Time-based dispensing derived from requested volume
 *
 * - Weight Measurement (HX711 Load Cell)
 *   • Post-dispense validation / feedback
 *   • Tare + measured output display
 *
 * - Wireless Communication (ESP-NOW)
 *   • Sends invoice data to printer node
 *   • Payload includes:
 *        - container_id
 *        - dispensed volume (float, in litres)
 *
 * - Debug & Logging
 *   • Serial logging
 *   • Optional TFT log screen for live status output
 *
 *
 * SYSTEM FLOW
 *
 * 1. User selects volume from touchscreen
 * 2. Pump activates for calculated duration
 * 3. UI shows "Processing"
 * 4. Pump stops → "Done" screen
 * 5. Invoice sent via ESP-NOW to printer
 * 6. User places bottle → weight measured and displayed
 *
 *
 * CONFIGURATION NOTES
 *
 * - CONTAINER_ID:
 *      Unique ID per container (used in invoice system)
 *
 * - PUMP_FR:
 *      Pump flow rate (litres/sec) - must be calibrated
 *
 * - CAL_FACTOR:
 *      Load cell calibration factor
 *
 * - printerMAC:
 *      MAC address of printer ESP32 device
 *
 *
 * SCALABILITY
 *
 * This firmware is intentionally modular:
 * - Flash identical code to multiple ESP32 units
 * - Assign unique CONTAINER_ID per unit
 * - All units can communicate with the same printer node
 *
 * PRINTER MAC ADDRESS VARIABLE NEEDS TO BE ADJUSTED PER
 * VENDING MACHINE.
 *
 *
 * VERSION
 *
 * v1.1.0 - Replaced time-based relay switching with a live
 *          weight polling loop.
 *
 * v1.0.0 - Temporary function drawInvoice added
 *        - Improved button specific touch area for home screen
 *
 * v0.1.0 - Initial ESP-NOW based container implementation
 *
 * ================================================================
 */

#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>
#include <HX711.h>
#include <SPI.h>
#include <WiFi.h>
#include <esp_now.h>


/*
 * The Container ID is used by the printer to identify
 * which container initiated the print request.
 * It can also be used to associate a specific brand
 * or product name on the invoice.
 *
 * Each container in vending machine must be assigned a
 * unique Container ID.
 */
#define CONTAINER_ID 1

// TFT Touch Pins
#define TOUCH_CLK     25
#define TOUCH_CS      26
#define TOUCH_DIN     32
#define TOUCH_DO      33
#define TOUCH_IRQ     27

// Pump pins
#define PUMP_PIN      13
#define PUMP_FR       0.029
#define PUMP_ON       LOW
#define PUMP_OFF      HIGH

// HX711 pins
#define HX711_DT_PIN  34
#define HX711_SCK_PIN 4
#define CAL_FACTOR    420.0f

TFT_eSPI tft = TFT_eSPI();
SPIClass touchSPI = SPIClass(HSPI);
XPT2046_Touchscreen ts(TOUCH_CS, TOUCH_IRQ);
HX711 scale;

/**
 * Button:
 * X, Y = Position on the screen
 * W, H, R = Size & radius
 */
#define BTN1_X  80
#define BTN1_Y  130
#define BTN1_W  150
#define BTN1_H  60
#define BTN1_R  5

#define BTN2_X  260
#define BTN2_Y  130
#define BTN2_W  150
#define BTN2_H  60
#define BTN2_R  3


// TFT Log screen configuration
#define LOG_X        10
#define LOG_Y        10
#define LOG_LINE_H   18
#define LOG_MAX_LINES 16

int  logLine  = 0;

bool onLogScreen        = false;
bool onDoneScreen       = false;
bool onProcessingScreen = false;

// printer devkit's mac - 68:FE:71:8B:01:40
uint8_t printerMAC[] = { 0x68, 0xFE, 0x71, 0x8B, 0x01, 0x40 };

// Data structure used to send invoice details to printer devkit
typedef struct {
    int container_id;
    float volume;
} InvoiceRequest;

InvoiceRequest invoice;


/**
 * Functions to initialize components in setup()
 *
 * init_loadcell    : Tares the HX711 followed by initializing and calibrating
 * init_wifi        : Initializes WiFi and displays MAC address in serial
 * init_esp_now     : Initializes ESP-NOW
 *
 */
void init_relay() {
    pinMode(PUMP_PIN, OUTPUT);
    digitalWrite(PUMP_PIN, PUMP_OFF);
}

void init_loadcell() {
    scale.begin(HX711_DT_PIN, HX711_SCK_PIN);
    scale.set_scale(CAL_FACTOR);
    scale.tare();
    Serial.println("[Loadcell]  Ready");
}

void init_wifi() {
    WiFi.mode(WIFI_STA);  // setting wifi to station mode - idk why
    WiFi.begin();

    Serial.print("[WiFi]    MAC Address: ");
    Serial.println(WiFi.macAddress());
}

void init_esp_now() {
    if (esp_now_init() != ESP_OK) {
        Serial.println("[ESP_NOW] Init failed!");
        return;
    }
    Serial.println("[ESP_NOW] Init successful! :D");
}


/**
 * Functions to draw state screens
 *
 * HomeScreen : Idle state, 2 Buttons w solid dark background
 * LogScreen  : Dispensing state, directs serial console log to TFT
 * DoneScreen : Post-dispense state
 *
 */
void drawHomeScreen() {
    onLogScreen = false;
    onDoneScreen = false;
    tft.fillScreen(TFT_BLACK);

    drawButton(BTN1_X, BTN1_Y, BTN1_W, BTN1_H, BTN1_R, "100 ML");
    drawButton(BTN2_X, BTN2_Y, BTN2_W, BTN2_H, BTN2_R, "500 ML");
}

void drawLogScreen() {
    tft.fillScreen(TFT_BLACK);
    logLine     = 0;
    onLogScreen = true;
}

void drawDoneScreen(){
    onDoneScreen = true;
    tft.fillScreen(TFT_GREEN);

    int rectW = 180;
    int rectH = 80;
    int rectX = (tft.width() - rectW) / 2;
    int rectY = (tft.height() - rectH) / 2;

    tft.fillRect(rectX, rectY, rectW, rectH, TFT_WHITE);
    tft.drawRect(rectX, rectY, rectW, rectH, TFT_BLACK);

    tft.setTextColor(TFT_BLACK, TFT_WHITE);
    tft.setTextSize(3);
    int textX = rectX + (rectW - (5 * 18)) / 2; // 5 chars * 18px per char at size 3
    int textY = rectY + (rectH - 24) / 2;       // 24px tall at size 3
    tft.setCursor(textX, textY);
    tft.print("Done!");
    delay(1000);

    // This shows the measuring weight state TTY type screen
    //  drawLogScreen();
}

void drawProcessingScreen(){
    onProcessingScreen = true;
    tft.fillScreen(TFT_GREEN);

    int rectW = 220;
    int rectH = 80;
    int rectX = (tft.width() - rectW) / 2;
    int rectY = (tft.height() - rectH) / 2;

    tft.fillRect(rectX, rectY, rectW, rectH, TFT_WHITE);
    tft.drawRect(rectX, rectY, rectW, rectH, TFT_BLACK);

    tft.setTextColor(TFT_BLACK, TFT_WHITE);
    tft.setTextSize(3);
    int textX = rectX + (rectW - (10 * 18)) / 2;  // 10 chars * 18px per char at size 3
    int textY = rectY + (rectH - 24) / 2;         // 24px tall at size 3
    tft.setCursor(textX, textY);
    tft.print("Processing");
}

void drawTapHint() {
    tft.setTextColor(TFT_DARKGREY, TFT_RED);
    tft.setTextSize(2);
    tft.setCursor(100, 280);
    tft.print("Tap anywhere to go back");
}

void drawInvoice(int container_id, float volume) {
    Serial.println("[TFT Invoice] Shown");
    tft.fillScreen(TFT_WHITE);

    int cardW = 260;
    int cardH = 180;
    int cardX = (tft.width() - cardW) / 2;
    int cardY = (tft.height() - cardH) / 2;

    tft.fillRect(cardX, cardY, cardW, cardH, TFT_WHITE);
    tft.drawRect(cardX, cardY, cardW, cardH, TFT_BLACK);

    tft.setTextColor(TFT_BLACK, TFT_WHITE);   // Title
    tft.setTextSize(2);
    String title = "INVOICE";
    int titleX = cardX + (cardW - (title.length() * 12)) / 2;
    int titleY = cardY + 10;

    tft.setCursor(titleX, titleY);
    tft.print(title);

    // Divider
    tft.drawLine(cardX + 10, titleY + 20, cardX + cardW - 10, titleY + 20, TFT_BLACK);

    tft.setTextSize(2);
    int textX = cardX + 20;
    int lineY = titleY + 40;

    tft.setCursor(textX, lineY);
    if      (container_id == 1) tft.printf("Sepnil Handwash");
    else if (container_id == 2) tft.printf("Lifeboy Handwash");
    else if (container_id == 3) tft.printf("Vim Liquid");
    else if (container_id == 4) tft.printf("Odonil");
    else                        tft.printf("Some brand");

    lineY += 30;
    tft.setCursor(textX, lineY);
    tft.printf("Volume  : %.2f ml", volume * 1000);

    lineY += 30;
    tft.setCursor(textX, lineY);
    tft.printf("Price   : %d BDT", (int)(volume * .85 * 1000));

    tft.setTextSize(1);
    String footer = "Thank you!";
    int footerX = cardX + (cardW - (footer.length() * 6)) / 2;

    tft.setCursor(footerX, cardY + cardH - 20);
    tft.print(footer);
}

/**
 * Functions to direct logs to TFT
 * tftLogsf() offers formatted printing
 */
void tftLog(const char* msg) {
    // Serial.println(msg);    // for debug serial
    Serial.println("[TFT Log] Shown");
    if (!onLogScreen) return;
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setTextSize(2);
    tft.setCursor(LOG_X, LOG_Y + logLine * LOG_LINE_H);
    tft.print(msg);
    logLine++;
}

void tftLogf(const char* fmt, ...) {
    char buf[128];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    tftLog(buf);
}


/**
 * Function to draw buttons on the screen
 */
void drawButton(int x, int y, int w, int h, int r, const char* label) {
    tft.fillRoundRect(x, y, w, h, r, TFT_WHITE);
    tft.drawRoundRect(x, y, w, h, r, TFT_DARKGREY);
    tft.setTextColor(TFT_BLACK, TFT_WHITE);
    tft.setTextSize(2);
    int tx = x + (w - strlen(label) * 12) / 2;
    int ty = y + (h - 16) / 2;
    tft.setCursor(tx, ty);
    tft.print(label);
}

bool isTapped(int tx, int ty, int bx, int by, int bw, int bh) {
    return (tx >= bx && tx <= bx + bw && ty >= by && ty <= by + bh);
}

float readWeight() {
    if (!scale.is_ready()) {
        tftLog("HX711 not ready");
        return -1;
    }
    float w = scale.get_units(5);
    if (w < 0) w = 0;
    return w;
}


/**
 * Functions related to sending invoice details to printer devkit
 */
void sendInvoice(float volume) {
    invoice.container_id = CONTAINER_ID;
    invoice.volume = volume;

    Serial.printf("[ESP-NOW] Sending data {%d, %.2f ml}\n",
                  invoice.container_id, invoice.volume * 1000);

    drawInvoice(invoice.container_id, invoice.volume);

    esp_now_send(printerMAC, (uint8_t *)&invoice, sizeof(invoice));
}

void onDataSent(const wifi_tx_info_t *info, esp_now_send_status_t status) {
    // Optional: print destination MAC (very useful)
    if (info) {
        char macStr[18];
        snprintf(macStr, sizeof(macStr),
                 "%02X:%02X:%02X:%02X:%02X:%02X",
                 info->des_addr[0], info->des_addr[1], info->des_addr[2],
                 info->des_addr[3], info->des_addr[4], info->des_addr[5]);

        Serial.print("[ESP-NOW] Printer Address: ");
        Serial.println(macStr);
    }

    Serial.print("[ESP-NOW] Send Status: ");
    Serial.println(status == ESP_NOW_SEND_SUCCESS ? "Success!" : "Failed!");
}


/**
 * Waits until load cell weight drops by targeted grams (negative reading after tare),
 * or until timeout elapses as a safety fallback.
 *
 * Returns true if target was hit, false if timed out.
 */
bool waitForWeightDrop(float targetGrams, unsigned long timeoutMs) {
    unsigned long start = millis();

    while (millis() - start < timeoutMs) {
        if (!scale.is_ready()) {
            delay(5);
            continue;
        }

        /**
         * Apparently calculating avg of 5 samples reading is slow
         * One sample with 20ms is FASTT
         */
        float reading = scale.get_units(1);  // ONE SAMPLE?!! YES!!! ^
        Serial.printf("[Scale]   %.1f g (target drop: %.0f g)\n", reading, targetGrams);

        if (reading <= -targetGrams) {
            return true;
        }

        delay(20);
    }

    Serial.println("[Scale]   Timeout — stopping pump by time limit");
    return false;
}


void dispense(float litres) {
    float targetGrams = litres * 1000.0f;

    /**
     * Timeout os kept as hard safety net as we don't want the pump
     * to run forever. 1.5 times more than the expected time is good imo.
     */
    unsigned long expectedMs = (unsigned long)((litres / PUMP_FR) * 1000);
    unsigned long timeoutMs  = max((unsigned long)5000, expectedMs * 3 / 2);

    drawProcessingScreen();
    delay(50);

    scale.tare();
    delay(100);

    digitalWrite(PUMP_PIN, PUMP_ON);
    Serial.println("[Relay]   On");

    // Hit target sounds cool, suggest better otherwise
    bool hitTarget = waitForWeightDrop(targetGrams, timeoutMs);

    digitalWrite(PUMP_PIN, PUMP_OFF);
    Serial.printf("[Relay]   %s\n", hitTarget ? "Target reached" : "Timeout!");

    // 6. Let relay transient settle before any SPI activity
    delay(150);   // jsut making sure relay transient is settled

    drawDoneScreen();
    sendInvoice(litres);
    drawTapHint();
}


void setup() {
    Serial.begin(115200);

    init_relay();
    init_loadcell();
    init_wifi();
    init_esp_now();

    /**
     * Expressif doc says, this registers the receiving callback function
     * NO MORE EXPLANATION FROM MY END.
     */
    esp_now_register_send_cb(onDataSent);

    esp_now_peer_info_t peerInfo = {};
    memcpy(peerInfo.peer_addr, printerMAC, 6);
    peerInfo.channel = 0;
    peerInfo.encrypt = false;

    if (esp_now_add_peer(&peerInfo) != ESP_OK) {
        Serial.println("[ESP-NOW] Adding printer peer failed!");
        return;
    }

    tft.init();
    tft.setRotation(1);
    touchSPI.begin(TOUCH_CLK, TOUCH_DO, TOUCH_DIN, TOUCH_CS);
    ts.begin(touchSPI);
    ts.setRotation(3);

    drawHomeScreen();
    Serial.println("-- Components Ready --");
}


void loop() {
    if (ts.touched()) {
        TS_Point p = ts.getPoint();
        int tx = map(p.x, 400, 3800, 0, 480);
        int ty = map(p.y, 400, 3800, 0, 320);
        //    Serial.print("x = ");   // for debug serial
        //    Serial.println(tx);     // for debug serial
        //    Serial.print("y = ");   // for debug serial
        //    Serial.println(ty);     // for debug serial


        while (ts.touched()) delay(10);  // wait for lift

        if (onDoneScreen) {
            drawHomeScreen();       // any tap returns to home
            return;
        }

        if (isTapped(tx, ty, BTN1_X, BTN1_Y, BTN1_W, BTN1_H)) {
            dispense(0.1);
        }
        else if (isTapped(tx, ty, BTN2_X, BTN2_Y, BTN2_W, BTN2_H)) {
            dispense(0.5);
        }
    }
}
