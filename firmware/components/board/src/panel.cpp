#include "ot3/board/panel.h"

#include <soc/lcd_cam_struct.h>

#include <algorithm>

#include "gpio_setup.h"
#include "ot3/board/pins.h"
#include "ot3/board/require.h"
#include "ot3/board/time.h"
#include "panel_commands.h"

namespace ot3::board {
namespace {

constexpr std::uint32_t kResetMs = 2;
constexpr std::uint32_t kAfterResetMs = 120;
constexpr std::uint32_t kAfterSleepOutMs = 120;
constexpr std::uint32_t kPixelClockHz = 16'000'000;
constexpr std::uint8_t kPorch = 4;  // front, sync and back, horizontal and vertical
constexpr std::uint32_t kBacklightHz = 2000;
constexpr std::uint8_t kBacklightChannel = 7;

void pulse_reset() {
    set_pin(pins::kPanelReset, false);
    wait_ms(kResetMs);
    set_pin(pins::kPanelReset, true);
    wait_ms(kAfterResetMs);
}

}  // namespace

bool PanelDriver::init(bool use_reset) {
    if (!Panel_RGB::init(use_reset)) {
        return false;
    }
    const Lock::Use lines = stm_lines_.take();
    send_start_commands();
    return true;
}

void PanelDriver::send_start_commands() {
    lgfx::gpio::pin_backup_t data_line(pins::kPanelCommandData);
    lgfx::gpio::pin_backup_t clock_line(pins::kPanelCommandClock);
    lgfx::gpio_hi(pins::kPanelSelect);
    lgfx::pinMode(pins::kPanelSelect, lgfx::pin_mode_t::output);
    for (const gpio_num_t line : {pins::kPanelCommandData, pins::kPanelCommandClock}) {
        lgfx::gpio_lo(line);
        lgfx::pinMode(line, lgfx::pin_mode_t::output);
    }
    lgfx::gpio_lo(pins::kPanelSelect);
    for (const PanelCommand& command : kPanelStartCommands) {
        writeCommand(command.command, 1);
        for (const std::uint8_t byte : data_of(command)) {
            writeData(byte, 1);
        }
        if (command.command == kSleepOut) {
            lgfx::delay(kAfterSleepOutMs);
        }
    }
    lgfx::gpio_hi(pins::kPanelSelect);
    data_line.restore();
    clock_line.restore();
}

void Panel::reset() {
    configure_pin(pins::kPanelReset, GPIO_MODE_OUTPUT_OD);
    pulse_reset();
}

void Panel::hold_awake() {
    require(gpio_sleep_sel_dis(pins::kPanelReset));  // light sleep must not reset the panel
    awake_.create("display");
    awake_.hold();
}

void Panel::configure() {
    auto light = light_.config();
    light.pin_bl = pins::kBacklight;
    light.freq = kBacklightHz;
    light.pwm_channel = kBacklightChannel;
    light_.config(light);

    auto bus = bus_.config();
    bus.panel = &driver_;
    std::ranges::copy(pins::kPixelData, std::begin(bus.pin_data));
    bus.pin_henable = pins::kPixelEnable;
    bus.pin_hsync = pins::kHorizontalSync;
    bus.pin_vsync = pins::kVerticalSync;
    bus.pin_pclk = pins::kPixelClock;
    bus.freq_write = kPixelClockHz;
    bus.hsync_front_porch = bus.hsync_pulse_width = bus.hsync_back_porch = kPorch;
    bus.vsync_front_porch = bus.vsync_pulse_width = bus.vsync_back_porch = kPorch;
    bus.hsync_polarity = bus.vsync_polarity = false;
    bus.pclk_idle_high = false;
    bus.de_idle_high = true;
    bus_.config(bus);

    auto panel = driver_.config();
    panel.memory_width = panel.panel_width = kWidth;
    panel.memory_height = panel.panel_height = kHeight;
    driver_.config(panel);
    auto detail = driver_.config_detail();
    detail.pin_cs = pins::kPanelSelect;
    detail.pin_sclk = pins::kPanelCommandClock;
    detail.pin_mosi = pins::kPanelCommandData;
    driver_.config_detail(detail);
    driver_.setLight(&light_);
    driver_.setBus(&bus_);
    device_.setPanel(&driver_);
}

bool Panel::start() {
    configure();
    return device_.init();
}

void Panel::set_brightness(std::uint8_t brightness) {
    device_.setBrightness(brightness);
}

void Panel::draw(const ScreenArea& area, const void* pixels) {
    lgfx::pixelcopy_t copy(pixels, device_.getColorDepth(), lgfx::rgb565_nonswapped);
    device_.pushImage(area.x, area.y, area.width, area.height, &copy);
}

void Panel::turn_off() {
    set_brightness(0);
    LCD_CAM.lcd_clock.clk_en = 0;
    LCD_CAM.lcd_user.lcd_start = 0;
    awake_.release();
    pulse_reset();
}

void Panel::turn_on() {
    awake_.hold();
    driver_.send_start_commands();
    LCD_CAM.lcd_clock.clk_en = 1;
    LCD_CAM.lcd_user.lcd_start = 1;
}

}  // namespace ot3::board
