#include <esp_camera.h>
#include <Preferences.h>
#include <SD_MMC.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <TJpg_Decoder.h>
#include <U8g2_for_Adafruit_GFX.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <driver/i2s.h>

// ================= 开机图（保持你原来的数据） =================
const uint16_t splash_img_w = 320;
const uint16_t splash_img_h = 240;
const uint16_t splash_img[] PROGMEM = {
    // ... 你的图片数据放这里 ...
};

// ================= 引脚 =================
#define PWDN_GPIO_NUM  -1
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM  15
#define SIOD_GPIO_NUM   4
#define SIOC_GPIO_NUM   5
#define Y9_GPIO_NUM    16
#define Y8_GPIO_NUM    17
#define Y7_GPIO_NUM    18
#define Y6_GPIO_NUM    12
#define Y5_GPIO_NUM    10
#define Y4_GPIO_NUM     8
#define Y3_GPIO_NUM     9
#define Y2_GPIO_NUM    11
#define VSYNC_GPIO_NUM  6
#define HREF_GPIO_NUM   7
#define PCLK_GPIO_NUM  13

#define TFT_SCLK_GPIO 19
#define TFT_MOSI_GPIO 20
#define TFT_CS_GPIO   45
#define TFT_DC_GPIO   47
#define TFT_RST_GPIO  21
#define BUTTON1_GPIO   0
#define BUTTON2_GPIO  46

#define SD_CLK_PIN 39
#define SD_CMD_PIN 38
#define SD_D0_PIN  40

#define I2S_MIC_SCK  41
#define I2S_MIC_WS   42
#define I2S_MIC_SD   2

// ================= 颜色与布局 =================
#define C_BG      0x0000
#define C_FG      0xFFFF
#define C_SEL     0x001F
#define C_RED     0xF800
#define C_GREEN   0x07E0
#define C_YELLOW  0xFFE0
#define C_GRAY    0x2104

#define STATUS_BAR_Y 216
#define STATUS_BAR_H 24

// ================= ST7789 =================
class St7789Panel : public Adafruit_GFX {
public:
    St7789Panel() : Adafruit_GFX(240, 320) {}
    void setColorCorrection(bool enabled) { colorCorrection = enabled; setRotation(panelRotation); }
    bool begin() {
        pinMode(TFT_CS_GPIO, OUTPUT); pinMode(TFT_DC_GPIO, OUTPUT); pinMode(TFT_RST_GPIO, OUTPUT);
        digitalWrite(TFT_CS_GPIO, HIGH); digitalWrite(TFT_DC_GPIO, HIGH);
        displaySPI.begin(TFT_SCLK_GPIO, -1, TFT_MOSI_GPIO, TFT_CS_GPIO);
        digitalWrite(TFT_RST_GPIO, HIGH); delay(10); digitalWrite(TFT_RST_GPIO, LOW); delay(20); digitalWrite(TFT_RST_GPIO, HIGH); delay(120);
        writeCommand(0x01); delay(150); writeCommand(0x11); delay(120);
        const uint8_t pf = 0x55; writeCommandData(0x3A, &pf, 1);
        const uint8_t porch[] = {0x0C,0x0C,0x00,0x33,0x33}; writeCommandData(0xB2, porch, sizeof(porch));
        const uint8_t gc = 0x35; writeCommandData(0xB7, &gc, 1);
        const uint8_t vcom = 0x19; writeCommandData(0xBB, &vcom, 1);
        const uint8_t lcm = 0x2C; writeCommandData(0xC0, &lcm, 1);
        const uint8_t vdv[] = {0x01,0xFF}; writeCommandData(0xC2, vdv, 2);
        const uint8_t vrh = 0x12; writeCommandData(0xC3, &vrh, 1);
        const uint8_t vdv2 = 0x20; writeCommandData(0xC4, &vdv2, 1);
        const uint8_t fr = 0x0F; writeCommandData(0xC6, &fr, 1);
        const uint8_t pw[] = {0xA4,0xA1}; writeCommandData(0xD0, pw, 2);
        const uint8_t pg[] = {0xD0,0x04,0x0D,0x11,0x13,0x2B,0x3F,0x54,0x4C,0x18,0x0D,0x0B,0x1F,0x23}; writeCommandData(0xE0, pg, sizeof(pg));
        const uint8_t ng[] = {0xD0,0x04,0x0C,0x11,0x13,0x2C,0x3F,0x44,0x51,0x2F,0x1F,0x1F,0x20,0x23}; writeCommandData(0xE1, ng, sizeof(ng));
        writeCommand(0x21); writeCommand(0x13); setRotation(1); writeCommand(0x29); delay(20);
        return true;
    }
    void setRotation(uint8_t rotation) override {
        Adafruit_GFX::setRotation(rotation); panelRotation = rotation & 3;
        static const uint8_t madctl[] = {0x00,0x60,0xC0,0xA0};
        uint8_t control = madctl[panelRotation] | (colorCorrection ? 0x00 : 0x08);
        writeCommandData(0x36, &control, 1);
    }
    void drawPixel(int16_t x, int16_t y, uint16_t color) override {
        if (x < 0 || y < 0 || x >= width() || y >= height()) return;
        displaySPI.beginTransaction(SPISettings(40000000, MSBFIRST, SPI_MODE0));
        digitalWrite(TFT_CS_GPIO, LOW); setWindow(x, y, x, y); displaySPI.write16(color);
        digitalWrite(TFT_CS_GPIO, HIGH); displaySPI.endTransaction();
    }
    void fillScreen(uint16_t color) override { fillRect(0,0,width(),height(),color); }
    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override {
        int32_t x0 = x < 0 ? 0 : x; int32_t y0 = y < 0 ? 0 : y;
        int32_t x1 = (int32_t)x + w > width() ? width() : (int32_t)x + w;
        int32_t y1 = (int32_t)y + h > height() ? height() : (int32_t)y + h;
        if (x1 <= x0 || y1 <= y0) return;
        displaySPI.beginTransaction(SPISettings(40000000, MSBFIRST, SPI_MODE0));
        digitalWrite(TFT_CS_GPIO, LOW); setWindow(x0, y0, x1-1, y1-1);
        for (int32_t i = 0; i < (x1-x0)*(y1-y0); ++i) displaySPI.write16(color);
        digitalWrite(TFT_CS_GPIO, HIGH); displaySPI.endTransaction();
    }
    void drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override {
        fillRect(x, y, w, 2, color); fillRect(x, y + h - 2, w, 2, color);
        fillRect(x, y, 2, h, color); fillRect(x + w - 2, y, 2, h, color);
    }
    void pushRgb565(int16_t x, int16_t y, uint16_t w, uint16_t h, const uint16_t *pixels) {
        int32_t x0 = x < 0 ? 0 : x; int32_t y0 = y < 0 ? 0 : y;
        int32_t x1 = (int32_t)x + w > width() ? width() : (int32_t)x + w;
        int32_t y1 = (int32_t)y + h > height() ? height() : (int32_t)y + h;
        if (x1 <= x0 || y1 <= y0) return;
        displaySPI.beginTransaction(SPISettings(40000000, MSBFIRST, SPI_MODE0));
        digitalWrite(TFT_CS_GPIO, LOW); setWindow(x0, y0, x1-1, y1-1);
        static uint8_t rowBytes[1024]; size_t vw = (size_t)(x1 - x0);
        for (int32_t row = y0; row < y1; ++row) {
            size_t offset = (size_t)(row - y) * w + (x0 - x);
            for (size_t col = 0; col < vw; ++col) {
                uint16_t p = pixels[offset + col];
                rowBytes[col*2] = (uint8_t)(p >> 8); rowBytes[col*2+1] = (uint8_t)p;
            }
            displaySPI.writeBytes(rowBytes, vw * 2);
        }
        digitalWrite(TFT_CS_GPIO, HIGH); displaySPI.endTransaction();
    }
private:
    SPIClass displaySPI{FSPI};
    bool colorCorrection = true;
    uint8_t panelRotation = 1;
    void writeCommand(uint8_t cmd) { writeCommandData(cmd, nullptr, 0); }
    void writeCommandData(uint8_t cmd, const uint8_t *data, size_t len) {
        displaySPI.beginTransaction(SPISettings(40000000, MSBFIRST, SPI_MODE0));
        digitalWrite(TFT_CS_GPIO, LOW); digitalWrite(TFT_DC_GPIO, LOW); displaySPI.transfer(cmd);
        if (len && data) { digitalWrite(TFT_DC_GPIO, HIGH); displaySPI.writeBytes(data, len); }
        digitalWrite(TFT_CS_GPIO, HIGH); displaySPI.endTransaction();
    }
    void setWindow(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
        uint8_t d[4] = {(uint8_t)(x0>>8),(uint8_t)x0,(uint8_t)(x1>>8),(uint8_t)x1};
        digitalWrite(TFT_DC_GPIO, LOW); displaySPI.transfer(0x2A);
        digitalWrite(TFT_DC_GPIO, HIGH); displaySPI.writeBytes(d, 4);
        d[0]=(uint8_t)(y0>>8); d[1]=(uint8_t)y0; d[2]=(uint8_t)(y1>>8); d[3]=(uint8_t)y1;
        digitalWrite(TFT_DC_GPIO, LOW); displaySPI.transfer(0x2B);
        digitalWrite(TFT_DC_GPIO, HIGH); displaySPI.writeBytes(d, 4);
        digitalWrite(TFT_DC_GPIO, LOW); displaySPI.transfer(0x2C);
        digitalWrite(TFT_DC_GPIO, HIGH);
    }
};

// ================= 全局变量 =================
St7789Panel tft;
int16_t g_ox = 0, g_oy = 0;
U8G2_FOR_ADAFRUIT_GFX u8g;
Preferences prefs;
sensor_t *sensor = nullptr;
bool sdReady = false;
bool confirmDelete = false;

// ★ 分辨率策略
int previewRes = FRAMESIZE_VGA;    // 预览: 640x480
int captureRes = FRAMESIZE_QXGA;   // 拍照: 2048x1536（失败自动回退 UXGA -> VGA）
int camQual = 12;

// ★ 拍照状态（阻止预览渲染）
volatile bool captureInProgress = false;
volatile bool cameraSwitching = false;

// ★ OSD（左下角状态栏左侧消息）
String osdMessage = "";
uint16_t osdColor = 0xFFFF;
uint32_t osdUntil = 0;

// ★ SD 剩余空间缓存
uint64_t g_sdTotal = 0, g_sdFree = 0;
int g_sdFreePct = 100;
uint32_t g_sdLastUpdate = 0;

// 录像
volatile bool recording = false;
File recFile;
SemaphoreHandle_t recFileMutex = nullptr;
uint32_t recFrames = 0;
uint32_t recStartMs = 0;
uint32_t lastRecFrameMs = 0;

// 菜单
enum Page { PG_PREVIEW = 0, PG_ROOT, PG_FILES, PG_SYSINFO, PG_ABOUT };
Page curPage = PG_PREVIEW;
int menuIdx = 0;
int menuTop = 0;
uint32_t lastPreviewMs = 0;
uint16_t tftInterval = 66;   // ★ 15 FPS 上限

#define MAX_FILES 64
String fileList[MAX_FILES];
int fileCount = 0;
int fileIdx = 0;
int fileTop = 0;

// ================= 前置声明 =================
void loadSettings();
void saveSettings();
void ensureDirs();
String getNextVideoFolder();
String getNextPhotoPath();
void drawStatusBar();
void renderFiles();
void osdShow(const String& msg, uint16_t color, uint32_t ms);
void osdError(const String& msg);
void osdSuccess(const String& msg);

// ================= 双核录像任务 =================
QueueHandle_t recQueue;
struct CamFrame { camera_fb_t *fb; };
volatile bool recWriteError = false;

void RecordTask(void *pvParameters) {
    while (true) {
        CamFrame frame;
        if (xQueueReceive(recQueue, &frame, portMAX_DELAY)) {
            if (frame.fb) {
                if (recFileMutex && xSemaphoreTake(recFileMutex, portMAX_DELAY) == pdTRUE) {
                    if (recording && recFile) {
                        size_t frameLen = frame.fb->len;
                        size_t w = recFile.write(frame.fb->buf, frameLen);
                        if (w != frameLen) recWriteError = true;
                        else recFrames++;
                    }
                    xSemaphoreGive(recFileMutex);
                }
                esp_camera_fb_return(frame.fb);
            }
        }
    }
}

// ================= 目录与文件系统 =================
void ensureDirs() {
    if (!SD_MMC.exists("/photos")) SD_MMC.mkdir("/photos");
    if (!SD_MMC.exists("/video")) SD_MMC.mkdir("/video");
}

String getNextVideoFolder() {
    int maxNum = 0;
    File root = SD_MMC.open("/video");
    if (root) {
        File file = root.openNextFile();
        while (file) {
            if (file.isDirectory()) {
                String name = file.name();
                int idx = name.lastIndexOf("VID_");
                if (idx != -1) {
                    int num = name.substring(idx + 4).toInt();
                    if (num > maxNum) maxNum = num;
                }
            }
            file = root.openNextFile();
        }
        root.close();
    }
    char buf[32];
    snprintf(buf, sizeof(buf), "/video/VID_%05d", maxNum + 1);
    SD_MMC.mkdir(buf);
    return String(buf);
}

String getNextPhotoPath() {
    int maxNum = 0;
    File root = SD_MMC.open("/photos");
    if (root) {
        File file = root.openNextFile();
        while (file) {
            if (!file.isDirectory()) {
                String name = file.name();
                int idx = name.lastIndexOf("IMG_");
                if (idx != -1) {
                    int num = name.substring(idx + 4).toInt();
                    if (num > maxNum) maxNum = num;
                }
            }
            file = root.openNextFile();
        }
        root.close();
    }
    char buf[32];
    snprintf(buf, sizeof(buf), "/photos/IMG_%05d.jpg", maxNum + 1);
    return String(buf);
}

// ================= OSD 与状态栏 =================
void osdShow(const String& msg, uint16_t color, uint32_t ms) {
    osdMessage = msg;
    osdColor = color;
    osdUntil = millis() + ms;
    drawStatusBar();
}
void osdError(const String& msg)   { osdShow("[错误] " + msg, C_RED, 3000); }
void osdSuccess(const String& msg) { osdShow("[完成] " + msg, C_GREEN, 3000); }

// 兼容旧调用
void showGlobalToast(const String& msg, uint32_t ms = 2000) {
    osdShow(msg, C_FG, ms);
}

void updateSDStatus() {
    uint32_t now = millis();
    if (now - g_sdLastUpdate < 1000) return;
    g_sdLastUpdate = now;
    if (!sdReady) { g_sdFreePct = 0; g_sdFree = 0; g_sdTotal = 0; return; }
    g_sdTotal = SD_MMC.totalBytes();
    uint64_t used = SD_MMC.usedBytes();
    g_sdFree = g_sdTotal > used ? g_sdTotal - used : 0;
    g_sdFreePct = g_sdTotal > 0 ? (int)((g_sdFree * 100) / g_sdTotal) : 0;
}

String formatSDInfo() {
    char buf[32];
    if (g_sdFree >= 1024ULL * 1024 * 1024) {
        snprintf(buf, sizeof(buf), "%.1fGB %d%%", (double)g_sdFree / (1024.0*1024*1024), g_sdFreePct);
    } else {
        snprintf(buf, sizeof(buf), "%lluMB %d%%", (unsigned long long)(g_sdFree / (1024ULL*1024)), g_sdFreePct);
    }
    return String(buf);
}

void drawStatusBar() {
    tft.fillRect(0, STATUS_BAR_Y, 320, STATUS_BAR_H, 0x0000);
    u8g.setFont(u8g2_font_wqy12_t_gb2312);
    u8g.setBackgroundColor(0x0000);

    // ---- 左侧 ----
    u8g.setForegroundColor(C_FG);
    if (captureInProgress) {
        u8g.setCursor(6, STATUS_BAR_Y + 17);
        u8g.print("拍照中...");
    } else if (recording) {
        if ((millis() / 500) % 2 == 0) tft.fillRect(6, STATUS_BAR_Y + 8, 8, 8, C_RED);
        uint32_t sec = (millis() - recStartMs) / 1000;
        char buf[24];
        snprintf(buf, sizeof(buf), "REC %02u:%02u", sec / 60, sec % 60);
        u8g.setCursor(20, STATUS_BAR_Y + 17);
        u8g.print(buf);
    } else if (millis() < osdUntil && osdMessage.length() > 0) {
        u8g.setForegroundColor(osdColor);
        u8g.setCursor(6, STATUS_BAR_Y + 17);
        u8g.print(osdMessage.c_str());
        u8g.setForegroundColor(C_FG);
    } else {
        u8g.setCursor(6, STATUS_BAR_Y + 17);
        u8g.print("READY");
    }

    // ---- 右侧 ----
    String rightText;
    uint16_t rcolor = C_FG;
    if (!sdReady) {
        rightText = "SD: FAIL";
        rcolor = C_RED;
    } else if (recording || captureInProgress) {
        rightText = formatSDInfo();
        if (g_sdFreePct < 5) rcolor = C_RED;
        else if (g_sdFreePct < 15) rcolor = C_YELLOW;
    } else {
        rightText = "SD: OK";
    }
    int w = u8g.getUTF8Width(rightText.c_str());
    int x = 320 - w - 10;
    if (x < 90) x = 90;
    u8g.setForegroundColor(rcolor);
    u8g.setCursor(x, STATUS_BAR_Y + 17);
    u8g.print(rightText.c_str());
    u8g.setForegroundColor(C_FG);
}

// ================= 中心正方形框（拍照中） =================
#define BOX_HALF 80   // 160x160

void drawCaptureBox(const char* title, int percent, uint16_t borderColor = C_FG) {
    int cx = 160, cy = 108;
    int x0 = cx - BOX_HALF, y0 = cy - BOX_HALF;
    // 半黑底 + 双线边框
    tft.fillRect(x0, y0, BOX_HALF*2, BOX_HALF*2, C_BG);
    tft.drawRect(x0, y0, BOX_HALF*2, BOX_HALF*2, borderColor);
    tft.drawRect(x0 + 3, y0 + 3, BOX_HALF*2 - 6, BOX_HALF*2 - 6, borderColor);

    u8g.setForegroundColor(C_FG);
    u8g.setBackgroundColor(C_BG);
    u8g.setFont(u8g2_font_wqy12_t_gb2312);

    int tw = u8g.getUTF8Width(title);
    u8g.setCursor(cx - tw/2, cy - 15);
    u8g.print(title);

    if (percent >= 0) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d%%", percent);
        int pw = u8g.getUTF8Width(buf);
        u8g.setCursor(cx - pw/2, cy + 12);
        u8g.print(buf);

        int barW = 120, barH = 12;
        int bx = cx - barW/2, by = cy + 25;
        tft.drawRect(bx, by, barW, barH, C_FG);
        if (percent > 0) {
            int fillW = (barW - 4) * percent / 100;
            if (fillW > 0) tft.fillRect(bx + 2, by + 2, fillW, barH - 4, C_GREEN);
        }
    }
}

void clearCaptureBox() {
    int cx = 160, cy = 108;
    tft.fillRect(cx - BOX_HALF, cy - BOX_HALF, BOX_HALF*2, BOX_HALF*2, C_BG);
    lastPreviewMs = 0;   // 让下一帧立即渲染恢复画面
}

// ================= 按键状态机 =================
struct Button { uint8_t pin; bool lastRaw; bool stable; uint32_t lastChange; uint32_t pressStart; bool longFired; bool startupHeld; };
struct Button b1 = {BUTTON1_GPIO, HIGH, HIGH, 0, 0, false, false};
struct Button b2 = {BUTTON2_GPIO, HIGH, HIGH, 0, 0, false, false};

#define DEBOUNCE_MS 20
#define LONG_PRESS_MS 600

void resetButtonState(struct Button &b) {
    bool raw = digitalRead(b.pin);
    uint32_t now = millis();
    b.lastRaw = raw; b.stable = raw; b.lastChange = now; b.pressStart = now;
    b.longFired = (raw == LOW); b.startupHeld = (raw == LOW);
}

void onButtonClick(int btn);
void onButtonLong(int btn);

void scanButton(struct Button &b, int id) {
    bool raw = digitalRead(b.pin);
    uint32_t now = millis();
    if (raw != b.lastRaw) { b.lastRaw = raw; b.lastChange = now; }
    if ((now - b.lastChange) < DEBOUNCE_MS) return;

    bool ns = raw;
    if (ns != b.stable) {
        b.stable = ns;
        if (!b.stable) { b.pressStart = now; b.longFired = false; b.startupHeld = false; }
        else {
            bool startupHeld = b.startupHeld;
            b.startupHeld = false;
            if (startupHeld || !b.longFired) onButtonClick(id);
        }
    }
    if (!b.stable && !b.longFired && (now - b.pressStart) >= LONG_PRESS_MS) {
        b.longFired = true;
        onButtonLong(id);
    }
}

// ================= 摄像头初始化 =================
bool initCameraAt(framesize_t size, int quality) {
    camera_config_t c = {};
    c.ledc_channel = LEDC_CHANNEL_0; c.ledc_timer = LEDC_TIMER_0;
    c.pin_d0 = Y2_GPIO_NUM; c.pin_d1 = Y3_GPIO_NUM; c.pin_d2 = Y4_GPIO_NUM; c.pin_d3 = Y5_GPIO_NUM;
    c.pin_d4 = Y6_GPIO_NUM; c.pin_d5 = Y7_GPIO_NUM; c.pin_d6 = Y8_GPIO_NUM; c.pin_d7 = Y9_GPIO_NUM;
    c.pin_xclk = XCLK_GPIO_NUM; c.pin_pclk = PCLK_GPIO_NUM; c.pin_vsync = VSYNC_GPIO_NUM; c.pin_href = HREF_GPIO_NUM;
    c.pin_sscb_sda = SIOD_GPIO_NUM; c.pin_sscb_scl = SIOC_GPIO_NUM;
    c.pin_pwdn = PWDN_GPIO_NUM; c.pin_reset = RESET_GPIO_NUM;

    bool hi = size >= FRAMESIZE_UXGA;
    // ★ QXGA 也需要 20MHz 让传感器速度可用（原代码 hi 用 8MHz 会导致 QXGA 极慢）
    c.xclk_freq_hz = 20000000;
    c.pixel_format = PIXFORMAT_JPEG;
    c.frame_size = size;
    c.jpeg_quality = quality;
    c.fb_count = 2;                        // 双缓冲
    c.fb_location = CAMERA_FB_IN_PSRAM;
    c.grab_mode = hi ? CAMERA_GRAB_WHEN_EMPTY : CAMERA_GRAB_LATEST;

    if (esp_camera_init(&c) != ESP_OK) return false;
    sensor_t *s = esp_camera_sensor_get();
    if (!s) return false;
    sensor = s;
    if (s->set_quality) s->set_quality(s, quality);
    return true;
}

// ★ 高分辨率初始化 → 立即降到 VGA 预览
bool initCamera() {
    if (!initCameraAt((framesize_t)captureRes, camQual)) {
        Serial.printf("Init %d failed, try UXGA\n", captureRes);
        captureRes = FRAMESIZE_UXGA;
        if (!initCameraAt((framesize_t)captureRes, camQual)) {
            Serial.println("Init UXGA failed, try VGA");
            captureRes = FRAMESIZE_VGA; previewRes = FRAMESIZE_VGA;
            if (!initCameraAt((framesize_t)captureRes, camQual)) return false;
        }
    }
    // 降到预览分辨率
    if (sensor && captureRes != previewRes) {
        sensor->set_framesize(sensor, (framesize_t)previewRes);
        delay(200);
        for (int i = 0; i < 3; i++) {
            camera_fb_t *fb = esp_camera_fb_get();
            if (fb) esp_camera_fb_return(fb);
        }
    }
    return true;
}

// ★ 分辨率切换（不重启驱动，画面定格）
bool switchResolution(framesize_t size) {
    if (!sensor) return false;
    cameraSwitching = true;
    // 释放当前帧
    camera_fb_t *fb = esp_camera_fb_get();
    if (fb) esp_camera_fb_return(fb);

    if (sensor->set_framesize(sensor, size) != 0) {
        cameraSwitching = false;
        return false;
    }
    delay(400);
    // 丢弃过渡帧
    for (int i = 0; i < 3; i++) {
        fb = esp_camera_fb_get();
        if (fb) esp_camera_fb_return(fb);
    }
    cameraSwitching = false;
    return true;
}

void restorePreviewResolution() {
    if (sensor) {
        sensor->set_framesize(sensor, (framesize_t)previewRes);
        delay(100);
        for (int i = 0; i < 2; i++) {
            camera_fb_t *fb = esp_camera_fb_get();
            if (fb) esp_camera_fb_return(fb);
        }
    }
}

bool initSD() {
    if (!SD_MMC.setPins(SD_CLK_PIN, SD_CMD_PIN, SD_D0_PIN)) return false;
    if (!SD_MMC.begin("/sdcard", true)) return false;
    if (SD_MMC.cardType() == CARD_NONE) { SD_MMC.end(); return false; }
    ensureDirs();
    return true;
}

// ================= ★ 拍照：QXGA + 画面定格 + 中心框进度 =================
bool doCapture() {
    if (!sdReady) { osdError("TF卡未挂载"); return false; }
    if (captureInProgress) return false;

    captureInProgress = true;
    drawStatusBar();

    // 1) 画中心框（画面保持定格）
    drawCaptureBox("拍摄中...", 0);
    delay(80);

    // 2) 切到 QXGA
    if (!switchResolution((framesize_t)captureRes)) {
        drawCaptureBox("切换失败", -1, C_RED);
        delay(500);
        clearCaptureBox();
        osdError("切分辨率失败");
        restorePreviewResolution();
        captureInProgress = false;
        return false;
    }

    // 3) 抓帧
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
        drawCaptureBox("抓帧失败", -1, C_RED);
        delay(500);
        clearCaptureBox();
        osdError("摄像头抓帧失败");
        restorePreviewResolution();
        captureInProgress = false;
        return false;
    }

    // 4) 创建文件
    String path = getNextPhotoPath();
    File f = SD_MMC.open(path, "w");
    if (!f) {
        esp_camera_fb_return(fb);
        drawCaptureBox("无法创建文件", -1, C_RED);
        delay(500);
        clearCaptureBox();
        osdError("无法创建文件");
        restorePreviewResolution();
        captureInProgress = false;
        return false;
    }

    // 5) 分块写入 + 真实百分比
    size_t total = fb->len;
    size_t written = 0;
    int lastPct = -1;
    const size_t CHUNK = 4096;
    bool writeErr = false;
    while (written < total) {
        size_t toWrite = min(CHUNK, total - written);
        size_t w = f.write(fb->buf + written, toWrite);
        if (w != toWrite) { writeErr = true; break; }
        written += w;
        int pct = (int)(written * 100 / total);
        if (pct != lastPct) {
            lastPct = pct;
            drawCaptureBox("拍摄中...", pct);
        }
    }
    f.flush();
    f.close();
    esp_camera_fb_return(fb);

    if (writeErr) {
        SD_MMC.remove(path);
        drawCaptureBox("写入失败", -1, C_RED);
        delay(500);
        clearCaptureBox();
        osdError("写入不完整");
        restorePreviewResolution();
        captureInProgress = false;
        return false;
    }

    // 6) 切回预览
    drawCaptureBox("恢复预览", 100);
    restorePreviewResolution();

    // 7) 清框 + 左下角"存储完毕"
    clearCaptureBox();
    osdSuccess("存储完毕");

    captureInProgress = false;
    drawStatusBar();
    return true;
}

// ================= 录像 =================
void startRecording() {
    if (!sdReady) { osdError("TF卡未挂载"); return; }
    if (recording) return;
    if (captureInProgress) { osdError("拍照中请稍候"); return; }

    updateSDStatus();
    if (g_sdTotal > 0 && g_sdFreePct < 2) { osdError("SD卡空间不足"); return; }

    String folder = getNextVideoFolder();
    String vidPath = folder + "/VID.mjpeg";
    recFile = SD_MMC.open(vidPath, "w");
    if (!recFile) { osdError("无法创建录像目录"); return; }

    recording = true;
    recFrames = 0;
    recStartMs = millis();
    lastRecFrameMs = 0;
    recWriteError = false;
    osdShow("开始录像", C_YELLOW, 1500);
}

void stopRecording() {
    if (!recording) return;
    recording = false;
    osdShow("正在保存...", C_YELLOW, 3000);

    CamFrame frame;
    while (xQueueReceive(recQueue, &frame, 0) == pdTRUE) {
        if (frame.fb) esp_camera_fb_return(frame.fb);
    }
    if (recFile) {
        if (recFileMutex) xSemaphoreTake(recFileMutex, portMAX_DELAY);
        recFile.flush();
        recFile.close();
        if (recFileMutex) xSemaphoreGive(recFileMutex);
    }
    if (recWriteError) osdError("录像写入失败");
    else osdSuccess("存储完毕");
}

void processRecording() {
    if (!recording) return;
    uint32_t now = millis();
    if ((uint32_t)(now - lastRecFrameMs) < 66) return;   // ★ 15 FPS
    lastRecFrameMs = now;

    // SD 空间检查
    updateSDStatus();
    if (g_sdTotal > 0 && g_sdFreePct < 5) {
        stopRecording();
        osdError("SD空间不足，已停止录像");
        return;
    }

    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) return;
    CamFrame frame = {fb};
    if (xQueueSend(recQueue, &frame, 0) != pdTRUE) esp_camera_fb_return(fb);
}

// ================= 绘图辅助 =================
void drawHeader(const char* title) {
    tft.fillRect(0, 0, 320, 24, C_SEL);
    u8g.setForegroundColor(C_FG); u8g.setBackgroundColor(C_SEL);
    u8g.setCursor(6, 18); u8g.print(title);
}
void drawItem(int row, const String &text, bool selected) {
    int y = 26 + row * 20;
    uint16_t bg = selected ? C_SEL : C_BG;
    tft.fillRect(0, y, 320, 20, bg);
    u8g.setForegroundColor(C_FG); u8g.setBackgroundColor(bg);
    u8g.setCursor(6, y + 15); u8g.print(text.c_str());
}
void clearBody() { tft.fillRect(0, 24, 320, STATUS_BAR_Y - 24, C_BG); }

// ================= 预览 =================
void renderPreview() {
    if (captureInProgress || cameraSwitching) return;
    uint32_t now = millis();
    if ((uint32_t)(now - lastPreviewMs) < tftInterval) return;
    lastPreviewMs = now;
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) return;

    static uint16_t lastW = 0, lastH = 0;
    if (fb->width != lastW || fb->height != lastH) {
        tft.fillRect(0, 0, 320, STATUS_BAR_Y, C_BG);
        lastW = fb->width; lastH = fb->height;
    }
    uint16_t maxDisplayH = STATUS_BAR_Y;
    uint8_t scale = 1;
    while (scale < 8 && ((fb->width + scale - 1) / scale > 320 || (fb->height + scale - 1) / scale > maxDisplayH)) scale *= 2;

    uint16_t rw = (fb->width + scale - 1) / scale;
    uint16_t rh = (fb->height + scale - 1) / scale;
    g_ox = (320 - rw) / 2;
    g_oy = (maxDisplayH - rh) / 2;
    TJpgDec.setJpgScale(scale);
    TJpgDec.drawJpg(0, 0, fb->buf, fb->len);
    esp_camera_fb_return(fb);
}

// ================= 页面渲染 =================
void renderRoot();
void renderSysInfo();
void renderAbout();

void renderPage() {
    switch (curPage) {
        case PG_ROOT:    renderRoot();    break;
        case PG_FILES:   renderFiles();   break;
        case PG_SYSINFO: renderSysInfo(); break;
        case PG_ABOUT:   renderAbout();   break;
        default: break;
    }
    drawStatusBar();
}

void renderRoot() {
    const char* items[] = { "相机预览", "文件管理", "系统信息", "关于/按键说明" };
    drawHeader("主菜单"); clearBody();
    for (int i = 0; i < 4; i++) drawItem(i, items[i], i == menuIdx);
}

void scanFiles() {
    fileCount = 0; fileIdx = 0; fileTop = 0;
    File root = SD_MMC.open("/photos");
    if (root) {
        File f = root.openNextFile();
        while (f && fileCount < MAX_FILES) {
            if (!f.isDirectory() && String(f.name()).endsWith(".jpg"))
                fileList[fileCount++] = "/photos/" + String(f.name());
            f = root.openNextFile();
        }
        root.close();
    }
    root = SD_MMC.open("/video");
    if (root) {
        File vDir = root.openNextFile();
        while (vDir && fileCount < MAX_FILES) {
            if (vDir.isDirectory()) {
                String dirName = "/video/" + String(vDir.name());
                File sub = SD_MMC.open(dirName);
                if (sub) {
                    File vf = sub.openNextFile();
                    while (vf && fileCount < MAX_FILES) {
                        if (String(vf.name()).endsWith(".mjpeg"))
                            fileList[fileCount++] = dirName + "/" + String(vf.name());
                        vf = sub.openNextFile();
                    }
                    sub.close();
                }
            }
            vDir = root.openNextFile();
        }
        root.close();
    }
}

void renderFiles() {
    drawHeader("文件管理"); clearBody();
    if (fileCount == 0) {
        drawItem(0, "无文件", false);
    } else {
        int visible = 8;
        if (fileIdx < fileTop) fileTop = fileIdx;
        if (fileIdx >= fileTop + visible) fileTop = fileIdx - visible + 1;
        for (int i = 0; i < visible && fileTop + i < fileCount; i++)
            drawItem(i, fileList[fileTop + i], (fileTop + i) == fileIdx);
    }
    drawStatusBar();
}

void renderSysInfo() {
    drawHeader("系统信息"); clearBody();
    int row = 0;
    drawItem(row++, "芯片: " + String(ESP.getChipModel()), false);
    drawItem(row++, "空闲堆: " + String(ESP.getFreeHeap() / 1024) + "KB", false);
    drawItem(row++, "SD卡: " + String(sdReady ? "已挂载" : "未挂载"), false);
    drawItem(row++, "剩余: " + formatSDInfo(), false);
    drawItem(row++, "拍照: QXGA(2048x1536)", false);
    drawItem(row++, "预览: VGA(640x480)", false);
}

void renderAbout() {
    drawHeader("关于/按键说明"); clearBody();
    drawItem(0, "ECMV 相机 v5.0", false);
    drawItem(1, "按键1短按: 拍照", false);
    drawItem(2, "按键2短按: 录像开/关", false);
    drawItem(3, "长按任一键: 进入菜单", false);
    drawItem(4, "菜单内: 键1上移 键2下移", false);
    drawItem(5, "长按: 确认/返回", false);
}

// ================= 菜单操作 =================
void gotoPage(Page p) {
    curPage = p; menuTop = 0;
    if (p == PG_FILES) scanFiles();
    tft.fillRect(0, 0, 320, STATUS_BAR_Y, C_BG);
    if (p != PG_PREVIEW) renderPage();
    else { lastPreviewMs = 0; drawStatusBar(); }
}

void loadSettings() {
    previewRes = prefs.getInt("pres", FRAMESIZE_VGA);
    captureRes = prefs.getInt("cres", FRAMESIZE_QXGA);
    camQual = prefs.getInt("qual", 12);
}
void saveSettings() {
    prefs.putInt("pres", previewRes);
    prefs.putInt("cres", captureRes);
    prefs.putInt("qual", camQual);
}

void confirmCurrent() {
    if (curPage == PG_ROOT) {
        switch (menuIdx) {
            case 0: gotoPage(PG_PREVIEW); break;
            case 1: gotoPage(PG_FILES);   break;
            case 2: gotoPage(PG_SYSINFO); break;
            case 3: gotoPage(PG_ABOUT);   break;
        }
    } else if (curPage == PG_FILES) {
        if (fileCount == 0) return;
        String path = fileList[fileIdx];
        String low = path; low.toLowerCase();
        if (low.endsWith(".jpg")) {
            File f = SD_MMC.open(path, "r");
            if (f) {
                size_t sz = f.size();
                uint8_t *buf = (uint8_t*)ps_malloc(sz);
                if (buf) {
                    f.read(buf, sz); f.close();
                    uint8_t scale = 1;
                    while (scale < 8 && (2048 / scale > 320 || 1536 / scale > STATUS_BAR_Y)) scale *= 2;
                    tft.fillRect(0, 0, 320, STATUS_BAR_Y, C_BG);
                    TJpgDec.setJpgScale(scale);
                    g_ox = 0; g_oy = 0;
                    TJpgDec.drawJpg(0, 0, buf, sz);
                    free(buf);
                    delay(1500);
                    tft.fillRect(0, 0, 320, STATUS_BAR_Y, C_BG);
                    lastPreviewMs = 0;
                }
            }
        } else {
            osdError("格式不支持");
        }
        renderFiles();
    } else {
        gotoPage(PG_ROOT);
    }
}

void backAction() {
    if (curPage == PG_FILES && fileCount > 0) {
        confirmDelete = true;
        tft.fillRect(30, 80, 260, 80, C_SEL);
        tft.drawRect(30, 80, 260, 80, C_FG);
        u8g.setForegroundColor(C_FG); u8g.setBackgroundColor(C_SEL);
        u8g.setCursor(55, 110); u8g.print("确认删除此文件吗？");
        u8g.setCursor(45, 140); u8g.print("按键1/按键2: 确认/取消");
        return;
    }
    if (curPage == PG_PREVIEW) return;
    if (curPage == PG_ROOT) { gotoPage(PG_PREVIEW); return; }
    gotoPage(PG_ROOT);
}

// ================= 按键事件 =================
void onButtonClick(int btn) {
    if (confirmDelete) {
        confirmDelete = false;
        if (btn == 0) {
            if (fileCount > 0) {
                String path = fileList[fileIdx];
                if (SD_MMC.exists(path)) {
                    SD_MMC.remove(path);
                    osdSuccess("已删除");
                    scanFiles();
                }
            }
        } else {
            osdShow("已取消", C_FG, 1500);
        }
        renderFiles();
        return;
    }

    if (curPage == PG_PREVIEW) {
        if (captureInProgress) return;   // 拍照中忽略

        if (btn == 0) {
            // ★ 按键1 = 拍照
            if (recording) { osdError("录像中无法拍照"); return; }
            doCapture();
        } else {
            // ★ 按键2 = 录像开关
            if (recording) stopRecording();
            else startRecording();
            drawStatusBar();
        }
        return;
    }

    // 菜单导航
    if (btn == 0) {
        if (menuIdx > 0) menuIdx--;
        if (curPage == PG_FILES && fileIdx > 0) fileIdx--;
        renderPage();
    } else {
        int maxIdx = 3;
        if (curPage == PG_FILES) {
            if (fileIdx < fileCount - 1) fileIdx++;
        } else {
            if (menuIdx < maxIdx) menuIdx++;
        }
        renderPage();
    }
}

void onButtonLong(int btn) {
    if (curPage == PG_PREVIEW) {
        showGlobalToast("进入菜单");
        gotoPage(PG_ROOT);
        return;
    }
    if (btn == 0 || (btn == 1 && curPage == PG_ROOT)) {
        showGlobalToast("长按: 确认");
        confirmCurrent();
    } else {
        showGlobalToast("长按: 返回");
        backAction();
    }
}

// ================= 开机画面 =================
void showSplashScreen() {
    tft.fillScreen(C_BG);
    int imgX = (320 - splash_img_w) / 2;
    int imgY = (240 - splash_img_h) / 2;
    if (splash_img_w > 0 && splash_img_h > 0) {
        tft.pushRgb565(imgX, imgY, splash_img_w, splash_img_h, splash_img);
    }
    int textY = 220;
    u8g.setFont(u8g2_font_wqy12_t_gb2312);
    u8g.setForegroundColor(C_FG);
    u8g.setBackgroundColor(C_BG);
    String msg = "System starting up...";
    int textX = (320 - u8g.getUTF8Width(msg.c_str())) / 2;
    u8g.setCursor(textX, textY);
    u8g.print(msg);
}

// ================= setup / loop =================
void setup() {
    Serial.begin(115200);
    prefs.begin("ecmv", false);
    loadSettings();

    if (!tft.begin()) { Serial.println("TFT init failed"); }
    tft.setColorCorrection(true); tft.setRotation(1);

    u8g.begin(tft);
    u8g.setFontMode(1);
    u8g.setFontDirection(0);
    u8g.setFont(u8g2_font_wqy12_t_gb2312);

    showSplashScreen();

    recQueue = xQueueCreate(3, sizeof(CamFrame));
    recFileMutex = xSemaphoreCreateMutex();
    xTaskCreatePinnedToCore(RecordTask, "RecordTask", 8192, NULL, 1, NULL, 0);

    pinMode(BUTTON1_GPIO, INPUT_PULLUP);
    pinMode(BUTTON2_GPIO, INPUT_PULLUP);

    // 开机防误触
    uint32_t startWait = millis();
    while ((digitalRead(BUTTON1_GPIO) == LOW || digitalRead(BUTTON2_GPIO) == LOW)
           && (millis() - startWait < 3000)) delay(10);

    sdReady = initSD();
    if (!sdReady) Serial.println("SD init failed");

    if (!initCamera()) Serial.println("Camera init failed");

    TJpgDec.setSwapBytes(false);
    TJpgDec.setCallback([](int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t *p) -> bool {
        tft.pushRgb565(x + g_ox, y + g_oy, w, h, p);
        return true;
    });

    delay(800);

    // ★ 开机直接进预览
    gotoPage(PG_PREVIEW);
    resetButtonState(b1);
    resetButtonState(b2);

    if (!sdReady) osdError("TF卡未挂载");
}

void loop() {
    scanButton(b1, 0);
    scanButton(b2, 1);

    updateSDStatus();

    if (curPage == PG_PREVIEW) {
        if (!captureInProgress) {
            processRecording();
            renderPreview();
        }
    }

    // 状态栏刷新（REC 闪烁 / OSD 过期 / SD 剩余更新）
    static uint32_t lastBarUpdate = 0;
    if (millis() - lastBarUpdate > 500) {
        lastBarUpdate = millis();
        if (recording || captureInProgress || (millis() < osdUntil)) {
            drawStatusBar();
        }
    }

    vTaskDelay(1);
}
