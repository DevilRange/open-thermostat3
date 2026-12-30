#pragma once
#include <cstdint>
#include <string_view>
/// A register whose bits are written one field at a time. Every write is recorded with the value of the whole register,
/// as in the vectors.
class FakeRegister {
public:
    constexpr explicit FakeRegister(std::string_view name) : name_(name) {}
    void write(std::uint32_t value);
    void change(std::uint32_t mask, bool set) { write(set ? value_ | mask : value_ & ~mask); }

private:
    std::string_view name_;
    std::uint32_t value_ = 0;
};
class FakeBit {
public:
    constexpr FakeBit(FakeRegister& target, std::uint32_t mask) : target_(target), mask_(mask) {}
    FakeBit& operator=(unsigned value) {
        target_.change(mask_, value != 0);
        return *this;
    }

private:
    FakeRegister& target_;
    std::uint32_t mask_;
};
struct FakeClockRegister : FakeRegister {
    FakeClockRegister() : FakeRegister("LCD_CAM.LCD_CLOCK") {}
    FakeBit clk_en{*this, 1U << 31U};
};
struct FakeUserRegister : FakeRegister {
    FakeUserRegister() : FakeRegister("LCD_CAM.LCD_USER") {}
    FakeBit lcd_start{*this, 1U << 27U};
};
struct FakeLcdCam {
    FakeClockRegister lcd_clock;
    FakeUserRegister lcd_user;
};
extern FakeLcdCam LCD_CAM;
