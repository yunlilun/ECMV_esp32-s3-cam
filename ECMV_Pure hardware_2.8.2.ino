#include <esp_camera.h>
#include <Preferences.h>
#include <SD_MMC.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <TJpg_Decoder.h>
#include <U8g2_for_Adafruit_GFX.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <driver/i2s.h>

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

// ================= 麦克风引脚 (请确认你的板子定义) =================
#define I2S_MIC_SCK  41
#define I2S_MIC_WS   42
#define I2S_MIC_SD   2

// ================= 颜色与布局 =================
#define C_BG      0x0000
#define C_FG      0xFFFF
#define C_SEL     0x001F
#define C_ACCENT  0x07FF
#define C_RED     0xF800
#define C_GREEN   0x07E0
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

String globalToastMsg = "";
uint32_t globalToastUntil = 0;
bool statusBarUpdateNeeded = true; 
uint32_t lastBarUpdate = 0;

int camRes = FRAMESIZE_VGA;
int camQual = 12;
int camBri = 0, camCon = 0, camSat = 0, camWb = 0;
uint8_t tftRot = 1;
bool tftFill = true;
uint16_t tftInterval = 333; 

bool recording = false;       
bool micRecording = false;    
File recFile;
File micFile;
uint32_t recFrames = 0;
uint32_t recStartMs = 0;
uint32_t lastRecFrameMs = 0;
uint32_t audioDataSize = 0;
int recSegSec = 30;
int recMode = 0; // 0: 视频+音频, 1: 仅视频

enum Page {
    PG_PREVIEW = 0, PG_ROOT, PG_CAM, PG_RECORD, PG_FILES, PG_KEYHELP, PG_SYSINFO, PG_ABOUT, PG_VOICE
};
Page curPage = PG_ROOT;
int menuIdx = 0;
int menuTop = 0;
uint32_t lastPreviewMs = 0;
uint32_t lastInfoMs = 0;

#define MAX_FILES 64
String fileList[MAX_FILES];
int fileCount = 0;
int fileIdx = 0;
int fileTop = 0;

// ================= 函数前置声明 =================
void loadSettings();
void saveSettings();
void ensureDirs();
String getNextVideoFolder();
String getNextPhotoPath();
String getNextAudioPath();
void drawStatusBar();

// ================= 双核写卡任务 =================
QueueHandle_t recQueue;
struct CamFrame { camera_fb_t *fb; };
volatile bool recWriteError = false;

void RecordTask(void *pvParameters) {
    while (true) {
        CamFrame frame;
        if (xQueueReceive(recQueue, &frame, portMAX_DELAY)) {
            if (recording && recFile) {
                size_t w = recFile.write(frame.fb->buf, frame.fb->len);
                if (w != frame.fb->len) recWriteError = true;
                else recFrames++;
            }
            esp_camera_fb_return(frame.fb);
        }
    }
}

// ================= 目录与文件系统 =================
void ensureDirs() {
    if (!SD_MMC.exists("/photos")) SD_MMC.mkdir("/photos");
    if (!SD_MMC.exists("/video")) SD_MMC.mkdir("/video");
    if (!SD_MMC.exists("/Audio")) SD_MMC.mkdir("/Audio");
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

String getNextAudioPath() {
    int maxNum = 0;
    File root = SD_MMC.open("/Audio");
    if (root) {
        File file = root.openNextFile();
        while (file) {
            if (!file.isDirectory()) {
                String name = file.name();
                int idx = name.lastIndexOf("AUD_");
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
    snprintf(buf, sizeof(buf), "/Audio/AUD_%05d.wav", maxNum + 1);
    return String(buf);
}

// ================= 音频处理 =================
void writeWavHeader(File &file, uint32_t dataSize) {
    uint8_t header[44];
    header[0] = 'R'; header[1] = 'I'; header[2] = 'F'; header[3] = 'F';
    uint32_t fileSize = dataSize + 36;
    header[4] = fileSize & 0xFF; header[5] = (fileSize >> 8) & 0xFF; header[6] = (fileSize >> 16) & 0xFF; header[7] = (fileSize >> 24) & 0xFF;
    header[8] = 'W'; header[9] = 'A'; header[10] = 'V'; header[11] = 'E';
    header[12] = 'f'; header[13] = 'm'; header[14] = 't'; header[15] = ' ';
    header[16] = 16; header[17] = 0; header[18] = 0; header[19] = 0;
    header[20] = 1; header[21] = 0; 
    header[22] = 1; header[23] = 0; 
    uint32_t sampleRate = 16000;
    header[24] = sampleRate & 0xFF; header[25] = (sampleRate >> 8) & 0xFF; header[26] = (sampleRate >> 16) & 0xFF; header[27] = (sampleRate >> 24) & 0xFF;
    uint32_t byteRate = sampleRate * 2; 
    header[28] = byteRate & 0xFF; header[29] = (byteRate >> 8) & 0xFF; header[30] = (byteRate >> 16) & 0xFF; header[31] = (byteRate >> 24) & 0xFF;
    header[32] = 2; header[33] = 0; 
    header[34] = 16; header[35] = 0; 
    header[36] = 'd'; header[37] = 'a'; header[38] = 't'; header[39] = 'a';
    header[40] = dataSize & 0xFF; header[41] = (dataSize >> 8) & 0xFF; header[42] = (dataSize >> 16) & 0xFF; header[43] = (dataSize >> 24) & 0xFF;
    file.write(header, 44);
}

// 启动 I2S 驱动 (仅在真正录音时调用，防止发热)
void startI2S() {
    i2s_config_t i2s_config = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
        .sample_rate = 16000,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
        .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 8,
        .dma_buf_len = 1024,
        .use_apll = false
    };
    i2s_driver_install(I2S_NUM_0, &i2s_config, 0, NULL);
    i2s_pin_config_t pin_config = {
        .bck_io_num = I2S_MIC_SCK,
        .ws_io_num = I2S_MIC_WS,
        .data_out_num = I2S_PIN_NO_CHANGE,
        .data_in_num = I2S_MIC_SD
    };
    i2s_set_pin(I2S_NUM_0, &pin_config);
}

// 彻底停止 I2S 驱动，释放 CPU 资源和 DMA
void stopI2S() {
    i2s_driver_uninstall(I2S_NUM_0);
}

void startMicRecord(String path) {
    micFile = SD_MMC.open(path, "w");
    if (!micFile) return;
    audioDataSize = 0;
    writeWavHeader(micFile, 0);
    startI2S(); // 按需启动
    micRecording = true;
}

void processMicRecord() {
    if (!micRecording || !micFile) return;
    size_t bytes_read = 0;
    static uint8_t buffer[1024];
    // 非阻塞读取
    i2s_read(I2S_NUM_0, buffer, sizeof(buffer), &bytes_read, 0);
    if (bytes_read > 0) {
        micFile.write(buffer, bytes_read);
        audioDataSize += bytes_read;
    }
}

void stopMicRecord() {
    if (!micRecording) return;
    micRecording = false;
    
    // 清空残留 I2S 缓存
    size_t bytes_read = 0;
    static uint8_t buffer[1024];
    while (i2s_read(I2S_NUM_0, buffer, sizeof(buffer), &bytes_read, 0) == ESP_OK && bytes_read > 0) {}
    
    if (micFile) {
        micFile.seek(0);
        writeWavHeader(micFile, audioDataSize);
        micFile.flush();
        micFile.close();
    }
    stopI2S(); // 彻底卸载，不再占用 CPU
    vTaskDelay(100 / portTICK_PERIOD_MS); // 给系统 100ms 喘息时间来安全释放硬件句柄，防止死机
}

// ================= 状态栏与提示 =================
void showGlobalToast(const String &msg, uint32_t ms = 2000) {
    globalToastMsg = msg;
    globalToastUntil = millis() + ms;
    drawStatusBar(); 
}

void drawStatusBar() {
    tft.fillRect(0, STATUS_BAR_Y, 320, STATUS_BAR_H, 0x0000);
    u8g.setFont(u8g2_font_wqy12_t_gb2312);
    u8g.setForegroundColor(0xFFFF); 
    u8g.setBackgroundColor(0x0000); 
    
    if (recording || micRecording) {
        if ((millis() / 500) % 2 == 0) {
            tft.fillRect(6, STATUS_BAR_Y + 8, 8, 8, 0xF800); 
        }
        u8g.setCursor(20, STATUS_BAR_Y + 17);
        uint32_t sec = (millis() - recStartMs) / 1000;
        char buf[32];
        sprintf(buf, "%s %02d:%02d", micRecording && !recording ? "AUD" : "REC", sec / 60, sec % 60);
        u8g.print(buf);
    } else {
        u8g.setCursor(6, STATUS_BAR_Y + 17);
        u8g.print("READY");
    }
    
    String rightText = "";
    if (millis() < globalToastUntil && globalToastMsg.length() > 0) {
        rightText = globalToastMsg;
    } else {
        rightText = sdReady ? "SD: OK" : "SD: FAIL";
    }
    
    int w = u8g.getUTF8Width(rightText.c_str());
    int x = 320 - w - 10;
    if (x < 80) x = 80; 
    u8g.setCursor(x, STATUS_BAR_Y + 17);
    u8g.print(rightText.c_str());
}

void drawDeleteConfirm() {
    tft.fillRect(30, 80, 260, 80, C_SEL);
    tft.drawRect(30, 80, 260, 80, C_FG); tft.drawRect(31, 81, 258, 78, C_FG); 
    u8g.setForegroundColor(C_FG); u8g.setBackgroundColor(C_SEL);
    u8g.setCursor(55, 110); u8g.print("确认删除此文件吗？");
    u8g.setCursor(45, 140); u8g.print("按键1: 确认   按键2: 取消");
}

void drawMicIcon(int cx, int cy) {
    tft.drawRoundRect(cx - 8, cy - 20, 16, 24, 8, C_FG);
    tft.drawLine(cx - 12, cy, cx - 12, cy + 6, C_FG);
    tft.drawLine(cx + 12, cy, cx + 12, cy + 6, C_FG);
    tft.drawLine(cx - 12, cy + 6, cx + 12, cy + 6, C_FG);
    tft.drawLine(cx, cy + 6, cx, cy + 14, C_FG);
    tft.drawLine(cx - 6, cy + 14, cx + 6, cy + 14, C_FG);
}

// ================= 按键状态机 =================
struct Button { uint8_t pin; bool lastRaw; bool stable; uint32_t lastChange; uint32_t pressStart; bool longFired; };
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
        if (!b.stable) { b.pressStart = now; b.longFired = false; } 
        else { if (!b.longFired) onButtonClick(id); }
    }
    if (!b.stable && !b.longFired && (now - b.pressStart) >= LONG_PRESS_MS) {
        b.longFired = true; onButtonLong(id);
    }
}

// ================= 核心功能 =================
bool applyCameraSettings();
bool initCamera() {
    camera_config_t c = {};
    c.ledc_channel = LEDC_CHANNEL_0; c.ledc_timer = LEDC_TIMER_0;
    c.pin_d0 = Y2_GPIO_NUM; c.pin_d1 = Y3_GPIO_NUM; c.pin_d2 = Y4_GPIO_NUM; c.pin_d3 = Y5_GPIO_NUM;
    c.pin_d4 = Y6_GPIO_NUM; c.pin_d5 = Y7_GPIO_NUM; c.pin_d6 = Y8_GPIO_NUM; c.pin_d7 = Y9_GPIO_NUM;
    c.pin_xclk = XCLK_GPIO_NUM; c.pin_pclk = PCLK_GPIO_NUM; c.pin_vsync = VSYNC_GPIO_NUM; c.pin_href = HREF_GPIO_NUM;
    c.pin_sscb_sda = SIOD_GPIO_NUM; c.pin_sscb_scl = SIOC_GPIO_NUM; c.pin_pwdn = PWDN_GPIO_NUM; c.pin_reset = RESET_GPIO_NUM;
    bool hi = camRes >= FRAMESIZE_UXGA;
    c.xclk_freq_hz = hi ? 8000000 : 20000000; c.pixel_format = PIXFORMAT_JPEG;
    c.frame_size = (framesize_t)camRes; c.jpeg_quality = camQual; c.fb_count = hi ? 1 : 2;
    c.fb_location = CAMERA_FB_IN_PSRAM; c.grab_mode = hi ? CAMERA_GRAB_WHEN_EMPTY : CAMERA_GRAB_LATEST;
    if (esp_camera_init(&c) != ESP_OK) return false;
    sensor = esp_camera_sensor_get();
    if (!sensor) return false;
    applyCameraSettings(); return true;
}

bool applyCameraSettings() {
    if (!sensor) return false;
    if (sensor->set_framesize) sensor->set_framesize(sensor, (framesize_t)camRes);
    if (sensor->set_brightness) sensor->set_brightness(sensor, camBri);
    if (sensor->set_contrast) sensor->set_contrast(sensor, camCon);
    if (sensor->set_saturation) sensor->set_saturation(sensor, camSat);
    if (sensor->set_wb_mode) sensor->set_wb_mode(sensor, camWb);
    if (sensor->set_quality) sensor->set_quality(sensor, camQual);
    return true;
}

bool initSD() {
    if (!SD_MMC.setPins(SD_CLK_PIN, SD_CMD_PIN, SD_D0_PIN)) return false;
    if (!SD_MMC.begin("/sdcard", true)) return false;
    if (SD_MMC.cardType() == CARD_NONE) { SD_MMC.end(); return false; }
    ensureDirs();
    return true;
}

bool saveSnapshot() {
    if (!sdReady) { showGlobalToast("拍照失败: SD未挂载"); return false; }
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) { showGlobalToast("拍照失败"); return false; }
    String path = getNextPhotoPath();
    File f = SD_MMC.open(path, "w");
    if (!f) { esp_camera_fb_return(fb); return false; }
    
    showGlobalToast("正在保存照片..."); 
    size_t w = f.write(fb->buf, fb->len);
    f.flush(); f.close(); esp_camera_fb_return(fb);
    if (w != fb->len) { SD_MMC.remove(path); showGlobalToast("拍照失败"); return false; }
    
    showGlobalToast("照片保存成功", 3000);
    return true;
}

void startRecording() {
    if (!sdReady) { showGlobalToast("录像失败: SD未挂载"); return; }
    if (recording) return;
    
    String folder = getNextVideoFolder();
    String vidPath = folder + "/VID.mjpeg";
    String audPath = folder + "/VID.wav";
    
    recFile = SD_MMC.open(vidPath, "w");
    if (!recFile) { showGlobalToast("创建失败"); return; }
    
    if (recMode == 0) startMicRecord(audPath);
    
    recording = true; recFrames = 0; recStartMs = millis(); lastRecFrameMs = 0;
    recWriteError = false;
    showGlobalToast(recMode == 0 ? "开始音视频录制" : "开始视频录制");
}

void stopRecording() {
    if (!recording) return;
    recording = false; 
    if (micRecording) stopMicRecord();
    
    showGlobalToast("正在保存...");
    CamFrame frame;
    while (xQueueReceive(recQueue, &frame, 0) == pdTRUE) esp_camera_fb_return(frame.fb);
    if (recFile) { recFile.flush(); recFile.close(); }
    
    if (recWriteError) showGlobalToast("保存异常", 3000);
    else showGlobalToast("录像保存成功", 3000); 
}

void processRecording() {
    if (!recording) return;
    uint32_t now = millis();
    if ((uint32_t)(now - lastRecFrameMs) < 150) return;
    lastRecFrameMs = now;
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) return;
    CamFrame frame = {fb};
    if (xQueueSend(recQueue, &frame, 0) != pdTRUE) esp_camera_fb_return(fb);
}

void startVoiceRecord() {
    if (!sdReady) { showGlobalToast("SD未挂载"); return; }
    String path = getNextAudioPath();
    startMicRecord(path);
    if (micRecording) {
        recStartMs = millis();
        showGlobalToast("开始录音笔...");
    }
}

void stopVoiceRecord() {
    if (!micRecording) return;
    stopMicRecord();
    showGlobalToast("录音已保存", 3000);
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

// ================= 预览绘制 =================
void renderPreview() {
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
    if (tftFill) {
        for (uint8_t c = 1; c <= 8; c *= 2) {
            uint16_t cw = (fb->width + c - 1) / c; uint16_t ch = (fb->height + c - 1) / c;
            if (cw < 320 || ch < maxDisplayH) break; scale = c;
        }
    } else {
        while (scale < 8 && ((fb->width + scale - 1) / scale > 320 || (fb->height + scale - 1) / scale > maxDisplayH)) scale *= 2;
    }
    uint16_t rw = (fb->width + scale - 1) / scale; uint16_t rh = (fb->height + scale - 1) / scale;
    g_ox = (320 - rw) / 2; g_oy = (maxDisplayH - rh) / 2;
    TJpgDec.setJpgScale(scale);
    TJpgDec.drawJpg(0, 0, fb->buf, fb->len);
    esp_camera_fb_return(fb);
}

// ================= 页面渲染 =================
void renderRoot();
void renderCam();
void renderRecord();
void renderKeyHelp();
void renderSysInfo();
void renderAbout();
void renderVoice();

void renderPage() {
    switch (curPage) {
        case PG_ROOT: renderRoot(); break; 
        case PG_CAM: renderCam(); break;
        case PG_RECORD: renderRecord(); break;
        case PG_FILES: renderFiles(); break; 
        case PG_KEYHELP: renderKeyHelp(); break;
        case PG_SYSINFO: renderSysInfo(); break; 
        case PG_ABOUT: renderAbout(); break;
        case PG_VOICE: renderVoice(); break;
        default: break;
    }
    drawStatusBar(); 
}

void renderRoot() {
    const char* items[] = { "进入相机预览", "录音笔模式", "摄像头设置", "拍摄与录像设置", "文件管理", "系统信息", "关于", "按键说明" };
    drawHeader("主菜单"); clearBody();
    for (int i = 0; i < 8; i++) drawItem(i, items[i], i == menuIdx);
}

void renderCam() {
    String v[] = { "分辨率: " + String(camRes), "JPEG画质: " + String(camQual), "亮度: " + String(camBri), "对比度: " + String(camCon), "饱和度: " + String(camSat), "白平衡: " + String(camWb), "返回" };
    drawHeader("摄像头设置"); clearBody();
    for (int i = 0; i < 7; i++) drawItem(i, v[i], i == menuIdx);
}

void renderRecord() {
    String v[] = { 
        "立即拍照", 
        recording ? "停止录像" : "开始录像", 
        "录像模式: " + String(recMode == 0 ? "视频+音频" : "仅视频"),
        "分段时长: " + String(recSegSec) + "秒", 
        "返回" 
    };
    drawHeader("拍摄与录像"); clearBody();
    for (int i = 0; i < 5; i++) drawItem(i, v[i], i == menuIdx);
}

void scanFiles() {
    fileCount = 0; fileIdx = 0; fileTop = 0;
    File root = SD_MMC.open("/photos");
    if (root) {
        File f = root.openNextFile();
        while (f && fileCount < MAX_FILES) {
            if (!f.isDirectory() && String(f.name()).endsWith(".jpg")) fileList[fileCount++] = "/photos/" + String(f.name());
            f = root.openNextFile();
        }
        root.close();
    }
    root = SD_MMC.open("/Audio");
    if (root) {
        File f = root.openNextFile();
        while (f && fileCount < MAX_FILES) {
            if (!f.isDirectory() && String(f.name()).endsWith(".wav")) fileList[fileCount++] = "/Audio/" + String(f.name());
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
                        if (String(vf.name()).endsWith(".mjpeg")) fileList[fileCount++] = dirName + "/" + String(vf.name());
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
    if (fileCount == 0) { drawItem(0, "无文件", false); } 
    else {
        int visible = 8;
        if (fileIdx < fileTop) fileTop = fileIdx;
        if (fileIdx >= fileTop + visible) fileTop = fileIdx - visible + 1;
        for (int i = 0; i < visible && fileTop + i < fileCount; i++) {
            drawItem(i, fileList[fileTop + i], (fileTop + i) == fileIdx);
        }
    }
    drawStatusBar(); 
}

void renderKeyHelp() {
    drawHeader("按键说明"); clearBody();
    drawItem(0, "菜单内：按键1上移 按键2下移", false);
    drawItem(1, "长按: 确认 / 返回", false);
    drawItem(2, "预览界面：", false);
    drawItem(3, "按键1短按: 音视频录制开关", false);
    drawItem(4, "按键2短按: 拍照", false);
    drawItem(5, "长按任意键: 进菜单", false);
}

void renderSysInfo() {
    drawHeader("系统信息"); clearBody();
    int row = 0;
    drawItem(row++, "芯片: " + String(ESP.getChipModel()), false);
    drawItem(row++, "空闲堆: " + String(ESP.getFreeHeap() / 1024) + "KB", false);
    drawItem(row++, "SD卡: " + String(sdReady ? "已挂载" : "未挂载"), false);
    drawItem(row++, "麦克风: " + String(micRecording ? "录音中" : "待机"), false);
}

void renderAbout() {
    drawHeader("关于"); clearBody();
    drawItem(0, "ECMV 相机", false); drawItem(1, "版本 3.2 (低功耗版)", false);
}

void renderVoice() {
    drawHeader("录音笔模式"); 
    clearBody();
    
    drawMicIcon(160, 60);
    
    if (micRecording) {
        u8g.setForegroundColor(C_RED);
        u8g.setFont(u8g2_font_wqy12_t_gb2312);
        u8g.setCursor(135, 105); 
        u8g.print("录音中...");
        
        u8g.setForegroundColor(C_FG);
        u8g.setCursor(50, 145); 
        u8g.print("按 [按键1] 停止并保存");
        u8g.setCursor(50, 165); 
        u8g.print("按 [按键2] 退出");
    } else {
        u8g.setForegroundColor(C_FG);
        u8g.setCursor(65, 110); 
        u8g.print("准备就绪");
        u8g.setCursor(50, 145); 
        u8g.print("按 [按键1] 开始录音");
        u8g.setCursor(50, 165); 
        u8g.print("按 [按键2] 返回菜单");
    }
    drawStatusBar();
}

// ================= 菜单操作 =================
void gotoPage(Page p) {
    curPage = p; menuIdx = 0; menuTop = 0;
    if (p == PG_FILES) scanFiles();
    tft.fillRect(0, 0, 320, STATUS_BAR_Y, C_BG); 
    if (p != PG_PREVIEW) renderPage(); else { lastPreviewMs = 0; drawStatusBar(); } 
}

void loadSettings() {
    camRes = prefs.getInt("res", FRAMESIZE_VGA); camQual = prefs.getInt("qual", 12);
    camBri = prefs.getInt("bri", 0); camCon = prefs.getInt("con", 0);
    camSat = prefs.getInt("sat", 0); camWb = prefs.getInt("wb", 0);
}

void saveSettings() {
    prefs.putInt("res", camRes); prefs.putInt("qual", camQual);
    prefs.putInt("bri", camBri); prefs.putInt("con", camCon);
    prefs.putInt("sat", camSat); prefs.putInt("wb", camWb);
}

void confirmCurrent() {
    if (curPage == PG_ROOT) {
        switch (menuIdx) {
            case 0: gotoPage(PG_PREVIEW); break; 
            case 1: gotoPage(PG_VOICE); break;
            case 2: gotoPage(PG_CAM); break; 
            case 3: gotoPage(PG_RECORD); break;
            case 4: gotoPage(PG_FILES); break;
            case 5: gotoPage(PG_SYSINFO); break;
            case 6: gotoPage(PG_ABOUT); break;
            case 7: gotoPage(PG_KEYHELP); break;
        }
    } else if (curPage == PG_CAM) {
        if (menuIdx == 6) { gotoPage(PG_ROOT); return; }
        switch (menuIdx) {
            case 0: camRes = constrain(camRes + 1, FRAMESIZE_QVGA, FRAMESIZE_UXGA); break;
            case 1: camQual = constrain(camQual + 1, 10, 63); break;
            case 2: camBri = constrain(camBri + 1, -2, 2); break;
            case 3: camCon = constrain(camCon + 1, -2, 2); break;
            case 4: camSat = constrain(camSat + 1, -2, 2); break;
            case 5: camWb = constrain(camWb + 1, 0, 4); break;
        } applyCameraSettings(); saveSettings(); renderCam();
    } else if (curPage == PG_RECORD) {
        if (menuIdx == 0) { saveSnapshot(); renderRecord(); return; }
        if (menuIdx == 1) { if (recording) stopRecording(); else startRecording(); renderRecord(); return; }
        if (menuIdx == 2) { recMode = 1 - recMode; renderRecord(); return; }
        if (menuIdx == 3) { recSegSec = (recSegSec >= 60) ? 10 : recSegSec + 10; renderRecord(); return; }
        if (menuIdx == 4) { gotoPage(PG_ROOT); return; }
    } else if (curPage == PG_FILES) {
        if (fileCount == 0) return;
        String path = fileList[fileIdx];
        String low = path; low.toLowerCase();
        if (low.endsWith(".jpg")) {
            File f = SD_MMC.open(path, "r");
            if (f) {
                size_t sz = f.size(); uint8_t *buf = (uint8_t*)ps_malloc(sz);
                if (buf) {
                    f.read(buf, sz); f.close();
                    uint8_t scale = 1;
                    while (scale < 8 && (640 / scale > 320 || 480 / scale > STATUS_BAR_Y)) scale *= 2;
                    tft.fillRect(0, 0, 320, STATUS_BAR_Y, C_BG);
                    TJpgDec.setJpgScale(scale); g_ox = 0; g_oy = 0;
                    TJpgDec.drawJpg(0, 0, buf, sz); free(buf); delay(1500);
                    tft.fillRect(0, 0, 320, STATUS_BAR_Y, C_BG); 
                }
            }
        } else { showGlobalToast("格式不支持", 1500); }
        renderFiles();
    } else {
        gotoPage(PG_ROOT);
    }
}

void backAction() {
    if (curPage == PG_FILES && fileCount > 0) { 
        confirmDelete = true; drawDeleteConfirm(); return; 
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
                if (SD_MMC.exists(path)) { SD_MMC.remove(path); showGlobalToast("已删除"); scanFiles(); }
            }
        } else { showGlobalToast("已取消"); }
        renderFiles(); return;
    }

    // ======== 录音笔专属按键逻辑 ========
    if (curPage == PG_VOICE) {
        if (btn == 0) { // 按键1
            if (micRecording) stopVoiceRecord(); 
            else startVoiceRecord();
            renderVoice();
        } else if (btn == 1) { // 按键2
            if (micRecording) stopVoiceRecord();
            // stopVoiceRecord 内部已经包含 vTaskDelay 用于安全释放，这里直接跳转是安全的
            gotoPage(PG_ROOT);
        }
        return; // 处理完录音笔逻辑直接返回，防止穿透
    }
    // ====================================

    if (curPage == PG_PREVIEW) {
        if (btn == 0) {
            if (recording) { stopRecording(); showGlobalToast("按键1: 停止录像"); }
            else { startRecording(); showGlobalToast("按键1: 录制"); }
        } else if (btn == 1) {
            saveSnapshot();
        }
        return;
    }
    
    if (btn == 0) {
        showGlobalToast("按键1: 上移");
        if (menuIdx > 0) menuIdx--;
        if (curPage == PG_FILES && fileIdx > 0) fileIdx--;
        renderPage();
    } else {
        showGlobalToast("按键2: 下移");
        int maxIdx = 9; 
        if (curPage == PG_ROOT) maxIdx = 7;
        else if (curPage == PG_CAM) maxIdx = 6;
        else if (curPage == PG_RECORD) maxIdx = 4;
        else if (curPage == PG_FILES) maxIdx = fileCount - 1;
        
        if (curPage == PG_FILES) { if (fileIdx < fileCount - 1) fileIdx++; }
        else { if (menuIdx < maxIdx) menuIdx++; }
        renderPage();
    }
}

void onButtonLong(int btn) {
    // 在录音笔模式下，禁用长按功能，防止一按住就退出！
    if (curPage == PG_VOICE) return;

    if (curPage == PG_PREVIEW) {
        if (btn == 0 || btn == 1) { showGlobalToast("进入菜单"); gotoPage(PG_ROOT); }
        return;
    }
    
    if (btn == 0) { showGlobalToast("长按: 确认"); confirmCurrent(); }
    else { showGlobalToast("长按: 返回"); backAction(); }
}

// ================= setup/loop =================
void setup() {
    Serial.begin(115200);
    prefs.begin("ecmv", false); loadSettings();

    recQueue = xQueueCreate(3, sizeof(CamFrame));
    xTaskCreatePinnedToCore(RecordTask, "RecordTask", 8192, NULL, 1, NULL, 0);

    if (!tft.begin()) { Serial.println("TFT init failed"); }
    tft.setColorCorrection(true); tft.setRotation(tftRot); tft.fillScreen(C_BG);

    u8g.begin(tft); u8g.setFontMode(1); u8g.setFontDirection(0); u8g.setFont(u8g2_font_wqy12_t_gb2312);

    pinMode(BUTTON1_GPIO, INPUT_PULLUP); pinMode(BUTTON2_GPIO, INPUT_PULLUP);

    sdReady = initSD();
    if (!initCamera()) Serial.println("Camera init failed");

    TJpgDec.setSwapBytes(false);
    TJpgDec.setCallback([](int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t *p) -> bool {
        tft.pushRgb565(x + g_ox, y + g_oy, w, h, p); return true;
    });

    gotoPage(PG_ROOT);
}

void loop() {
    scanButton(b1, 0); 
    scanButton(b2, 1);
    
    if (curPage == PG_PREVIEW) {
        processRecording(); 
        if (micRecording) processMicRecord(); 
        renderPreview();    
    } else if (curPage == PG_VOICE) {
        if (micRecording) {
            processMicRecord(); 
            if (millis() - lastBarUpdate > 500) { 
                lastBarUpdate = millis();
                drawStatusBar();
            }
        }
    }

    if (statusBarUpdateNeeded || (recording && millis() - lastBarUpdate > 1000)) {
        if (millis() > globalToastUntil && globalToastMsg != "") globalToastMsg = ""; 
        drawStatusBar();
        statusBarUpdateNeeded = false;
        lastBarUpdate = millis();
    }

    // 增加循环延时，大幅降低 CPU 占用和发热
    vTaskDelay(10 / portTICK_PERIOD_MS); 
}
