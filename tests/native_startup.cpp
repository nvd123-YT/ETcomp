#include "launcher/game_api.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>

int main() {
  auto game=recomp::create_game();
  assert(game);
  assert(!game->is_loaded());
  assert(game->last_error().empty());

  // A generated game has no bundled ROM and starts unloaded.
  const auto wrong_path=std::filesystem::temp_directory_path()/
      "generated-atari-game-invalid-rom.bin";
  {
    std::ofstream output(wrong_path,std::ios::binary|std::ios::trunc);
    assert(output);
    const std::array<std::uint8_t,4096> wrong_rom{};
    output.write(reinterpret_cast<const char*>(wrong_rom.data()),
                 static_cast<std::streamsize>(wrong_rom.size()));
    assert(output);
  }
  assert(!game->load_game_file(wrong_path));
  assert(!game->is_loaded());
  // The exact diagnostic text may evolve; the important contract is that
  // invalid ROM input is rejected and a useful error is reported.
  assert(!game->last_error().empty());
  std::error_code ignored;
  std::filesystem::remove(wrong_path,ignored);

  // A frame request without a verified ROM is a harmless no-op.
  recomp::InputState input;
  game->run_frame(input);
  assert(!game->is_loaded());
  const auto frame=game->video_frame();
  assert(frame.width==160);
  assert(frame.height==192);
  assert(frame.pitch_bytes==160U*sizeof(std::uint32_t));
  assert(frame.argb_pixels.size()==160U*192U);
  return 0;
}
