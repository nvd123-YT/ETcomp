#include "atari2600/cartridge.hpp"

#include "atari2600/hash.hpp"

#include <fstream>
#include <iterator>
#include <utility>

namespace atari2600 {

std::uint8_t Cartridge::bank_count() const noexcept {
  switch(mapper) {
    case CartridgeMapper::F8: return 2;
    case CartridgeMapper::F6: return 4;
    default: return 1;
  }
}

std::uint8_t Cartridge::initial_bank() const noexcept {
  return static_cast<std::uint8_t>(bank_count()-1U);
}

std::uint8_t Cartridge::read_bank(std::uint8_t bank,std::uint16_t address) const noexcept {
  if(rom.empty()) return 0xff;
  const auto window_offset=static_cast<std::size_t>(address&0x0fffU);
  if(mapper==CartridgeMapper::Linear2K)
    return rom[window_offset&0x07ffU];
  if(mapper==CartridgeMapper::Linear4K)
    return rom[window_offset];
  const auto selected=static_cast<std::size_t>(bank%bank_count());
  const auto offset=selected*4096U+window_offset;
  return offset<rom.size()?rom[offset]:0xff;
}

std::uint16_t Cartridge::read(std::uint16_t address) const noexcept {
  return read_bank(initial_bank(),address);
}

int Cartridge::bank_for_hotspot(std::uint16_t address) const noexcept {
  const auto bus_address=static_cast<std::uint16_t>(address&0x1fffU);
  if((bus_address&0x1ff0U)!=0x1ff0U) return -1;
  const auto low=static_cast<unsigned>(bus_address&0x000fU);
  if(mapper==CartridgeMapper::F8) {
    if(low==8U) return 0;
    if(low==9U) return 1;
  } else if(mapper==CartridgeMapper::F6) {
    if(low>=6U&&low<=9U) return static_cast<int>(low-6U);
  }
  return -1;
}

const char* Cartridge::mapper_name() const noexcept {
  switch(mapper) {
    case CartridgeMapper::Linear2K: return "2K linear";
    case CartridgeMapper::Linear4K: return "4K linear";
    case CartridgeMapper::F8: return "F8 (8K, 2 banks)";
    case CartridgeMapper::F6: return "F6 (16K, 4 banks)";
  }
  return "Unknown";
}

CartridgeResult parse_cartridge(std::vector<std::uint8_t> bytes,
                                std::filesystem::path source) {
  Cartridge cart;
  switch(bytes.size()) {
    case 2048: cart.mapper=CartridgeMapper::Linear2K; break;
    case 4096: cart.mapper=CartridgeMapper::Linear4K; break;
    case 8192: cart.mapper=CartridgeMapper::F8; break;
    case 16384: cart.mapper=CartridgeMapper::F6; break;
    default:
      return {{}, "Unsupported cartridge size: expected a raw 2 KiB or 4 KiB linear ROM, "
                  "an 8 KiB F8 ROM, or a 16 KiB F6 ROM; got "+
                  std::to_string(bytes.size())+" bytes."};
  }

  cart.sha256 = sha256_hex(bytes);
  cart.rom = std::move(bytes);
  cart.source = std::move(source);

  const auto vector_offset = cart.rom.size() - 4U;
  cart.reset_vector = static_cast<std::uint16_t>(
      cart.rom[vector_offset] |
      (static_cast<std::uint16_t>(cart.rom[vector_offset + 1U]) << 8U));
  return {std::move(cart), {}};
}

CartridgeResult load_cartridge(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) return {{}, "Could not open ROM: " + path.string()};

  const std::istreambuf_iterator<char> first{input};
  const std::istreambuf_iterator<char> last{};
  std::vector<std::uint8_t> bytes(first, last);
  if (input.bad()) return {{}, "Failed while reading ROM: " + path.string()};
  return parse_cartridge(std::move(bytes), path);
}

} // namespace atari2600
