#pragma once

#include "launcher/game_api.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace recomp::session {

inline std::string encode_input_replay(std::span<const InputState> frames) {
  std::ostringstream out;
  out << "ATARI2600_INPUT_REPLAY 2\n";
  const auto encode_joystick=[](const JoystickInput& joy) {
    return (joy.up?1:0)|(joy.down?2:0)|(joy.left?4:0)|(joy.right?8:0)|(joy.fire?16:0);
  };
  for (const auto& frame : frames) {
    out << encode_joystick(frame.joysticks[0]) << ' '
        << encode_joystick(frame.joysticks[1]) << ' '
        << static_cast<unsigned>(frame.paddles[0]) << ' '
        << static_cast<unsigned>(frame.paddles[1]) << ' '
        << static_cast<unsigned>(frame.paddles[2]) << ' '
        << static_cast<unsigned>(frame.paddles[3]) << ' '
        << (frame.paddle_fire[0]?1:0) << ' '
        << (frame.paddle_fire[1]?1:0) << ' '
        << (frame.reset_pressed?1:0) << ' '
        << (frame.select_pressed?1:0) << ' '
        << (frame.color_pressed?1:0) << ' '
        << (frame.difficulty_b[0]?1:0) << ' '
        << (frame.difficulty_b[1]?1:0) << '\n';
  }
  return out.str();
}

inline bool decode_input_replay(std::string_view text,
                                std::vector<InputState>& frames,
                                std::string& error) {
  std::istringstream in{std::string(text)};
  std::string header;
  if (!std::getline(in,header) ||
      (header!="ATARI2600_INPUT_REPLAY 1"&&header!="ATARI2600_INPUT_REPLAY 2")) {
    error="Replay file header/version is invalid.";
    return false;
  }
  const bool version_two=header=="ATARI2600_INPUT_REPLAY 2";
  std::vector<InputState> decoded;
  std::string line;
  while (std::getline(in,line)) {
    if (line.empty()) continue;
    int j0=0,j1=0,p0=0,p1=0,p2=0,p3=0,pf0=0,pf1=0,reset=0,select=0,color=0,diff0=0,diff1=0;
    std::istringstream row(line);
    if (!(row>>j0>>j1>>p0>>p1>>p2>>p3>>pf0>>pf1>>reset>>select>>color) ||
        (version_two&&!(row>>diff0>>diff1))) {
      error="Replay contains a malformed input frame.";
      return false;
    }
    std::string extra;
    if (row>>extra || j0<0 || j0>31 || j1<0 || j1>31 ||
        p0<0 || p0>255 || p1<0 || p1>255 || p2<0 || p2>255 || p3<0 || p3>255 ||
        pf0<0 || pf0>1 || pf1<0 || pf1>1 || reset<0 || reset>1 ||
        select<0 || select>1 || color<0 || color>1 ||
        diff0<0 || diff0>1 || diff1<0 || diff1>1) {
      error="Replay contains out-of-range input values.";
      return false;
    }
    const auto decode_joystick=[](int bits) {
      return JoystickInput{
        (bits&1)!=0,(bits&2)!=0,(bits&4)!=0,(bits&8)!=0,(bits&16)!=0};
    };
    InputState frame;
    frame.joysticks[0]=decode_joystick(j0);
    frame.joysticks[1]=decode_joystick(j1);
    frame.paddles={static_cast<std::uint8_t>(p0),static_cast<std::uint8_t>(p1),
                   static_cast<std::uint8_t>(p2),static_cast<std::uint8_t>(p3)};
    frame.paddle_fire={pf0!=0,pf1!=0};
    frame.reset_pressed=reset!=0;
    frame.select_pressed=select!=0;
    frame.color_pressed=color!=0;
    frame.difficulty_b={diff0!=0,diff1!=0};
    decoded.push_back(frame);
    if (decoded.size()>1000000U) {
      error="Replay exceeds the one-million-frame safety limit.";
      return false;
    }
  }
  if (decoded.empty()) {
    error="Replay file contains no frames.";
    return false;
  }
  frames=std::move(decoded);
  error.clear();
  return true;
}

inline void write_u16(std::ostream& out,std::uint16_t value) {
  out.put(static_cast<char>(value&0xffU));
  out.put(static_cast<char>((value>>8U)&0xffU));
}

inline void write_u32(std::ostream& out,std::uint32_t value) {
  for (unsigned shift=0;shift<32;shift+=8)
    out.put(static_cast<char>((value>>shift)&0xffU));
}

inline bool write_bmp(const std::filesystem::path& path,const VideoFrame& frame,
                      std::string& error) {
  if (frame.width==0 || frame.height==0 ||
      frame.argb_pixels.size()<static_cast<std::size_t>(frame.width)*frame.height) {
    error="No complete game frame is available to capture.";
    return false;
  }
  const std::uint64_t pixel_bytes=static_cast<std::uint64_t>(frame.width)*frame.height*4ULL;
  if (pixel_bytes>0xffffffffULL-54ULL) {
    error="The game frame is too large for a BMP screenshot.";
    return false;
  }
  const std::uint32_t pitch=frame.pitch_bytes?frame.pitch_bytes:frame.width*4U;
  if (pitch<frame.width*4U || (pitch%4U)!=0U ||
      static_cast<std::uint64_t>(pitch/4U)*frame.height>frame.argb_pixels.size()) {
    error="The game frame uses an unsupported pixel layout.";
    return false;
  }
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(),ec);
  if (ec) {
    error="Could not create screenshot folder: "+ec.message();
    return false;
  }
  std::ofstream out(path,std::ios::binary);
  if (!out) {
    error="Could not write screenshot: "+path.string();
    return false;
  }
  out.put('B');
  out.put('M');
  write_u32(out,static_cast<std::uint32_t>(54ULL+pixel_bytes));
  write_u16(out,0);
  write_u16(out,0);
  write_u32(out,54);
  write_u32(out,40);
  write_u32(out,frame.width);
  write_u32(out,frame.height);
  write_u16(out,1);
  write_u16(out,32);
  write_u32(out,0);
  write_u32(out,static_cast<std::uint32_t>(pixel_bytes));
  write_u32(out,2835);
  write_u32(out,2835);
  write_u32(out,0);
  write_u32(out,0);
  const std::size_t stride=pitch/sizeof(std::uint32_t);
  for (std::uint32_t row=frame.height;row>0;--row) {
    const std::size_t offset=static_cast<std::size_t>(row-1U)*stride;
    for (std::uint32_t column=0;column<frame.width;++column)
      write_u32(out,frame.argb_pixels[offset+column]);
  }
  if (!out) {
    error="Failed while writing screenshot: "+path.string();
    return false;
  }
  error.clear();
  return true;
}

} // namespace recomp::session
