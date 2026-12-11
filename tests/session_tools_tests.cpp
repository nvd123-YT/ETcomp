#include "launcher/session_tools.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

int main() {
  recomp::InputState first;
  first.joysticks[0]={true,false,true,true,true};
  first.joysticks[1]={false,true,false,true,false};
  first.paddles={0,64,128,255};
  first.paddle_fire={true,false};
  first.reset_pressed=true;
  first.color_pressed=true;
  first.difficulty_b={true,false};

  recomp::InputState second;
  second.joysticks[1].fire=true;
  second.paddles={255,200,100,0};
  second.select_pressed=true;

  const std::vector<recomp::InputState> original{first,second};
  const auto encoded=recomp::session::encode_input_replay(original);
  std::vector<recomp::InputState> decoded;
  std::string error;
  assert(recomp::session::decode_input_replay(encoded,decoded,error));
  assert(error.empty());
  assert(decoded.size()==2);
  assert(decoded[0].joysticks[0].up&&decoded[0].joysticks[0].left&&
         decoded[0].joysticks[0].right&&decoded[0].joysticks[0].fire);
  assert(decoded[0].joysticks[1].down&&decoded[0].joysticks[1].right);
  assert(decoded[0].paddles==first.paddles);
  assert(decoded[0].paddle_fire[0]&&!decoded[0].paddle_fire[1]);
  assert(decoded[0].reset_pressed&&decoded[0].color_pressed);
  assert(decoded[0].difficulty_b[0]&&!decoded[0].difficulty_b[1]);
  assert(decoded[1].joysticks[1].fire&&decoded[1].select_pressed);
  assert(decoded[1].paddles==second.paddles);
  assert(!decoded[1].difficulty_b[0]&&!decoded[1].difficulty_b[1]);

  decoded.clear();
  assert(!recomp::session::decode_input_replay("BAD HEADER\n",decoded,error));
  assert(!error.empty());
  assert(!recomp::session::decode_input_replay(
      "ATARI2600_INPUT_REPLAY 1\n99 0 0 0 0 0 0 0 0 0 0\n",decoded,error));
  decoded.clear();
  assert(recomp::session::decode_input_replay(
      "ATARI2600_INPUT_REPLAY 1\n0 0 0 0 0 0 0 0 0 0 0\n",decoded,error));
  assert(!decoded[0].difficulty_b[0]&&!decoded[0].difficulty_b[1]);
  assert(!recomp::session::decode_input_replay(
      "ATARI2600_INPUT_REPLAY 2\n0 0 0 0 0 0 0 0 0 0 0 2 0\n",decoded,error));

  const auto temp=std::filesystem::temp_directory_path()/"atari2600-session-tools-test";
  std::error_code ec;
  std::filesystem::remove_all(temp,ec);
  std::filesystem::create_directories(temp,ec);
  assert(!ec);
  const std::vector<std::uint32_t> pixels{
    0xff112233U,0xff445566U,
    0xff778899U,0xffaabbccU
  };
  recomp::VideoFrame frame{2,2,8,pixels};
  const auto screenshot=temp/"frame.bmp";
  assert(recomp::session::write_bmp(screenshot,frame,error));
  std::ifstream input(screenshot,std::ios::binary);
  const std::string bytes((std::istreambuf_iterator<char>(input)),
                           std::istreambuf_iterator<char>());
  assert(bytes.size()==70);
  assert(bytes.substr(0,2)=="BM");
  assert(static_cast<unsigned char>(bytes[18])==2);
  assert(static_cast<unsigned char>(bytes[22])==2);
  // BMP rows are stored bottom-up; the first BGRX pixel is the lower-left pixel.
  assert(static_cast<unsigned char>(bytes[54])==0x99);
  assert(static_cast<unsigned char>(bytes[55])==0x88);
  assert(static_cast<unsigned char>(bytes[56])==0x77);
  input.close();
  std::filesystem::remove_all(temp,ec);
  return 0;
}
