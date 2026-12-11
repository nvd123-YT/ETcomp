#include "launcher/game_api.hpp"
#include "atari2600/cartridge.hpp"
#include "atari2600/machine.hpp"
#include "native_blocks.hpp"
#include "native_game_data.hpp"
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {
class GeneratedNativeGame final : public recomp::Game {
  atari2600::AtariMachine machine_;
  std::string error_;
  bool loaded_{false};
public:
  bool load_game_file(const std::filesystem::path& path) override {
    loaded_=false; error_.clear();
    auto result=atari2600::load_cartridge(path);
    if (!result) { error_=result.error; return false; }
    if (result.cartridge.size()!=atari2600_generated::kCartridgeSize) {
      error_="This build requires the exact original cartridge size."; return false;
    }
    if (result.cartridge.sha256!=atari2600_generated::kCartridgeSha256) {
      error_="This ROM does not match this native game build. Select the exact original ROM revision."; return false;
    }
    if (result.cartridge.reset_vector!=atari2600_generated::kResetVector) {
      error_="The selected ROM has an unexpected reset vector."; return false;
    }
    if (!machine_.load(std::move(result.cartridge))) { error_=std::string(machine_.last_error()); return false; }
    loaded_=true; error_.clear(); return true;
  }
  bool is_loaded() const noexcept override { return loaded_ && machine_.loaded(); }
  void reset() override { if (is_loaded()) machine_.reset(); error_.clear(); }
  void run_frame(const recomp::InputState& input) override {
    if (!is_loaded()) return;
    error_.clear();
    for (unsigned player=0;player<2;++player) {
      const auto& joy=input.joysticks[player];
      machine_.set_joystick(player,{joy.up,joy.down,joy.left,joy.right,joy.fire});
      machine_.set_paddle_fire(player,input.paddle_fire[player]);
    }
    for (unsigned paddle=0;paddle<4;++paddle) machine_.set_paddle(paddle,input.paddles[paddle]);
    std::uint8_t switches=0xff;
    if (input.reset_pressed) switches=static_cast<std::uint8_t>(switches&~0x01U);
    if (input.select_pressed) switches=static_cast<std::uint8_t>(switches&~0x02U);
    if (input.difficulty_b[0]) switches=static_cast<std::uint8_t>(switches&~0x40U);
    if (input.difficulty_b[1]) switches=static_cast<std::uint8_t>(switches&~0x08U);
    if (input.color_pressed) switches=static_cast<std::uint8_t>(switches&~0x80U);
    machine_.set_console_switches(switches);
    const auto result=machine_.run_native_frame_with_fallback(&atari2600_generated::execute_native_block);
    if (!result.ok) error_=result.error;
  }
  recomp::VideoFrame video_frame() const override {
    constexpr auto width=static_cast<std::uint32_t>(atari2600::AtariMachine::ScreenWidth);
    constexpr auto height=static_cast<std::uint32_t>(atari2600::AtariMachine::NtscVisibleHeight);
    constexpr std::size_t first_line=static_cast<std::size_t>(atari2600::AtariMachine::NtscFirstVisibleLine);
    const auto pixels=machine_.framebuffer();
    const auto first_pixel=first_line*width;
    return {width,height,width*static_cast<std::uint32_t>(sizeof(std::uint32_t)),pixels.subspan(first_pixel,static_cast<std::size_t>(width)*height)};
  }
  std::vector<float> take_audio_samples() override { return machine_.take_audio_samples(); }
  std::string_view last_error() const override { return error_; }
  bool save_state(std::vector<std::uint8_t>& bytes,std::string& error) const override { if(!is_loaded()){error="Load the matching ROM before saving.";return false;} return machine_.save_state(bytes,error); }
  bool load_state(std::span<const std::uint8_t> bytes,std::string& error) override { if(!is_loaded()){error="Load the matching ROM before restoring a save.";return false;} const bool ok=machine_.load_state(bytes,error); if(ok) error_.clear(); return ok; }
  recomp::InputDiagnostics input_diagnostics() const override {
    const auto d=machine_.input_diagnostics();
    return {d.swcha_reads,d.swchb_reads,d.reset_asserted_reads,d.select_asserted_reads,d.last_swcha,d.last_swchb};
  }
};
} // namespace

std::unique_ptr<recomp::Game> recomp::create_game() {
  return std::make_unique<GeneratedNativeGame>();
}
