#include "face.h"
#include "local_link.h"
#include "control_board.h"

#include <Arduino.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>
#include <algorithm>
#include <cmath>


namespace {
// Otto Cam's ST7789, same wiring and orientation as CAMERA_VERSION_CONFIG.
constexpr int kMosi = 45, kClock = 48, kDc = 47, kReset = 1, kBacklight = 38;
constexpr int kSize = 240, kRows = 8;
esp_lcd_panel_handle_t panel = nullptr;
DMA_ATTR uint16_t strips[2][kRows * kSize];
unsigned nextStrip = 0;

// The ST7789 receives the high byte of each RGB565 pixel first.
constexpr uint16_t rgb(int r, int g, int b) {
    return __builtin_bswap16(((r & 248) << 8) | ((g & 252) << 3) | (b >> 3));
}
constexpr auto mint = rgb(86, 247, 208), ice = rgb(84, 205, 255);
constexpr auto amber = rgb(255, 186, 70), rose = rgb(255, 113, 131);
constexpr auto night = rgb(6, 20, 36), white = rgb(241, 255, 255);

// Clip each primitive to a short DMA strip, avoiding a full-screen frame buffer.
struct Band {
    uint16_t* pixels;
    int top;
    void oval(int cx, int cy, int rx, int ry, uint16_t color) const {
        int first = std::max(top, cy - ry);
        int last = std::min(top + kRows - 1, cy + ry);
        for (int y = first; y <= last; ++y) {
            float t = float(y - cy) / (ry + .35f);
            int dx = int(rx * sqrtf(1.f - t * t) + .5f);
            auto row = pixels + (y - top) * kSize;
            std::fill(row + cx - dx, row + cx + dx + 1, color);
        }
    }
    void bar(int x, int y, int halfHeight, int radius, uint16_t color) const {
        int begin = std::max(top, y - halfHeight);
        int end = std::min(top + kRows - 1, y + halfHeight);
        for (int i = begin; i <= end; ++i) {
            auto row = pixels + (i - top) * kSize;
            std::fill(row + x - radius, row + x + radius + 1, color);
        }
        oval(x, y - halfHeight, radius, radius, color);
        oval(x, y + halfHeight, radius, radius, color);
    }
};

struct Expression {
    bool connected, muted, listening;
    int bob, gaze, eyeHeight;
    otto::Mouth mouth;
    float phase;
    bool hostMute;
    uint8_t fault, emotion;
    int dx,dy;

    void drawMouth(const Band &b, uint16_t tint) const {
        if (b.top < 112 || b.top >= 216) return;
        const int cy = 160 + bob;
        if (mouth.gap == 0) {
            const bool pressed = mouth.shape == otto::Shape::Press;
            const int w = mouth.width;
            for (int x = -w; x <= w; ++x) {
                const int bend = !connected ? 0 : pressed ? (x*x/120) :
                    emotion==ottoctl::Tender ? -2+x*x/66 : emotion==ottoctl::Happy ||
                    emotion==ottoctl::Love ? 5-x*x/31 : 4-x*x/42;
                b.oval(120+dx+x,cy+bend,2,2,tint);
            }
            return;
        }
        // Draw the lip rim, teeth and tongue from the same moving inner
        // boundary. No rectangular overlays can escape the mouth on a blink.
        const int w = mouth.width, h = mouth.gap;
        const bool rounded = mouth.shape == otto::Shape::Round || mouth.shape == otto::Shape::Pucker;
        const int center = cy + h/4;
        for (int x = -w; x <= w; ++x) {
            const float u = float(x) / w;
            const float q = u*u;
            const float profile = rounded ? q : .45f*q+.55f*q*q;
            const float radius = sqrtf(std::max(0.f,1.f-profile));
            const int extent = int((h+2.7f)*radius+.5f);
            const int mid = center + mouth.lift/2 - int(mouth.lift*q+.5f);
            const int inner = std::max(0,extent-3);
            const int tooth = std::min(inner, int(mouth.teeth*.64f*(1.f-q)+.25f));
            const int tongue = std::min(inner, int(mouth.tongue*(.45f+h*.025f)*
                                             std::max(0.f,1.f-1.65f*q)+.5f));
            const int first = std::max(b.top,mid-extent);
            const int last = std::min(b.top+kRows-1,mid+extent);
            for (int y = first; y<=last; ++y) {
                const int d = y-mid;
                uint16_t color = tint;
                if (abs(d)<inner && abs(x)<w-2) {
                    color = night;
                    if (d <= -inner+tooth) color = white;
                    else if (d >= inner-tongue) color = rose;
                }
                b.pixels[(y-b.top)*kSize + 120+dx+x] = color;
            }
        }
    }

    void draw(const Band& b) const {
        const auto tint = fault ? rose : !connected ? rgb(80, 117, 144) : muted ? amber : listening ? mint : ice;
        const int eyeY = 103 + bob;
        for (int side : {-1, 1}) {
            int x = 120 + dx + 50 * side;
            const bool smile=emotion==ottoctl::Happy || (emotion==ottoctl::Wink && side<0);
            if(eyeHeight>=8 && emotion==ottoctl::Love) {
                int skip=int(1.5f*sinf(phase*8));
                for(int i=-21;i<=21;++i) {
                    int y=eyeY+16-abs(i);
                    b.bar(x+i,y-6,std::max(1,int(13-std::abs(i)*.52f)+skip),1,rose);
                }
                for(int k: {-1,1})b.oval(x+k*10,eyeY-9,12+skip,12+skip,rose);
                b.oval(x-13,eyeY-14,4,3,white);
            } else if (eyeHeight < 8 || smile || emotion==ottoctl::Sleep) {
                // Curved smiling eyelids.
                for (int i = -19; i <= 19; i += 2)
                    b.oval(x + i, eyeY + (emotion==ottoctl::Sleep ? 1 : -1)*(3-i*i/64), 3, 3, tint);
            } else {
                int h = emotion==ottoctl::Curious && side<0 ? eyeHeight*2/3 : eyeHeight;
                b.oval(x, eyeY, 27, h + 3, night);
                b.oval(x, eyeY, 24, h, tint);
                // Converge slightly toward the listener. Highlights move with the pupils.
                int pupil = x + gaze - side * 2;
                b.oval(pupil, eyeY+dy, 15, h * 7 / 10, night);
                if (h > 14) {
                    b.oval(pupil - 6, eyeY + dy - h/3, 6, 5, white);
                    b.oval(pupil + 6, eyeY + dy + h/4, 3, 3, tint);
                }
            }
            if(emotion==ottoctl::Tender || emotion==ottoctl::Think) {
                for(int i=-14;i<=14;i+=2)
                    b.oval(x+i,eyeY-41+(emotion==ottoctl::Tender ? side:-side)*i/3,2,2,tint);
            } else if (listening && !mouth.talking()) {
                for (int i = -13; i <= 13; i += 2)
                    b.oval(x + i, eyeY - 47 + i*i/40, 2, 2, tint);
            }
            if (connected && (!muted || emotion==ottoctl::Happy || emotion==ottoctl::Love)) {
                const int cheek = 148 + bob - mouth.accent/7;
                b.oval(x + side*11, cheek, 11, 4, rgb(144, 49, 78));
                b.oval(x + side*11, cheek-1, 9, 2, rose);
            }
        }
        drawMouth(b,tint);
        if(connected && !fault && b.top<56){
            const auto &v=bodyView();
            if(attention.on){
                b.oval(21,40,7,7,attention.has?mint:amber);
                b.oval(21,40,4,4,night);
                b.oval(21,40,2,2,attention.has?mint:amber);
            }
            if(v.phase!=ottoctl::Idle && v.phase!=ottoctl::Running){
                const auto color=v.phase==ottoctl::Testing ? rose : v.phase==ottoctl::Review ? mint : ice;
                for(int i=0;i<(v.joint?v.joint:1);++i)b.oval(43+i*9,40,3,3,color);
                for(int i=0;i<10;++i)b.bar(160+i*6,40,2,1,i*10<v.progress?color:night);
            } else if(v.level<=100) {
                for(int i=0;i<10;++i)b.bar(159+i*6,40,1+i/2,1,i*10<v.level?mint:night);
            } else if(v.driven) {
                for(int i=0;i<6;++i)if(v.driven & (1<<i))b.oval(166+i*8,40,3,3,rose);
            }
        }
        // A broken link works for both USB and wireless connections.
        if (fault) {
            // Fail closed. Dots distinguish I2S, DSP and task failures.
            for (int i = -9; i <= 9; i++) {
                b.oval(120 + i, 37 + i, 2, 2, rose);
                b.oval(120 + i, 37 - i, 2, 2, rose);
            }
            for (int i = 0; i < fault; ++i)
                b.oval(120 - (fault - 1) * 6 + i * 12, 53, 3, 3, white);
        } else if (!connected) {
            for (int side : {-1, 1}) {
                b.oval(120 + side*13, 40, 10, 7, amber);
                b.oval(120 + side*13, 40, 7, 4, 0);
            }
            for (int i = -10; i <= 10; ++i) b.oval(120 + i/2, 40 - i, 4, 2, 0);
            for (int i = -10; i <= 10; ++i) b.oval(120 + i/2, 40 - i, 1, 1, rose);
        } else if (muted) {
            b.oval(120, 40, 10, 10, amber);
            b.oval(120, 39, 8, 8, 0);
            b.oval(120, 33, 15, 8, 0);
            b.bar(120, 37, 5, 4, amber);
            b.bar(120, 51, 2, 1, amber);
            for (int i = -11; i <= 11; ++i) b.oval(120 + i, 40 + i, 3, 3, 0);
            for (int i = -11; i <= 11; ++i) b.oval(120 + i, 40 + i, 1, 1, rose);
            if (hostMute) {
                b.oval(145, 39, 6, 6, amber);
                b.oval(145, 39, 4, 4, 0);
                b.bar(145, 45, 1, 6, amber);
                b.oval(145, 45, 1, 2, night);
            }
        } else if (listening && b.top < 56) {
            for (int i = -2; i <= 2; ++i)
                b.bar(120 + i*8, 39, 3 + int(3 * sinf(phase*6 + i)) + (2 - abs(i))*2, 2, mint);
        } else if (!listening) {
            b.oval(120, 40, 9, 9, ice);
            b.oval(120, 40, 6, 6, 0);
            b.bar(120, 37, 2, 1, ice);
            b.oval(122, 41, 2, 1, ice);
        }
    }
};

// Two lines of setup information on the device only. Do not put credentials in USB status.
void printLine(uint16_t* strip,int y,int top,const char *line,uint16_t color){
    static const char glyphs[]="0123456789OT-PIN.:FW";
    static const uint8_t bits[][7]={
        {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
        {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
        {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
        {14,17,17,15,1,1,14},{14,17,17,17,17,17,14},{31,4,4,4,4,4,4},
        {0,0,0,31,0,0,0},{30,17,17,30,16,16,16},{14,4,4,4,4,4,14},
        {17,25,25,21,19,19,17},{0,0,0,0,0,6,6},{0,6,6,0,6,6,0},
        {31,16,16,30,16,16,16},{17,17,17,21,21,21,10}};
    int n=std::min(20,int(strlen(line)));
    for(int i=0;i<n;++i){
        const char *g=strchr(glyphs,line[i]);if(!g)continue;
        for(int r=0;r<8;r++){
            int dy=y+r-top;if(dy<0||dy>=14)continue;
            int x=(240-12*n)/2+12*i;
            for(int j=0;j<5;j++)if(bits[g-glyphs][dy/2]&(16>>j)){
                strip[r*240+x+2*j]=strip[r*240+x+2*j+1]=color;
            }
        }
    }
}
void render(const Expression* face) {
    // ST7789's next window command waits for the previous SPI color transfer.
    // Alternate strips so DMA and rendering never access the same memory.
    int begin = face ? 24 : 0, end = face ? 192 : kSize;
    static uint32_t updated=0;
    if(face && millis()-updated>=350){
        char top[24]{},bottom[24]{};
        if(face->muted)deskLine(top,bottom);
        for(int y=192;y<240;y+=8){
            auto *strip=strips[nextStrip++ % 2];std::fill_n(strip,kSize*kRows,uint16_t(0));
            printLine(strip,y,199,top,mint);printLine(strip,y,219,bottom,white);
            if(esp_lcd_panel_draw_bitmap(panel,0,y,240,y+8,strip)!=ESP_OK)return;
        }
        updated=millis();
    }
    static bool wasSpeaking = false;
    static unsigned lastStatus = ~0u;
    const unsigned status = face ? (unsigned(face->connected) | unsigned(face->muted)<<1 |
        unsigned(face->listening)<<2 | unsigned(face->hostMute)<<3 | unsigned(face->fault)<<4) : ~0u;
    const bool speaking = face && face->connected && !face->fault && face->mouth.talking();
    const bool mouthFirst = face && status == lastStatus && (speaking || wasSpeaking);
    wasSpeaking = speaking;
    lastStatus = status;
    for (int row = begin; row < end; row += kRows) {
        // Draw the mouth first while the corresponding I2S blocks are queued.
        // Keep the order on state changes so mute and fault indicators lead.
        const int y = mouthFirst ? (row < 80 ? row+112 : row-56) : row;
        auto* buffer = strips[nextStrip++ % 2];
        std::fill_n(buffer, kSize * kRows, uint16_t(0));
        if (face) face->draw({buffer, y});
        if (esp_lcd_panel_draw_bitmap(panel, 0, y, kSize, y + kRows, buffer) != ESP_OK) return;
    }
}


} // namespace

bool faceBegin() {
    pinMode(kBacklight, OUTPUT);
    digitalWrite(kBacklight, LOW);
    spi_bus_config_t bus = {};
    bus.sclk_io_num = kClock;
    bus.mosi_io_num = kMosi;
    bus.miso_io_num = bus.quadwp_io_num = bus.quadhd_io_num = -1;
    bus.max_transfer_sz = sizeof(strips[0]);
    if (spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;
    esp_lcd_panel_io_spi_config_t spi = {};
    spi.cs_gpio_num = -1;
    spi.dc_gpio_num = kDc;
    spi.spi_mode = 3;
    spi.pclk_hz = 40000000;
    spi.trans_queue_depth = 2;
    spi.lcd_cmd_bits = spi.lcd_param_bits = 8;
    esp_lcd_panel_io_handle_t io = nullptr;
    if (esp_lcd_new_panel_io_spi(SPI3_HOST, &spi, &io) != ESP_OK) return false;
    esp_lcd_panel_dev_config_t lcd = {};
    lcd.reset_gpio_num = kReset;
    lcd.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
    lcd.bits_per_pixel = 16;
    esp_lcd_panel_handle_t handle = nullptr;
    if (esp_lcd_new_panel_st7789(io, &lcd, &handle) != ESP_OK ||
        esp_lcd_panel_reset(handle) != ESP_OK || esp_lcd_panel_init(handle) != ESP_OK ||
        esp_lcd_panel_invert_color(handle, true) != ESP_OK) return false;
    panel = handle;
    render(nullptr);
    if (esp_lcd_panel_disp_on_off(panel, true) != ESP_OK) return false;
    digitalWrite(kBacklight, HIGH);
    return true;
}

void faceTick(bool connected, bool muted, bool listening, const otto::Mouth &sample, bool hostMute, uint8_t fault) {
    if (!panel) return;
    uint32_t now = millis();
    float phase = (now % 4000) * .00157079633f;
    const auto mouth = connected && !fault ? sample : otto::Mouth{};
    bool attentive = connected && !muted && listening && !mouth.talking();
    int blink = int(now % 4030) - 3630;
    int height = connected ? (attentive ? 33 : 29 + mouth.accent/5) : 13;
    height = std::min(height, abs(blink) * height / 96);
    int gaze = attentive || mouth.talking() ? 0 : int(4.f * sinf(phase) + 1.f * sinf(phase*3));
    uint8_t emotion=connected && !fault ? bodyView().face : uint8_t(ottoctl::Normal);
    if(connected && !fault && attention.has && emotion==ottoctl::Normal && !mouth.talking()){
        if(now-attention.acquired<650)emotion=ottoctl::Wink;
        else if(attention.size>54)emotion=ottoctl::Curious;
    }
    int bob=int(2.7f * sinf(phase));
    if(emotion==ottoctl::Nod)bob=int(6*sinf(phase*10));
    if(emotion==ottoctl::Shake)gaze=int(9*sinf(phase*10));
    if(emotion==ottoctl::Think)gaze=-7;
    if(emotion==ottoctl::Curious)gaze=6;
    if(emotion==ottoctl::Surprise)height=std::min(36,height+6);
    if(emotion==ottoctl::Tender)height=std::min(21,height);
    if(attention.on && (attention.has||attention.headX||attention.headY)){
        gaze=attention.lookX;
        bob+=attention.headY;
    }
    Expression face{connected, muted, connected && !muted && listening,
                    bob, gaze, height, mouth, phase, hostMute, fault, emotion, attention.headX, attention.lookY};
    render(&face);

}
