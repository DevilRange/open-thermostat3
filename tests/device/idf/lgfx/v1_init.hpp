#pragma once
// The part of LovyanGFX 1.2.26 that the firmware uses. The calls and waits behind it are those of the library's source for this panel.
// That the real library makes them is shown with the real image in the emulator, not here.
#include <cstddef>
#include <cstdint>
#include <initializer_list>
namespace lgfx {
enum color_depth_t : std::uint32_t { rgb565_2Byte = 16, rgb565_nonswapped = 16 | 0x100 };
enum class pin_mode_t : std::uint8_t { output, input };
struct pixelcopy_t {
    pixelcopy_t(const void* pixels, color_depth_t to, color_depth_t from) : src_data(pixels), dst_depth(to), src_depth(from) {}
    const void* src_data;
    color_depth_t dst_depth;
    color_depth_t src_depth;
};
void gpio_hi(int pin);
void gpio_lo(int pin);
void pinMode(int pin, pin_mode_t mode);
void delay(std::uint32_t milliseconds);
namespace gpio {
class pin_backup_t {
public:
    explicit pin_backup_t(int pin);
    void restore();

private:
    int pin_;
    bool uart_was_connected_;
};
}  // namespace gpio
class Light_PWM {
public:
    struct config_t {
        std::uint32_t freq = 1200;
        std::int16_t pin_bl = -1;
        std::uint8_t offset = 0;
        std::uint8_t pwm_channel = 7;
        bool invert = false;
    };
    [[nodiscard]] const config_t& config() const { return config_; }
    void config(const config_t& config) { config_ = config; }
    void init(std::uint8_t brightness);
    void setBrightness(std::uint8_t brightness);

private:
    config_t config_;
};
class Panel_RGB;
class Bus_RGB {
public:
    struct config_t {
        Panel_RGB* panel = nullptr;
        std::uint32_t freq_write = 16000000;
        std::int8_t pin_pclk = -1, pin_vsync = -1, pin_hsync = -1, pin_henable = -1;
        std::int8_t pin_data[16]{};
        std::int8_t hsync_pulse_width = 0, hsync_back_porch = 0, hsync_front_porch = 0;
        std::int8_t vsync_pulse_width = 0, vsync_back_porch = 0, vsync_front_porch = 0;
        bool hsync_polarity = false, vsync_polarity = false, pclk_active_neg = true, de_idle_high = false, pclk_idle_high = false;
    };
    [[nodiscard]] const config_t& config() const { return config_; }
    void config(const config_t& config) { config_ = config; }
    void init();

private:
    config_t config_;
};
class Panel_RGB {
public:
    struct config_t {
        std::uint16_t memory_width = 0, memory_height = 0, panel_width = 0, panel_height = 0;
    };
    struct config_detail_t {
        std::int8_t pin_cs = -1, pin_sclk = -1, pin_mosi = -1;
    };
    Panel_RGB() = default;
    Panel_RGB(const Panel_RGB&) = delete;
    Panel_RGB& operator=(const Panel_RGB&) = delete;
    Panel_RGB(Panel_RGB&&) = delete;
    Panel_RGB& operator=(Panel_RGB&&) = delete;
    virtual ~Panel_RGB() = default;
    virtual bool init(bool use_reset);
    [[nodiscard]] const config_t& config() const { return config_; }
    void config(const config_t& config) { config_ = config; }
    [[nodiscard]] const config_detail_t& config_detail() const { return detail_; }
    void config_detail(const config_detail_t& detail) { detail_ = detail; }
    void setLight(Light_PWM* light) { light_ = light; }
    void setBus(Bus_RGB* bus) { bus_ = bus; }
    [[nodiscard]] Light_PWM& light() const { return *light_; }
    void writeCommand(std::uint32_t command, std::uint_fast8_t size);
    void writeData(std::uint32_t data, std::uint_fast8_t size);

private:
    config_t config_;
    config_detail_t detail_;
    Light_PWM* light_ = nullptr;
    Bus_RGB* bus_ = nullptr;
};
class LGFX_Device {
public:
    void setPanel(Panel_RGB* panel) { panel_ = panel; }
    bool init();
    void setBrightness(std::uint8_t brightness) { panel_->light().setBrightness(brightness); }
    [[nodiscard]] color_depth_t getColorDepth() const { return rgb565_2Byte; }
    void pushImage(std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height, pixelcopy_t* copy);

private:
    Panel_RGB* panel_ = nullptr;
};
}  // namespace lgfx
