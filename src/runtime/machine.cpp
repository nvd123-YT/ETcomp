#include "atari2600/machine.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <utility>
#include <type_traits>
#include <vector>

namespace atari2600 {
namespace {

constexpr std::uint8_t bit(std::uint8_t value, unsigned index) {
  return static_cast<std::uint8_t>((value >> index) & 1U);
}

std::string format_cpu_address(std::uint16_t address) {
  constexpr char digits[]="0123456789ABCDEF";
  std::string result="$0000";
  for (int i=0;i<4;++i) {
    result[static_cast<std::size_t>(4-i)]=digits[address&0x0fU];
    address=static_cast<std::uint16_t>(address>>4U);
  }
  return result;
}

struct Tia {
  static constexpr int Width = AtariMachine::ScreenWidth;
  static constexpr int Height = AtariMachine::NtscHeight;
  static constexpr int ColorClocksPerLine = 228;
  static constexpr int CpuCyclesPerLine = 76;
  static constexpr int FirstVisibleClock = 68;

  std::array<std::uint8_t, 0x40> reg{};
  std::array<std::uint8_t, 8> collisions{};
  std::array<JoystickState, 2> joystick{};
  std::array<std::uint8_t, 4> paddle_position{128,128,128,128};
  std::array<bool, 2> paddle_fire{false,false};
  std::uint32_t paddle_charge_cycles{};
  bool paddle_charging{false};
  std::array<std::uint8_t, 2> audio_state{0,0};
  std::array<std::uint16_t, 2> audio_divider{};
  std::array<std::uint8_t, 2> poly4{0x0f,0x0f};
  std::array<std::uint8_t, 2> poly5{0x1f,0x1f};
  std::uint32_t audio_clock_phase{};
  std::uint64_t audio_sample_phase{};
  float audio_dc_filter{};
  std::vector<float> audio_samples;
  std::vector<std::uint32_t> pixels =
      std::vector<std::uint32_t>(static_cast<std::size_t>(Width * Height), 0xff000000U);
  std::array<int, 2> player_x{40, 112};
  std::array<int, 2> missile_x{40, 112};
  int ball_x{80};
  int color_clock{};
  int scanline{};
  std::uint64_t frames{};
  // The 2600 CPU generates vertical timing in software. Once this TIA has
  // seen VSYNC asserted, the falling edge (VSYNC cleared) is the authoritative
  // start of scanline 0; a fixed line-count frame is only a pre-sync fallback.
  bool vsync_seen{};
  bool wsync_pending{};
  std::array<std::uint8_t,2> delayed_player_graphics{0,0};
  bool delayed_ball_enable{false};
  bool hmove_blank_current{false};

  // Oink! USA is an NTSC cartridge. The low bit of TIA color registers
  // is unused, so each color register address selects one of 128 entries.
  // RGB values follow Stella's standard NTSC palette (hue-major, luminance-
  // minor ordering); this replaces the old HSV-like approximation which
  // produced visibly incorrect greens, purples, and skin tones.
  static constexpr std::array<std::uint32_t,128> NtscPalette = {
      0x000000U,0x4a4a4aU,0x6f6f6fU,0x8e8e8eU,0xaaaaaaU,0xc0c0c0U,0xd6d6d6U,0xecececU,
      0x484800U,0x69690fU,0x86861dU,0xa2a22aU,0xbbbb35U,0xd2d240U,0xe8e84aU,0xfcfc54U,
      0x7c2c00U,0x904811U,0xa26221U,0xb47a30U,0xc3903dU,0xd2a44aU,0xdfb755U,0xecc860U,
      0x901c00U,0xa33915U,0xb55328U,0xc66c3aU,0xd5824aU,0xe39759U,0xf0aa67U,0xfcbc74U,
      0x940000U,0xa71a1aU,0xb83232U,0xc84848U,0xd65c5cU,0xe46f6fU,0xf08080U,0xfc9090U,
      0x840064U,0x97197aU,0xa8308fU,0xb846a2U,0xc659b3U,0xd46cc3U,0xe07cd2U,0xec8ce0U,
      0x500084U,0x68199aU,0x7d30adU,0x9246c0U,0xa459d0U,0xb56ce0U,0xc57ceeU,0xd48cfcU,
      0x140090U,0x331aa3U,0x4e32b5U,0x6848c6U,0x7f5cd5U,0x956fe3U,0xa980f0U,0xbc90fcU,
      0x000094U,0x181aa7U,0x2d32b8U,0x4248c8U,0x545cd6U,0x656fe4U,0x7580f0U,0x8490fcU,
      0x001c88U,0x183b9dU,0x2d57b0U,0x4272c2U,0x548ad2U,0x65a0e1U,0x75b5efU,0x84c8fcU,
      0x003064U,0x185080U,0x2d6d98U,0x4288b0U,0x54a0c5U,0x65b7d9U,0x75ccebU,0x84e0fcU,
      0x004030U,0x18624eU,0x2d8169U,0x429e82U,0x54b899U,0x65d1aeU,0x75e7c2U,0x84fcd4U,
      0x004400U,0x1a661aU,0x328432U,0x48a048U,0x5cba5cU,0x6fd26fU,0x80e880U,0x90fc90U,
      0x143c00U,0x355f18U,0x527e2dU,0x6e9c42U,0x87b754U,0x9ed065U,0xb4e775U,0xc8fc84U,
      0x303800U,0x505916U,0x6d762bU,0x88923eU,0xa0ab4fU,0xb7c25fU,0xccd86eU,0xe0ec7cU,
      0x482c00U,0x694d14U,0x866a26U,0xa28638U,0xbb9f47U,0xd2b656U,0xe8cc63U,0xfce070U,
  };

  [[nodiscard]] static std::uint32_t color(std::uint8_t value) {
    const auto palette_index=static_cast<std::size_t>((value & 0xfeU)>>1U);
    return 0xff000000U | NtscPalette[palette_index];
  }

  [[nodiscard]] static std::array<int, 3> copies(std::uint8_t nusiz) {
    switch (nusiz & 7U) {
      case 1: return {0, 16, -1};
      case 2: return {0, 32, -1};
      case 3: return {0, 16, 32};
      case 4: return {0, 64, -1};
      case 6: return {0, 32, 64};
      default: return {0, -1, -1};
    }
  }

  [[nodiscard]] bool playfield_pixel(int x) const {
    const int half_x = (x < 80) ? x : x - 80;
    const int bit_index = half_x / 4;
    bool set = false;
    if (bit_index < 4) {
      set = bit(reg[0x0d], static_cast<unsigned>(4 + bit_index)) != 0;
    } else if (bit_index < 12) {
      set = bit(reg[0x0e], static_cast<unsigned>(11 - bit_index)) != 0;
    } else {
      set = bit(reg[0x0f], static_cast<unsigned>(bit_index - 12)) != 0;
    }
    if (x >= 80 && (reg[0x0a] & 0x01U) != 0) {
      const int mirror_x = 79 - (x - 80);
      const int mirror_bit = mirror_x / 4;
      if (mirror_bit < 4) set = bit(reg[0x0d], static_cast<unsigned>(4 + mirror_bit)) != 0;
      else if (mirror_bit < 12) set = bit(reg[0x0e], static_cast<unsigned>(11 - mirror_bit)) != 0;
      else set = bit(reg[0x0f], static_cast<unsigned>(mirror_bit - 12)) != 0;
    }
    return set;
  }

  [[nodiscard]] bool player_pixel(unsigned player, int x) const {
    const auto nusiz = reg[player == 0 ? 0x04 : 0x05];
    const unsigned scale = (nusiz & 7U) == 5U ? 2U : ((nusiz & 7U) == 7U ? 4U : 1U);
    const auto copies_at = copies(nusiz);
    for (const int offset : copies_at) {
      if (offset < 0) continue;
      const int local = x - (player_x[player] + offset);
      if (local < 0 || local >= static_cast<int>(8U * scale)) continue;
      unsigned pixel = static_cast<unsigned>(local) / scale;
      if ((reg[player == 0 ? 0x0b : 0x0c] & 0x08U) != 0) pixel = 7U - pixel;
      const auto graphics = (reg[player == 0 ? 0x25 : 0x26] & 0x01U) != 0
          ? delayed_player_graphics[player]
          : reg[player == 0 ? 0x1b : 0x1c];
      if (bit(graphics, 7U - pixel) != 0) return true;
    }
    return false;
  }

  [[nodiscard]] bool missile_pixel(unsigned player, int x) const {
    const auto enable = reg[player == 0 ? 0x1d : 0x1e];
    if ((enable & 0x02U) == 0) return false;
    const auto nusiz = reg[player == 0 ? 0x04 : 0x05];
    const unsigned width = 1U << ((nusiz >> 4U) & 3U);
    for (const int offset : copies(nusiz)) {
      if (offset < 0) continue;
      const int local = x - (missile_x[player] + offset);
      if (local >= 0 && local < static_cast<int>(width)) return true;
    }
    return false;
  }

  [[nodiscard]] bool ball_pixel(int x) const {
    const bool enabled = (reg[0x27] & 0x01U) != 0
        ? delayed_ball_enable : (reg[0x1f] & 0x02U) != 0;
    if (!enabled) return false;
    const unsigned width = 1U << ((reg[0x0a] >> 4U) & 3U);
    return x >= ball_x && x < ball_x + static_cast<int>(width);
  }

  void set_collision(unsigned index, unsigned bit_index) {
    collisions[index] |= static_cast<std::uint8_t>(1U << (6U + bit_index));
  }

  void render_pixel(int x) {
    const bool p0 = player_pixel(0, x);
    const bool p1 = player_pixel(1, x);
    const bool m0 = missile_pixel(0, x);
    const bool m1 = missile_pixel(1, x);
    const bool pf = playfield_pixel(x);
    const bool bl = ball_pixel(x);

    if (m0 && p0) set_collision(0,0);
    if (m0 && p1) set_collision(0,1);
    if (m1 && p0) set_collision(1,1);
    if (m1 && p1) set_collision(1,0);
    if (p0 && pf) set_collision(2,1);
    if (p0 && bl) set_collision(2,0);
    if (p1 && pf) set_collision(3,1);
    if (p1 && bl) set_collision(3,0);
    if (m0 && pf) set_collision(4,1);
    if (m0 && bl) set_collision(4,0);
    if (m1 && pf) set_collision(5,1);
    if (m1 && bl) set_collision(5,0);
    if (bl && pf) set_collision(6,1);
    if (p0 && p1) set_collision(7,1);
    if (m0 && m1) set_collision(7,0);

    std::uint8_t color_value = reg[0x09];
    const bool pf_or_ball_priority = (reg[0x0a] & 0x04U) != 0;
    if (pf_or_ball_priority && (pf || bl)) {
      color_value = reg[0x08];
    } else if (p0 || m0) {
      color_value = reg[0x06];
    } else if (p1 || m1) {
      color_value = reg[0x07];
    } else if (pf || bl) {
      // CTRLPF score mode colors the left and right playfield halves with
      // COLUP0 and COLUP1 respectively.
      if ((reg[0x0a] & 0x02U) != 0 && pf) {
        color_value = reg[x < 80 ? 0x06 : 0x07];
      } else {
        color_value = reg[0x08];
      }
    }

    // HMOVE blanks the first eight visible color clocks of the scanline on
    // which the register is strobed; it does not blank the whole scanline.
    if ((reg[0x01] & 0x02U) != 0 || (hmove_blank_current && x < 8)) {
      color_value = 0;
    }
    const auto y = scanline;
    if (y >= 0 && y < Height) {
      pixels[static_cast<std::size_t>(y * Width + x)] = color(color_value);
    }
  }

  void tick_color_clock() {
    if (color_clock >= FirstVisibleClock) {
      render_pixel(color_clock - FirstVisibleClock);
    }
    ++color_clock;
    if (color_clock >= ColorClocksPerLine) {
      color_clock = 0;
      ++scanline;
      if (scanline >= Height && !vsync_seen) {
        // Keep startup/test cartridges without a VSYNC routine usable. Oink
        // switches to software-defined frame boundaries as soon as it pulses
        // VSYNC, preventing even a one-line error from accumulating per frame.
        scanline = 0;
        ++frames;
      }
      hmove_blank_current = false;
    }
  }

  void clock_audio_chip() {
    for (unsigned channel = 0; channel < 2; ++channel) {
      const unsigned control_register = 0x15U + channel;
      const unsigned frequency_register = 0x17U + channel;
      const auto control = static_cast<std::uint8_t>(reg[control_register] & 0x0fU);
      const auto frequency = static_cast<std::uint16_t>((reg[frequency_register] & 0x1fU) + 1U);
      if (++audio_divider[channel] < frequency) continue;
      audio_divider[channel] = 0;

      switch (control) {
        case 0:
          audio_state[channel] = 0;
          break;
        case 1: {
          const auto feedback = static_cast<std::uint8_t>(
              ((poly4[channel] >> 3U) ^ (poly4[channel] >> 2U)) & 1U);
          poly4[channel] = static_cast<std::uint8_t>(
              ((poly4[channel] << 1U) | feedback) & 0x0fU);
          audio_state[channel] = static_cast<std::uint8_t>(poly4[channel] & 1U);
          break;
        }
        case 2: case 3: case 5: case 6: {
          const auto feedback = static_cast<std::uint8_t>(
              ((poly5[channel] >> 4U) ^ (poly5[channel] >> 2U)) & 1U);
          poly5[channel] = static_cast<std::uint8_t>(
              ((poly5[channel] << 1U) | feedback) & 0x1fU);
          if (control == 3) {
            const auto poly4_feedback = static_cast<std::uint8_t>(
                ((poly4[channel] >> 3U) ^ (poly4[channel] >> 2U)) & 1U);
            poly4[channel] = static_cast<std::uint8_t>(
                ((poly4[channel] << 1U) | poly4_feedback) & 0x0fU);
            audio_state[channel] = static_cast<std::uint8_t>(
                (poly5[channel] & 1U) && (poly4[channel] & 1U));
          } else {
            audio_state[channel] = static_cast<std::uint8_t>(poly5[channel] & 1U);
          }
          break;
        }
        case 4: case 7:
          audio_state[channel] ^= 1U;
          break;
        default:
          audio_state[channel] ^= 1U;
          break;
      }
    }
  }

  void tick_audio_sample() {
    const float left = static_cast<float>(audio_state[0] * (reg[0x19] & 0x0fU));
    const float right = static_cast<float>(audio_state[1] * (reg[0x1a] & 0x0fU));
    const float raw = (left + right) / 30.0F;
    // Approximate the console's AC-coupled output to avoid a DC speaker offset.
    audio_dc_filter += 0.003F * (raw - audio_dc_filter);
    audio_samples.push_back(std::clamp((raw - audio_dc_filter) * 2.5F,-1.0F,1.0F));
  }

  void tick_cpu_cycle() {
    if (paddle_charging && (reg[0x01] & 0x80U) == 0) {
      ++paddle_charge_cycles;
    }
    if (++audio_clock_phase >= 38U) {
      audio_clock_phase = 0;
      clock_audio_chip();
    }
    audio_sample_phase += 48000U;
    if (audio_sample_phase >= 1193182U) {
      audio_sample_phase -= 1193182U;
      tick_audio_sample();
    }
    tick_color_clock();
    tick_color_clock();
    tick_color_clock();
  }

  void reset() {
    reg.fill(0);
    collisions.fill(0);
    color_clock = 0;
    scanline = 0;
    frames = 0;
    vsync_seen = false;
    wsync_pending = false;
    delayed_player_graphics = {0,0};
    delayed_ball_enable = false;
    hmove_blank_current = false;
    audio_state = {0,0};
    audio_divider = {0,0};
    poly4 = {0x0f,0x0f};
    poly5 = {0x1f,0x1f};
    audio_clock_phase = 0;
    audio_sample_phase = 0;
    audio_dc_filter = 0.0F;
    audio_samples.clear();
    paddle_charge_cycles = 0;
    paddle_charging = false;
    paddle_position = {128,128,128,128};
    paddle_fire = {false,false};
    player_x = {40,112};
    missile_x = {40,112};
    ball_x = 80;
    std::fill(pixels.begin(), pixels.end(), 0xff000000U);
  }

  [[nodiscard]] std::uint8_t read(unsigned address) const {
    address &= 0x0fU;
    if (address < 8U) return collisions[address];
    if (address >= 8U && address <= 11U) {
      const auto paddle = address - 8U;
      const auto threshold = 32U + static_cast<std::uint32_t>(paddle_position[paddle]) * 7U;
      return paddle_charging && paddle_charge_cycles < threshold ? 0x00U : 0x80U;
    }
    if (address == 12U || address == 13U) {
      const auto player = address - 12U;
      const bool pressed = joystick[player].fire || paddle_fire[player];
      return pressed ? 0x00U : 0x80U;
    }
    return 0x80U;
  }

  void position_object(int& pos) {
    pos = (color_clock - FirstVisibleClock + 5 + Width) % Width;
  }

  void write(unsigned address, std::uint8_t value) {
    address &= 0x3fU;
    const auto previous = reg[address];
    reg[address] = value;
    switch (address) {
      // Vertical-delay latches are updated by the opposite player's graphics
      // register strobe, as on the TIA. VDELP0/VDELP1 select these latches.
      case 0x1b:
        delayed_player_graphics[1] = reg[0x1c];
        break;
      case 0x1c:
        delayed_player_graphics[0] = reg[0x1b];
        delayed_ball_enable = (reg[0x1f] & 0x02U) != 0;
        break;
      case 0x00: {
        const bool was_vsync = (previous & 0x02U) != 0;
        const bool is_vsync = (value & 0x02U) != 0;
        if (is_vsync) vsync_seen = true;
        if (was_vsync && !is_vsync) {
          // Stella's raster origin is the scanline on which VSYNC is cleared.
          // Oink asserts VSYNC for three WSYNCs, then clears it at line start.
          scanline = 0;
          ++frames;
        }
        break;
      }
      case 0x01:
        if ((value & 0x80U) != 0) {
          paddle_charge_cycles = 0;
          paddle_charging = false;
        } else if (!paddle_charging || (previous & 0x80U) != 0) {
          paddle_charge_cycles = 0;
          paddle_charging = true;
        }
        break;
      case 0x02: wsync_pending = true; break;
      case 0x10: position_object(player_x[0]); break;
      case 0x11: position_object(player_x[1]); break;
      case 0x12: position_object(missile_x[0]); break;
      case 0x13: position_object(missile_x[1]); break;
      case 0x14: position_object(ball_x); break;
      case 0x2a: {
        const auto motion = [](std::uint8_t v) {
          int n = static_cast<int>((v >> 4U) & 0x0fU);
          if (n >= 8) n -= 16;
          return n;
        };
        player_x[0] = (player_x[0] - motion(reg[0x20]) + Width) % Width;
        player_x[1] = (player_x[1] - motion(reg[0x21]) + Width) % Width;
        missile_x[0] = (missile_x[0] - motion(reg[0x22]) + Width) % Width;
        missile_x[1] = (missile_x[1] - motion(reg[0x23]) + Width) % Width;
        ball_x = (ball_x - motion(reg[0x24]) + Width) % Width;
        hmove_blank_current = true;
        break;
      }
      case 0x2b:
        for (unsigned i = 0x20; i <= 0x24; ++i) reg[i] = 0;
        break;
      case 0x2c: collisions.fill(0); break;
      default: break;
    }
  }

  [[nodiscard]] std::uint8_t take_wsync_stall() {
    if (!wsync_pending) return 0;
    wsync_pending = false;
    const int cpu_in_line = color_clock / 3;
    const int remaining = CpuCyclesPerLine - cpu_in_line;
    return static_cast<std::uint8_t>(remaining == CpuCyclesPerLine ? 0 : remaining);
  }
};

struct Riot {
  std::array<std::uint8_t,128> ram{};
  std::uint8_t swcha{0xff};
  std::uint8_t swchb{0xff};
  std::uint8_t swcha_input{0xff};
  std::uint8_t swchb_input{0xff};
  std::uint8_t swacnt{};
  std::uint8_t swbcnt{};
  std::uint8_t timer{};
  std::uint16_t prescale{1};
  std::uint16_t divider{1};
  bool underflow{false};

  void reset() {
    ram.fill(0);
    swcha = 0xff;
    swchb = 0xff;
    swcha_input = 0xff;
    swchb_input = 0xff;
    swacnt = 0;
    swbcnt = 0;
    timer = 0;
    prescale = 1;
    divider = 1;
    underflow = false;
  }

  void tick(std::uint32_t cycles) {
    while (cycles-- != 0U) {
      if (divider > 1U) {
        --divider;
        continue;
      }
      divider = prescale;
      if (timer == 0) {
        timer = 0xff;
        underflow = true;
        prescale = 1;
        divider = 1;
      } else {
        --timer;
      }
    }
  }

  [[nodiscard]] std::uint8_t read(unsigned address) const {
    switch (address & 0x1fU) {
      case 0x00: return static_cast<std::uint8_t>(
          (swcha & swacnt) | (swcha_input & static_cast<std::uint8_t>(~swacnt)));
      case 0x01: return swacnt;
      case 0x02: return static_cast<std::uint8_t>(
          (swchb & swbcnt) | (swchb_input & static_cast<std::uint8_t>(~swbcnt)));
      case 0x03: return swbcnt;
      case 0x04: return timer;
      case 0x05: return underflow ? 0x80U : 0x00U;
      default: return 0xffU;
    }
  }

  void write(unsigned address, std::uint8_t value) {
    switch (address & 0x1fU) {
      case 0x00: swcha = value; break;
      case 0x01: swacnt = value; break;
      case 0x02: swchb = value; break;
      case 0x03: swbcnt = value; break;
      case 0x14: timer = value; prescale = 1; divider = 1; underflow = false; break;
      case 0x15: timer = value; prescale = 8; divider = 8; underflow = false; break;
      case 0x16: timer = value; prescale = 64; divider = 64; underflow = false; break;
      case 0x17: timer = value; prescale = 1024; divider = 1024; underflow = false; break;
      default: break;
    }
  }
};


struct TiaStateSnapshot {
  std::array<std::uint8_t,0x40> reg{};
  std::array<std::uint8_t,8> collisions{};
  std::array<std::uint8_t,2> joystick{};
  std::array<std::uint8_t,4> paddle_position{};
  std::array<std::uint8_t,2> paddle_fire{};
  std::uint32_t paddle_charge_cycles{};
  std::uint8_t paddle_charging{};
  std::array<std::uint8_t,2> audio_state{};
  std::array<std::uint16_t,2> audio_divider{};
  std::array<std::uint8_t,2> poly4{},poly5{};
  std::uint32_t audio_clock_phase{};
  std::uint64_t audio_sample_phase{};
  float audio_dc_filter{};
  std::array<std::int32_t,2> player_x{},missile_x{};
  std::int32_t ball_x{},color_clock{},scanline{};
  std::uint64_t frames{};
  std::uint8_t vsync_seen{},wsync_pending{};
  std::array<std::uint8_t,2> delayed_player_graphics{};
  std::uint8_t delayed_ball_enable{},hmove_blank_current{};
};
struct RiotStateSnapshot {
  std::array<std::uint8_t,128> ram{};
  std::uint8_t swcha{},swchb{},swcha_input{},swchb_input{},swacnt{},swbcnt{},timer{};
  std::uint16_t prescale{},divider{};
  std::uint8_t underflow{};
};
struct MachineStateSnapshot {
  std::array<char,8> magic{};
  std::uint32_t version{};
  std::uint32_t pixel_count{};
  std::uint64_t checksum{};
  std::array<char,65> rom_sha256{};
  CpuState cpu{};
  std::array<std::uint8_t,128> ram{};
  TiaStateSnapshot tia{};
  RiotStateSnapshot riot{};
  std::array<std::uint8_t,2> joystick{};
  std::array<std::uint8_t,4> paddle_position{};
  std::array<std::uint8_t,2> paddle_fire{};
  std::uint8_t switches{};
  std::uint8_t cartridge_bank{};
  std::uint64_t instruction_start{},elapsed_cycles{};
  InputDiagnostics input_diagnostics{};
};
static_assert(std::is_trivially_copyable_v<MachineStateSnapshot>);
constexpr std::array<char,8> kMachineStateMagic{'A','2','6','S','T','A','T','1'};
std::uint8_t pack_joystick(const JoystickState& value) {
  return static_cast<std::uint8_t>((value.up?1U:0U)|(value.down?2U:0U)|
      (value.left?4U:0U)|(value.right?8U:0U)|(value.fire?16U:0U));
}
JoystickState unpack_joystick(std::uint8_t value) {
  return {(value&1U)!=0,(value&2U)!=0,(value&4U)!=0,(value&8U)!=0,(value&16U)!=0};
}
std::uint64_t machine_state_checksum(const std::vector<std::uint8_t>& bytes) {
  std::uint64_t hash=1469598103934665603ULL;
  for(const auto value:bytes) {
    hash^=value;
    hash*=1099511628211ULL;
  }
  return hash;
}

} // namespace

struct AtariMachine::Impl {
  CpuState cpu{};
  Cartridge cartridge;
  std::array<std::uint8_t,128> ram{};
  Tia tia;
  Riot riot;
  std::array<JoystickState,2> joystick{};
  std::array<std::uint8_t,4> paddle_position{128,128,128,128};
  std::array<bool,2> paddle_fire{false,false};
  std::uint8_t switches{0xff};
  std::uint8_t cartridge_bank{};
  std::uint64_t instruction_start{};
  std::uint64_t elapsed_cycles{};
  bool is_loaded{false};
  std::string error;
  InputDiagnostics input_diagnostics{};

  void activate_cartridge_hotspot(std::uint16_t address) noexcept {
    const int selected=cartridge.bank_for_hotspot(address);
    if(selected>=0) cartridge_bank=static_cast<std::uint8_t>(selected);
  }

  void sync_to(std::uint64_t target) {
    if (target <= elapsed_cycles) return;
    auto delta = target - elapsed_cycles;
    while (delta-- != 0U) {
      tia.tick_cpu_cycle();
      riot.tick(1);
      ++elapsed_cycles;
    }
  }

  [[nodiscard]] std::uint8_t read_bus(std::uint16_t raw_address) {
    const auto address = static_cast<std::uint16_t>(raw_address & 0x1fffU);
    if ((address & 0x1000U) != 0) {
      activate_cartridge_hotspot(address);
      return cartridge.read_bank(cartridge_bank,address);
    }
    if ((address & 0x0080U) != 0) {
      if ((address & 0x0200U) != 0) {
        const auto reg=static_cast<unsigned>(address & 0x001fU);
        if (reg==0x00U) {
          ++input_diagnostics.swcha_reads;
          input_diagnostics.last_swcha=riot.read(address);
        } else if (reg==0x02U) {
          ++input_diagnostics.swchb_reads;
          input_diagnostics.last_swchb=riot.read(address);
          if ((riot.swchb_input&0x01U)==0U)
            ++input_diagnostics.reset_asserted_reads;
          if ((riot.swchb_input&0x02U)==0U)
            ++input_diagnostics.select_asserted_reads;
        }
        return riot.read(address);
      }
      return ram[address & 0x007fU];
    }
    return tia.read(address);
  }

  void write_bus(std::uint16_t raw_address, std::uint8_t value) {
    const auto address = static_cast<std::uint16_t>(raw_address & 0x1fffU);
    if ((address & 0x1000U) != 0) {
      activate_cartridge_hotspot(address);
      return;
    }
    if ((address & 0x0080U) != 0) {
      if ((address & 0x0200U) != 0) riot.write(address,value);
      else ram[address & 0x007fU] = value;
      return;
    }
    tia.write(address,value);
  }

  void update_inputs() {
    std::uint8_t directions = 0xff;
    const auto set = [&directions](unsigned bit_index, bool pressed) {
      if (pressed) directions &= static_cast<std::uint8_t>(~(1U << bit_index));
    };
    set(4,joystick[0].up);
    set(5,joystick[0].down);
    set(6,joystick[0].left);
    set(7,joystick[0].right);
    set(0,joystick[1].up);
    set(1,joystick[1].down);
    set(2,joystick[1].left);
    set(3,joystick[1].right);
    riot.swcha_input = directions;
    riot.swchb_input = switches;
    tia.joystick = joystick;
    tia.paddle_position = paddle_position;
    tia.paddle_fire = paddle_fire;
  }
};

AtariMachine::AtariMachine() : impl_(std::make_unique<Impl>()) {}
AtariMachine::~AtariMachine() = default;
AtariMachine::AtariMachine(AtariMachine&&) noexcept = default;
AtariMachine& AtariMachine::operator=(AtariMachine&&) noexcept = default;

bool AtariMachine::load(Cartridge cartridge) {
  if (cartridge.size() != 2048 && cartridge.size() != 4096 &&
      cartridge.size() != 8192 && cartridge.size() != 16384) {
    impl_->error = "Supported cartridges are 2 KiB/4 KiB linear, 8 KiB F8, and 16 KiB F6.";
    impl_->is_loaded = false;
    return false;
  }
  impl_->cartridge = std::move(cartridge);
  impl_->is_loaded = true;
  reset();
  return true;
}

void AtariMachine::reset() {
  impl_->cartridge_bank=impl_->cartridge.initial_bank();
  impl_->ram.fill(0);
  impl_->tia.reset();
  impl_->riot.reset();
  impl_->elapsed_cycles = 0;
  impl_->instruction_start = 0;
  impl_->error.clear();
  impl_->update_inputs();
  impl_->cpu = {};
  impl_->cpu.sp = 0xfd;
  impl_->cpu.status = static_cast<std::uint8_t>(
      CpuFlags::InterruptDisable | CpuFlags::Unused);
  if (impl_->is_loaded) {
    begin_instruction(0);
    for (std::uint8_t cycle=0;cycle<5;++cycle) {
      (void)read(static_cast<std::uint16_t>(0x0100U|impl_->cpu.sp),cycle);
    }
    const auto low=read(0xfffc,5);
    const auto high=read(0xfffd,6);
    impl_->cpu.pc=static_cast<std::uint16_t>(
        low|(static_cast<std::uint16_t>(high)<<8U));
    impl_->cpu.cycles=7;
    end_instruction(7);
  }
}

bool AtariMachine::loaded() const noexcept { return impl_->is_loaded; }
const Cartridge& AtariMachine::cartridge() const noexcept { return impl_->cartridge; }
std::uint8_t AtariMachine::cartridge_bank() const noexcept { return impl_->cartridge_bank; }
void AtariMachine::activate_cartridge_hotspot(std::uint16_t address) noexcept {
  if(impl_&&impl_->is_loaded) impl_->activate_cartridge_hotspot(address);
}
const CpuState& AtariMachine::cpu_state() const noexcept { return impl_->cpu; }
CpuState& AtariMachine::native_cpu_state() noexcept { return impl_->cpu; }
CpuBus& AtariMachine::native_cpu_bus() noexcept { return *this; }
std::span<const std::uint32_t> AtariMachine::framebuffer() const noexcept { return impl_->tia.pixels; }
std::vector<float> AtariMachine::take_audio_samples() {
  std::vector<float> samples;
  samples.swap(impl_->tia.audio_samples);
  return samples;
}
std::uint64_t AtariMachine::frame_count() const noexcept { return impl_->tia.frames; }
std::uint64_t AtariMachine::cpu_cycles() const noexcept { return impl_->cpu.cycles; }
std::string_view AtariMachine::last_error() const noexcept { return impl_->error; }
InputDiagnostics AtariMachine::input_diagnostics() const noexcept {
  return impl_->input_diagnostics;
}

void AtariMachine::set_joystick(unsigned player, JoystickState state) {
  if (player >= 2) return;
  impl_->joystick[player] = state;
  impl_->update_inputs();
}

void AtariMachine::set_paddle(unsigned paddle, std::uint8_t position) {
  if (paddle >= impl_->paddle_position.size()) return;
  impl_->paddle_position[paddle] = position;
  impl_->update_inputs();
}

void AtariMachine::set_paddle_fire(unsigned player, bool pressed) {
  if (player >= 2) return;
  impl_->paddle_fire[player] = pressed;
  impl_->update_inputs();
}

std::uint8_t AtariMachine::paddle_position(unsigned paddle) const noexcept {
  return paddle < impl_->paddle_position.size() ? impl_->paddle_position[paddle] : 128;
}

void AtariMachine::set_console_switches(std::uint8_t active_low_switches) noexcept {
  impl_->switches = active_low_switches;
  impl_->update_inputs();
}

void AtariMachine::begin_instruction(std::uint64_t total_cycles) {
  impl_->instruction_start = total_cycles;
  impl_->sync_to(total_cycles);
}

void AtariMachine::end_instruction(std::uint8_t cycles) {
  impl_->sync_to(impl_->instruction_start + cycles);
}

std::uint8_t AtariMachine::read(std::uint16_t address,std::uint8_t cycle_offset) {
  impl_->sync_to(impl_->instruction_start + cycle_offset);
  return impl_->read_bus(address);
}

void AtariMachine::write(std::uint16_t address,std::uint8_t value,std::uint8_t cycle_offset) {
  impl_->sync_to(impl_->instruction_start + cycle_offset);
  impl_->write_bus(address,value);
}

void AtariMachine::after_instruction() {
  const auto stall=impl_->tia.take_wsync_stall();
  if (stall!=0) {
    impl_->sync_to(impl_->elapsed_cycles+stall);
    impl_->cpu.cycles+=stall;
  }
}

MachineRunResult AtariMachine::run_native_frame(
    std::size_t (*dispatcher)(AtariMachine&),std::uint64_t max_cpu_cycles) {
  MachineRunResult result;
  if (!impl_->is_loaded) {
    result.ok=false;
    result.error="No cartridge is loaded.";
    return result;
  }
  if (dispatcher==nullptr) {
    result.ok=false;
    result.error="No native block dispatcher was supplied.";
    return result;
  }

  const auto starting_frame=frame_count();
  const auto starting_cycles=cpu_cycles();
  while (frame_count()==starting_frame &&
         cpu_cycles()-starting_cycles<max_cpu_cycles) {
    impl_->update_inputs();
    const auto executed=dispatcher(*this);
    if (executed==0) {
      result.ok=false;
      result.error="No generated native block for PC "+format_cpu_address(cpu_state().pc)+
          ". Native dynamic-block compilation/dispatch is required for this path.";
      break;
    }
    result.instructions+=executed;
  }
  result.frame_advanced=frame_count()>starting_frame;
  result.cpu_cycles=cpu_cycles()-starting_cycles;
  if (result.ok && !result.frame_advanced) {
    result.ok=false;
    result.error="Native frame execution limit reached before the next frame.";
  }
  return result;
}

MachineRunResult AtariMachine::run_native_frame_with_fallback(
    std::size_t (*dispatcher)(AtariMachine&),std::uint64_t max_cpu_cycles) {
  MachineRunResult result;
  if (!impl_->is_loaded) {
    result.ok=false;
    result.error="No cartridge is loaded.";
    return result;
  }
  if (dispatcher==nullptr) {
    result.ok=false;
    result.error="No native block dispatcher was supplied.";
    return result;
  }

  const auto starting_frame=frame_count();
  const auto starting_cycles=cpu_cycles();
  while (frame_count()==starting_frame &&
         cpu_cycles()-starting_cycles<max_cpu_cycles) {
    impl_->update_inputs();
    const auto executed=dispatcher(*this);
    if (executed!=0) {
      result.instructions+=executed;
      continue;
    }

    // Dynamic control flow is normal on the 6507: RTS, indirect jumps and
    // routines copied into RIOT RAM cannot always be known by static analysis.
    // Interpret only this unresolved instruction, then try native dispatch
    // again on the resulting PC. Most gameplay therefore remains native.
    const auto step=step_instruction();
    if (!step.supported) {
      constexpr char hex[]="0123456789ABCDEF";
      std::string opcode_hex;
      opcode_hex.push_back(hex[(step.opcode>>4U)&0x0fU]);
      opcode_hex.push_back(hex[step.opcode&0x0fU]);
      result.ok=false;
      result.error="Interpreter fallback encountered unsupported opcode $"+
          opcode_hex+" at PC "+format_cpu_address(step.instruction_address)+".";
      break;
    }
    ++result.instructions;
  }
  result.frame_advanced=frame_count()>starting_frame;
  result.cpu_cycles=cpu_cycles()-starting_cycles;
  if (result.ok && !result.frame_advanced) {
    result.ok=false;
    result.error="Hybrid frame execution limit reached before the next frame.";
  }
  return result;
}

MachineRunResult AtariMachine::run_native_frames(
    std::size_t (*dispatcher)(AtariMachine&),std::uint32_t frames,
    std::uint64_t max_cpu_cycles_per_frame) {
  MachineRunResult total;
  for (std::uint32_t i=0;i<frames;++i) {
    const auto current=run_native_frame(dispatcher,max_cpu_cycles_per_frame);
    total.instructions+=current.instructions;
    total.cpu_cycles+=current.cpu_cycles;
    total.frame_advanced=total.frame_advanced||current.frame_advanced;
    if (!current.ok) {
      total.ok=false;
      total.error=current.error;
      return total;
    }
  }
  return total;
}


bool AtariMachine::save_state(std::vector<std::uint8_t>& bytes,std::string& error) const {
  if(!impl_||!impl_->is_loaded||impl_->cartridge.sha256.size()!=64U) {
    error="Cannot save state because no valid cartridge is loaded.";
    return false;
  }
  MachineStateSnapshot saved{};
  saved.magic=kMachineStateMagic;
  saved.version=2;
  saved.pixel_count=static_cast<std::uint32_t>(Tia::Width*Tia::Height);
  std::copy(impl_->cartridge.sha256.begin(),impl_->cartridge.sha256.end(),saved.rom_sha256.begin());
  saved.cpu=impl_->cpu;
  saved.ram=impl_->ram;
  const auto& tia=impl_->tia;
  saved.tia.reg=tia.reg;
  saved.tia.collisions=tia.collisions;
  for(std::size_t i=0;i<2;++i) {
    saved.tia.joystick[i]=pack_joystick(tia.joystick[i]);
    saved.tia.paddle_fire[i]=tia.paddle_fire[i]?1U:0U;
    saved.tia.audio_state[i]=tia.audio_state[i];
    saved.tia.audio_divider[i]=tia.audio_divider[i];
    saved.tia.poly4[i]=tia.poly4[i];
    saved.tia.poly5[i]=tia.poly5[i];
    saved.tia.player_x[i]=tia.player_x[i];
    saved.tia.missile_x[i]=tia.missile_x[i];
  }
  saved.tia.paddle_position=tia.paddle_position;
  saved.tia.paddle_charge_cycles=tia.paddle_charge_cycles;
  saved.tia.paddle_charging=tia.paddle_charging?1U:0U;
  saved.tia.audio_clock_phase=tia.audio_clock_phase;
  saved.tia.audio_sample_phase=tia.audio_sample_phase;
  saved.tia.audio_dc_filter=tia.audio_dc_filter;
  saved.tia.ball_x=tia.ball_x;
  saved.tia.color_clock=tia.color_clock;
  saved.tia.scanline=tia.scanline;
  saved.tia.frames=tia.frames;
  saved.tia.vsync_seen=tia.vsync_seen?1U:0U;
  saved.tia.wsync_pending=tia.wsync_pending?1U:0U;
  saved.tia.delayed_player_graphics=tia.delayed_player_graphics;
  saved.tia.delayed_ball_enable=tia.delayed_ball_enable?1U:0U;
  saved.tia.hmove_blank_current=tia.hmove_blank_current?1U:0U;
  const auto& riot=impl_->riot;
  saved.riot.ram=riot.ram;
  saved.riot.swcha=riot.swcha; saved.riot.swchb=riot.swchb;
  saved.riot.swcha_input=riot.swcha_input; saved.riot.swchb_input=riot.swchb_input;
  saved.riot.swacnt=riot.swacnt; saved.riot.swbcnt=riot.swbcnt;
  saved.riot.timer=riot.timer; saved.riot.prescale=riot.prescale;
  saved.riot.divider=riot.divider; saved.riot.underflow=riot.underflow?1U:0U;
  for(std::size_t i=0;i<2;++i) {
    saved.joystick[i]=pack_joystick(impl_->joystick[i]);
    saved.paddle_fire[i]=impl_->paddle_fire[i]?1U:0U;
  }
  saved.paddle_position=impl_->paddle_position;
  saved.switches=impl_->switches;
  saved.cartridge_bank=impl_->cartridge_bank;
  saved.instruction_start=impl_->instruction_start;
  saved.elapsed_cycles=impl_->elapsed_cycles;
  saved.input_diagnostics=impl_->input_diagnostics;
  const auto pixel_bytes=impl_->tia.pixels.size()*sizeof(std::uint32_t);
  bytes.resize(sizeof(saved)+pixel_bytes);
  std::memcpy(bytes.data(),&saved,sizeof(saved));
  std::memcpy(bytes.data()+sizeof(saved),impl_->tia.pixels.data(),pixel_bytes);
  saved.checksum=machine_state_checksum(bytes);
  std::memcpy(bytes.data(),&saved,sizeof(saved));
  error.clear();
  return true;
}

bool AtariMachine::load_state(std::span<const std::uint8_t> bytes,std::string& error) {
  if(!impl_||!impl_->is_loaded||impl_->cartridge.sha256.size()!=64U) {
    error="Cannot load state because no valid cartridge is loaded.";
    return false;
  }
  constexpr auto pixel_count=static_cast<std::size_t>(Tia::Width*Tia::Height);
  const auto expected_size=sizeof(MachineStateSnapshot)+pixel_count*sizeof(std::uint32_t);
  if(bytes.size()!=expected_size) {
    error="Save-state size is invalid or belongs to an incompatible format.";
    return false;
  }
  MachineStateSnapshot saved{};
  std::memcpy(&saved,bytes.data(),sizeof(saved));
  const bool compatible_legacy_state=saved.version==1U&&
      impl_->cartridge.bank_count()==1U;
  if(saved.magic!=kMachineStateMagic||
     (saved.version!=2U&&!compatible_legacy_state)||saved.pixel_count!=pixel_count) {
    error="Save-state header/version is invalid.";
    return false;
  }
  if(std::string_view(saved.rom_sha256.data(),64)!=impl_->cartridge.sha256) {
    error="This save state belongs to a different game.";
    return false;
  }
  const auto stored_checksum=saved.checksum;
  saved.checksum=0;
  std::vector<std::uint8_t> checked(bytes.begin(),bytes.end());
  std::memcpy(checked.data(),&saved,sizeof(saved));
  if(machine_state_checksum(checked)!=stored_checksum) {
    error="Save state failed its integrity check.";
    return false;
  }
  const auto valid_bool=[](std::uint8_t value){return value<=1U;};
  if(!valid_bool(saved.tia.paddle_charging)||!valid_bool(saved.tia.vsync_seen)||
     !valid_bool(saved.tia.wsync_pending)||!valid_bool(saved.tia.delayed_ball_enable)||
     !valid_bool(saved.tia.hmove_blank_current)||!valid_bool(saved.riot.underflow)||
     saved.tia.color_clock<0||saved.tia.color_clock>=Tia::ColorClocksPerLine||
     saved.tia.scanline<0||saved.tia.scanline>1000000||
     !std::isfinite(saved.tia.audio_dc_filter)||
     saved.tia.audio_clock_phase>=38U||saved.tia.audio_sample_phase>=1193182U||
     saved.riot.prescale==0U||saved.riot.divider==0U||
     (!compatible_legacy_state&&saved.cartridge_bank>=impl_->cartridge.bank_count())) {
    error="Save state contains invalid hardware state values.";
    return false;
  }
  for(std::size_t i=0;i<2;++i) {
    if(saved.tia.joystick[i]>31U||saved.joystick[i]>31U||
       !valid_bool(saved.tia.paddle_fire[i])||!valid_bool(saved.paddle_fire[i])) {
      error="Save state contains invalid controller state values.";
      return false;
    }
  }
  Tia& tia=impl_->tia;
  impl_->cpu=saved.cpu;
  impl_->ram=saved.ram;
  tia.reg=saved.tia.reg;
  tia.collisions=saved.tia.collisions;
  for(std::size_t i=0;i<2;++i) {
    tia.joystick[i]=unpack_joystick(saved.tia.joystick[i]);
    tia.paddle_fire[i]=saved.tia.paddle_fire[i]!=0;
    tia.audio_state[i]=saved.tia.audio_state[i];
    tia.audio_divider[i]=saved.tia.audio_divider[i];
    tia.poly4[i]=saved.tia.poly4[i];
    tia.poly5[i]=saved.tia.poly5[i];
    tia.player_x[i]=saved.tia.player_x[i];
    tia.missile_x[i]=saved.tia.missile_x[i];
  }
  tia.paddle_position=saved.tia.paddle_position;
  tia.paddle_charge_cycles=saved.tia.paddle_charge_cycles;
  tia.paddle_charging=saved.tia.paddle_charging!=0;
  tia.audio_clock_phase=saved.tia.audio_clock_phase;
  tia.audio_sample_phase=saved.tia.audio_sample_phase;
  tia.audio_dc_filter=saved.tia.audio_dc_filter;
  tia.ball_x=saved.tia.ball_x;
  tia.color_clock=saved.tia.color_clock;
  tia.scanline=saved.tia.scanline;
  tia.frames=saved.tia.frames;
  tia.vsync_seen=saved.tia.vsync_seen!=0;
  tia.wsync_pending=saved.tia.wsync_pending!=0;
  tia.delayed_player_graphics=saved.tia.delayed_player_graphics;
  tia.delayed_ball_enable=saved.tia.delayed_ball_enable!=0;
  tia.hmove_blank_current=saved.tia.hmove_blank_current!=0;
  tia.audio_samples.clear();
  std::memcpy(tia.pixels.data(),bytes.data()+sizeof(saved),pixel_count*sizeof(std::uint32_t));
  Riot& riot=impl_->riot;
  riot.ram=saved.riot.ram;
  riot.swcha=saved.riot.swcha; riot.swchb=saved.riot.swchb;
  riot.swcha_input=saved.riot.swcha_input; riot.swchb_input=saved.riot.swchb_input;
  riot.swacnt=saved.riot.swacnt; riot.swbcnt=saved.riot.swbcnt;
  riot.timer=saved.riot.timer; riot.prescale=saved.riot.prescale;
  riot.divider=saved.riot.divider; riot.underflow=saved.riot.underflow!=0;
  for(std::size_t i=0;i<2;++i) {
    impl_->joystick[i]=unpack_joystick(saved.joystick[i]);
    impl_->paddle_fire[i]=saved.paddle_fire[i]!=0;
  }
  impl_->paddle_position=saved.paddle_position;
  impl_->switches=saved.switches;
  impl_->cartridge_bank=compatible_legacy_state
      ?impl_->cartridge.initial_bank():saved.cartridge_bank;
  impl_->instruction_start=saved.instruction_start;
  impl_->elapsed_cycles=saved.elapsed_cycles;
  impl_->input_diagnostics=saved.input_diagnostics;
  impl_->error.clear();
  error.clear();
  return true;
}

bool AtariMachine::save_frame_ppm(const std::string& path,std::string& error) const {
  std::ofstream output(path,std::ios::binary);
  if (!output) {
    error = "Could not open screenshot output: " + path;
    return false;
  }
  output << "P6\n" << AtariMachine::ScreenWidth << " " << AtariMachine::NtscHeight << "\n255\n";
  for (const auto pixel : impl_->tia.pixels) {
    const char rgb[3] = {
      static_cast<char>((pixel >> 16U) & 0xffU),
      static_cast<char>((pixel >> 8U) & 0xffU),
      static_cast<char>(pixel & 0xffU)
    };
    output.write(rgb,3);
  }
  if (!output) {
    error = "Failed while writing screenshot output: " + path;
    return false;
  }
  return true;
}

} // namespace atari2600
