#include "atari2600/machine.hpp"
#include "atari2600/cpu6507.hpp"

#include <string>

namespace atari2600 {
namespace {
std::string unsupported_opcode_message(const CpuStepResult& step) {
  const auto hex="0123456789ABCDEF";
  const auto address=step.instruction_address;
  return "Unsupported 6502 opcode $"+
      std::string(1,hex[(step.opcode>>4U)&0x0fU])+
      std::string(1,hex[step.opcode&0x0fU])+
      " at address $"+
      std::string(1,hex[(address>>12U)&0x0fU])+
      std::string(1,hex[(address>>8U)&0x0fU])+
      std::string(1,hex[(address>>4U)&0x0fU])+
      std::string(1,hex[address&0x0fU]);
}
}

CpuStepResult AtariMachine::step_instruction() {
  if (!loaded()) return {0,0,false,0};
  const auto starting_cycles=native_cpu_state().cycles;
  Cpu6507 reference;
  reference.set_state(native_cpu_state());
  const auto result=reference.step(native_cpu_bus());
  auto updated=reference.state();
  // after_instruction() lets the shared TIA bus add WSYNC idle cycles while
  // the reference CPU is operating on a temporary state object.
  const auto hardware_stall=native_cpu_state().cycles-starting_cycles;
  updated.cycles+=hardware_stall;
  native_cpu_state()=updated;
  return result;
}

MachineRunResult AtariMachine::run_frame(std::uint64_t max_cpu_cycles) {
  MachineRunResult result;
  if (!loaded()) {
    result.ok=false;
    result.error="No cartridge is loaded.";
    return result;
  }
  const auto starting_frame=frame_count();
  const auto starting_cycles=cpu_cycles();
  while (frame_count()==starting_frame &&
         cpu_cycles()-starting_cycles<max_cpu_cycles) {
    const auto step=step_instruction();
    ++result.instructions;
    if (!step.supported) {
      result.ok=false;
      result.error=unsupported_opcode_message(step);
      break;
    }
  }
  result.frame_advanced=frame_count()>starting_frame;
  result.cpu_cycles=cpu_cycles()-starting_cycles;
  if (result.ok && !result.frame_advanced) {
    result.ok=false;
    result.error="Frame execution limit reached before the next frame. The ROM may be stalled or unsupported.";
  }
  return result;
}

MachineRunResult AtariMachine::run_frames(std::uint32_t frames,
                                           std::uint64_t max_cpu_cycles_per_frame) {
  MachineRunResult total;
  for (std::uint32_t i=0;i<frames;++i) {
    const auto current=run_frame(max_cpu_cycles_per_frame);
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

} // namespace atari2600
