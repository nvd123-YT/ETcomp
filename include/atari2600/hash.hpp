#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace atari2600 {

// Returns the lowercase, 64-character hexadecimal SHA-256 digest.
[[nodiscard]] std::string sha256_hex(std::span<const std::uint8_t> bytes);

} // namespace atari2600
