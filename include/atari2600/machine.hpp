#pragma once

#include "atari2600/cartridge.hpp"
#include "atari2600/cpu_state.hpp"

#include <cstdint>
#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace atari2600 {

struct JoystickState {
  bool up{};
  bool down{};
  bool left{};
  bool right{};
  bool fire{};
};

struct PaddleState {
  std::uint8_t position{128};
  bool fire{};
};

struct InputDiagnostics {
  std::uint64_t swcha_reads{};
  std::uint64_t swchb_reads{};
  std::uint64_t reset_asserted_reads{};
  std::uint64_t select_asserted_reads{};
  std::uint8_t last_swcha{0xff};
  std::uint8_t last_swchb{0xff};
};

struct MachineRunResult {
  bool ok{true};
  bool frame_advanced{false};
  std::uint64_t instructions{};
  std::uint64_t cpu_cycles{};
  std::string error;
};

// First playable-system integration target: 13-bit Atari address decoding,
// cycle-synchronized TIA/RIOT access, and a software-rendered 160-pixel raster.
// This currently supports 2 KiB/4 KiB linear, 8 KiB F8, and 16 KiB F6 cartridges.
class AtariMachine final : private CpuBus {
public:
  static constexpr int ScreenWidth = 160;
  static constexpr int NtscHeight = 262;
  static constexpr int NtscFirstVisibleLine = 37;
  static constexpr int NtscVisibleHeight = 192;

  AtariMachine();
  ~AtariMachine();
  AtariMachine(AtariMachine&&) noexcept;
  AtariMachine& operator=(AtariMachine&&) noexcept;
  AtariMachine(const AtariMachine&) = delete;
  AtariMachine& operator=(const AtariMachine&) = delete;

  [[nodiscard]] bool load(Cartridge cartridge);
  void reset();
  [[nodiscard]] bool loaded() const noexcept;
  [[nodiscard]] const Cartridge& cartridge() const noexcept;
  [[nodiscard]] std::uint8_t cartridge_bank() const noexcept;
  // Native dispatchers call this when an instruction begins at a cartridge
  // hotspot, matching the fetch-side bank switch performed by the interpreter.
  void activate_cartridge_hotspot(std::uint16_t address) noexcept;
  [[nodiscard]] const CpuState& cpu_state() const noexcept;
  [[nodiscard]] CpuState& native_cpu_state() noexcept;
  [[nodiscard]] CpuBus& native_cpu_bus() noexcept;
  [[nodiscard]] std::span<const std::uint32_t> framebuffer() const noexcept;
  [[nodiscard]] std::vector<float> take_audio_samples();
  [[nodiscard]] std::uint64_t frame_count() const noexcept;
  [[nodiscard]] std::uint64_t cpu_cycles() const noexcept;
  [[nodiscard]] std::string_view last_error() const noexcept;
  [[nodiscard]] InputDiagnostics input_diagnostics() const noexcept;
  [[nodiscard]] bool save_state(std::vector<std::uint8_t>& bytes, std::string& error) const;
  [[nodiscard]] bool load_state(std::span<const std::uint8_t> bytes, std::string& error);

  void set_joystick(unsigned player, JoystickState state);
  // Paddle indices 0/1 are on controller port 0; 2/3 are on port 1.
  // Positions range from 0 (fast charge) to 255 (slow charge).
  void set_paddle(unsigned paddle, std::uint8_t position);
  void set_paddle_fire(unsigned player, bool pressed);
  [[nodiscard]] std::uint8_t paddle_position(unsigned paddle) const noexcept;
  void set_console_switches(std::uint8_t active_low_switches) noexcept;

  [[nodiscard]] CpuStepResult step_instruction();
  [[nodiscard]] MachineRunResult run_frame(std::uint64_t max_cpu_cycles = 40000);
  // Executes only generated native block functions. A zero return from the
  // dispatcher means the current PC has no compiled block.
  [[nodiscard]] MachineRunResult run_native_frame(
      std::size_t (*dispatcher)(AtariMachine&),
      std::uint64_t max_cpu_cycles = 40000);
  // Prefer generated blocks, but execute a single reference instruction whenever
  // control flow reaches an address without a generated block. This covers
  // RTS/indirect targets and code paths created or copied at runtime.
  [[nodiscard]] MachineRunResult run_native_frame_with_fallback(
      std::size_t (*dispatcher)(AtariMachine&),
      std::uint64_t max_cpu_cycles = 40000);
  [[nodiscard]] MachineRunResult run_native_frames(
      std::size_t (*dispatcher)(AtariMachine&), std::uint32_t frames,
      std::uint64_t max_cpu_cycles_per_frame = 40000);
  [[nodiscard]] MachineRunResult run_frames(std::uint32_t frames,
                                            std::uint64_t max_cpu_cycles_per_frame = 40000);
  [[nodiscard]] bool save_frame_ppm(const std::string& path,
                                    std::string& error) const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;

  void begin_instruction(std::uint64_t total_cycles) override;
  void end_instruction(std::uint8_t cycles) override;
  [[nodiscard]] std::uint8_t read(std::uint16_t address,
                                  std::uint8_t cycle_offset) override;
  void write(std::uint16_t address, std::uint8_t value,
             std::uint8_t cycle_offset) override;
  void after_instruction() override;
};

} // namespace atari2600
