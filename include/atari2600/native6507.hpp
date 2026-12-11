#pragma once

#include "atari2600/cpu_state.hpp"

#include <array>
#include <cstdint>

namespace atari2600::native {

enum class Operation : std::uint8_t {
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

struct InstructionDef {
  Operation operation{Operation::Invalid};
  Mode mode{Mode::Implied};
  std::uint8_t length{1};
  std::uint8_t cycles{};
  bool page_penalty{false};
};

using InstructionTable = std::array<InstructionDef,256>;

[[nodiscard]] constexpr InstructionTable make_instruction_table() {
  InstructionTable table{};
  const auto put = [&table](std::uint8_t code,Operation operation,Mode mode,
                            std::uint8_t cycles,bool page_penalty=false) {
    table[code]={operation,mode,
        static_cast<std::uint8_t>(
          mode==Mode::Implied || mode==Mode::Accumulator ? 1 :
          mode==Mode::Absolute || mode==Mode::AbsoluteX ||
          mode==Mode::AbsoluteY || mode==Mode::Indirect ? 3 : 2),
        cycles,page_penalty};
  };
  const auto read_group = [&put](Operation operation,
                                  std::array<std::uint8_t,8> codes) {
    put(codes[0],operation,Mode::IndexedIndirect,6);
    put(codes[1],operation,Mode::ZeroPage,3);
    put(codes[2],operation,Mode::Immediate,2);
    put(codes[3],operation,Mode::Absolute,4);
    put(codes[4],operation,Mode::IndirectIndexed,5,true);
    put(codes[5],operation,Mode::ZeroPageX,4);
    put(codes[6],operation,Mode::AbsoluteY,4,true);
    put(codes[7],operation,Mode::AbsoluteX,4,true);
  };

  read_group(Operation::ORA,{0x01,0x05,0x09,0x0d,0x11,0x15,0x19,0x1d});
  read_group(Operation::AND,{0x21,0x25,0x29,0x2d,0x31,0x35,0x39,0x3d});
  read_group(Operation::EOR,{0x41,0x45,0x49,0x4d,0x51,0x55,0x59,0x5d});
  read_group(Operation::ADC,{0x61,0x65,0x69,0x6d,0x71,0x75,0x79,0x7d});
  read_group(Operation::LDA,{0xa1,0xa5,0xa9,0xad,0xb1,0xb5,0xb9,0xbd});
  read_group(Operation::CMP,{0xc1,0xc5,0xc9,0xcd,0xd1,0xd5,0xd9,0xdd});
  read_group(Operation::SBC,{0xe1,0xe5,0xe9,0xed,0xf1,0xf5,0xf9,0xfd});

  put(0x81,Operation::STA,Mode::IndexedIndirect,6);
  put(0x85,Operation::STA,Mode::ZeroPage,3);
  put(0x8d,Operation::STA,Mode::Absolute,4);
  put(0x91,Operation::STA,Mode::IndirectIndexed,6);
  put(0x95,Operation::STA,Mode::ZeroPageX,4);
  put(0x99,Operation::STA,Mode::AbsoluteY,5);
  put(0x9d,Operation::STA,Mode::AbsoluteX,5);

  put(0xa0,Operation::LDY,Mode::Immediate,2);
  put(0xa4,Operation::LDY,Mode::ZeroPage,3);
  put(0xac,Operation::LDY,Mode::Absolute,4);
  put(0xb4,Operation::LDY,Mode::ZeroPageX,4);
  put(0xbc,Operation::LDY,Mode::AbsoluteX,4,true);
  put(0xa2,Operation::LDX,Mode::Immediate,2);
  put(0xa6,Operation::LDX,Mode::ZeroPage,3);
  put(0xae,Operation::LDX,Mode::Absolute,4);
  put(0xb6,Operation::LDX,Mode::ZeroPageY,4);
  put(0xbe,Operation::LDX,Mode::AbsoluteY,4,true);
  put(0x84,Operation::STY,Mode::ZeroPage,3);
  put(0x8c,Operation::STY,Mode::Absolute,4);
  put(0x94,Operation::STY,Mode::ZeroPageX,4);
  put(0x86,Operation::STX,Mode::ZeroPage,3);
  put(0x8e,Operation::STX,Mode::Absolute,4);
  put(0x96,Operation::STX,Mode::ZeroPageY,4);

  const auto rmw_group = [&put](Operation operation,std::uint8_t accumulator,
      std::uint8_t zero_page,std::uint8_t absolute,std::uint8_t zero_page_x,
      std::uint8_t absolute_x) {
    put(accumulator,operation,Mode::Accumulator,2);
    put(zero_page,operation,Mode::ZeroPage,5);
    put(absolute,operation,Mode::Absolute,6);
    put(zero_page_x,operation,Mode::ZeroPageX,6);
    put(absolute_x,operation,Mode::AbsoluteX,7);
  };
  rmw_group(Operation::ASL,0x0a,0x06,0x0e,0x16,0x1e);
  rmw_group(Operation::ROL,0x2a,0x26,0x2e,0x36,0x3e);
  rmw_group(Operation::LSR,0x4a,0x46,0x4e,0x56,0x5e);
  rmw_group(Operation::ROR,0x6a,0x66,0x6e,0x76,0x7e);
  put(0xc6,Operation::DEC,Mode::ZeroPage,5);
  put(0xce,Operation::DEC,Mode::Absolute,6);
  put(0xd6,Operation::DEC,Mode::ZeroPageX,6);
  put(0xde,Operation::DEC,Mode::AbsoluteX,7);
  put(0xe6,Operation::INC,Mode::ZeroPage,5);
  put(0xee,Operation::INC,Mode::Absolute,6);
  put(0xf6,Operation::INC,Mode::ZeroPageX,6);
  put(0xfe,Operation::INC,Mode::AbsoluteX,7);

  put(0x10,Operation::BPL,Mode::Relative,2);
  put(0x30,Operation::BMI,Mode::Relative,2);
  put(0x50,Operation::BVC,Mode::Relative,2);
  put(0x70,Operation::BVS,Mode::Relative,2);
  put(0x90,Operation::BCC,Mode::Relative,2);
  put(0xb0,Operation::BCS,Mode::Relative,2);
  put(0xd0,Operation::BNE,Mode::Relative,2);
  put(0xf0,Operation::BEQ,Mode::Relative,2);
  put(0x24,Operation::BIT,Mode::ZeroPage,3);
  put(0x2c,Operation::BIT,Mode::Absolute,4);
  put(0xc0,Operation::CPY,Mode::Immediate,2);
  put(0xc4,Operation::CPY,Mode::ZeroPage,3);
  put(0xcc,Operation::CPY,Mode::Absolute,4);
  put(0xe0,Operation::CPX,Mode::Immediate,2);
  put(0xe4,Operation::CPX,Mode::ZeroPage,3);
  put(0xec,Operation::CPX,Mode::Absolute,4);

  put(0x4c,Operation::JMP,Mode::Absolute,3);
  put(0x6c,Operation::JMP,Mode::Indirect,5);
  put(0x20,Operation::JSR,Mode::Absolute,6);
  put(0x60,Operation::RTS,Mode::Implied,6);
  put(0x40,Operation::RTI,Mode::Implied,6);
  put(0x00,Operation::BRK,Mode::Implied,7);

  put(0x48,Operation::PHA,Mode::Implied,3);
  put(0x08,Operation::PHP,Mode::Implied,3);
  put(0x68,Operation::PLA,Mode::Implied,4);
  put(0x28,Operation::PLP,Mode::Implied,4);

  put(0x18,Operation::CLC,Mode::Implied,2);
  put(0x38,Operation::SEC,Mode::Implied,2);
  put(0x58,Operation::CLI,Mode::Implied,2);
  put(0x78,Operation::SEI,Mode::Implied,2);
  put(0xb8,Operation::CLV,Mode::Implied,2);
  put(0xd8,Operation::CLD,Mode::Implied,2);
  put(0xf8,Operation::SED,Mode::Implied,2);
  put(0x88,Operation::DEY,Mode::Implied,2);
  put(0xa8,Operation::TAY,Mode::Implied,2);
  put(0xc8,Operation::INY,Mode::Implied,2);
  put(0xe8,Operation::INX,Mode::Implied,2);
  put(0x8a,Operation::TXA,Mode::Implied,2);
  put(0x9a,Operation::TXS,Mode::Implied,2);
  put(0xaa,Operation::TAX,Mode::Implied,2);
  put(0xba,Operation::TSX,Mode::Implied,2);
  put(0xca,Operation::DEX,Mode::Implied,2);
  put(0x98,Operation::TYA,Mode::Implied,2);
  put(0xea,Operation::NOP,Mode::Implied,2);

  return table;
}

inline constexpr auto kInstructionTable=make_instruction_table();

inline void set_flag(CpuState& state,std::uint8_t flag,bool value) noexcept {
  if (value) state.status|=flag;
  else state.status=static_cast<std::uint8_t>(state.status&~flag);
  state.status=static_cast<std::uint8_t>((state.status|CpuFlags::Unused)&~CpuFlags::Break);
}

inline void set_nz(CpuState& state,std::uint8_t value) noexcept {
  set_flag(state,CpuFlags::Zero,value==0);
  set_flag(state,CpuFlags::Negative,(value&0x80U)!=0);
}

inline void adc(CpuState& state,std::uint8_t value) noexcept {
  const auto carry=static_cast<std::uint16_t>((state.status&CpuFlags::Carry)!=0);
  const auto binary=static_cast<std::uint16_t>(state.a)+value+carry;
  const auto binary_result=static_cast<std::uint8_t>(binary);
  set_flag(state,CpuFlags::Overflow,
      ((~(state.a^value)&(state.a^binary_result))&0x80U)!=0);
  if ((state.status&CpuFlags::Decimal)!=0) {
    std::uint16_t low=(state.a&0x0fU)+(value&0x0fU)+carry;
    std::uint16_t high=(state.a>>4U)+(value>>4U);
    if (low>9U) low+=6U;
    if (low>0x0fU) ++high;
    if (high>9U) high+=6U;
    set_flag(state,CpuFlags::Carry,high>0x0fU);
    state.a=static_cast<std::uint8_t>((high<<4U)|(low&0x0fU));
    set_flag(state,CpuFlags::Zero,binary_result==0);
    set_flag(state,CpuFlags::Negative,(binary_result&0x80U)!=0);
  } else {
    set_flag(state,CpuFlags::Carry,binary>0xffU);
    state.a=binary_result;
    set_nz(state,state.a);
  }
}

inline void sbc(CpuState& state,std::uint8_t value) noexcept {
  const auto borrow=static_cast<int>((state.status&CpuFlags::Carry)==0);
  const auto binary=static_cast<int>(state.a)-static_cast<int>(value)-borrow;
  const auto binary_result=static_cast<std::uint8_t>(binary);
  set_flag(state,CpuFlags::Carry,binary>=0);
  set_flag(state,CpuFlags::Overflow,
      (((state.a^binary_result)&(state.a^value))&0x80U)!=0);
  if ((state.status&CpuFlags::Decimal)!=0) {
    int low=static_cast<int>(state.a&0x0fU)-static_cast<int>(value&0x0fU)-borrow;
    int high=static_cast<int>(state.a>>4U)-static_cast<int>(value>>4U);
    if (low<0) { low-=6; --high; }
    if (high<0) high-=6;
    state.a=static_cast<std::uint8_t>(
        ((static_cast<unsigned int>(high)<<4U)&0xf0U)|
        (static_cast<unsigned int>(low)&0x0fU));
    set_flag(state,CpuFlags::Zero,binary_result==0);
    set_flag(state,CpuFlags::Negative,(binary_result&0x80U)!=0);
  } else {
    state.a=binary_result;
    set_nz(state,state.a);
  }
}

inline void push(CpuState& state,CpuBus& bus,std::uint8_t value,
                 std::uint8_t cycle) {
  bus.write(static_cast<std::uint16_t>(0x0100U|state.sp),value,cycle);
  --state.sp;
}

inline std::uint8_t pull(CpuState& state,CpuBus& bus,std::uint8_t cycle) {
  ++state.sp;
  return bus.read(static_cast<std::uint16_t>(0x0100U|state.sp),cycle);
}

template<std::uint8_t Opcode>
inline void execute(CpuState& state,CpuBus& bus,std::uint16_t instruction_address,
                    std::uint8_t operand_low,std::uint8_t operand_high) {
  constexpr auto instruction=kInstructionTable[Opcode];
  static_assert(instruction.operation!=Operation::Invalid,
                "Native translation requested for an unsupported opcode.");

  bus.begin_instruction(state.cycles);
  (void)bus.read(instruction_address,0);
  if constexpr (instruction.length>1) {
    (void)bus.read(static_cast<std::uint16_t>(instruction_address+1U),1);
  }
  if constexpr (instruction.length>2 && instruction.operation!=Operation::JSR) {
    (void)bus.read(static_cast<std::uint16_t>(instruction_address+2U),2);
  }
  state.pc=static_cast<std::uint16_t>(instruction_address+instruction.length);
  std::uint8_t cycles=instruction.cycles;

  const auto finish=[&](std::uint8_t used) {
    bus.end_instruction(used);
    state.cycles+=used;
    bus.after_instruction();
  };

  if constexpr (instruction.operation==Operation::BRK) {
    (void)bus.read(static_cast<std::uint16_t>(instruction_address+1U),1);
    state.pc=static_cast<std::uint16_t>(instruction_address+2U);
    push(state,bus,static_cast<std::uint8_t>(state.pc>>8U),2);
    push(state,bus,static_cast<std::uint8_t>(state.pc),3);
    push(state,bus,static_cast<std::uint8_t>(state.status|CpuFlags::Break|CpuFlags::Unused),4);
    state.status|=CpuFlags::InterruptDisable;
    const auto low=bus.read(0xfffe,5);
    const auto high=bus.read(0xffff,6);
    state.pc=static_cast<std::uint16_t>(low|(static_cast<std::uint16_t>(high)<<8U));
    finish(cycles);
    return;
  } else if constexpr (instruction.operation==Operation::JSR) {
    (void)bus.read(static_cast<std::uint16_t>(0x0100U|state.sp),2);
    const auto return_address=static_cast<std::uint16_t>(instruction_address+2U);
    push(state,bus,static_cast<std::uint8_t>(return_address>>8U),3);
    push(state,bus,static_cast<std::uint8_t>(return_address),4);
    (void)bus.read(static_cast<std::uint16_t>(instruction_address+2U),5);
    state.pc=static_cast<std::uint16_t>(operand_low|
        (static_cast<std::uint16_t>(operand_high)<<8U));
    finish(cycles);
    return;
  } else if constexpr (instruction.operation==Operation::RTS) {
    (void)bus.read(static_cast<std::uint16_t>(instruction_address+1U),1);
    (void)bus.read(static_cast<std::uint16_t>(0x0100U|state.sp),2);
    const auto low=pull(state,bus,3);
    const auto high=pull(state,bus,4);
    const auto target=static_cast<std::uint16_t>(low|
        (static_cast<std::uint16_t>(high)<<8U));
    (void)bus.read(target,5);
    state.pc=static_cast<std::uint16_t>(target+1U);
    finish(cycles);
    return;
  } else if constexpr (instruction.operation==Operation::RTI) {
    (void)bus.read(static_cast<std::uint16_t>(instruction_address+1U),1);
    (void)bus.read(static_cast<std::uint16_t>(0x0100U|state.sp),2);
    state.status=static_cast<std::uint8_t>(
        (pull(state,bus,3)|CpuFlags::Unused)&~CpuFlags::Break);
    const auto low=pull(state,bus,4);
    const auto high=pull(state,bus,5);
    state.pc=static_cast<std::uint16_t>(low|
        (static_cast<std::uint16_t>(high)<<8U));
    finish(cycles);
    return;
  } else if constexpr (instruction.operation==Operation::JMP) {
    const auto pointer=static_cast<std::uint16_t>(operand_low|
        (static_cast<std::uint16_t>(operand_high)<<8U));
    if constexpr (instruction.mode==Mode::Absolute) {
      state.pc=pointer;
    } else {
      const auto low=bus.read(pointer,3);
      const auto high_address=static_cast<std::uint16_t>(
          (pointer&0xff00U)|static_cast<std::uint8_t>(pointer+1U));
      const auto high=bus.read(high_address,4);
      state.pc=static_cast<std::uint16_t>(low|
          (static_cast<std::uint16_t>(high)<<8U));
    }
    finish(cycles);
    return;
  } else if constexpr (
      instruction.operation==Operation::BCC || instruction.operation==Operation::BCS ||
      instruction.operation==Operation::BEQ || instruction.operation==Operation::BMI ||
      instruction.operation==Operation::BNE || instruction.operation==Operation::BPL ||
      instruction.operation==Operation::BVC || instruction.operation==Operation::BVS) {
    bool take=false;
    if constexpr (instruction.operation==Operation::BCC) take=(state.status&CpuFlags::Carry)==0;
    else if constexpr (instruction.operation==Operation::BCS) take=(state.status&CpuFlags::Carry)!=0;
    else if constexpr (instruction.operation==Operation::BEQ) take=(state.status&CpuFlags::Zero)!=0;
    else if constexpr (instruction.operation==Operation::BMI) take=(state.status&CpuFlags::Negative)!=0;
    else if constexpr (instruction.operation==Operation::BNE) take=(state.status&CpuFlags::Zero)==0;
    else if constexpr (instruction.operation==Operation::BPL) take=(state.status&CpuFlags::Negative)==0;
    else if constexpr (instruction.operation==Operation::BVC) take=(state.status&CpuFlags::Overflow)==0;
    else if constexpr (instruction.operation==Operation::BVS) take=(state.status&CpuFlags::Overflow)!=0;
    if (take) {
      const auto before=state.pc;
      const auto displacement=static_cast<std::int8_t>(operand_low);
      state.pc=static_cast<std::uint16_t>(state.pc+displacement);
      (void)bus.read(before,2);
      ++cycles;
      if ((before&0xff00U)!=(state.pc&0xff00U)) {
        (void)bus.read(static_cast<std::uint16_t>(
            (before&0xff00U)|(state.pc&0x00ffU)),3);
        ++cycles;
      }
    }
    finish(cycles);
    return;
  } else if constexpr (instruction.mode==Mode::Implied ||
                       instruction.mode==Mode::Accumulator) {
    (void)bus.read(static_cast<std::uint16_t>(instruction_address+1U),1);
    auto value=state.a;
    if constexpr (instruction.operation==Operation::CLC) set_flag(state,CpuFlags::Carry,false);
    else if constexpr (instruction.operation==Operation::SEC) set_flag(state,CpuFlags::Carry,true);
    else if constexpr (instruction.operation==Operation::CLD) set_flag(state,CpuFlags::Decimal,false);
    else if constexpr (instruction.operation==Operation::SED) set_flag(state,CpuFlags::Decimal,true);
    else if constexpr (instruction.operation==Operation::CLI) set_flag(state,CpuFlags::InterruptDisable,false);
    else if constexpr (instruction.operation==Operation::SEI) set_flag(state,CpuFlags::InterruptDisable,true);
    else if constexpr (instruction.operation==Operation::CLV) set_flag(state,CpuFlags::Overflow,false);
    else if constexpr (instruction.operation==Operation::DEX) { --state.x; set_nz(state,state.x); }
    else if constexpr (instruction.operation==Operation::DEY) { --state.y; set_nz(state,state.y); }
    else if constexpr (instruction.operation==Operation::INX) { ++state.x; set_nz(state,state.x); }
    else if constexpr (instruction.operation==Operation::INY) { ++state.y; set_nz(state,state.y); }
    else if constexpr (instruction.operation==Operation::TAX) { state.x=state.a; set_nz(state,state.x); }
    else if constexpr (instruction.operation==Operation::TAY) { state.y=state.a; set_nz(state,state.y); }
    else if constexpr (instruction.operation==Operation::TSX) { state.x=state.sp; set_nz(state,state.x); }
    else if constexpr (instruction.operation==Operation::TXA) { state.a=state.x; set_nz(state,state.a); }
    else if constexpr (instruction.operation==Operation::TXS) { state.sp=state.x; }
    else if constexpr (instruction.operation==Operation::TYA) { state.a=state.y; set_nz(state,state.a); }
    else if constexpr (instruction.operation==Operation::PHA) {
      push(state,bus,state.a,2);
    } else if constexpr (instruction.operation==Operation::PHP) {
      push(state,bus,static_cast<std::uint8_t>(state.status|CpuFlags::Break|CpuFlags::Unused),2);
    } else if constexpr (instruction.operation==Operation::PLA) {
      (void)bus.read(static_cast<std::uint16_t>(0x0100U|state.sp),2);
      state.a=pull(state,bus,3); set_nz(state,state.a);
    } else if constexpr (instruction.operation==Operation::PLP) {
      (void)bus.read(static_cast<std::uint16_t>(0x0100U|state.sp),2);
      state.status=static_cast<std::uint8_t>(
          (pull(state,bus,3)|CpuFlags::Unused)&~CpuFlags::Break);
    } else if constexpr (instruction.operation==Operation::ASL ||
                         instruction.operation==Operation::LSR ||
                         instruction.operation==Operation::ROL ||
                         instruction.operation==Operation::ROR) {
      if constexpr (instruction.operation==Operation::ASL) {
        set_flag(state,CpuFlags::Carry,(value&0x80U)!=0);
        value=static_cast<std::uint8_t>(value<<1U);
      } else if constexpr (instruction.operation==Operation::LSR) {
        set_flag(state,CpuFlags::Carry,(value&1U)!=0);
        value=static_cast<std::uint8_t>(value>>1U);
      } else if constexpr (instruction.operation==Operation::ROL) {
        const auto carry=static_cast<std::uint8_t>((state.status&CpuFlags::Carry)!=0);
        set_flag(state,CpuFlags::Carry,(value&0x80U)!=0);
        value=static_cast<std::uint8_t>((value<<1U)|carry);
      } else {
        const auto carry=static_cast<std::uint8_t>((state.status&CpuFlags::Carry)!=0);
        set_flag(state,CpuFlags::Carry,(value&1U)!=0);
        value=static_cast<std::uint8_t>((value>>1U)|(carry<<7U));
      }
      state.a=value;
      set_nz(state,state.a);
    }
    finish(cycles);
    return;
  }

  constexpr bool is_store=instruction.operation==Operation::STA ||
      instruction.operation==Operation::STX || instruction.operation==Operation::STY;
  constexpr bool is_rmw=instruction.operation==Operation::ASL ||
      instruction.operation==Operation::LSR || instruction.operation==Operation::ROL ||
      instruction.operation==Operation::ROR || instruction.operation==Operation::INC ||
      instruction.operation==Operation::DEC;

  std::uint16_t address{};
  std::uint8_t data_cycle{};
  bool page_crossed=false;
  bool immediate=false;
  std::uint8_t value{};

  if constexpr (instruction.mode==Mode::Immediate) {
    value=operand_low;
    data_cycle=1;
    immediate=true;
  } else if constexpr (instruction.mode==Mode::ZeroPage) {
    address=operand_low;
    data_cycle=2;
  } else if constexpr (instruction.mode==Mode::ZeroPageX ||
                       instruction.mode==Mode::ZeroPageY) {
    (void)bus.read(operand_low,2);
    const auto index=instruction.mode==Mode::ZeroPageX ? state.x : state.y;
    address=static_cast<std::uint8_t>(operand_low+index);
    data_cycle=3;
  } else if constexpr (instruction.mode==Mode::Absolute) {
    address=static_cast<std::uint16_t>(
        operand_low|(static_cast<std::uint16_t>(operand_high)<<8U));
    data_cycle=3;
  } else if constexpr (instruction.mode==Mode::AbsoluteX ||
                       instruction.mode==Mode::AbsoluteY) {
    const auto base=static_cast<std::uint16_t>(
        operand_low|(static_cast<std::uint16_t>(operand_high)<<8U));
    const auto index=instruction.mode==Mode::AbsoluteX ? state.x : state.y;
    address=static_cast<std::uint16_t>(base+index);
    page_crossed=(base&0xff00U)!=(address&0xff00U);
    constexpr bool needs_dummy=is_store || is_rmw;
    if (needs_dummy || page_crossed) {
      (void)bus.read(static_cast<std::uint16_t>(
          (base&0xff00U)|(address&0x00ffU)),3);
    }
    data_cycle=(needs_dummy || page_crossed) ? 4 : 3;
    if constexpr (instruction.page_penalty) {
      if (page_crossed) ++cycles;
    }
  } else if constexpr (instruction.mode==Mode::IndexedIndirect) {
    (void)bus.read(operand_low,2);
    const auto pointer=static_cast<std::uint8_t>(operand_low+state.x);
    const auto low=bus.read(pointer,3);
    const auto high=bus.read(static_cast<std::uint8_t>(pointer+1U),4);
    address=static_cast<std::uint16_t>(
        low|(static_cast<std::uint16_t>(high)<<8U));
    data_cycle=5;
  } else if constexpr (instruction.mode==Mode::IndirectIndexed) {
    const auto low=bus.read(operand_low,2);
    const auto high=bus.read(static_cast<std::uint8_t>(operand_low+1U),3);
    const auto base=static_cast<std::uint16_t>(
        low|(static_cast<std::uint16_t>(high)<<8U));
    address=static_cast<std::uint16_t>(base+state.y);
    page_crossed=(base&0xff00U)!=(address&0xff00U);
    constexpr bool needs_dummy=is_store || is_rmw;
    if (needs_dummy || page_crossed) {
      (void)bus.read(static_cast<std::uint16_t>(
          (base&0xff00U)|(address&0x00ffU)),4);
    }
    data_cycle=(needs_dummy || page_crossed) ? 5 : 4;
    if constexpr (instruction.page_penalty) {
      if (page_crossed) ++cycles;
    }
  }

  if (!immediate && !is_store) value=bus.read(address,data_cycle);
  const auto compare=[&](std::uint8_t reg,std::uint8_t operand) {
    set_flag(state,CpuFlags::Carry,reg>=operand);
    set_nz(state,static_cast<std::uint8_t>(reg-operand));
  };

  if constexpr (instruction.operation==Operation::ADC) adc(state,value);
  else if constexpr (instruction.operation==Operation::SBC) sbc(state,value);
  else if constexpr (instruction.operation==Operation::AND) { state.a&=value; set_nz(state,state.a); }
  else if constexpr (instruction.operation==Operation::ORA) { state.a|=value; set_nz(state,state.a); }
  else if constexpr (instruction.operation==Operation::EOR) { state.a^=value; set_nz(state,state.a); }
  else if constexpr (instruction.operation==Operation::LDA) { state.a=value; set_nz(state,state.a); }
  else if constexpr (instruction.operation==Operation::LDX) { state.x=value; set_nz(state,state.x); }
  else if constexpr (instruction.operation==Operation::LDY) { state.y=value; set_nz(state,state.y); }
  else if constexpr (instruction.operation==Operation::CMP) compare(state.a,value);
  else if constexpr (instruction.operation==Operation::CPX) compare(state.x,value);
  else if constexpr (instruction.operation==Operation::CPY) compare(state.y,value);
  else if constexpr (instruction.operation==Operation::BIT) {
    set_flag(state,CpuFlags::Zero,(state.a&value)==0);
    set_flag(state,CpuFlags::Negative,(value&0x80U)!=0);
    set_flag(state,CpuFlags::Overflow,(value&0x40U)!=0);
  } else if constexpr (is_store) {
    const auto store_value=instruction.operation==Operation::STA ? state.a :
        (instruction.operation==Operation::STX ? state.x : state.y);
    bus.write(address,store_value,data_cycle);
  } else if constexpr (is_rmw) {
    auto result=value;
    if constexpr (instruction.operation==Operation::ASL) {
      set_flag(state,CpuFlags::Carry,(value&0x80U)!=0);
      result=static_cast<std::uint8_t>(value<<1U);
    } else if constexpr (instruction.operation==Operation::LSR) {
      set_flag(state,CpuFlags::Carry,(value&1U)!=0);
      result=static_cast<std::uint8_t>(value>>1U);
    } else if constexpr (instruction.operation==Operation::ROL) {
      const auto carry=static_cast<std::uint8_t>((state.status&CpuFlags::Carry)!=0);
      set_flag(state,CpuFlags::Carry,(value&0x80U)!=0);
      result=static_cast<std::uint8_t>((value<<1U)|carry);
    } else if constexpr (instruction.operation==Operation::ROR) {
      const auto carry=static_cast<std::uint8_t>((state.status&CpuFlags::Carry)!=0);
      set_flag(state,CpuFlags::Carry,(value&1U)!=0);
      result=static_cast<std::uint8_t>((value>>1U)|(carry<<7U));
    } else if constexpr (instruction.operation==Operation::INC) {
      result=static_cast<std::uint8_t>(value+1U);
    } else {
      result=static_cast<std::uint8_t>(value-1U);
    }
    bus.write(address,value,static_cast<std::uint8_t>(data_cycle+1U));
    bus.write(address,result,static_cast<std::uint8_t>(data_cycle+2U));
    set_nz(state,result);
  }

  finish(cycles);
}

} // namespace atari2600::native
