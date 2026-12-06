#include <esp_camera.h>
#include <Preferences.h>
#include <SD_MMC.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <TJpg_Decoder.h>
#include <U8g2_for_Adafruit_GFX.h>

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

// ================= 颜色 =================
#define C_BG      0x0000
#define C_FG      0xFFFF
#define C_SEL     0x001F   // 蓝底
#define C_ACCENT  0x07FF
#define C_RED     0xF800
#define C_GREEN   0x07E0
#define C_GRAY    0x2104

// ================= ST7789 =================
class St7789Panel : public Adafruit_GFX {
public:
    St7789Panel() : Adafruit_GFX(240, 320) {}

    void setColorCorrection(bool enabled) {
        colorCorrection = enabled;
        setRotation(panelRotation);
    }
    bool begin() {
        pinMode(TFT_CS_GPIO, OUTPUT);
        pinMode(TFT_DC_GPIO, OUTPUT);
        pinMode(TFT_RST_GPIO, OUTPUT);
        digitalWrite(TFT_CS_GPIO, HIGH);
        digitalWrite(TFT_DC_GPIO, HIGH);
        displaySPI.begin(TFT_SCLK_GPIO, -1, TFT_MOSI_GPIO, TFT_CS_GPIO);
        digitalWrite(TFT_RST_GPIO, HIGH);
        delay(10);
        digitalWrite(TFT_RST_GPIO, LOW);
        delay(20);
        digitalWrite(TFT_RST_GPIO, HIGH);
        delay(120);
        writeCommand(0x01); delay(150);
        writeCommand(0x11); delay(120);
        const uint8_t pf = 0x55;
        writeCommandData(0x3A, &pf, 1);
        const uint8_t porch[] = {0x0C,0x0C,0x00,0x33,0x33};
        writeCommandData(0xB2, porch, sizeof(porch));
        const uint8_t gc = 0x35; writeCommandData(0xB7, &gc, 1);
        const uint8_t vcom = 0x19; writeCommandData(0xBB, &vcom, 1);
        const uint8_t lcm = 0x2C; writeCommandData(0xC0, &lcm, 1);
        const uint8_t vdv[] = {0x01,0xFF}; writeCommandData(0xC2, vdv, 2);
        const uint8_t vrh = 0x12; writeCommandData(0xC3, &vrh, 1);
        const uint8_t vdv2 = 0x20; writeCommandData(0xC4, &vdv2, 1);
        const uint8_t fr = 0x0F; writeCommandData(0xC6, &fr, 1);
        const uint8_t pw[] = {0xA4,0xA1}; writeCommandData(0xD0, pw, 2);
        const uint8_t pg[] = {0xD0,0x04,0x0D,0x11,0x13,0x2B,0x3F,0x54,0x4C,0x18,0x0D,0x0B,0x1F,0x23};
        writeCommandData(0xE0, pg, sizeof(pg));
        const uint8_t ng[] = {0xD0,0x04,0x0C,0x11,0x13,0x2C,0x3F,0x44,0x51,0x2F,0x1F,0x1F,0x20,0x23};
        writeCommandData(0xE1, ng, sizeof(ng));
        writeCommand(0x21);
        writeCommand(0x13);
        setRotation(1);
        writeCommand(0x29);
        delay(20);
        return true;
    }
    void setRotation(uint8_t rotation) override {
        Adafruit_GFX::setRotation(rotation);
        panelRotation = rotation & 3;
        static const uint8_t madctl[] = {0x00,0x60,0xC0,0xA0};
        uint8_t control = madctl[panelRotation] | (colorCorrection ? 0x00 : 0x08);
        writeCommandData(0x36, &control, 1);
    }
    void drawPixel(int16_t x, int16_t y, uint16_t color) override {
        if (x < 0 || y < 0 || x >= width() || y >= height()) return;
        displaySPI.beginTransaction(SPISettings(40000000, MSBFIRST, SPI_MODE0));
        digitalWrite(TFT_CS_GPIO, LOW);
        setWindow(x, y, x, y);
        displaySPI.write16(color);
        digitalWrite(TFT_CS_GPIO, HIGH);
        displaySPI.endTransaction();
    }
    void fillScreen(uint16_t color) override { fillRect(0,0,width(),height(),color); }
    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override {
        int32_t x0 = x < 0 ? 0 : x;
        int32_t y0 = y < 0 ? 0 : y;
        int32_t x1 = (int32_t)x + w > width() ? width() : (int32_t)x + w;
        int32_t y1 = (int32_t)y + h > height() ? height() : (int32_t)y + h;
        if (x1 <= x0 || y1 <= y0) return;
        displaySPI.beginTransaction(SPISettings(40000000, MSBFIRST, SPI_MODE0));
        digitalWrite(TFT_CS_GPIO, LOW);
        setWindow(x0, y0, x1-1, y1-1);
        for (int32_t i = 0; i < (x1-x0)*(y1-y0); ++i) displaySPI.write16(color);
        digitalWrite(TFT_CS_GPIO, HIGH);
        displaySPI.endTransaction();
    }
    void pushRgb565(int16_t x, int16_t y, uint16_t w, uint16_t h, const uint16_t *pixels) {
        int32_t x0 = x < 0 ? 0 : x;
        int32_t y0 = y < 0 ? 0 : y;
        int32_t x1 = (int32_t)x + w > width() ? width() : (int32_t)x + w;
        int32_t y1 = (int32_t)y + h > height() ? height() : (int32_t)y + h;
        if (x1 <= x0 || y1 <= y0) return;
        displaySPI.beginTransaction(SPISettings(40000000, MSBFIRST, SPI_MODE0));
        digitalWrite(TFT_CS_GPIO, LOW);
        setWindow(x0, y0, x1-1, y1-1);
        static uint8_t rowBytes[1024];
        size_t vw = (size_t)(x1 - x0);
        for (int32_t row = y0; row < y1; ++row) {
            size_t offset = (size_t)(row - y) * w + (x0 - x);
            for (size_t col = 0; col < vw; ++col) {
                uint16_t p = pixels[offset + col];
                rowBytes[col*2] = (uint8_t)(p >> 8);
                rowBytes[col*2+1] = (uint8_t)p;
            }
            displaySPI.writeBytes(rowBytes, vw * 2);
        }
        digitalWrite(TFT_CS_GPIO, HIGH);
        displaySPI.endTransaction();
    }
private:
    SPIClass displaySPI{FSPI};
    bool colorCorrection = true;
    uint8_t panelRotation = 1;
    void writeCommand(uint8_t cmd) { writeCommandData(cmd, nullptr, 0); }
    void writeCommandData(uint8_t cmd, const uint8_t *data, size_t len) {
        displaySPI.beginTransaction(SPISettings(40000000, MSBFIRST, SPI_MODE0));
        digitalWrite(TFT_CS_GPIO, LOW);
        digitalWrite(TFT_DC_GPIO, LOW);
        displaySPI.transfer(cmd);
        if (len && data) {
            digitalWrite(TFT_DC_GPIO, HIGH);
            displaySPI.writeBytes(data, len);
        }
        digitalWrite(TFT_CS_GPIO, HIGH);
        displaySPI.endTransaction();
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

// 全局提示框
String globalToastMsg = "";
uint32_t globalToastUntil = 0;

// 摄像头参数
int camRes = FRAMESIZE_VGA;
int camQual = 12;
int camBri = 0, camCon = 0, camSat = 0, camWb = 0;
int camSharp = 0, camDenoise = 0, camEffect = 0;
bool camAwb = true, camAwbGain = true, camAec = true, camAec2 = false;
int camAeLevel = 0, camAecValue = 300;
bool camAgc = true; int camAgcGain = 0, camGainCeil = 0;
bool camHmirror = false, camVflip = false;
bool camDcw = true, camBpc = false, camWpc = true, camRawGma = true, camLenc = true, camColorbar = false;

// TFT 参数
uint8_t tftRot = 1;
bool tftFill = true;
uint16_t tftInterval = 250;

// 录像/拍照
bool recording = false;
File recFile;
uint32_t recFrames = 0;
uint32_t recStartMs = 0;
uint32_t lastRecFrameMs = 0;
int recSegSec = 30;

// ================= 页面 =================
enum Page {
    PG_PREVIEW = 0,
    PG_ROOT,
    PG_CAM,
    PG_EXPOSURE,
    PG_IMAGE,
    PG_SCREEN,
    PG_RECORD,
    PG_FILES,
    PG_KEYSET,
    PG_KEYHELP,
    PG_SYSINFO,
    PG_ABOUT,
    PG_MAX
};

Page curPage = PG_ROOT; // 开机默认进主菜单
int menuIdx = 0;
int menuTop = 0;
uint32_t lastPreviewMs = 0;
uint32_t lastInfoMs = 0;

// 文件列表
#define MAX_FILES 64
String fileList[MAX_FILES];
int fileCount = 0;
int fileIdx = 0;
int fileTop = 0;

// ================= 全局提示框 =================
void showGlobalToast(const String &msg, uint32_t ms = 2000) {
    globalToastMsg = msg;
    globalToastUntil = millis() + ms;
}

void drawGlobalToast() {
    if (globalToastMsg.length() == 0 || millis() > globalToastUntil) return;
    
    u8g.setFont(u8g2_font_wqy12_t_gb2312);
    int w = u8g.getUTF8Width(globalToastMsg.c_str());
    if (w <= 0) w = 100; // 兜底保护
    
    // 右上角绘制，稍微加大加宽背景防止文字溢出
    int x = 320 - w - 12;
    if (x < 0) x = 0;
    
    // 绘制白底，高度加大到 22，确保文字完全在底色内
    tft.fillRect(x - 6, 2, w + 12, 22, 0xFFFF); 
    
    u8g.setForegroundColor(0x0000); // 黑字
    u8g.setBackgroundColor(0xFFFF);
    u8g.setCursor(x, 17);
    u8g.print(globalToastMsg.c_str());
}

// ================= 按键状态机 =================
struct Button {
    uint8_t pin;
    bool lastRaw;
    bool stable;
    uint32_t lastChange;
    uint32_t pressStart;
    bool longFired;
};

struct Button b1 = {BUTTON1_GPIO, HIGH, HIGH, 0, 0, false};
struct Button b2 = {BUTTON2_GPIO, HIGH, HIGH, 0, 0, false};

#define DEBOUNCE_MS 20
#define LONG_PRESS_MS 600 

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
        if (!b.stable) { 
            b.pressStart = now;
            b.longFired = false;
        } else { 
            if (!b.longFired) onButtonClick(id); 
        }
    }
    if (!b.stable && !b.longFired && (now - b.pressStart) >= LONG_PRESS_MS) {
        b.longFired = true;
        onButtonLong(id);
    }
}

// ================= 工具函数 =================
String fmtRes(int v) {
    switch (v) {
        case FRAMESIZE_QVGA: return "QVGA 320x240";
        case FRAMESIZE_CIF:  return "CIF 400x296";
        case FRAMESIZE_HVGA: return "HVGA 480x320";
        case FRAMESIZE_VGA:  return "VGA 640x480";
        case FRAMESIZE_SVGA: return "SVGA 800x600";
        case FRAMESIZE_XGA:  return "XGA 1024x768";
        case FRAMESIZE_HD:   return "HD 1280x720";
        case FRAMESIZE_SXGA: return "SXGA 1280x1024";
        case FRAMESIZE_UXGA: return "UXGA 1600x1200";
        default: return String(v);
    }
}
String fmtWb(int v) { const char* n[] = {"自动","晴天","阴天","办公室","室内"}; return (v>=0&&v<=4)?n[v]:String(v); }
String fmtEffect(int v) { const char* n[] = {"无","负片","灰度","红色偏色","绿色偏色","蓝色偏色","复古"}; return (v>=0&&v<=6)?n[v]:String(v); }
String fmtGainCeil(int v) { const char* n[] = {"2x","4x","8x","16x","32x","64x","128x"}; return (v>=0&&v<=6)?n[v]:String(v); }

// ================= 摄像头 =================
bool applyCameraSettings();

bool initCamera() {
    camera_config_t c = {};
    c.ledc_channel = LEDC_CHANNEL_0;
    c.ledc_timer = LEDC_TIMER_0;
    c.pin_d0 = Y2_GPIO_NUM; c.pin_d1 = Y3_GPIO_NUM;
    c.pin_d2 = Y4_GPIO_NUM; c.pin_d3 = Y5_GPIO_NUM;
    c.pin_d4 = Y6_GPIO_NUM; c.pin_d5 = Y7_GPIO_NUM;
    c.pin_d6 = Y8_GPIO_NUM; c.pin_d7 = Y9_GPIO_NUM;
    c.pin_xclk = XCLK_GPIO_NUM; c.pin_pclk = PCLK_GPIO_NUM;
    c.pin_vsync = VSYNC_GPIO_NUM; c.pin_href = HREF_GPIO_NUM;
    c.pin_sscb_sda = SIOD_GPIO_NUM; c.pin_sscb_scl = SIOC_GPIO_NUM;
    c.pin_pwdn = PWDN_GPIO_NUM; c.pin_reset = RESET_GPIO_NUM;
    bool hi = camRes >= FRAMESIZE_UXGA;
    c.xclk_freq_hz = hi ? 8000000 : 20000000;
    c.pixel_format = PIXFORMAT_JPEG;
    c.frame_size = (framesize_t)camRes;
    c.jpeg_quality = camQual;
    c.fb_count = hi ? 1 : 2;
    c.fb_location = CAMERA_FB_IN_PSRAM;
    c.grab_mode = hi ? CAMERA_GRAB_WHEN_EMPTY : CAMERA_GRAB_LATEST;
    if (esp_camera_init(&c) != ESP_OK) return false;
    sensor = esp_camera_sensor_get();
    if (!sensor) return false;
    applyCameraSettings();
    return true;
}

bool applyCameraSettings() {
    if (!sensor) return false;
    if (sensor->set_framesize) sensor->set_framesize(sensor, (framesize_t)camRes);
    if (sensor->set_brightness) sensor->set_brightness(sensor, camBri);
    if (sensor->set_contrast) sensor->set_contrast(sensor, camCon);
    if (sensor->set_saturation) sensor->set_saturation(sensor, camSat);
    if (sensor->set_wb_mode) sensor->set_wb_mode(sensor, camWb);
    if (sensor->set_quality) sensor->set_quality(sensor, camQual);
    if (sensor->set_sharpness) sensor->set_sharpness(sensor, camSharp);
    if (sensor->set_denoise) sensor->set_denoise(sensor, camDenoise);
    if (sensor->set_special_effect) sensor->set_special_effect(sensor, camEffect);
    if (sensor->set_whitebal) sensor->set_whitebal(sensor, camAwb);
    if (sensor->set_awb_gain) sensor->set_awb_gain(sensor, camAwbGain);
    if (sensor->set_exposure_ctrl) sensor->set_exposure_ctrl(sensor, camAec);
    if (sensor->set_aec2) sensor->set_aec2(sensor, camAec2);
    if (sensor->set_ae_level) sensor->set_ae_level(sensor, camAeLevel);
    if (sensor->set_aec_value) sensor->set_aec_value(sensor, camAecValue);
    if (sensor->set_gain_ctrl) sensor->set_gain_ctrl(sensor, camAgc);
    if (sensor->set_agc_gain) sensor->set_agc_gain(sensor, camAgcGain);
    if (sensor->set_gainceiling) sensor->set_gainceiling(sensor, (gainceiling_t)camGainCeil);
    if (sensor->set_hmirror) sensor->set_hmirror(sensor, camHmirror);
    if (sensor->set_vflip) sensor->set_vflip(sensor, camVflip);
    if (sensor->set_dcw) sensor->set_dcw(sensor, camDcw);
    if (sensor->set_bpc) sensor->set_bpc(sensor, camBpc);
    if (sensor->set_wpc) sensor->set_wpc(sensor, camWpc);
    if (sensor->set_raw_gma) sensor->set_raw_gma(sensor, camRawGma);
    if (sensor->set_lenc) sensor->set_lenc(sensor, camLenc);
    if (sensor->set_colorbar) sensor->set_colorbar(sensor, camColorbar);
    return true;
}

// ================= SD (含兼容性重试) =================
bool initSD() {
    if (!SD_MMC.setPins(SD_CLK_PIN, SD_CMD_PIN, SD_D0_PIN)) {
        Serial.println("SD_MMC.setPins failed");
        return false;
    }
    
    // 对于老卡（Class 6），尝试 10MHz 频率挂载
    if (!SD_MMC.begin("/sdcard", true, false, 10000)) {
        Serial.println("SD Mount Failed with 10MHz. Retrying with default...");
        // 如果 10MHz 失败，再尝试默认频率
        if (!SD_MMC.begin("/sdcard", true)) {
            Serial.println("SD Mount Failed completely.");
            return false;
        }
    }
    
    if (SD_MMC.cardType() == CARD_NONE) { 
        SD_MMC.end(); 
        Serial.println("No SD card attached");
        return false; 
    }
    
    Serial.printf("SD Card Mounted. Size: %llu MB\n", SD_MMC.cardSize() / (1024 * 1024));
    return true;
}

String genPath(const char* prefix, const char* ext) {
    char buf[48];
    for (int i = 0; i < 200; i++) {
        uint32_t n = esp_random();
        snprintf(buf, sizeof(buf), "/%s_%08lX.%s", prefix, (unsigned long)n, ext);
        if (!SD_MMC.exists(buf)) return String(buf);
    }
    return String("");
}

// ================= 拍照 / 录像 =================
bool saveSnapshot() {
    if (!sdReady) { showGlobalToast("拍照失败: SD未挂载"); return false; }
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) { showGlobalToast("拍照失败: 取帧异常"); return false; }
    String path = genPath("snap", "jpg");
    if (path.length() == 0) { esp_camera_fb_return(fb); showGlobalToast("拍照失败: 文件名错误"); return false; }
    File f = SD_MMC.open(path, "w");
    if (!f) { esp_camera_fb_return(fb); showGlobalToast("拍照失败: 无法创建文件"); return false; }
    size_t w = f.write(fb->buf, fb->len);
    f.close();
    esp_camera_fb_return(fb);
    if (w != fb->len) { SD_MMC.remove(path); showGlobalToast("拍照失败: 写入不完整"); return false; }
    showGlobalToast("拍照成功");
    return true;
}

void startRecording() {
    if (!sdReady) { showGlobalToast("录像失败: SD未挂载"); return; }
    if (recording) return;
    String path = genPath("rec", "mjpeg");
    if (path.length() == 0) { showGlobalToast("录像失败: 文件名错误"); return; }
    recFile = SD_MMC.open(path, "w");
    if (!recFile) { showGlobalToast("录像失败: 无法创建文件"); return; }
    recording = true;
    recFrames = 0;
    recStartMs = millis();
    lastRecFrameMs = 0;
}

void stopRecording() {
    if (!recording) return;
    recording = false;
    if (recFile) recFile.close();
}

void processRecording() {
    if (!recording) return;
    uint32_t now = millis();
    if ((uint32_t)(now - lastRecFrameMs) < 150) return;
    lastRecFrameMs = now;
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) return;
    if (recFile) {
        size_t w = recFile.write(fb->buf, fb->len);
        if (w != fb->len) {
            esp_camera_fb_return(fb);
            stopRecording();
            showGlobalToast("录像中断: SD写入失败");
            return;
        }
        recFrames++;
    }
    esp_camera_fb_return(fb);
    if (recSegSec > 0 && (millis() - recStartMs) >= (uint32_t)recSegSec * 1000UL) {
        stopRecording();
        showGlobalToast("分段录像已保存");
    }
}

// ================= 预览绘制 =================
void renderPreview() {
    uint32_t now = millis();
    if ((uint32_t)(now - lastPreviewMs) < tftInterval) return;
    lastPreviewMs = now;

    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) return;

    static uint16_t lastW = 0, lastH = 0;
    if (fb->width != lastW || fb->height != lastH) {
        tft.fillScreen(C_BG);
        lastW = fb->width;
        lastH = fb->height;
    }

    uint8_t scale = 1;
    if (tftFill) {
        for (uint8_t c = 1; c <= 8; c *= 2) {
            uint16_t cw = (fb->width + c - 1) / c;
            uint16_t ch = (fb->height + c - 1) / c;
            if (cw < 320 || ch < 240) break;
            scale = c;
        }
    } else {
        while (scale < 8 &&
               ((fb->width + scale - 1) / scale > 320 ||
                (fb->height + scale - 1) / scale > 240)) scale *= 2;
    }
    uint16_t rw = (fb->width + scale - 1) / scale;
    uint16_t rh = (fb->height + scale - 1) / scale;
    
    g_ox = (320 - rw) / 2;
    g_oy = (240 - rh) / 2;

    TJpgDec.setJpgScale(scale);
    TJpgDec.drawJpg(0, 0, fb->buf, fb->len);
    esp_camera_fb_return(fb);

    // 左上角显示录像红点与计时
    if (recording) {
        if ((millis() / 500) % 2 == 0) {
            tft.fillRect(6, 8, 8, 8, 0xF800); 
        } else {
            tft.fillRect(6, 8, 8, 8, 0x0000); // 这里最好是用该点的背景色，但视频流太复杂，黑块遮挡面积很小可以忽略，或干脆不遮挡让红点只亮不灭也可以
        }
        u8g.setForegroundColor(0xFFFF); 
        u8g.setBackgroundColor(0xF800);
        u8g.setCursor(18, 16);
        uint32_t sec = (millis() - recStartMs) / 1000;
        char buf[32];
        sprintf(buf, "录像中 %02d:%02d", sec / 60, sec % 60);
        u8g.print(buf);
    }

    // 最后画右上角提示，保证在最上层
    drawGlobalToast();
}

// ================= 绘图辅助 =================
void drawHeader(const char* title) {
    tft.fillRect(0, 0, 320, 24, C_SEL);
    u8g.setForegroundColor(C_FG);
    u8g.setBackgroundColor(C_SEL);
    u8g.setCursor(6, 18);
    u8g.print(title);
}

void drawFooter(const char* text) {
    tft.fillRect(0, 222, 320, 18, C_GRAY);
    u8g.setForegroundColor(0xC618);
    u8g.setBackgroundColor(C_GRAY);
    u8g.setCursor(4, 236);
    u8g.print(text);
}

void drawItem(int row, const String &text, bool selected) {
    int y = 26 + row * 20;
    uint16_t bg = selected ? C_SEL : C_BG;
    tft.fillRect(0, y, 320, 20, bg);
    u8g.setForegroundColor(C_FG);
    u8g.setBackgroundColor(bg);
    u8g.setCursor(6, y + 15);
    u8g.print(text.c_str());
}

void clearBody() { tft.fillRect(0, 24, 320, 198, C_BG); }

// ================= 页面渲染 =================
void renderRoot();
void renderCam();
void renderExposure();
void renderImage();
void renderScreen();
void renderRecord();
void renderFiles();
void renderKeySet();
void renderKeyHelp();
void renderSysInfo();
void renderAbout();

void renderPage() {
    switch (curPage) {
        case PG_ROOT: renderRoot(); break;
        case PG_CAM: renderCam(); break;
        case PG_EXPOSURE: renderExposure(); break;
        case PG_IMAGE: renderImage(); break;
        case PG_SCREEN: renderScreen(); break;
        case PG_RECORD: renderRecord(); break;
        case PG_FILES: renderFiles(); break;
        case PG_KEYSET: renderKeySet(); break;
        case PG_KEYHELP: renderKeyHelp(); break;
        case PG_SYSINFO: renderSysInfo(); break;
        case PG_ABOUT: renderAbout(); break;
        default: break;
    }
    drawGlobalToast(); // 菜单重绘最后叠加提示
}

void renderRoot() {
    const char* items[] = {
        "进入相机预览", "摄像头设置", "曝光与增益", "图像校正", "屏幕设置", 
        "拍摄与录像", "文件管理", "系统信息", "关于", "按键说明"
    };
    drawHeader("主菜单");
    clearBody();
    for (int i = 0; i < 10; i++) {
        drawItem(i, items[i], i == menuIdx);
    }
    drawFooter("按键1:上移 按键2:下移  长按确认/返回");
}

void renderCam() {
    String v[] = { "分辨率: " + fmtRes(camRes), "JPEG画质: " + String(camQual), "亮度: " + String(camBri), "对比度: " + String(camCon), "饱和度: " + String(camSat), "白平衡: " + fmtWb(camWb), "返回" };
    drawHeader("摄像头设置");
    clearBody();
    for (int i = 0; i < 7; i++) drawItem(i, v[i], i == menuIdx);
    drawFooter("短按选择  长按确认/返回");
}

void renderExposure() {
    String v[] = { "自动白平衡: " + String(camAwb ? "开" : "关"), "AWB增益: " + String(camAwbGain ? "开" : "关"), "自动曝光: " + String(camAec ? "开" : "关"), "AE微调: " + String(camAeLevel), "曝光值: " + String(camAecValue), "自动增益: " + String(camAgc ? "开" : "关"), "手动增益: " + String(camAgcGain), "增益上限: " + fmtGainCeil(camGainCeil), "返回" };
    drawHeader("曝光与增益");
    clearBody();
    for (int i = 0; i < 9; i++) drawItem(i, v[i], i == menuIdx);
    drawFooter("短按选择  长按确认/返回");
}

void renderImage() {
    String v[] = { "水平镜像: " + String(camHmirror ? "开" : "关"), "垂直翻转: " + String(camVflip ? "开" : "关"), "DCW: " + String(camDcw ? "开" : "关"), "BPC: " + String(camBpc ? "开" : "关"), "WPC: " + String(camWpc ? "开" : "关"), "Gamma: " + String(camRawGma ? "开" : "关"), "镜头校正: " + String(camLenc ? "开" : "关"), "测试色条: " + String(camColorbar ? "开" : "关"), "锐度: " + String(camSharp), "降噪: " + String(camDenoise), "特效: " + fmtEffect(camEffect), "返回" };
    drawHeader("图像校正");
    clearBody();
    for (int i = 0; i < 12; i++) drawItem(i, v[i], i == menuIdx);
    drawFooter("短按选择  长按确认/返回");
}

void renderScreen() {
    String v[] = { "方向: " + String(tftRot), "填充模式: " + String(tftFill ? "全屏裁切" : "完整适配"), "刷新间隔: " + String(tftInterval) + "ms", "返回" };
    drawHeader("屏幕设置");
    clearBody();
    for (int i = 0; i < 4; i++) drawItem(i, v[i], i == menuIdx);
    drawFooter("短按选择  长按确认/返回");
}

void renderRecord() {
    String v[] = { "立即拍照", recording ? "停止录像" : "开始录像", "分段时长: " + String(recSegSec) + "秒", "返回" };
    drawHeader("拍摄与录像");
    clearBody();
    for (int i = 0; i < 4; i++) drawItem(i, v[i], i == menuIdx);
    drawFooter("短按选择  长按执行/返回");
}

void scanFiles() {
    fileCount = 0; fileIdx = 0; fileTop = 0;
    File root = SD_MMC.open("/");
    if (!root) return;
    File f = root.openNextFile();
    while (f && fileCount < MAX_FILES) {
        if (!f.isDirectory()) {
            String n = f.name();
            if (n.startsWith("/")) n = n.substring(1);
            if (n.endsWith(".jpg") || n.endsWith(".JPG") || n.endsWith(".mjpeg"))
                fileList[fileCount++] = n;
        }
        f = root.openNextFile();
    }
    root.close();
}

void renderFiles() {
    drawHeader("文件管理");
    clearBody();
    if (fileCount == 0) {
        drawItem(0, "无文件", false);
    } else {
        int visible = 9;
        if (fileIdx < fileTop) fileTop = fileIdx;
        if (fileIdx >= fileTop + visible) fileTop = fileIdx - visible + 1;
        for (int i = 0; i < visible && fileTop + i < fileCount; i++) {
            drawItem(i, fileList[fileTop + i], (fileTop + i) == fileIdx);
        }
    }
    drawFooter("长按删除/返回  短按滚动");
}

void renderKeySet() {
    String v[] = { "按键1单击: 录像开/关", "按键2单击: 立即拍照", "按键1长按: 打开菜单", "按键2长按: 打开菜单", "返回" };
    drawHeader("按键说明");
    clearBody();
    for (int i = 0; i < 5; i++) drawItem(i, v[i], i == menuIdx);
    drawFooter("短按选择  长按确认/返回");
}

void renderKeyHelp() {
    drawHeader("按键说明");
    clearBody();
    drawItem(0, "菜单内：", false);
    drawItem(1, "按键1短按: 上移", false);
    drawItem(2, "按键2短按: 下移", false);
    drawItem(3, "按键1长按: 确认", false);
    drawItem(4, "按键2长按: 返回", false);
    drawItem(5, "视频流界面：", false);
    drawItem(6, "按键1短按: 开始/停止录像", false);
    drawItem(7, "按键2短按: 拍照", false);
    drawItem(8, "按键1/2长按: 进入菜单", false);
    drawFooter("按键2长按返回");
}

void renderSysInfo() {
    drawHeader("系统信息");
    clearBody();
    int row = 0;
    drawItem(row++, "芯片: " + String(ESP.getChipModel()), false);
    drawItem(row++, "空闲堆: " + String(ESP.getFreeHeap() / 1024) + "KB", false);
    drawItem(row++, "SD: " + String(sdReady ? "已挂载" : "未挂载"), false);
    drawItem(row++, "录像: " + String(recording ? "进行中" : "停止"), false);
    drawItem(row++, "温度: " + String((int)temperatureRead()) + "C", false);
    drawFooter("按键2长按返回");
}

void renderAbout() {
    drawHeader("关于");
    clearBody();
    drawItem(0, "ECMV 相机", false);
    drawItem(1, "固件版本 2.0", false);
    drawFooter("按键2长按返回");
}

// ================= 菜单操作 =================
void gotoPage(Page p) {
    curPage = p;
    menuIdx = 0;
    menuTop = 0;
    if (p == PG_FILES) scanFiles();
    tft.fillScreen(C_BG);
    if (p != PG_PREVIEW) {
        renderPage();
    } else {
        lastPreviewMs = 0; 
    }
}

void adjustValue(int dir) {
    if (curPage == PG_CAM) {
        switch (menuIdx) {
            case 0: camRes = constrain(camRes + dir, FRAMESIZE_QVGA, FRAMESIZE_UXGA); break;
            case 1: camQual = constrain(camQual + dir, 10, 63); break;
            case 2: camBri = constrain(camBri + dir, -2, 2); break;
            case 3: camCon = constrain(camCon + dir, -2, 2); break;
            case 4: camSat = constrain(camSat + dir, -2, 2); break;
            case 5: camWb = constrain(camWb + dir, 0, 4); break;
        }
        applyCameraSettings();
    } else if (curPage == PG_EXPOSURE) {
        switch (menuIdx) {
            case 0: camAwb = !camAwb; break;
            case 1: camAwbGain = !camAwbGain; break;
            case 2: camAec = !camAec; break;
            case 3: camAeLevel = constrain(camAeLevel + dir, -2, 2); break;
            case 4: camAecValue = constrain(camAecValue + dir * 10, 0, 1200); break;
            case 5: camAgc = !camAgc; break;
            case 6: camAgcGain = constrain(camAgcGain + dir, 0, 30); break;
            case 7: camGainCeil = constrain(camGainCeil + dir, 0, 6); break;
        }
        applyCameraSettings();
    } else if (curPage == PG_IMAGE) {
        switch (menuIdx) {
            case 0: camHmirror = !camHmirror; break;
            case 1: camVflip = !camVflip; break;
            case 2: camDcw = !camDcw; break;
            case 3: camBpc = !camBpc; break;
            case 4: camWpc = !camWpc; break;
            case 5: camRawGma = !camRawGma; break;
            case 6: camLenc = !camLenc; break;
            case 7: camColorbar = !camColorbar; break;
            case 8: camSharp = constrain(camSharp + dir, -2, 2); break;
            case 9: camDenoise = constrain(camDenoise + dir, 0, 8); break;
            case 10: camEffect = constrain(camEffect + dir, 0, 6); break;
        }
        applyCameraSettings();
    } else if (curPage == PG_SCREEN) {
        switch (menuIdx) {
            case 0: tftRot = (tftRot + dir + 4) % 4; tft.setRotation(tftRot); break;
            case 1: tftFill = !tftFill; break;
            case 2: {
                uint16_t vals[] = {250, 500, 750, 1000, 1500};
                int cur = 1;
                for (int i = 0; i < 5; i++) if (vals[i] == tftInterval) cur = i;
                cur = constrain(cur + dir, 0, 4);
                tftInterval = vals[cur];
                break;
            }
        }
    } else if (curPage == PG_RECORD) {
        if (menuIdx == 2) recSegSec = constrain(recSegSec + dir * 5, 5, 600);
    }
}

void saveSettings() {
    prefs.putInt("res", camRes); prefs.putInt("qual", camQual);
    prefs.putInt("bri", camBri); prefs.putInt("con", camCon);
    prefs.putInt("sat", camSat); prefs.putInt("wb", camWb);
}

void loadSettings() {
    camRes = prefs.getInt("res", FRAMESIZE_VGA);
    camQual = prefs.getInt("qual", 12);
    camBri = prefs.getInt("bri", 0); camCon = prefs.getInt("con", 0);
    camSat = prefs.getInt("sat", 0); camWb = prefs.getInt("wb", 0);
}

void confirmCurrent() {
    if (curPage == PG_ROOT) {
        switch (menuIdx) {
            case 0: gotoPage(PG_PREVIEW); break;
            case 1: gotoPage(PG_CAM); break;
            case 2: gotoPage(PG_EXPOSURE); break;
            case 3: gotoPage(PG_IMAGE); break;
            case 4: gotoPage(PG_SCREEN); break;
            case 5: gotoPage(PG_RECORD); break;
            case 6: gotoPage(PG_FILES); break;
            case 7: gotoPage(PG_SYSINFO); break;
            case 8: gotoPage(PG_ABOUT); break;
            case 9: gotoPage(PG_KEYHELP); break;
        }
    } else if (curPage == PG_CAM) {
        if (menuIdx == 6) { gotoPage(PG_ROOT); return; }
        adjustValue(1);
        saveSettings();
        renderCam();
    } else if (curPage == PG_EXPOSURE) {
        if (menuIdx == 8) { gotoPage(PG_ROOT); return; }
        adjustValue(1);
        saveSettings();
        renderExposure();
    } else if (curPage == PG_IMAGE) {
        if (menuIdx == 11) { gotoPage(PG_ROOT); return; }
        adjustValue(1);
        saveSettings();
        renderImage();
    } else if (curPage == PG_SCREEN) {
        if (menuIdx == 3) { gotoPage(PG_ROOT); return; }
        adjustValue(1);
        saveSettings();
        renderScreen();
    } else if (curPage == PG_RECORD) {
        if (menuIdx == 0) { saveSnapshot(); renderRecord(); return; }
        if (menuIdx == 1) {
            if (recording) stopRecording(); else startRecording();
            renderRecord();
            return;
        }
        if (menuIdx == 3) { gotoPage(PG_ROOT); return; }
        adjustValue(1);
        renderRecord();
    } else if (curPage == PG_FILES) {
        if (fileCount == 0) return;
        String path = "/" + fileList[fileIdx];
        String low = fileList[fileIdx]; low.toLowerCase();
        if (low.endsWith(".jpg")) {
            File f = SD_MMC.open(path, "r");
            if (f) {
                size_t sz = f.size();
                uint8_t *buf = (uint8_t*)ps_malloc(sz);
                if (buf) {
                    f.read(buf, sz); f.close();
                    uint8_t scale = 1;
                    while (scale < 8 && (640 / scale > 320 || 480 / scale > 240)) scale *= 2;
                    tft.fillScreen(C_BG);
                    TJpgDec.setJpgScale(scale);
                    g_ox = 0; g_oy = 0;
                    TJpgDec.drawJpg(0, 0, buf, sz);
                    free(buf); delay(1500);
                }
            }
        }
        renderFiles();
    } else if (curPage == PG_KEYSET || curPage == PG_KEYHELP || curPage == PG_SYSINFO || curPage == PG_ABOUT) {
        gotoPage(PG_ROOT);
    }
}

void backAction() {
    if (curPage == PG_FILES && fileCount > 0) {
        String path = "/" + fileList[fileIdx];
        if (SD_MMC.exists(path)) {
            SD_MMC.remove(path);
            showGlobalToast("已删除文件");
            scanFiles();
            renderFiles();
            return;
        }
    }
    if (curPage == PG_PREVIEW) return;
    if (curPage == PG_ROOT) { gotoPage(PG_PREVIEW); return; }
    gotoPage(PG_ROOT);
}

// ================= 按键事件 =================
void onButtonClick(int btn) {
    if (curPage == PG_PREVIEW) {
        if (btn == 0) {
            if (recording) {
                stopRecording();
                showGlobalToast("按键1单击：停止录像");
            } else {
                startRecording();
                showGlobalToast("按键1单击：开始录像");
            }
        } else if (btn == 1) {
            saveSnapshot();
        }
        return;
    }
    
    if (btn == 0) {
        showGlobalToast("按键1：上移");
        if (menuIdx > 0) menuIdx--;
        if (curPage == PG_FILES && fileIdx > 0) fileIdx--;
        renderPage();
    } else {
        showGlobalToast("按键2：下移");
        int maxIdx = 0;
        if (curPage == PG_ROOT) maxIdx = 9;
        else if (curPage == PG_CAM) maxIdx = 6;
        else if (curPage == PG_EXPOSURE) maxIdx = 8;
        else if (curPage == PG_IMAGE) maxIdx = 11;
        else if (curPage == PG_SCREEN) maxIdx = 3;
        else if (curPage == PG_RECORD) maxIdx = 3;
        else if (curPage == PG_FILES) maxIdx = fileCount - 1;
        else if (curPage == PG_KEYHELP || curPage == PG_KEYSET) maxIdx = 4;
        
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
        if (btn == 0 || btn == 1) { showGlobalToast("进入菜单"); gotoPage(PG_ROOT); }
        return;
    }
    if (btn == 0) { showGlobalToast("长按：确认"); confirmCurrent(); }
    else { showGlobalToast("长按：返回"); backAction(); }
}

// ================= setup/loop =================
void setup() {
    Serial.begin(115200);
    prefs.begin("ecmv", false);
    loadSettings();

    if (!tft.begin()) { Serial.println("TFT init failed"); }
    tft.setColorCorrection(true);
    tft.setRotation(tftRot);
    tft.fillScreen(C_BG);

    u8g.begin(tft);
    u8g.setFontMode(1);
    u8g.setFontDirection(0);
    u8g.setFont(u8g2_font_wqy12_t_gb2312);

    pinMode(BUTTON1_GPIO, INPUT_PULLUP);
    pinMode(BUTTON2_GPIO, INPUT_PULLUP);

    sdReady = initSD();
    if (!initCamera()) Serial.println("Camera init failed");

    TJpgDec.setSwapBytes(false);
    TJpgDec.setCallback([](int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t *p) -> bool {
        tft.pushRgb565(x + g_ox, y + g_oy, w, h, p);
        return true;
    });

    gotoPage(PG_ROOT); // 开机进主菜单
}

void loop() {
    scanButton(b1, 0);
    scanButton(b2, 1);
    processRecording(); // 无论哪个界面，后台持续录像

    if (curPage == PG_PREVIEW) {
        renderPreview();
    } else if (curPage == PG_SYSINFO) {
        if (millis() - lastInfoMs > 1000) {
            lastInfoMs = millis();
            renderSysInfo();
            drawGlobalToast();
        }
    }

    // 提示超时擦除
    if (globalToastMsg.length() > 0 && millis() >= globalToastUntil) {
        globalToastMsg = "";
        if (curPage != PG_PREVIEW) {
            renderPage(); 
        }
    }

    delay(5);
}
