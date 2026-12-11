#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace atari2600 {

enum class TvStandard { Ntsc, Pal };
enum class CartridgeMapper : std::uint8_t { Linear2K, Linear4K, F8, F6 };

struct Cartridge {
  std::vector<std::uint8_t> rom;
  std::uint16_t reset_vector{};
  std::string sha256;
  std::filesystem::path source;
  TvStandard tv_standard{TvStandard::Ntsc};
  CartridgeMapper mapper{CartridgeMapper::Linear4K};

  [[nodiscard]] std::size_t size() const noexcept { return rom.size(); }
  [[nodiscard]] std::uint16_t read(std::uint16_t address) const noexcept;
  [[nodiscard]] std::uint8_t bank_count() const noexcept;
  [[nodiscard]] std::uint8_t initial_bank() const noexcept;
  [[nodiscard]] std::uint8_t read_bank(std::uint8_t bank,std::uint16_t address) const noexcept;
  [[nodiscard]] int bank_for_hotspot(std::uint16_t address) const noexcept;
  [[nodiscard]] const char* mapper_name() const noexcept;
};

struct CartridgeResult {
  Cartridge cartridge;
  std::string error;

  [[nodiscard]] explicit operator bool() const noexcept { return error.empty(); }
};

[[nodiscard]] CartridgeResult load_cartridge(const std::filesystem::path& path);
[[nodiscard]] CartridgeResult parse_cartridge(
    std::vector<std::uint8_t> bytes, std::filesystem::path source = {});

} // namespace atari2600
