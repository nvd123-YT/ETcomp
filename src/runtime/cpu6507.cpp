#include "atari2600/cpu6507.hpp"

#include <array>
#include <cstdint>

namespace atari2600 {
namespace {

enum class Op : std::uint8_t {
  Invalid, ADC, AND, ASL, BCC, BCS, BEQ, BIT, BMI, BNE, BPL, BRK, BVC,
  BVS, CLC, CLD, CLI, CLV, CMP, CPX, CPY, DEC, DEX, DEY, EOR, INC, INX,
  INY, JMP, JSR, LDA, LDX, LDY, LSR, NOP, ORA, PHA, PHP, PLA, PLP, ROL,
  ROR, RTI, RTS, SBC, SEC, SED, SEI, STA, STX, STY, TAX, TAY, TSX, TXA,
  TXS, TYA
};

enum class Mode : std::uint8_t {
  Implied, Accumulator, Immediate, ZeroPage, ZeroPageX, ZeroPageY,
  Absolute, AbsoluteX, AbsoluteY, Indirect, IndexedIndirect, IndirectIndexed,
  Relative
};

enum class Access : std::uint8_t { Read, Write, ReadModifyWrite };

struct Instruction {
  Op op{Op::Invalid};
  Mode mode{Mode::Implied};
  std::uint8_t cycles{};
  bool page_penalty{false};
};

using Table = std::array<Instruction, 256>;

void put(Table& table, std::uint8_t code, Op op, Mode mode,
         std::uint8_t cycles, bool page_penalty = false) {
  table[code] = {op, mode, cycles, page_penalty};
}

const Table& instructions() {
  static const Table table = [] {
    Table t{};

    // Eight regular ALU read forms: (zp,X), zp, #imm, abs,
    // (zp),Y, zp,X, abs,Y, abs,X.
    const auto read_group = [&t](Op op, std::array<std::uint8_t, 8> codes) {
      put(t, codes[0], op, Mode::IndexedIndirect, 6);
      put(t, codes[1], op, Mode::ZeroPage, 3);
      put(t, codes[2], op, Mode::Immediate, 2);
      put(t, codes[3], op, Mode::Absolute, 4);
      put(t, codes[4], op, Mode::IndirectIndexed, 5, true);
      put(t, codes[5], op, Mode::ZeroPageX, 4);
      put(t, codes[6], op, Mode::AbsoluteY, 4, true);
      put(t, codes[7], op, Mode::AbsoluteX, 4, true);
    };
    read_group(Op::ORA, {0x01,0x05,0x09,0x0d,0x11,0x15,0x19,0x1d});
    read_group(Op::AND, {0x21,0x25,0x29,0x2d,0x31,0x35,0x39,0x3d});
    read_group(Op::EOR, {0x41,0x45,0x49,0x4d,0x51,0x55,0x59,0x5d});
    read_group(Op::ADC, {0x61,0x65,0x69,0x6d,0x71,0x75,0x79,0x7d});
    read_group(Op::LDA, {0xa1,0xa5,0xa9,0xad,0xb1,0xb5,0xb9,0xbd});
    read_group(Op::CMP, {0xc1,0xc5,0xc9,0xcd,0xd1,0xd5,0xd9,0xdd});
    read_group(Op::SBC, {0xe1,0xe5,0xe9,0xed,0xf1,0xf5,0xf9,0xfd});

    // Stores.
    put(t,0x81,Op::STA,Mode::IndexedIndirect,6);
    put(t,0x85,Op::STA,Mode::ZeroPage,3);
    put(t,0x8d,Op::STA,Mode::Absolute,4);
    put(t,0x91,Op::STA,Mode::IndirectIndexed,6);
    put(t,0x95,Op::STA,Mode::ZeroPageX,4);
    put(t,0x99,Op::STA,Mode::AbsoluteY,5);
    put(t,0x9d,Op::STA,Mode::AbsoluteX,5);

    // Index-register loads and stores.
    put(t,0xa0,Op::LDY,Mode::Immediate,2);
    put(t,0xa4,Op::LDY,Mode::ZeroPage,3);
    put(t,0xac,Op::LDY,Mode::Absolute,4);
    put(t,0xb4,Op::LDY,Mode::ZeroPageX,4);
    put(t,0xbc,Op::LDY,Mode::AbsoluteX,4,true);
    put(t,0xa2,Op::LDX,Mode::Immediate,2);
    put(t,0xa6,Op::LDX,Mode::ZeroPage,3);
    put(t,0xae,Op::LDX,Mode::Absolute,4);
    put(t,0xb6,Op::LDX,Mode::ZeroPageY,4);
    put(t,0xbe,Op::LDX,Mode::AbsoluteY,4,true);
    put(t,0x84,Op::STY,Mode::ZeroPage,3);
    put(t,0x8c,Op::STY,Mode::Absolute,4);
    put(t,0x94,Op::STY,Mode::ZeroPageX,4);
    put(t,0x86,Op::STX,Mode::ZeroPage,3);
    put(t,0x8e,Op::STX,Mode::Absolute,4);
    put(t,0x96,Op::STX,Mode::ZeroPageY,4);

    // Memory shifts and rotates.
    const auto rmw_group = [&t](Op op, std::uint8_t accumulator,
                                std::uint8_t zp, std::uint8_t absolute,
                                std::uint8_t zpx, std::uint8_t absx) {
      put(t,accumulator,op,Mode::Accumulator,2);
      put(t,zp,op,Mode::ZeroPage,5);
      put(t,absolute,op,Mode::Absolute,6);
      put(t,zpx,op,Mode::ZeroPageX,6);
      put(t,absx,op,Mode::AbsoluteX,7);
    };
    rmw_group(Op::ASL,0x0a,0x06,0x0e,0x16,0x1e);
    rmw_group(Op::ROL,0x2a,0x26,0x2e,0x36,0x3e);
    rmw_group(Op::LSR,0x4a,0x46,0x4e,0x56,0x5e);
    rmw_group(Op::ROR,0x6a,0x66,0x6e,0x76,0x7e);
    put(t,0xc6,Op::DEC,Mode::ZeroPage,5);
    put(t,0xce,Op::DEC,Mode::Absolute,6);
    put(t,0xd6,Op::DEC,Mode::ZeroPageX,6);
    put(t,0xde,Op::DEC,Mode::AbsoluteX,7);
    put(t,0xe6,Op::INC,Mode::ZeroPage,5);
    put(t,0xee,Op::INC,Mode::Absolute,6);
    put(t,0xf6,Op::INC,Mode::ZeroPageX,6);
    put(t,0xfe,Op::INC,Mode::AbsoluteX,7);

    // Branches and BIT.
    put(t,0x10,Op::BPL,Mode::Relative,2);
    put(t,0x30,Op::BMI,Mode::Relative,2);
    put(t,0x50,Op::BVC,Mode::Relative,2);
    put(t,0x70,Op::BVS,Mode::Relative,2);
    put(t,0x90,Op::BCC,Mode::Relative,2);
    put(t,0xb0,Op::BCS,Mode::Relative,2);
    put(t,0xd0,Op::BNE,Mode::Relative,2);
    put(t,0xf0,Op::BEQ,Mode::Relative,2);
    put(t,0x24,Op::BIT,Mode::ZeroPage,3);
    put(t,0x2c,Op::BIT,Mode::Absolute,4);
    put(t,0xc0,Op::CPY,Mode::Immediate,2);
    put(t,0xc4,Op::CPY,Mode::ZeroPage,3);
    put(t,0xcc,Op::CPY,Mode::Absolute,4);
    put(t,0xe0,Op::CPX,Mode::Immediate,2);
    put(t,0xe4,Op::CPX,Mode::ZeroPage,3);
    put(t,0xec,Op::CPX,Mode::Absolute,4);

    // Control flow.
    put(t,0x4c,Op::JMP,Mode::Absolute,3);
    put(t,0x6c,Op::JMP,Mode::Indirect,5);
    put(t,0x20,Op::JSR,Mode::Absolute,6);
    put(t,0x60,Op::RTS,Mode::Implied,6);
    put(t,0x40,Op::RTI,Mode::Implied,6);
    put(t,0x00,Op::BRK,Mode::Implied,7);

    // Stack operations.
    put(t,0x48,Op::PHA,Mode::Implied,3);
    put(t,0x08,Op::PHP,Mode::Implied,3);
    put(t,0x68,Op::PLA,Mode::Implied,4);
    put(t,0x28,Op::PLP,Mode::Implied,4);

    // Implied instructions and flags.
    put(t,0x18,Op::CLC,Mode::Implied,2);
    put(t,0x38,Op::SEC,Mode::Implied,2);
    put(t,0x58,Op::CLI,Mode::Implied,2);
    put(t,0x78,Op::SEI,Mode::Implied,2);
    put(t,0xb8,Op::CLV,Mode::Implied,2);
    put(t,0xd8,Op::CLD,Mode::Implied,2);
    put(t,0xf8,Op::SED,Mode::Implied,2);
    put(t,0x88,Op::DEY,Mode::Implied,2);
    put(t,0xa8,Op::TAY,Mode::Implied,2);
    put(t,0xc8,Op::INY,Mode::Implied,2);
    put(t,0xe8,Op::INX,Mode::Implied,2);
    put(t,0x8a,Op::TXA,Mode::Implied,2);
    put(t,0x9a,Op::TXS,Mode::Implied,2);
    put(t,0xaa,Op::TAX,Mode::Implied,2);
    put(t,0xba,Op::TSX,Mode::Implied,2);
    put(t,0xca,Op::DEX,Mode::Implied,2);
    put(t,0x98,Op::TYA,Mode::Implied,2);
    put(t,0xea,Op::NOP,Mode::Implied,2);

    return t;
  }();
  return table;
}

Access access_for(Op op) {
  switch (op) {
    case Op::STA: case Op::STX: case Op::STY: return Access::Write;
    case Op::ASL: case Op::LSR: case Op::ROL: case Op::ROR:
    case Op::INC: case Op::DEC: return Access::ReadModifyWrite;
    default: return Access::Read;
  }
}

struct EffectiveAddress {
  std::uint16_t address{};
  std::uint8_t value{};
  std::uint8_t data_cycle{};
  bool immediate{false};
  bool page_crossed{false};
};

std::uint16_t add_index(std::uint16_t base, std::uint8_t index) {
  return static_cast<std::uint16_t>(base + index);
}

bool is_branch(Op op) {
  return op == Op::BCC || op == Op::BCS || op == Op::BEQ || op == Op::BMI ||
         op == Op::BNE || op == Op::BPL || op == Op::BVC || op == Op::BVS;
}

std::string_view op_name(Op op) noexcept {
  switch (op) {
    case Op::ADC: return "ADC"; case Op::AND: return "AND";
    case Op::ASL: return "ASL"; case Op::BCC: return "BCC";
    case Op::BCS: return "BCS"; case Op::BEQ: return "BEQ";
    case Op::BIT: return "BIT"; case Op::BMI: return "BMI";
    case Op::BNE: return "BNE"; case Op::BPL: return "BPL";
    case Op::BRK: return "BRK"; case Op::BVC: return "BVC";
    case Op::BVS: return "BVS"; case Op::CLC: return "CLC";
    case Op::CLD: return "CLD"; case Op::CLI: return "CLI";
    case Op::CLV: return "CLV"; case Op::CMP: return "CMP";
    case Op::CPX: return "CPX"; case Op::CPY: return "CPY";
    case Op::DEC: return "DEC"; case Op::DEX: return "DEX";
    case Op::DEY: return "DEY"; case Op::EOR: return "EOR";
    case Op::INC: return "INC"; case Op::INX: return "INX";
    case Op::INY: return "INY"; case Op::JMP: return "JMP";
    case Op::JSR: return "JSR"; case Op::LDA: return "LDA";
    case Op::LDX: return "LDX"; case Op::LDY: return "LDY";
    case Op::LSR: return "LSR"; case Op::NOP: return "NOP";
    case Op::ORA: return "ORA"; case Op::PHA: return "PHA";
    case Op::PHP: return "PHP"; case Op::PLA: return "PLA";
    case Op::PLP: return "PLP"; case Op::ROL: return "ROL";
    case Op::ROR: return "ROR"; case Op::RTI: return "RTI";
    case Op::RTS: return "RTS"; case Op::SBC: return "SBC";
    case Op::SEC: return "SEC"; case Op::SED: return "SED";
    case Op::SEI: return "SEI"; case Op::STA: return "STA";
    case Op::STX: return "STX"; case Op::STY: return "STY";
    case Op::TAX: return "TAX"; case Op::TAY: return "TAY";
    case Op::TSX: return "TSX"; case Op::TXA: return "TXA";
    case Op::TXS: return "TXS"; case Op::TYA: return "TYA";
    default: return "???";
  }
}

std::string_view mode_name(Mode mode) noexcept {
  switch (mode) {
    case Mode::Implied: return "implied";
    case Mode::Accumulator: return "accumulator";
    case Mode::Immediate: return "immediate";
    case Mode::ZeroPage: return "zero-page";
    case Mode::ZeroPageX: return "zero-page-x";
    case Mode::ZeroPageY: return "zero-page-y";
    case Mode::Absolute: return "absolute";
    case Mode::AbsoluteX: return "absolute-x";
    case Mode::AbsoluteY: return "absolute-y";
    case Mode::Indirect: return "indirect";
    case Mode::IndexedIndirect: return "indexed-indirect";
    case Mode::IndirectIndexed: return "indirect-indexed";
    case Mode::Relative: return "relative";
  }
  return "unknown";
}

std::uint8_t mode_length(Mode mode) noexcept {
  switch (mode) {
    case Mode::Immediate: case Mode::ZeroPage: case Mode::ZeroPageX:
    case Mode::ZeroPageY: case Mode::IndexedIndirect: case Mode::IndirectIndexed:
    case Mode::Relative: return 2;
    case Mode::Absolute: case Mode::AbsoluteX: case Mode::AbsoluteY:
    case Mode::Indirect: return 3;
    case Mode::Implied: case Mode::Accumulator: return 1;
  }
  return 1;
}

} // namespace


CpuOpcodeInfo Cpu6507::describe_opcode(std::uint8_t opcode) noexcept {
  const auto& instruction = instructions()[opcode];
  if (instruction.op == Op::Invalid) {
    return {"???","unknown",1,0,false,false,false,false,true,false,false};
  }
  const auto op = instruction.op;
  const auto mode = instruction.mode;
  return {
      op_name(op),
      mode_name(mode),
      mode_length(mode),
      instruction.cycles,
      instruction.page_penalty,
      true,
      is_branch(op),
      op == Op::JMP && mode == Mode::Absolute,
      (op == Op::JMP && mode == Mode::Indirect) ||
          op == Op::RTS || op == Op::RTI || op == Op::BRK,
      op == Op::JSR,
      op == Op::RTS || op == Op::RTI
  };
}

std::uint8_t Cpu6507::read(CpuBus& bus, std::uint16_t address,
                           std::uint8_t offset) {
  return bus.read(static_cast<std::uint16_t>(address & 0x1fffU), offset);
}

void Cpu6507::write(CpuBus& bus, std::uint16_t address, std::uint8_t value,
                    std::uint8_t offset) {
  bus.write(static_cast<std::uint16_t>(address & 0x1fffU), value, offset);
}

std::uint8_t Cpu6507::fetch(CpuBus& bus, std::uint8_t offset) {
  const auto value = read(bus, state_.pc, offset);
  ++state_.pc;
  return value;
}

void Cpu6507::push(CpuBus& bus, std::uint8_t value, std::uint8_t offset) {
  write(bus, static_cast<std::uint16_t>(0x0100U | state_.sp), value, offset);
  --state_.sp;
}

std::uint8_t Cpu6507::pull(CpuBus& bus, std::uint8_t offset) {
  ++state_.sp;
  return read(bus, static_cast<std::uint16_t>(0x0100U | state_.sp), offset);
}

void Cpu6507::set_flag(std::uint8_t flag, bool value) noexcept {
  if (value) state_.status |= flag;
  else state_.status &= static_cast<std::uint8_t>(~flag);
  state_.status |= Unused;
  state_.status &= static_cast<std::uint8_t>(~Break);
}

void Cpu6507::set_nz(std::uint8_t value) noexcept {
  set_flag(Zero, value == 0);
  set_flag(Negative, (value & 0x80U) != 0);
}

void Cpu6507::set_state(CpuState state) noexcept {
  state.status = static_cast<std::uint8_t>((state.status | Unused) & ~Break);
  state_ = state;
}

void Cpu6507::reset(CpuBus& bus) {
  state_ = {};
  bus.begin_instruction(0);
  state_.sp = 0xfd;
  state_.status = static_cast<std::uint8_t>(InterruptDisable | Unused);
  // Reset performs seven bus cycles; the final two fetch the reset vector.
  for (std::uint8_t cycle = 0; cycle < 5; ++cycle) {
    (void)read(bus, static_cast<std::uint16_t>(0x0100U | state_.sp), cycle);
  }
  const auto low = read(bus, 0xfffc, 5);
  const auto high = read(bus, 0xfffd, 6);
  state_.pc = static_cast<std::uint16_t>(low | (static_cast<std::uint16_t>(high) << 8U));
  state_.cycles = 7;
  bus.end_instruction(7);
}

void Cpu6507::adc(std::uint8_t value) noexcept {
  const auto carry_in = static_cast<std::uint16_t>((state_.status & Carry) != 0);
  const auto binary = static_cast<std::uint16_t>(state_.a) + value + carry_in;
  const auto binary_result = static_cast<std::uint8_t>(binary);
  set_flag(Overflow, ((~(state_.a ^ value) & (state_.a ^ binary_result)) & 0x80U) != 0);

  if ((state_.status & Decimal) != 0) {
    std::uint16_t low = (state_.a & 0x0fU) + (value & 0x0fU) + carry_in;
    std::uint16_t high = (state_.a >> 4U) + (value >> 4U);
    if (low > 9U) low += 6U;
    if (low > 0x0fU) ++high;
    if (high > 9U) high += 6U;
    set_flag(Carry, high > 0x0fU);
    state_.a = static_cast<std::uint8_t>((high << 4U) | (low & 0x0fU));
    // NMOS 6502 N/Z are derived from the unadjusted binary ALU result.
    set_flag(Zero, binary_result == 0);
    set_flag(Negative, (binary_result & 0x80U) != 0);
  } else {
    set_flag(Carry, binary > 0xffU);
    state_.a = binary_result;
    set_nz(state_.a);
  }
}

void Cpu6507::sbc(std::uint8_t value) noexcept {
  const auto borrow = static_cast<int>((state_.status & Carry) == 0);
  const auto binary = static_cast<int>(state_.a) - static_cast<int>(value) - borrow;
  const auto binary_result = static_cast<std::uint8_t>(binary);
  set_flag(Carry, binary >= 0);
  set_flag(Overflow, (((state_.a ^ binary_result) & (state_.a ^ value)) & 0x80U) != 0);

  if ((state_.status & Decimal) != 0) {
    int low = static_cast<int>(state_.a & 0x0fU) -
              static_cast<int>(value & 0x0fU) - borrow;
    int high = static_cast<int>(state_.a >> 4U) - static_cast<int>(value >> 4U);
    if (low < 0) {
      low -= 6;
      --high;
    }
    if (high < 0) high -= 6;
    state_.a = static_cast<std::uint8_t>(
        ((static_cast<unsigned int>(high) << 4U) & 0xf0U) |
        (static_cast<unsigned int>(low) & 0x0fU));
    set_flag(Zero, binary_result == 0);
    set_flag(Negative, (binary_result & 0x80U) != 0);
  } else {
    state_.a = binary_result;
    set_nz(state_.a);
  }
}

CpuStepResult Cpu6507::step(CpuBus& bus) {
  bus.begin_instruction(state_.cycles);
  const auto instruction_address = state_.pc;
  const auto opcode = fetch(bus, 0);
  const auto finish = [this, &bus, opcode, instruction_address](std::uint8_t cycles,
                                           bool supported = true) {
    bus.end_instruction(cycles);
    state_.cycles += cycles;
    // Match native instruction completion: WSYNC holds the 6507 until the
    // next scanline. Omitting this hook desynchronizes TIA raster writes.
    bus.after_instruction();
    return CpuStepResult{opcode, cycles, supported, instruction_address};
  };
  const auto instruction = instructions()[opcode];
  if (instruction.op == Op::Invalid) return finish(0, false);

  const auto op = instruction.op;
  const auto mode = instruction.mode;

  if (op == Op::BRK) {
    (void)fetch(bus, 1); // BRK consumes its padding byte.
    push(bus, static_cast<std::uint8_t>(state_.pc >> 8U), 2);
    push(bus, static_cast<std::uint8_t>(state_.pc & 0xffU), 3);
    push(bus, static_cast<std::uint8_t>(state_.status | Break | Unused), 4);
    state_.status |= InterruptDisable;
    const auto low = read(bus, 0xfffe, 5);
    const auto high = read(bus, 0xffff, 6);
    state_.pc = static_cast<std::uint16_t>(low | (static_cast<std::uint16_t>(high) << 8U));
    return finish(instruction.cycles);
  }

  if (op == Op::JSR) {
    const auto low = fetch(bus, 1);
    (void)read(bus, static_cast<std::uint16_t>(0x0100U | state_.sp), 2);
    push(bus, static_cast<std::uint8_t>(state_.pc >> 8U), 3);
    push(bus, static_cast<std::uint8_t>(state_.pc & 0xffU), 4);
    const auto high = fetch(bus, 5);
    state_.pc = static_cast<std::uint16_t>(low | (static_cast<std::uint16_t>(high) << 8U));
    return finish(instruction.cycles);
  }

  if (op == Op::RTS) {
    (void)read(bus, state_.pc, 1);
    (void)read(bus, static_cast<std::uint16_t>(0x0100U | state_.sp), 2);
    const auto low = pull(bus, 3);
    const auto high = pull(bus, 4);
    const auto target = static_cast<std::uint16_t>(low | (static_cast<std::uint16_t>(high) << 8U));
    (void)read(bus, target, 5);
    state_.pc = static_cast<std::uint16_t>(target + 1U);
    return finish(instruction.cycles);
  }

  if (op == Op::RTI) {
    (void)read(bus, state_.pc, 1);
    (void)read(bus, static_cast<std::uint16_t>(0x0100U | state_.sp), 2);
    state_.status = static_cast<std::uint8_t>((pull(bus, 3) | Unused) & ~Break);
    const auto low = pull(bus, 4);
    const auto high = pull(bus, 5);
    state_.pc = static_cast<std::uint16_t>(low | (static_cast<std::uint16_t>(high) << 8U));
    return finish(instruction.cycles);
  }

  if (op == Op::JMP) {
    const auto low = fetch(bus, 1);
    const auto high = fetch(bus, 2);
    const auto target = static_cast<std::uint16_t>(low | (static_cast<std::uint16_t>(high) << 8U));
    if (mode == Mode::Absolute) {
      state_.pc = target;
    } else {
      const auto target_low = read(bus, target, 3);
      // Preserve the NMOS 6502 JMP ($xxFF) page-wrap bug.
      const auto high_address = static_cast<std::uint16_t>(
          (target & 0xff00U) | static_cast<std::uint8_t>(target + 1U));
      const auto target_high = read(bus, high_address, 4);
      state_.pc = static_cast<std::uint16_t>(
          target_low | (static_cast<std::uint16_t>(target_high) << 8U));
    }
    return finish(instruction.cycles);
  }

  if (is_branch(op)) {
    const auto displacement = static_cast<std::int8_t>(fetch(bus, 1));
    bool take = false;
    switch (op) {
      case Op::BCC: take = (state_.status & Carry) == 0; break;
      case Op::BCS: take = (state_.status & Carry) != 0; break;
      case Op::BEQ: take = (state_.status & Zero) != 0; break;
      case Op::BMI: take = (state_.status & Negative) != 0; break;
      case Op::BNE: take = (state_.status & Zero) == 0; break;
      case Op::BPL: take = (state_.status & Negative) == 0; break;
      case Op::BVC: take = (state_.status & Overflow) == 0; break;
      case Op::BVS: take = (state_.status & Overflow) != 0; break;
      default: break;
    }
    auto used = instruction.cycles;
    if (take) {
      const auto before = state_.pc;
      (void)read(bus, state_.pc, 2);
      state_.pc = static_cast<std::uint16_t>(state_.pc + displacement);
      ++used;
      if ((before & 0xff00U) != (state_.pc & 0xff00U)) {
        (void)read(bus, static_cast<std::uint16_t>(
            (before & 0xff00U) | (state_.pc & 0x00ffU)), 3);
        ++used;
      }
    }
    return finish(used);
  }

  if (mode == Mode::Implied || mode == Mode::Accumulator) {
    (void)read(bus, state_.pc, 1);
    auto value = state_.a;
    switch (op) {
      case Op::CLC: set_flag(Carry,false); break;
      case Op::CLD: set_flag(Decimal,false); break;
      case Op::CLI: set_flag(InterruptDisable,false); break;
      case Op::CLV: set_flag(Overflow,false); break;
      case Op::SEC: set_flag(Carry,true); break;
      case Op::SED: set_flag(Decimal,true); break;
      case Op::SEI: set_flag(InterruptDisable,true); break;
      case Op::DEX: --state_.x; set_nz(state_.x); break;
      case Op::DEY: --state_.y; set_nz(state_.y); break;
      case Op::INX: ++state_.x; set_nz(state_.x); break;
      case Op::INY: ++state_.y; set_nz(state_.y); break;
      case Op::TAX: state_.x = state_.a; set_nz(state_.x); break;
      case Op::TAY: state_.y = state_.a; set_nz(state_.y); break;
      case Op::TSX: state_.x = state_.sp; set_nz(state_.x); break;
      case Op::TXA: state_.a = state_.x; set_nz(state_.a); break;
      case Op::TXS: state_.sp = state_.x; break;
      case Op::TYA: state_.a = state_.y; set_nz(state_.a); break;
      case Op::PHA: push(bus,state_.a,2); break;
      case Op::PHP: push(bus,static_cast<std::uint8_t>(state_.status | Break | Unused),2); break;
      case Op::PLA:
        (void)read(bus, static_cast<std::uint16_t>(0x0100U | state_.sp), 2);
        state_.a = pull(bus,3); set_nz(state_.a); break;
      case Op::PLP:
        (void)read(bus, static_cast<std::uint16_t>(0x0100U | state_.sp), 2);
        state_.status = static_cast<std::uint8_t>((pull(bus,3) | Unused) & ~Break); break;
      case Op::ASL: case Op::LSR: case Op::ROL: case Op::ROR:
        if (op == Op::ASL) {
          set_flag(Carry,(value & 0x80U) != 0);
          value = static_cast<std::uint8_t>(value << 1U);
        } else if (op == Op::LSR) {
          set_flag(Carry,(value & 0x01U) != 0);
          value = static_cast<std::uint8_t>(value >> 1U);
        } else if (op == Op::ROL) {
          const auto carry = static_cast<std::uint8_t>((state_.status & Carry) != 0);
          set_flag(Carry,(value & 0x80U) != 0);
          value = static_cast<std::uint8_t>((value << 1U) | carry);
        } else {
          const auto carry = static_cast<std::uint8_t>((state_.status & Carry) != 0);
          set_flag(Carry,(value & 0x01U) != 0);
          value = static_cast<std::uint8_t>((value >> 1U) | (carry << 7U));
        }
        state_.a = value; set_nz(state_.a); break;
      case Op::NOP: break;
      default: return finish(0, false);
    }
    return finish(instruction.cycles);
  }

  // Resolve the effective address and bus timing for memory operations.
  const auto access = access_for(op);
  EffectiveAddress ea{};
  std::uint8_t used = instruction.cycles;
  switch (mode) {
    case Mode::Immediate:
      ea.value = fetch(bus,1); ea.immediate = true; ea.data_cycle = 1; break;
    case Mode::ZeroPage:
      ea.address = fetch(bus,1); ea.data_cycle = 2; break;
    case Mode::ZeroPageX: case Mode::ZeroPageY: {
      const auto base = fetch(bus,1);
      (void)read(bus,base,2);
      const auto index = mode == Mode::ZeroPageX ? state_.x : state_.y;
      ea.address = static_cast<std::uint8_t>(base + index);
      ea.data_cycle = 3;
      break;
    }
    case Mode::Absolute: {
      const auto low = fetch(bus,1);
      const auto high = fetch(bus,2);
      ea.address = static_cast<std::uint16_t>(low | (static_cast<std::uint16_t>(high) << 8U));
      ea.data_cycle = 3;
      break;
    }
    case Mode::AbsoluteX: case Mode::AbsoluteY: {
      const auto low = fetch(bus,1);
      const auto high = fetch(bus,2);
      const auto base = static_cast<std::uint16_t>(low | (static_cast<std::uint16_t>(high) << 8U));
      const auto index = mode == Mode::AbsoluteX ? state_.x : state_.y;
      ea.address = add_index(base,index);
      ea.page_crossed = (base & 0xff00U) != (ea.address & 0xff00U);
      const bool needs_dummy = access != Access::Read || ea.page_crossed;
      if (needs_dummy) {
        (void)read(bus,static_cast<std::uint16_t>(
            (base & 0xff00U) | (ea.address & 0x00ffU)),3);
      }
      ea.data_cycle = needs_dummy ? 4 : 3;
      if (instruction.page_penalty && ea.page_crossed) ++used;
      break;
    }
    case Mode::IndexedIndirect: {
      const auto zp = fetch(bus,1);
      (void)read(bus,zp,2);
      const auto ptr = static_cast<std::uint8_t>(zp + state_.x);
      const auto low = read(bus,ptr,3);
      const auto high = read(bus,static_cast<std::uint8_t>(ptr + 1U),4);
      ea.address = static_cast<std::uint16_t>(low | (static_cast<std::uint16_t>(high) << 8U));
      ea.data_cycle = 5;
      break;
    }
    case Mode::IndirectIndexed: {
      const auto zp = fetch(bus,1);
      const auto low = read(bus,zp,2);
      const auto high = read(bus,static_cast<std::uint8_t>(zp + 1U),3);
      const auto base = static_cast<std::uint16_t>(low | (static_cast<std::uint16_t>(high) << 8U));
      ea.address = add_index(base,state_.y);
      ea.page_crossed = (base & 0xff00U) != (ea.address & 0xff00U);
      const bool needs_dummy = access != Access::Read || ea.page_crossed;
      if (needs_dummy) {
        (void)read(bus,static_cast<std::uint16_t>(
            (base & 0xff00U) | (ea.address & 0x00ffU)),4);
      }
      ea.data_cycle = needs_dummy ? 5 : 4;
      if (instruction.page_penalty && ea.page_crossed) ++used;
      break;
    }
    default: return finish(0, false);
  }

  std::uint8_t value = ea.value;
  if (!ea.immediate && access != Access::Write) {
    value = read(bus,ea.address,ea.data_cycle);
  }

  const auto compare = [this](std::uint8_t reg, std::uint8_t operand) {
    const auto result = static_cast<std::uint8_t>(reg - operand);
    set_flag(Carry,reg >= operand);
    set_nz(result);
  };

  switch (op) {
    case Op::ADC: adc(value); break;
    case Op::AND: state_.a &= value; set_nz(state_.a); break;
    case Op::BIT:
      set_flag(Zero,(state_.a & value) == 0);
      set_flag(Negative,(value & 0x80U) != 0);
      set_flag(Overflow,(value & 0x40U) != 0);
      break;
    case Op::CMP: compare(state_.a,value); break;
    case Op::CPX: compare(state_.x,value); break;
    case Op::CPY: compare(state_.y,value); break;
    case Op::EOR: state_.a ^= value; set_nz(state_.a); break;
    case Op::LDA: state_.a = value; set_nz(state_.a); break;
    case Op::LDX: state_.x = value; set_nz(state_.x); break;
    case Op::LDY: state_.y = value; set_nz(state_.y); break;
    case Op::ORA: state_.a |= value; set_nz(state_.a); break;
    case Op::SBC: sbc(value); break;
    case Op::STA: write(bus,ea.address,state_.a,ea.data_cycle); break;
    case Op::STX: write(bus,ea.address,state_.x,ea.data_cycle); break;
    case Op::STY: write(bus,ea.address,state_.y,ea.data_cycle); break;
    case Op::ASL: case Op::LSR: case Op::ROL: case Op::ROR:
    case Op::INC: case Op::DEC: {
      auto result = value;
      if (op == Op::ASL) {
        set_flag(Carry,(value & 0x80U) != 0); result = static_cast<std::uint8_t>(value << 1U);
      } else if (op == Op::LSR) {
        set_flag(Carry,(value & 0x01U) != 0); result = static_cast<std::uint8_t>(value >> 1U);
      } else if (op == Op::ROL) {
        const auto carry = static_cast<std::uint8_t>((state_.status & Carry) != 0);
        set_flag(Carry,(value & 0x80U) != 0); result = static_cast<std::uint8_t>((value << 1U) | carry);
      } else if (op == Op::ROR) {
        const auto carry = static_cast<std::uint8_t>((state_.status & Carry) != 0);
        set_flag(Carry,(value & 0x01U) != 0); result = static_cast<std::uint8_t>((value >> 1U) | (carry << 7U));
      } else if (op == Op::INC) {
        result = static_cast<std::uint8_t>(value + 1U);
      } else {
        result = static_cast<std::uint8_t>(value - 1U);
      }
      write(bus,ea.address,value,static_cast<std::uint8_t>(ea.data_cycle + 1U));
      write(bus,ea.address,result,static_cast<std::uint8_t>(ea.data_cycle + 2U));
      set_nz(result);
      break;
    }
    default: return finish(0, false);
  }

  return finish(used);
}

} // namespace atari2600
