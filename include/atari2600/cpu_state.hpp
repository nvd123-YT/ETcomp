#pragma once

#include <cstdint>
#include <string_view>

namespace atari2600 {

class CpuBus {
public:
  virtual ~CpuBus() = default;
  virtual void begin_instruction(std::uint64_t) {}
  virtual void end_instruction(std::uint8_t) {}
  virtual void after_instruction() {}
  [[nodiscard]] virtual std::uint8_t read(std::uint16_t address,
                                          std::uint8_t cycle_offset) = 0;
  virtual void write(std::uint16_t address, std::uint8_t value,
                     std::uint8_t cycle_offset) = 0;
};

struct CpuState {
  std::uint8_t a{};
  std::uint8_t x{};
  std::uint8_t y{};
  std::uint8_t sp{0xfd};
  std::uint8_t status{0x24};
  std::uint16_t pc{};
  std::uint64_t cycles{};
};

struct CpuStepResult {
  std::uint8_t opcode{};
  std::uint8_t cycles{};
  bool supported{true};
  std::uint16_t instruction_address{};
};

struct CpuOpcodeInfo {
  std::string_view mnemonic;
  std::string_view addressing_mode;
  std::uint8_t length{1};
  std::uint8_t cycles{};
  bool page_cross_penalty{false};
  bool supported{false};
  bool conditional_branch{false};
  bool direct_jump{false};
  bool indirect_exit{false};
  bool subroutine_call{false};
  bool subroutine_return{false};
};

struct CpuFlags {
  static constexpr std::uint8_t Carry = 0x01;
  static constexpr std::uint8_t Zero = 0x02;
  static constexpr std::uint8_t InterruptDisable = 0x04;
  static constexpr std::uint8_t Decimal = 0x08;
  static constexpr std::uint8_t Break = 0x10;
  static constexpr std::uint8_t Unused = 0x20;
  static constexpr std::uint8_t Overflow = 0x40;
  static constexpr std::uint8_t Negative = 0x80;
};

} // namespace atari2600
