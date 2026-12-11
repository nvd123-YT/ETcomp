#include "launcher/game_api.hpp"
#include "launcher/session_tools.hpp"
#include "native_game_data.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef GAME_LAUNCHER_PROJECT_NAME
#define GAME_LAUNCHER_PROJECT_NAME "AtariGame"
#endif

namespace {

std::filesystem::path g_user_data_override;

constexpr std::size_t kActionCount=18;
constexpr std::size_t kGamepadActionCount=10;
constexpr std::uint32_t kStartupResetDelayFrames=60;
constexpr std::uint32_t kConsoleSwitchPulseMaxFrames=180;
constexpr std::uint32_t kConsoleSwitchPulseFramesAfterRead=8;
constexpr const char* kActionNames[kActionCount]={
  "Joystick 1 Up","Joystick 1 Down","Joystick 1 Left","Joystick 1 Right","Joystick 1 Fire",
  "Joystick 2 Up","Joystick 2 Down","Joystick 2 Left","Joystick 2 Right","Joystick 2 Fire",
  "Paddle 1 Decrease","Paddle 1 Increase","Paddle 2 Decrease","Paddle 2 Increase",
  "Paddle 3 Decrease","Paddle 3 Increase","Paddle 4 Decrease","Paddle 4 Increase"
};

constexpr SDL_Scancode kDefaultKeys[kActionCount]={
  SDL_SCANCODE_UP,SDL_SCANCODE_DOWN,SDL_SCANCODE_LEFT,SDL_SCANCODE_RIGHT,SDL_SCANCODE_SPACE,
  SDL_SCANCODE_W,SDL_SCANCODE_S,SDL_SCANCODE_A,SDL_SCANCODE_D,SDL_SCANCODE_F,
  SDL_SCANCODE_J,SDL_SCANCODE_L,SDL_SCANCODE_I,SDL_SCANCODE_K,
  SDL_SCANCODE_KP_4,SDL_SCANCODE_KP_6,SDL_SCANCODE_KP_8,SDL_SCANCODE_KP_2
};

constexpr SDL_GamepadButton kDefaultButtons[kGamepadActionCount]={
  SDL_GAMEPAD_BUTTON_DPAD_UP,SDL_GAMEPAD_BUTTON_DPAD_DOWN,
  SDL_GAMEPAD_BUTTON_DPAD_LEFT,SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
  SDL_GAMEPAD_BUTTON_SOUTH,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
  SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,SDL_GAMEPAD_BUTTON_BACK,
  SDL_GAMEPAD_BUTTON_START,SDL_GAMEPAD_BUTTON_EAST
};

constexpr SDL_GamepadAxis kDefaultPaddleAxes[4]={
  SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_LEFTY,
  SDL_GAMEPAD_AXIS_RIGHTX,SDL_GAMEPAD_AXIS_RIGHTY
};

constexpr SDL_DialogFileFilter kRomFileFilters[]={
  {"Atari 2600 ROM files","a26;bin;rom"},{"All files","*"}
};

struct ResolutionPreset {
  const char* label;
  int width;
  int height;
};

constexpr std::array<ResolutionPreset,13> kResolutionPresets{{
  {"Custom / resizable",0,0},
  {"320 x 240 (native low)",320,240},
  {"640 x 480",640,480},
  {"800 x 600",800,600},
  {"1024 x 768",1024,768},
  {"1280 x 720 (HD)",1280,720},
  {"1280 x 960",1280,960},
  {"1600 x 900",1600,900},
  {"1920 x 1080 (Full HD)",1920,1080},
  {"1920 x 1440",1920,1440},
  {"2560 x 1440 (QHD)",2560,1440},
  {"3840 x 2160 (4K UHD)",3840,2160},
  {"7680 x 4320 (8K UHD)",7680,4320}
}};

constexpr std::array<int,11> kUpscaleFactors{{0,1,2,3,4,6,8,10,12,16,20}};
constexpr const char* kUpscaleLabels=
    "Auto fit\0"
    "Native 1x\0"
    "2x\0"
    "3x\0"
    "4x\0"
    "6x\0"
    "8x\0"
    "10x\0"
    "12x\0"
    "16x\0"
    "20x\0";

struct Settings {
  bool integer_scale{true};
  bool linear_filter{false};
  int resolution_mode{0};
  int upscale_mode{0};
  bool scanlines{false};
  bool fullscreen{false};
  bool muted{false};
  float volume{0.8F};
  float speed_multiplier{1.0F};
  float joystick_deadzone{0.28F};
  bool show_performance{false};
  bool pause_on_focus_loss{true};
  bool auto_save_resume{true};
  bool show_input_overlay{false};
  bool widescreen_layout{false};
  bool show_game_hud{true};
  bool mouse_paddle{false};
  bool show_on_screen_controls{false};
  bool controller_rumble{false};
  bool loop_replay{false};
  bool always_on_top{false};
  int auto_save_interval_seconds{60};
  int turbo_period_frames{4};
  float brightness{1.0F};
  float contrast{1.0F};
  float saturation{1.0F};
  float scanline_strength{0.28F};
  int palette_mode{0};
  bool phosphor_persistence{false};
  bool turbo_fire{false};
  int rewind_seconds{2};
  std::array<bool,2> difficulty_b{};
  bool black_white{false};
  std::array<bool,4> paddle_inverted{};
  std::array<SDL_Scancode,kActionCount> keys{};
  std::array<SDL_GamepadButton,kGamepadActionCount> buttons{};
  std::array<int,kGamepadActionCount> joystick_buttons{};
  std::array<SDL_GamepadAxis,4> paddle_axes{};
};

struct FileDialogResult {
  std::mutex mutex;
  bool ready{false};
  std::string path;
  std::string error;
};

struct AppState {
  std::unique_ptr<recomp::Game> game;
  SDL_Window* window{};
  SDL_Gamepad* gamepad{};
  SDL_Joystick* joystick{};
  SDL_Texture* texture{};
  std::uint32_t texture_width{};
  std::uint32_t texture_height{};
  Settings settings;
  std::array<bool,kActionCount> key_down{};
  std::array<bool,kActionCount> action_pressed_latch{};
  std::array<bool,kActionCount> virtual_actions{};
  std::array<bool,kGamepadActionCount> button_down{};
  std::array<std::uint8_t,4> paddle_values{128,128,128,128};
  int capture_key{-1};
  int capture_button{-1};
  int capture_joystick_button{-1};
  bool pending_select_pulse{false};
  bool running{true};
  bool options_open{true};
  bool paused{true};
  bool game_started{false};
  bool step_requested{false};
  std::uint32_t startup_reset_delay_frames{};
  std::uint32_t reset_frames_remaining{};
  std::uint64_t reset_asserted_reads_before{};
  bool reset_seen_by_game{false};
  bool reset_timed_out{false};
  recomp::InputDiagnostics input_trace{};
  std::string runtime_error;
  bool rom_valid{false};
  std::string rom_path;
  std::string rom_status{"No game ROM selected. Choose your legally obtained matching dump to continue."};
  FileDialogResult dialog_result;
  std::filesystem::path preferences_file;
  std::filesystem::path replay_file;
  std::vector<recomp::InputState> replay_frames;
  std::size_t replay_position{};
  bool recording{false};
  bool replaying{false};
  std::array<bool,2> previous_fire_state{};
  std::string replay_status;
  std::string screenshot_status;
  std::string video_status;
  std::uint64_t total_frames{};
  std::uint64_t stats_window_frames{};
  std::uint64_t stats_window_started_ns{};
  double measured_game_fps{};
  std::uint64_t playtime_ns{};
  std::uint64_t last_playtime_tick_ns{};
  std::uint64_t last_auto_save_tick_ns{};
  int save_slot{0};
  std::string save_status;
  std::string rewind_status;
  std::deque<std::vector<std::uint8_t>> rewind_history;
  std::size_t rewind_bytes{};
  bool rewind_held{false};
  std::vector<std::uint32_t> processed_pixels;
  std::vector<std::uint32_t> previous_pixels;
  std::uint64_t processed_frame_stamp{~std::uint64_t{0}};
};

std::filesystem::path preferences_path() {
  if(!g_user_data_override.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(g_user_data_override,ec);
    if(ec) return {};
    return g_user_data_override/"settings.ini";
  }
  char* base=SDL_GetPrefPath("GeneratedAtariGame",GAME_LAUNCHER_PROJECT_NAME);
  if (!base) return {};
  const auto result=std::filesystem::path(base)/"settings.ini";
  SDL_free(base);
  return result;
}

void set_default_controls(Settings& settings) {
  std::copy(std::begin(kDefaultKeys),std::end(kDefaultKeys),settings.keys.begin());
  std::copy(std::begin(kDefaultButtons),std::end(kDefaultButtons),settings.buttons.begin());
  settings.joystick_buttons.fill(-1);
  settings.joystick_buttons[4]=0;
  std::copy(std::begin(kDefaultPaddleAxes),std::end(kDefaultPaddleAxes),settings.paddle_axes.begin());
}

void save_settings(const AppState& state) {
  if (state.preferences_file.empty()) return;
  std::error_code ec;
  std::filesystem::create_directories(state.preferences_file.parent_path(),ec);
  std::ofstream out(state.preferences_file,std::ios::trunc);
  if (!out) return;
  out << "integer_scale=" << state.settings.integer_scale << '\n'
      << "linear_filter=" << state.settings.linear_filter << '\n'
      << "resolution_mode=" << state.settings.resolution_mode << '\n'
      << "upscale_mode=" << state.settings.upscale_mode << '\n'
      << "scanlines=" << state.settings.scanlines << '\n'
      << "brightness=" << state.settings.brightness << '\n'
      << "contrast=" << state.settings.contrast << '\n'
      << "saturation=" << state.settings.saturation << '\n'
      << "scanline_strength=" << state.settings.scanline_strength << '\n'
      << "palette_mode=" << state.settings.palette_mode << '\n'
      << "phosphor_persistence=" << state.settings.phosphor_persistence << '\n'
      << "turbo_fire=" << state.settings.turbo_fire << '\n'
      << "rewind_seconds=" << state.settings.rewind_seconds << '\n'
      << "difficulty_b_0=" << state.settings.difficulty_b[0] << '\n'
      << "difficulty_b_1=" << state.settings.difficulty_b[1] << '\n'
      << "black_white=" << state.settings.black_white << '\n'
      << "fullscreen=" << state.settings.fullscreen << '\n'
      << "muted=" << state.settings.muted << '\n'
      << "volume=" << state.settings.volume << '\n'
      << "speed_multiplier=" << state.settings.speed_multiplier << '\n'
      << "joystick_deadzone=" << state.settings.joystick_deadzone << '\n'
      << "show_performance=" << state.settings.show_performance << '\n'
      << "pause_on_focus_loss=" << state.settings.pause_on_focus_loss << '\n'
      << "auto_save_resume=" << state.settings.auto_save_resume << '\n'
      << "show_input_overlay=" << state.settings.show_input_overlay << '\n'
      << "widescreen_layout=" << state.settings.widescreen_layout << '\n'
      << "show_game_hud=" << state.settings.show_game_hud << '\n'
      << "mouse_paddle=" << state.settings.mouse_paddle << '\n'
      << "show_on_screen_controls=" << state.settings.show_on_screen_controls << '\n'
      << "controller_rumble=" << state.settings.controller_rumble << '\n'
      << "loop_replay=" << state.settings.loop_replay << '\n'
      << "always_on_top=" << state.settings.always_on_top << '\n'
      << "auto_save_interval_seconds=" << state.settings.auto_save_interval_seconds << '\n'
      << "turbo_period_frames=" << state.settings.turbo_period_frames << '\n'
      << "playtime_seconds=" << state.playtime_ns/1000000000ULL << '\n'
      << "game_file=" << state.rom_path << '\n';
  for (std::size_t i=0;i<state.settings.paddle_inverted.size();++i)
    out << "paddle_inverted_" << i << '=' << state.settings.paddle_inverted[i] << '\n';
  for (std::size_t i=0;i<state.settings.keys.size();++i)
    out << "key_" << i << '=' << static_cast<int>(state.settings.keys[i]) << '\n';
  for (std::size_t i=0;i<state.settings.buttons.size();++i)
    out << "button_" << i << '=' << static_cast<int>(state.settings.buttons[i]) << '\n';
  for (std::size_t i=0;i<state.settings.joystick_buttons.size();++i)
    out << "joystick_button_" << i << '=' << state.settings.joystick_buttons[i] << '\n';
  for (std::size_t i=0;i<state.settings.paddle_axes.size();++i)
    out << "paddle_axis_" << i << '=' << static_cast<int>(state.settings.paddle_axes[i]) << '\n';
}

void load_settings(AppState& state) {
  set_default_controls(state.settings);
  state.preferences_file=preferences_path();
  if (!state.preferences_file.empty())
    state.replay_file=state.preferences_file.parent_path()/"replays"/"last-session.rpl";
  std::ifstream in(state.preferences_file);
  std::string line;
  while (std::getline(in,line)) {
    const auto sep=line.find('=');
    if (sep==std::string::npos) continue;
    const auto key=line.substr(0,sep);
    const auto value=line.substr(sep+1);
    try {
      if (key=="integer_scale") state.settings.integer_scale=std::stoi(value)!=0;
      else if (key=="linear_filter") state.settings.linear_filter=std::stoi(value)!=0;
      else if (key=="resolution_mode") state.settings.resolution_mode=std::clamp(std::stoi(value),0,static_cast<int>(kResolutionPresets.size()-1));
      else if (key=="upscale_mode") state.settings.upscale_mode=std::clamp(std::stoi(value),0,static_cast<int>(kUpscaleFactors.size()-1));
      else if (key=="scanlines") state.settings.scanlines=std::stoi(value)!=0;
      else if (key=="brightness") { const float v=std::stof(value); state.settings.brightness=std::isfinite(v)?std::clamp(v,0.25F,2.0F):1.0F; }
      else if (key=="contrast") { const float v=std::stof(value); state.settings.contrast=std::isfinite(v)?std::clamp(v,0.25F,2.0F):1.0F; }
      else if (key=="saturation") { const float v=std::stof(value); state.settings.saturation=std::isfinite(v)?std::clamp(v,0.0F,2.0F):1.0F; }
      else if (key=="scanline_strength") { const float v=std::stof(value); state.settings.scanline_strength=std::isfinite(v)?std::clamp(v,0.0F,1.0F):0.28F; }
      else if (key=="palette_mode") { const int v=std::stoi(value); if(v>=0&&v<=4) state.settings.palette_mode=v; }
      else if (key=="phosphor_persistence") state.settings.phosphor_persistence=std::stoi(value)!=0;
      else if (key=="turbo_fire") state.settings.turbo_fire=std::stoi(value)!=0;
      else if (key=="rewind_seconds") state.settings.rewind_seconds=std::clamp(std::stoi(value),1,8);
      else if (key=="difficulty_b_0") state.settings.difficulty_b[0]=std::stoi(value)!=0;
      else if (key=="difficulty_b_1") state.settings.difficulty_b[1]=std::stoi(value)!=0;
      else if (key=="black_white") state.settings.black_white=std::stoi(value)!=0;
      else if (key=="fullscreen") state.settings.fullscreen=std::stoi(value)!=0;
      else if (key=="muted") state.settings.muted=std::stoi(value)!=0;
      else if (key=="volume") {
        const float parsed=std::stof(value);
        state.settings.volume=std::isfinite(parsed)?std::clamp(parsed,0.0F,2.0F):0.8F;
      } else if (key=="speed_multiplier") {
        const float parsed=std::stof(value);
        state.settings.speed_multiplier=std::isfinite(parsed)
            ?std::clamp(parsed,0.25F,4.0F):1.0F;
      } else if (key=="joystick_deadzone") {
        const float parsed=std::stof(value);
        state.settings.joystick_deadzone=std::isfinite(parsed)
            ?std::clamp(parsed,0.05F,0.75F):0.28F;
      }
      else if (key=="show_performance")
        state.settings.show_performance=std::stoi(value)!=0;
      else if (key=="pause_on_focus_loss")
        state.settings.pause_on_focus_loss=std::stoi(value)!=0;
      else if (key=="auto_save_resume")
        state.settings.auto_save_resume=std::stoi(value)!=0;
      else if (key=="show_input_overlay")
        state.settings.show_input_overlay=std::stoi(value)!=0;
      else if (key=="auto_save_interval_seconds")
        state.settings.auto_save_interval_seconds=std::clamp(std::stoi(value),10,300);
      else if (key=="widescreen_layout") state.settings.widescreen_layout=std::stoi(value)!=0;
      else if (key=="show_game_hud") state.settings.show_game_hud=std::stoi(value)!=0;
      else if (key=="mouse_paddle") state.settings.mouse_paddle=std::stoi(value)!=0;
      else if (key=="show_on_screen_controls") state.settings.show_on_screen_controls=std::stoi(value)!=0;
      else if (key=="controller_rumble") state.settings.controller_rumble=std::stoi(value)!=0;
      else if (key=="loop_replay") state.settings.loop_replay=std::stoi(value)!=0;
      else if (key=="always_on_top") state.settings.always_on_top=std::stoi(value)!=0;
      else if (key=="turbo_period_frames") state.settings.turbo_period_frames=std::clamp(std::stoi(value),2,30);
      else if (key=="playtime_seconds") {
        const auto seconds=std::stoull(value);
        state.playtime_ns=std::min<std::uint64_t>(seconds,315360000ULL)*1000000000ULL;
      } else if (key=="game_file") {
        state.rom_path=value;
      } else if (key.rfind("paddle_inverted_",0)==0) {
        const auto i=static_cast<std::size_t>(std::stoul(key.substr(16)));
        if (i<state.settings.paddle_inverted.size())
          state.settings.paddle_inverted[i]=std::stoi(value)!=0;
      }
      else if (key.rfind("key_",0)==0) {
        const auto i=static_cast<std::size_t>(std::stoul(key.substr(4)));
        const auto v=std::stoi(value);
        if (i<state.settings.keys.size() && v>=0 && v<SDL_SCANCODE_COUNT)
          state.settings.keys[i]=static_cast<SDL_Scancode>(v);
      } else if (key.rfind("button_",0)==0) {
        const auto i=static_cast<std::size_t>(std::stoul(key.substr(7)));
        const auto v=std::stoi(value);
        if (i<state.settings.buttons.size() && v>=0 && v<SDL_GAMEPAD_BUTTON_COUNT)
          state.settings.buttons[i]=static_cast<SDL_GamepadButton>(v);
      } else if (key.rfind("joystick_button_",0)==0) {
        const auto i=static_cast<std::size_t>(std::stoul(key.substr(16)));
        const auto v=std::stoi(value);
        if (i<state.settings.joystick_buttons.size() && v>=-1 && v<256)
          state.settings.joystick_buttons[i]=v;
      } else if (key.rfind("paddle_axis_",0)==0) {
        const auto i=static_cast<std::size_t>(std::stoul(key.substr(12)));
        const auto v=std::stoi(value);
        if (i<state.settings.paddle_axes.size() && v>=0 && v<SDL_GAMEPAD_AXIS_COUNT)
          state.settings.paddle_axes[i]=static_cast<SDL_GamepadAxis>(v);
      }
    } catch (...) {
      // Invalid preference values leave the default in place.
    }
  }
}

void append_session_log(const AppState& state,const std::string& message) {
  if(state.preferences_file.empty()) return;
  const auto directory=state.preferences_file.parent_path()/"logs";
  std::error_code ec;
  std::filesystem::create_directories(directory,ec);
  if(ec) return;
  std::ofstream out(directory/"game.log",std::ios::app);
  if(out) out << SDL_GetTicksNS() << " " << message << '\n';
}

void SDLCALL rom_file_selected(void* userdata,const char* const* filelist,int) {
  auto* result=static_cast<FileDialogResult*>(userdata);
  if(!result) return;
  std::lock_guard lock(result->mutex);
  if(!filelist) {
    result->error=SDL_GetError();
    result->path.clear();
  } else if(filelist[0]) {
    result->path=filelist[0];
    result->error.clear();
  } else {
    result->path.clear();
    result->error.clear();
  }
  result->ready=true;
}

void request_rom_file(AppState& state) {
  SDL_ShowOpenFileDialog(&rom_file_selected,&state.dialog_result,state.window,
      kRomFileFilters,static_cast<int>(std::size(kRomFileFilters)),
      state.rom_path.empty()?nullptr:state.rom_path.c_str(),false);
}

bool load_auto_state(AppState& state);

bool load_rom_path(AppState& state,const std::string& selected_path) {
  if(selected_path.empty()) return false;
  state.rom_path=selected_path;
  state.rom_valid=state.game->load_game_file(std::filesystem::u8path(selected_path));
  state.rom_status=state.rom_valid
      ?"Verified. This dump matches the native game build."
      :std::string(state.game->last_error());
  state.game_started=false;
  state.options_open=true;
  state.paused=true;
  state.recording=false;
  state.replaying=false;
  state.replay_position=0;
  state.startup_reset_delay_frames=0;
  state.reset_frames_remaining=0;
  state.reset_seen_by_game=false;
  state.reset_timed_out=false;
  state.rewind_history.clear();
  state.rewind_bytes=0;
  state.runtime_error.clear();
  state.key_down.fill(false);
  state.button_down.fill(false);
  state.action_pressed_latch.fill(false);
  state.processed_frame_stamp=~std::uint64_t{0};
  append_session_log(state,state.rom_valid
      ?"Loaded verified ROM: "+selected_path
      :"Rejected ROM: "+selected_path+" ("+state.rom_status+")");
  save_settings(state);
  if(state.rom_valid&&state.settings.auto_save_resume)
    (void)load_auto_state(state);
  if(state.rom_valid&&state.last_auto_save_tick_ns==0)
    state.last_auto_save_tick_ns=SDL_GetTicksNS();
  return state.rom_valid;
}

void process_file_dialog_result(AppState& state) {
  std::string selected_path,dialog_error;
  {
    std::lock_guard lock(state.dialog_result.mutex);
    if(!state.dialog_result.ready) return;
    selected_path.swap(state.dialog_result.path);
    dialog_error.swap(state.dialog_result.error);
    state.dialog_result.ready=false;
  }
  if(!dialog_error.empty()) {
    state.rom_status="The ROM file picker failed: "+dialog_error;
    append_session_log(state,state.rom_status);
    return;
  }
  if(selected_path.empty()) return;
  (void)load_rom_path(state,selected_path);
}

void load_saved_rom(AppState& state) {
  if(state.rom_path.empty()) return;
  state.rom_valid=state.game->load_game_file(std::filesystem::u8path(state.rom_path));
  state.rom_status=state.rom_valid
      ?"Verified. Your saved ROM path is ready."
      :std::string(state.game->last_error());
}

void restart_game(AppState& state);
void advance_reset_sequence(AppState& state);
recomp::InputState make_input(AppState& state);

bool save_input_replay(AppState& state) {
  if (state.replay_frames.empty()) {
    state.replay_status="There are no recorded frames to save.";
    return false;
  }
  if (state.replay_file.empty()) {
    state.replay_status="Replay storage is unavailable for this installation.";
    return false;
  }
  std::error_code ec;
  std::filesystem::create_directories(state.replay_file.parent_path(),ec);
  if (ec) {
    state.replay_status="Could not create replay folder: "+ec.message();
    return false;
  }
  std::ofstream out(state.replay_file,std::ios::binary|std::ios::trunc);
  if (!out) {
    state.replay_status="Could not write replay file: "+state.replay_file.string();
    return false;
  }
  const auto encoded=recomp::session::encode_input_replay(state.replay_frames);
  out.write(encoded.data(),static_cast<std::streamsize>(encoded.size()));
  if (!out) {
    state.replay_status="A write error occurred while saving the replay.";
    return false;
  }
  state.replay_status="Saved "+std::to_string(state.replay_frames.size())+
      " frames to "+state.replay_file.string();
  return true;
}

bool load_input_replay(AppState& state) {
  if (state.replay_file.empty()) {
    state.replay_status="Replay storage is unavailable for this installation.";
    return false;
  }
  std::error_code file_error;
  const auto replay_size=std::filesystem::file_size(state.replay_file,file_error);
  if (file_error||replay_size>64ULL*1024ULL*1024ULL) {
    state.replay_status="Replay file is missing or exceeds the 64 MiB safety limit.";
    return false;
  }
  std::ifstream in(state.replay_file,std::ios::binary);
  if (!in) {
    state.replay_status="No replay file has been saved for this game yet.";
    return false;
  }
  const std::string contents((std::istreambuf_iterator<char>(in)),
                              std::istreambuf_iterator<char>());
  std::vector<recomp::InputState> decoded;
  std::string error;
  if (!recomp::session::decode_input_replay(contents,decoded,error)) {
    state.replay_status=error;
    return false;
  }
  state.replay_frames=std::move(decoded);
  state.replay_position=0;
  state.replay_status="Loaded "+std::to_string(state.replay_frames.size())+
      " recorded frames.";
  return true;
}

void start_input_recording(AppState& state) {
  if(!state.rom_valid||!state.game||!state.game->is_loaded()) return;
  state.recording=false;
  restart_game(state);
  state.replay_frames.clear();
  state.replay_position=0;
  state.replaying=false;
  state.recording=true;
  state.replay_status="Recording from a fresh game reset...";
  state.options_open=false;
  state.paused=false;
  state.last_playtime_tick_ns=SDL_GetTicksNS();
  state.pending_select_pulse=false;
  state.action_pressed_latch.fill(false);
}

void start_input_playback(AppState& state) {
  if(!state.rom_valid||!state.game||!state.game->is_loaded()) return;
  if (state.replay_frames.empty()&&!load_input_replay(state)) return;
  restart_game(state);
  state.replaying=true;
  state.replay_position=0;
  state.recording=false;
  state.replay_status="Playing recorded input...";
  state.options_open=false;
  state.paused=false;
}

bool capture_screenshot(AppState& state) {
  if (!state.game||!state.rom_valid||!state.game->is_loaded()) return false;
  const auto directory=state.preferences_file.parent_path()/"screenshots";
  std::error_code ec;
  std::filesystem::create_directories(directory,ec);
  if (ec) {
    state.screenshot_status="Could not create screenshot folder: "+ec.message();
    return false;
  }
  std::uint64_t index=1;
  std::filesystem::path destination;
  do {
    destination=directory/("screenshot_"+std::to_string(index++)+".bmp");
  } while (std::filesystem::exists(destination,ec)&&!ec);
  if (ec) {
    state.screenshot_status="Could not inspect screenshot folder: "+ec.message();
    return false;
  }
  std::string error;
  if (!recomp::session::write_bmp(destination,state.game->video_frame(),error)) {
    state.screenshot_status=error;
    return false;
  }
  state.screenshot_status="Screenshot saved: "+destination.string();
  append_session_log(state,state.screenshot_status);
  return true;
}


std::filesystem::path save_state_path(const AppState& state,int slot) {
  return state.preferences_file.parent_path()/("save-slot-"+std::to_string(slot+1)+".a26state");
}

bool save_game_state(AppState& state,int slot) {
  if(!state.game||!state.rom_valid||!state.game->is_loaded()||state.preferences_file.empty()) {
    state.save_status="Save-state storage is unavailable for this installation.";
    return false;
  }
  std::vector<std::uint8_t> bytes;
  std::string error;
  if(!state.game->save_state(bytes,error)) {
    state.save_status="Save failed: "+error;
    return false;
  }
  const auto destination=save_state_path(state,slot);
  std::error_code ec;
  std::filesystem::create_directories(destination.parent_path(),ec);
  if(ec) {
    state.save_status="Could not create save folder: "+ec.message();
    return false;
  }
  const auto temporary=destination.string()+".tmp";
  {
    std::ofstream out(temporary,std::ios::binary|std::ios::trunc);
    if(!out) {
      state.save_status="Could not open save-state file for writing.";
      return false;
    }
    out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    out.close();
    if(!out) {
      state.save_status="Failed while writing save-state file.";
      std::filesystem::remove(temporary,ec);
      return false;
    }
  }
  std::filesystem::rename(temporary,destination,ec);
  if(ec) {
    std::error_code remove_error;
    std::filesystem::remove(destination,remove_error);
    ec.clear();
    std::filesystem::rename(temporary,destination,ec);
  }
  if(ec) {
    state.save_status="Could not finalize save-state file: "+ec.message();
    std::filesystem::remove(temporary,ec);
    return false;
  }
  state.save_status="Saved slot "+std::to_string(slot+1)+".";
  const auto preview_directory=state.preferences_file.parent_path()/"save-previews";
  const auto preview_path=preview_directory/("slot-"+std::to_string(slot+1)+".bmp");
  std::string preview_error;
  if(!recomp::session::write_bmp(preview_path,state.game->video_frame(),preview_error))
    append_session_log(state,"Save preview not written: "+preview_error);
  else
    append_session_log(state,"Updated save preview: "+preview_path.string());
  append_session_log(state,state.save_status);
  return true;
}

bool load_game_state(AppState& state,int slot) {
  if(!state.game||!state.rom_valid||!state.game->is_loaded()||state.preferences_file.empty()) {
    state.save_status="Save-state storage is unavailable for this installation.";
    return false;
  }
  const auto source=save_state_path(state,slot);
  std::error_code ec;
  const auto size=std::filesystem::file_size(source,ec);
  if(ec||size==0||size>2ULL*1024ULL*1024ULL) {
    state.save_status="Save slot "+std::to_string(slot+1)+" is missing or invalid.";
    return false;
  }
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
  std::ifstream in(source,std::ios::binary);
  if(!in) {
    state.save_status="Could not open save slot "+std::to_string(slot+1)+".";
    return false;
  }
  in.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
  if(!in) {
    state.save_status="Could not read save slot "+std::to_string(slot+1)+".";
    return false;
  }
  std::string error;
  if(!state.game->load_state(bytes,error)) {
    state.save_status="Load failed: "+error;
    return false;
  }
  state.recording=false;
  state.replaying=false;
  state.rewind_history.clear();
  state.rewind_bytes=0;
  state.processed_frame_stamp=~std::uint64_t{0};
  state.options_open=false;
  state.paused=false;
  state.game_started=true;
  state.last_playtime_tick_ns=SDL_GetTicksNS();
  state.last_auto_save_tick_ns=state.last_playtime_tick_ns;
  state.save_status="Loaded slot "+std::to_string(slot+1)+".";
  append_session_log(state,state.save_status);
  return true;
}

std::filesystem::path auto_save_state_path(const AppState& state) {
  if(state.preferences_file.empty()) return {};
  return state.preferences_file.parent_path()/"auto-resume.a26state";
}

bool save_auto_state(AppState& state) {
  if(!state.settings.auto_save_resume||!state.game||!state.rom_valid||
     !state.game->is_loaded()||state.preferences_file.empty()) return false;
  // Throttle retries too: a disk-full or permission error must not be logged
  // and retried once per render loop iteration.
  state.last_auto_save_tick_ns=SDL_GetTicksNS();
  std::vector<std::uint8_t> bytes;
  std::string error;
  if(!state.game->save_state(bytes,error)) {
    state.save_status="Auto-save failed: "+error;
    append_session_log(state,state.save_status);
    return false;
  }
  const auto destination=auto_save_state_path(state);
  std::error_code ec;
  std::filesystem::create_directories(destination.parent_path(),ec);
  if(ec) {
    state.save_status="Could not create auto-save folder: "+ec.message();
    append_session_log(state,state.save_status);
    return false;
  }
  auto temporary=destination;
  temporary += ".tmp";
  {
    std::ofstream out(temporary,std::ios::binary|std::ios::trunc);
    if(!out) {
      state.save_status="Could not open auto-save file for writing.";
      append_session_log(state,state.save_status);
      return false;
    }
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    out.close();
    if(!out) {
      state.save_status="Failed while writing auto-save file.";
      std::filesystem::remove(temporary,ec);
      append_session_log(state,state.save_status);
      return false;
    }
  }
  std::filesystem::rename(temporary,destination,ec);
  if(ec) {
    std::error_code ignored;
    std::filesystem::remove(destination,ignored);
    ec.clear();
    std::filesystem::rename(temporary,destination,ec);
  }
  if(ec) {
    state.save_status="Could not finalize auto-save: "+ec.message();
    std::filesystem::remove(temporary,ec);
    append_session_log(state,state.save_status);
    return false;
  }
  state.save_status="Automatically saved the current session.";
  state.last_auto_save_tick_ns=SDL_GetTicksNS();
  append_session_log(state,state.save_status);
  return true;
}

bool load_auto_state(AppState& state) {
  if(!state.settings.auto_save_resume||!state.game||!state.rom_valid||
     !state.game->is_loaded()||state.preferences_file.empty()) return false;
  const auto source=auto_save_state_path(state);
  std::error_code ec;
  const auto size=std::filesystem::file_size(source,ec);
  if(ec||size==0||size>2ULL*1024ULL*1024ULL) return false;
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
  std::ifstream in(source,std::ios::binary);
  if(!in) return false;
  in.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
  if(!in) return false;
  std::string error;
  if(!state.game->load_state(bytes,error)) {
    state.save_status="Previous auto-save was not restored: "+error;
    append_session_log(state,state.save_status);
    return false;
  }
  // Auto-resume means continue playing immediately after the previous
  // session is restored; do not leave the restored game paused behind
  // the options screen.
  state.options_open=false;
  state.paused=false;
  state.game_started=true;
  state.last_playtime_tick_ns=SDL_GetTicksNS();
  state.last_auto_save_tick_ns=state.last_playtime_tick_ns;
  state.processed_frame_stamp=~std::uint64_t{0};
  state.save_status="Restored the previous session automatically.";
  append_session_log(state,state.save_status);
  return true;
}

void trim_rewind_history(AppState& state) {
  const auto max_frames=static_cast<std::size_t>(state.settings.rewind_seconds)*60U;
  constexpr std::size_t max_bytes=64U*1024U*1024U;
  while(!state.rewind_history.empty()&&
        (state.rewind_history.size()>max_frames||state.rewind_bytes>max_bytes)) {
    state.rewind_bytes-=state.rewind_history.front().size();
    state.rewind_history.pop_front();
  }
}

void store_rewind_snapshot(AppState& state) {
  if(!state.game) return;
  std::vector<std::uint8_t> snapshot;
  std::string error;
  if(!state.game->save_state(snapshot,error)) {
    state.rewind_status="Rewind unavailable: "+error;
    return;
  }
  state.rewind_bytes+=snapshot.size();
  state.rewind_history.push_back(std::move(snapshot));
  trim_rewind_history(state);
  state.rewind_status="Rewind buffer: "+std::to_string(state.rewind_history.size())+" frames.";
}

bool rewind_one_frame(AppState& state) {
  if(state.rewind_history.empty()) {
    state.rewind_status="Rewind buffer is empty.";
    return false;
  }
  std::string error;
  const auto& snapshot=state.rewind_history.back();
  if(!state.game->load_state(snapshot,error)) {
    state.rewind_status="Rewind restore failed: "+error;
    return false;
  }
  state.rewind_bytes-=snapshot.size();
  state.rewind_history.pop_back();
  if(state.total_frames>0) --state.total_frames;
  state.processed_frame_stamp=~std::uint64_t{0};
  state.last_playtime_tick_ns=SDL_GetTicksNS();
  state.rewind_status="Rewinding... "+std::to_string(state.rewind_history.size())+" frames remain.";
  return true;
}

void update_session_stats(AppState& state) {
  ++state.total_frames;
  ++state.stats_window_frames;
  const std::uint64_t now=SDL_GetTicksNS();
  if (!state.paused&&state.last_playtime_tick_ns!=0&&now>=state.last_playtime_tick_ns)
    state.playtime_ns+=now-state.last_playtime_tick_ns;
  state.last_playtime_tick_ns=now;
  if (state.stats_window_started_ns==0) state.stats_window_started_ns=now;
  const std::uint64_t elapsed=now-state.stats_window_started_ns;
  if (elapsed>=1000000000ULL) {
    state.measured_game_fps=static_cast<double>(state.stats_window_frames)*
        1000000000.0/static_cast<double>(elapsed);
    state.stats_window_frames=0;
    state.stats_window_started_ns=now;
  }
}

void run_emulated_frame(AppState& state,SDL_AudioStream* audio) {
  if(!state.game||!state.rom_valid||!state.game->is_loaded()) {
    state.paused=true;
    state.options_open=true;
    return;
  }
  recomp::InputState input;
  if (state.replaying) {
    if (state.replay_position>=state.replay_frames.size()) {
      if(state.settings.loop_replay&&!state.replay_frames.empty()) {
        state.replay_position=0;
        state.replay_status="Looping recorded input...";
      } else {
        state.replaying=false;
        state.paused=true;
        state.replay_status="Replay finished.";
        return;
      }
    }
    input=state.replay_frames[state.replay_position++];
  } else {
    input=make_input(state);
  }
  if (state.recording) {
    if (state.replay_frames.size()<1000000U) {
      state.replay_frames.push_back(input);
    } else {
      state.recording=false;
      save_input_replay(state);
      state.replay_status="Recording reached the one-million-frame limit and was saved.";
    }
  }
  if(!state.replaying) store_rewind_snapshot(state);
  if(state.settings.controller_rumble&&state.gamepad) {
    for(std::size_t player=0;player<input.joysticks.size();++player) {
      const bool fire=input.joysticks[player].fire;
      if(fire&&!state.previous_fire_state[player])
        (void)SDL_RumbleGamepad(state.gamepad,0x5000,0x9000,80);
      state.previous_fire_state[player]=fire;
    }
  } else {
    state.previous_fire_state.fill(false);
  }
  state.game->run_frame(input);
  update_session_stats(state);
  advance_reset_sequence(state);
  state.action_pressed_latch.fill(false);
  state.pending_select_pulse=false;
  state.step_requested=false;
  if (audio) {
    auto samples=state.game->take_audio_samples();
    const bool normal_speed=std::abs(state.settings.speed_multiplier-1.0F)<0.01F;
    if (!state.settings.muted&&normal_speed&&!samples.empty()) {
      for (auto& sample:samples)
        sample=std::clamp(sample*state.settings.volume,-1.0F,1.0F);
      SDL_PutAudioStreamData(audio,samples.data(),
          static_cast<int>(samples.size()*sizeof(float)));
    }
  }
  if (!state.game->last_error().empty()) {
    state.runtime_error=std::string(state.game->last_error());
    state.paused=true;
    state.recording=false;
    state.replaying=false;
  } else if (state.replaying&&state.replay_position>=state.replay_frames.size()) {
    state.replaying=false;
    state.paused=true;
    state.replay_status="Replay finished.";
  }
}

void request_console_reset(AppState& state) {
  state.reset_asserted_reads_before=state.game->input_diagnostics().reset_asserted_reads;
  state.reset_seen_by_game=false;
  state.reset_timed_out=false;
  state.reset_frames_remaining=kConsoleSwitchPulseMaxFrames;
}

void restart_game(AppState& state) {
  if (!state.game||!state.rom_valid||!state.game->is_loaded()) return;
  state.game->reset();
  state.rewind_history.clear();
  state.rewind_bytes=0;
  state.rewind_held=false;
  state.processed_frame_stamp=~std::uint64_t{0};
  state.previous_pixels.clear();
  if (state.recording) save_input_replay(state);
  state.recording=false;
  state.replaying=false;
  state.replay_position=0;
  state.game_started=true;
  state.options_open=false;
  state.paused=false;
  state.startup_reset_delay_frames=kStartupResetDelayFrames;
  state.reset_frames_remaining=0;
  state.reset_seen_by_game=false;
  state.reset_timed_out=false;
  state.pending_select_pulse=false;
  state.key_down.fill(false);
  state.button_down.fill(false);
  state.action_pressed_latch.fill(false);
  state.input_trace=state.game->input_diagnostics();
  state.runtime_error.clear();
  state.last_playtime_tick_ns=SDL_GetTicksNS();
  state.last_auto_save_tick_ns=state.last_playtime_tick_ns;
  append_session_log(state,"Game reset.");
}

void advance_reset_sequence(AppState& state) {
  state.input_trace=state.game->input_diagnostics();
  if (state.reset_frames_remaining>0) {
    if (state.input_trace.reset_asserted_reads>state.reset_asserted_reads_before) {
      state.reset_seen_by_game=true;
      if (state.reset_frames_remaining>kConsoleSwitchPulseFramesAfterRead)
        state.reset_frames_remaining=kConsoleSwitchPulseFramesAfterRead;
    }
    --state.reset_frames_remaining;
    if (state.reset_frames_remaining==0&&!state.reset_seen_by_game)
      state.reset_timed_out=true;
  } else if (state.startup_reset_delay_frames>0) {
    --state.startup_reset_delay_frames;
    if (state.startup_reset_delay_frames==0) request_console_reset(state);
  }
}

const char* button_name(SDL_GamepadButton button) {
  switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH:return "South";
    case SDL_GAMEPAD_BUTTON_EAST:return "East";
    case SDL_GAMEPAD_BUTTON_WEST:return "West";
    case SDL_GAMEPAD_BUTTON_NORTH:return "North";
    case SDL_GAMEPAD_BUTTON_BACK:return "Back";
    case SDL_GAMEPAD_BUTTON_START:return "Start";
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:return "L3";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:return "R3";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:return "L1";
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:return "R1";
    case SDL_GAMEPAD_BUTTON_DPAD_UP:return "D-pad Up";
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:return "D-pad Down";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:return "D-pad Left";
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:return "D-pad Right";
    default:return "Unmapped";
  }
}

const char* axis_name(SDL_GamepadAxis axis) {
  switch (axis) {
    case SDL_GAMEPAD_AXIS_LEFTX:return "Left Stick X";
    case SDL_GAMEPAD_AXIS_LEFTY:return "Left Stick Y";
    case SDL_GAMEPAD_AXIS_RIGHTX:return "Right Stick X";
    case SDL_GAMEPAD_AXIS_RIGHTY:return "Right Stick Y";
    case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:return "Left Trigger";
    case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:return "Right Trigger";
    default:return "Unknown";
  }
}

bool axis_negative(Sint16 value,float deadzone) {
  return value < -static_cast<Sint16>(std::clamp(deadzone,0.05F,0.75F)*32767.0F);
}
bool axis_positive(Sint16 value,float deadzone) {
  return value > static_cast<Sint16>(std::clamp(deadzone,0.05F,0.75F)*32767.0F);
}

std::uint8_t axis_to_paddle(Sint16 value,SDL_GamepadAxis axis) {
  if (axis==SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis==SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
    return static_cast<std::uint8_t>(
        (static_cast<std::uint32_t>(std::max<Sint16>(0,value))*255U)/32767U);
  }
  return static_cast<std::uint8_t>(
      (static_cast<std::uint32_t>(static_cast<int>(value)+32768)*255U)/65535U);
}

bool action_down(const AppState& state,std::size_t i,const bool* keyboard_state) {
  const auto scancode=state.settings.keys[i];
  const bool polled_key=keyboard_state && scancode>SDL_SCANCODE_UNKNOWN &&
      scancode<SDL_SCANCODE_COUNT && keyboard_state[scancode];
  const bool keyboard=state.key_down[i]||polled_key||state.action_pressed_latch[i];
  const bool gamepad=i<state.settings.buttons.size() && state.gamepad &&
      state.settings.buttons[i]>=0 && state.settings.buttons[i]<SDL_GAMEPAD_BUTTON_COUNT &&
      (state.button_down[i]||SDL_GetGamepadButton(state.gamepad,state.settings.buttons[i]));
  const int raw_button=i<state.settings.joystick_buttons.size()?state.settings.joystick_buttons[i]:-1;
  const bool joystick=state.joystick && raw_button>=0 &&
      raw_button<SDL_GetNumJoystickButtons(state.joystick) &&
      SDL_GetJoystickButton(state.joystick,raw_button);
  const bool virtual_input=state.virtual_actions[i];
  return keyboard||gamepad||joystick||virtual_input;
}

recomp::InputState make_input(AppState& state) {
  recomp::InputState input;
  const auto* keys=SDL_GetKeyboardState(nullptr);
  const auto axis=[&state](SDL_GamepadAxis selected)->Sint16 {
    return state.gamepad?SDL_GetGamepadAxis(state.gamepad,selected):0;
  };
  const auto raw_axis=[&state](int index)->Sint16 {
    return state.joystick&&index<SDL_GetNumJoystickAxes(state.joystick)
        ?SDL_GetJoystickAxis(state.joystick,index):0;
  };
  Uint8 raw_hat=0;
  if(state.joystick&&SDL_GetNumJoystickHats(state.joystick)>0)
    raw_hat=SDL_GetJoystickHat(state.joystick,0);
  const float deadzone=state.settings.joystick_deadzone;
  const bool raw_up=(raw_hat&SDL_HAT_UP)!=0||axis_negative(raw_axis(1),deadzone);
  const bool raw_down=(raw_hat&SDL_HAT_DOWN)!=0||axis_positive(raw_axis(1),deadzone);
  const bool raw_left=(raw_hat&SDL_HAT_LEFT)!=0||axis_negative(raw_axis(0),deadzone);
  const bool raw_right=(raw_hat&SDL_HAT_RIGHT)!=0||axis_positive(raw_axis(0),deadzone);
  auto& p0=input.joysticks[0];
  auto& p1=input.joysticks[1];
  p0={action_down(state,0,keys)||axis_negative(axis(SDL_GAMEPAD_AXIS_LEFTY),deadzone)||raw_up,
      action_down(state,1,keys)||axis_positive(axis(SDL_GAMEPAD_AXIS_LEFTY),deadzone)||raw_down,
      action_down(state,2,keys)||axis_negative(axis(SDL_GAMEPAD_AXIS_LEFTX),deadzone)||raw_left,
      action_down(state,3,keys)||axis_positive(axis(SDL_GAMEPAD_AXIS_LEFTX),deadzone)||raw_right,
      action_down(state,4,keys)};
  p1={action_down(state,5,keys)||axis_negative(axis(SDL_GAMEPAD_AXIS_RIGHTY),deadzone),
      action_down(state,6,keys)||axis_positive(axis(SDL_GAMEPAD_AXIS_RIGHTY),deadzone),
      action_down(state,7,keys)||axis_negative(axis(SDL_GAMEPAD_AXIS_RIGHTX),deadzone),
      action_down(state,8,keys)||axis_positive(axis(SDL_GAMEPAD_AXIS_RIGHTX),deadzone),
      action_down(state,9,keys)};
  const auto turbo_period=static_cast<std::uint64_t>(
      std::clamp(state.settings.turbo_period_frames,2,30));
  if(state.settings.turbo_fire&&(state.total_frames%turbo_period)>=turbo_period/2U) {
    p0.fire=false;
    p1.fire=false;
  }
  input.difficulty_b=state.settings.difficulty_b;
  if(state.gamepad) {
    for(std::size_t i=0;i<state.settings.paddle_axes.size();++i) {
      const auto selected=state.settings.paddle_axes[i];
      const auto value=axis_to_paddle(axis(selected),selected);
      state.paddle_values[i]=state.settings.paddle_inverted[i]
          ?static_cast<std::uint8_t>(255U-value):value;
    }
  } else if(state.joystick) {
    for(int i=0;i<SDL_GetNumJoystickAxes(state.joystick)&&i<4;++i) {
      const auto value=SDL_GetJoystickAxis(state.joystick,i);
      const auto mapped=static_cast<std::uint8_t>(
        (static_cast<std::uint32_t>(static_cast<int>(value)+32768)*255U)/65535U);
      state.paddle_values[static_cast<std::size_t>(i)]=
        state.settings.paddle_inverted[static_cast<std::size_t>(i)]
            ?static_cast<std::uint8_t>(255U-mapped):mapped;
    }
  }
  if(state.settings.mouse_paddle) {
    float mouse_x=0.0F,mouse_y=0.0F;
    int window_width=0,window_height=0;
    SDL_GetMouseState(&mouse_x,&mouse_y);
    SDL_GetWindowSize(state.window,&window_width,&window_height);
    if(window_width>0) {
      const float normalized=std::clamp(mouse_x/static_cast<float>(window_width),0.0F,1.0F);
      state.paddle_values[0]=static_cast<std::uint8_t>(std::lround(normalized*255.0F));
      if(state.settings.paddle_inverted[0])
        state.paddle_values[0]=static_cast<std::uint8_t>(255U-state.paddle_values[0]);
    }
  }
  for(std::size_t i=0;i<4;++i) {
    const auto decrease=10U+i*2U,increase=decrease+1U;
    if(action_down(state,decrease,keys)&&!action_down(state,increase,keys)&&state.paddle_values[i]>0)
      --state.paddle_values[i];
    if(action_down(state,increase,keys)&&!action_down(state,decrease,keys)&&state.paddle_values[i]<255)
      ++state.paddle_values[i];
  }
  input.paddles=state.paddle_values;
  input.paddle_fire={p0.fire,p1.fire};
  input.reset_pressed=state.reset_frames_remaining>0;
  input.select_pressed=state.pending_select_pulse;
  input.color_pressed=state.settings.black_white||(keys&&keys[SDL_SCANCODE_F1]!=0);
  return input;
}

bool apply_fullscreen_resolution(SDL_Window* window,int resolution_mode,
                                 std::string& status) {
  const auto safe_mode=std::clamp(resolution_mode,0,
      static_cast<int>(kResolutionPresets.size()-1));
  if(safe_mode==0) {
    const bool ok=SDL_SetWindowFullscreenMode(window,nullptr);
    status=ok?"Fullscreen uses the active desktop display mode."
             :"Could not select the desktop fullscreen mode: "+std::string(SDL_GetError());
    return ok;
  }
  const auto& requested=kResolutionPresets[static_cast<std::size_t>(safe_mode)];
  const SDL_DisplayID display=SDL_GetDisplayForWindow(window);
  if(display==0) {
    (void)SDL_SetWindowFullscreenMode(window,nullptr);
    status="Could not identify the display for the requested fullscreen resolution; using the active desktop mode.";
    return false;
  }
  int mode_count=0;
  SDL_DisplayMode** modes=SDL_GetFullscreenDisplayModes(display,&mode_count);
  if(!modes) {
    (void)SDL_SetWindowFullscreenMode(window,nullptr);
    status="Could not enumerate fullscreen display modes: "+std::string(SDL_GetError())+
        ". Using the active desktop mode.";
    return false;
  }
  const SDL_DisplayMode* best=nullptr;
  float best_refresh=-1.0F;
  for(int i=0;i<mode_count&&modes[i];++i) {
    const auto* mode=modes[i];
    const float density=(std::isfinite(mode->pixel_density)&&mode->pixel_density>0.0F)
        ?mode->pixel_density:1.0F;
    const int physical_width=static_cast<int>(std::lround(mode->w*density));
    const int physical_height=static_cast<int>(std::lround(mode->h*density));
    if(physical_width!=requested.width||physical_height!=requested.height) continue;
    if(!best||mode->refresh_rate>best_refresh) {
      best=mode;
      best_refresh=mode->refresh_rate;
    }
  }
  bool applied=false;
  if(best) applied=SDL_SetWindowFullscreenMode(window,best);
  if(applied) {
    status="Fullscreen mode selected: "+std::to_string(requested.width)+" x "+
        std::to_string(requested.height);
    if(best_refresh>0.0F) status+=" @ "+std::to_string(static_cast<int>(std::lround(best_refresh)))+" Hz";
  } else if(!best) {
    (void)SDL_SetWindowFullscreenMode(window,nullptr);
    status="This display does not offer "+std::to_string(requested.width)+" x "+
        std::to_string(requested.height)+" fullscreen; using its active desktop mode.";
  } else {
    (void)SDL_SetWindowFullscreenMode(window,nullptr);
    status="Could not apply the requested fullscreen mode: "+std::string(SDL_GetError())+
        ". Using the active desktop mode.";
  }
  SDL_free(modes);
  return applied;
}

void apply_display_scaling(SDL_Window* window,SDL_Renderer* renderer,
                           const ImGuiStyle& base_style,float base_font_scale) {
  int window_width=0,window_height=0,pixel_width=0,pixel_height=0;
  SDL_GetWindowSize(window,&window_width,&window_height);
  SDL_GetWindowSizeInPixels(window,&pixel_width,&pixel_height);
  float density_x=window_width>0?static_cast<float>(pixel_width)/static_cast<float>(window_width):1.0F;
  float density_y=window_height>0?static_cast<float>(pixel_height)/static_cast<float>(window_height):1.0F;
  if(!std::isfinite(density_x)||density_x<=0.0F) density_x=1.0F;
  if(!std::isfinite(density_y)||density_y<=0.0F) density_y=1.0F;
  const float pixel_density=std::sqrt(density_x*density_y);
  if(!SDL_SetRenderScale(renderer,density_x,density_y))
    SDL_Log("Could not apply renderer pixel-density scale %.3f x %.3f: %s",
      density_x,density_y,SDL_GetError());
  float display_scale=SDL_GetWindowDisplayScale(window);
  if(!std::isfinite(display_scale)||display_scale<=0.0F) display_scale=pixel_density;
  const float content_scale=display_scale/pixel_density;
  ImGui::GetStyle()=base_style;
  ImGui::GetStyle().ScaleAllSizes(content_scale);
  ImGui::GetIO().FontGlobalScale=base_font_scale*content_scale;
  SDL_Log("Display scaling: window=%dx%d pixels=%dx%d render-scale=%.3f x %.3f display-scale=%.3f ui-scale=%.3f",
    window_width,window_height,pixel_width,pixel_height,density_x,density_y,display_scale,content_scale);
}


const std::vector<std::uint32_t>& prepare_video_pixels(
    AppState& state,const recomp::VideoFrame& frame) {
  const auto count=static_cast<std::size_t>(frame.width)*frame.height;
  if(state.processed_frame_stamp==state.total_frames&&state.processed_pixels.size()==count)
    return state.processed_pixels;
  state.processed_pixels.resize(count);
  const auto source_stride=(frame.pitch_bytes?frame.pitch_bytes:frame.width*4U)/4U;
  const bool phosphor=state.settings.phosphor_persistence&&state.previous_pixels.size()==count;
  for(std::uint32_t y=0;y<frame.height;++y) {
    for(std::uint32_t x=0;x<frame.width;++x) {
      const auto i=static_cast<std::size_t>(y)*frame.width+x;
      const auto pixel=frame.argb_pixels[static_cast<std::size_t>(y)*source_stride+x];
      float r=static_cast<float>((pixel>>16U)&0xffU);
      float g=static_cast<float>((pixel>>8U)&0xffU);
      float b=static_cast<float>(pixel&0xffU);
      const float luminance=0.2126F*r+0.7152F*g+0.0722F*b;
      r=luminance+(r-luminance)*state.settings.saturation;
      g=luminance+(g-luminance)*state.settings.saturation;
      b=luminance+(b-luminance)*state.settings.saturation;
      const auto adjust=[&state](float c) {
        return std::clamp((c-127.5F)*state.settings.contrast+127.5F,0.0F,255.0F)*
            state.settings.brightness;
      };
      r=std::clamp(adjust(r),0.0F,255.0F);
      g=std::clamp(adjust(g),0.0F,255.0F);
      b=std::clamp(adjust(b),0.0F,255.0F);
      const float gray=0.2126F*r+0.7152F*g+0.0722F*b;
      switch(state.settings.palette_mode) {
        case 1: r=gray; g=gray; b=gray; break;
        case 2: r=gray; g=gray*0.72F; b=gray*0.30F; break;
        case 3: r=gray*0.28F; g=gray; b=gray*0.22F; break;
        case 4: r=gray*0.62F; g=gray*0.82F; b=gray; break;
        default: break;
      }
      if(phosphor) {
        const auto previous=state.previous_pixels[i];
        r=r*0.82F+static_cast<float>((previous>>16U)&0xffU)*0.18F;
        g=g*0.82F+static_cast<float>((previous>>8U)&0xffU)*0.18F;
        b=b*0.82F+static_cast<float>(previous&0xffU)*0.18F;
      }
      const auto rr=static_cast<std::uint32_t>(std::lround(std::clamp(r,0.0F,255.0F)));
      const auto gg=static_cast<std::uint32_t>(std::lround(std::clamp(g,0.0F,255.0F)));
      const auto bb=static_cast<std::uint32_t>(std::lround(std::clamp(b,0.0F,255.0F)));
      state.processed_pixels[i]=0xff000000U|(rr<<16U)|(gg<<8U)|bb;
    }
  }
  state.previous_pixels.resize(count);
  for(std::uint32_t y=0;y<frame.height;++y) {
    for(std::uint32_t x=0;x<frame.width;++x) {
      state.previous_pixels[static_cast<std::size_t>(y)*frame.width+x]=
          frame.argb_pixels[static_cast<std::size_t>(y)*source_stride+x];
    }
  }
  state.processed_frame_stamp=state.total_frames;
  return state.processed_pixels;
}

void draw_options(AppState& state) {
  if(!state.options_open) return;
  const ImVec2 display_size=ImGui::GetIO().DisplaySize;
  ImGui::SetNextWindowPos(ImVec2(0.0F,0.0F),ImGuiCond_Always);
  ImGui::SetNextWindowSize(display_size,ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,0.0F);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(24,18));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(12,10));
  const auto flags=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|
    ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoBringToFrontOnFocus|
    ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoNavInputs|ImGuiWindowFlags_NoNavFocus;
  ImGui::Begin("##generated_game_launcher",nullptr,flags);
  ImGui::TextColored(ImVec4(0.98F,0.76F,0.32F,1.0F),"%s",GAME_LAUNCHER_PROJECT_NAME);
  ImGui::SameLine();
  ImGui::TextDisabled("NATIVE GAME LAUNCHER");
  ImGui::SameLine();
  const float right=ImGui::GetWindowWidth()-ImGui::GetStyle().WindowPadding.x-270.0F;
  ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),right));
  const bool can_start=state.rom_valid&&state.game&&state.game->is_loaded();
  ImGui::BeginDisabled(!can_start);
  const char* start_label=state.game_started?"RESUME GAME":"START GAME";
  if(ImGui::Button(start_label,ImVec2(180,44))) {
    if(can_start) {
      if(!state.game_started) {
        state.game_started=true;
        state.startup_reset_delay_frames=kStartupResetDelayFrames;
        state.reset_frames_remaining=0;
        state.reset_seen_by_game=false;
        state.reset_timed_out=false;
        state.input_trace=state.game->input_diagnostics();
      }
      state.options_open=false;
      state.paused=false;
      state.pending_select_pulse=false;
      state.action_pressed_latch.fill(false);
    }
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  if(ImGui::Button("QUIT",ImVec2(100,44))) state.running=false;
  ImGui::TextDisabled(can_start
      ?"Configure controls, display and audio. Press Escape during play to return here."
      :"A matching ROM dump is required before gameplay can start.");
  ImGui::Separator();

  if(ImGui::BeginTabBar("generated_launcher_tabs",ImGuiTabBarFlags_FittingPolicyScroll)) {
    if(ImGui::BeginTabItem("Game ROM")) {
      ImGui::Spacing();
      ImGui::TextUnformatted("YOUR CARTRIDGE FILE");
      ImGui::TextWrapped("This native game build requires your own legally obtained ROM dump. The ROM is not included in the launcher.");
      ImGui::Spacing();
      if(ImGui::Button("CHOOSE GAME ROM...",ImVec2(-1,48))) request_rom_file(state);
      ImGui::Spacing();
      if(state.rom_valid) {
        ImGui::TextColored(ImVec4(0.30F,0.86F,0.52F,1.0F),"ROM VERIFIED");
        ImGui::TextWrapped("The selected file matches this build and is ready to play.");
      } else {
        ImGui::TextColored(ImVec4(1.0F,0.48F,0.36F,1.0F),"ROM REQUIRED");
        ImGui::TextWrapped("%s",state.rom_status.c_str());
      }
      if(!state.rom_path.empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled("SELECTED FILE");
        ImGui::TextWrapped("%s",state.rom_path.c_str());
      }
      ImGui::Spacing();
      ImGui::Separator();
      ImGui::TextUnformatted("FILE REQUIREMENTS");
      ImGui::BulletText("Raw .a26, .bin, or .rom file");
      ImGui::BulletText("Exact original cartridge size and revision");
      ImGui::TextDisabled("Expected SHA-256");
      ImGui::TextWrapped("%s",atari2600_generated::kCartridgeSha256);
      ImGui::TextWrapped("The selected path is saved locally. The ROM file itself is never copied into this project.");
      ImGui::EndTabItem();
    }
    if(ImGui::BeginTabItem("Controls")) {
      ImGui::Spacing();
      ImGui::TextWrapped("Keyboard input works independently of controllers. Select a binding, then press the key or button to assign it.");
      if(state.gamepad) ImGui::Text("SDL gamepad detected: %s",SDL_GetGamepadName(state.gamepad));
      else if(state.joystick) ImGui::Text("Raw controller detected: %s",SDL_GetJoystickName(state.joystick));
      else ImGui::TextDisabled("No controller detected. Connect a USB/Bluetooth controller to use it.");
      const ImVec2 available=ImGui::GetContentRegionAvail();
      ImGui::BeginChild("##launcher_controls_scroll",ImVec2(0,available.y-56.0F),ImGuiChildFlags_Borders);
      if(ImGui::BeginTable("generated_bindings",4,
          ImGuiTableFlags_BordersInnerH|ImGuiTableFlags_RowBg|ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Action",ImGuiTableColumnFlags_WidthStretch,1.15F);
        ImGui::TableSetupColumn("Keyboard",ImGuiTableColumnFlags_WidthStretch,0.9F);
        ImGui::TableSetupColumn("SDL Gamepad",ImGuiTableColumnFlags_WidthStretch,0.9F);
        ImGui::TableSetupColumn("Raw joystick",ImGuiTableColumnFlags_WidthStretch,0.9F);
        ImGui::TableHeadersRow();
        for(std::size_t i=0;i<kActionCount;++i) {
          ImGui::TableNextRow();
          ImGui::TableSetColumnIndex(0);
          ImGui::TextUnformatted(kActionNames[i]);
          ImGui::TableSetColumnIndex(1);
          ImGui::PushID(static_cast<int>(i));
          const auto* key_name=SDL_GetScancodeName(state.settings.keys[i]);
          const std::string key_label=state.capture_key==static_cast<int>(i)
            ?"Press a key...":(key_name[0]?key_name:"Unmapped");
          if(ImGui::Button(key_label.c_str(),ImVec2(-1,32))) {
            state.capture_key=static_cast<int>(i);
            state.capture_button=-1;
            state.capture_joystick_button=-1;
          }
          ImGui::PopID();
          ImGui::TableSetColumnIndex(2);
          if(i<kGamepadActionCount) {
            ImGui::PushID(static_cast<int>(100+i));
            const std::string button_label=state.capture_button==static_cast<int>(i)
              ?"Press a button...":button_name(state.settings.buttons[i]);
            if(ImGui::Button(button_label.c_str(),ImVec2(-1,32))) {
              state.capture_button=static_cast<int>(i);
              state.capture_key=-1;
              state.capture_joystick_button=-1;
            }
            ImGui::PopID();
          } else ImGui::TextDisabled("Keyboard / analog");
          ImGui::TableSetColumnIndex(3);
          if(i<kGamepadActionCount) {
            ImGui::PushID(static_cast<int>(200+i));
            const int mapped=state.settings.joystick_buttons[i];
            const std::string raw_label=state.capture_joystick_button==static_cast<int>(i)
              ?"Press a button...":(mapped<0?"Unmapped":"Button "+std::to_string(mapped+1));
            if(ImGui::Button(raw_label.c_str(),ImVec2(-1,32))) {
              state.capture_joystick_button=static_cast<int>(i);
              state.capture_key=-1;
              state.capture_button=-1;
            }
            ImGui::PopID();
          } else ImGui::TextDisabled("Keyboard / analog");
        }
        ImGui::EndTable();
      }
      ImGui::Spacing();
      ImGui::TextUnformatted("ANALOG PADDLE AXES");
      const char* axes[]={"Left Stick X","Left Stick Y","Right Stick X","Right Stick Y",
                          "Left Trigger","Right Trigger"};
      for(std::size_t i=0;i<state.settings.paddle_axes.size();++i) {
        ImGui::PushID(static_cast<int>(300+i));
        ImGui::Text("Paddle %zu",i+1);
        ImGui::SameLine(150);
        int selected=static_cast<int>(state.settings.paddle_axes[i]);
        if(ImGui::Combo("##paddle_axis",&selected,axes,SDL_GAMEPAD_AXIS_COUNT)) {
          state.settings.paddle_axes[i]=static_cast<SDL_GamepadAxis>(selected);
          save_settings(state);
        }
        ImGui::PopID();
      }
      ImGui::EndChild();
      const auto live_input=make_input(state);
      ImGui::Separator();
      ImGui::TextUnformatted("LIVE CONTROLLER TEST");
      for (std::size_t player=0;player<live_input.joysticks.size();++player) {
        const auto& joy=live_input.joysticks[player];
        ImGui::Text("Joystick %zu: U %s  D %s  L %s  R %s  FIRE %s",
            player+1,joy.up?"ON":"--",joy.down?"ON":"--",
            joy.left?"ON":"--",joy.right?"ON":"--",joy.fire?"ON":"--");
      }
      for (std::size_t paddle=0;paddle<live_input.paddles.size();++paddle) {
        const float amount=static_cast<float>(live_input.paddles[paddle])/255.0F;
        const std::string label="Paddle "+std::to_string(paddle+1)+"  "+
            std::to_string(static_cast<unsigned>(live_input.paddles[paddle]));
        ImGui::ProgressBar(amount,ImVec2(-1,18),label.c_str());
      }
      ImGui::SliderFloat("Joystick analog deadzone",&state.settings.joystick_deadzone,
                         0.05F,0.75F,"%.2f");
      if(ImGui::IsItemDeactivatedAfterEdit()) save_settings(state);
      for(std::size_t i=0;i<state.settings.paddle_inverted.size();++i) {
        ImGui::PushID(static_cast<int>(600+i));
        const std::string label="Invert paddle "+std::to_string(i+1);
        if(ImGui::Checkbox(label.c_str(),&state.settings.paddle_inverted[i])) save_settings(state);
        ImGui::PopID();
      }
      if(ImGui::Button("Restore default controls",ImVec2(240,40))) {
        set_default_controls(state.settings);
        state.key_down.fill(false);
        state.button_down.fill(false);
        state.action_pressed_latch.fill(false);
        state.capture_key=-1;
        state.capture_button=-1;
        state.capture_joystick_button=-1;
        state.paddle_values.fill(128);
        state.settings.paddle_inverted.fill(false);
        state.settings.joystick_deadzone=0.28F;
        save_settings(state);
      }
      ImGui::EndTabItem();
    }
    if(ImGui::BeginTabItem("Video")) {
      ImGui::Spacing();
      ImGui::TextWrapped("The Atari picture is presented in its corrected 4:3 view. Nearest-neighbour scaling keeps original pixels crisp.");
      const char* resolution_items=
          "Custom / resizable\0"
          "320 x 240 (native low)\0"
          "640 x 480\0"
          "800 x 600\0"
          "1024 x 768\0"
          "1280 x 720 (HD)\0"
          "1280 x 960\0"
          "1600 x 900\0"
          "1920 x 1080 (Full HD)\0"
          "1920 x 1440\0"
          "2560 x 1440 (QHD)\0"
          "3840 x 2160 (4K UHD)\0"
          "7680 x 4320 (8K UHD)\0";
      if(ImGui::Combo("Output resolution",&state.settings.resolution_mode,resolution_items)) {
        const auto& preset=kResolutionPresets[static_cast<std::size_t>(state.settings.resolution_mode)];
        if(state.settings.fullscreen) {
          (void)apply_fullscreen_resolution(state.window,state.settings.resolution_mode,state.video_status);
          (void)SDL_SyncWindow(state.window);
        } else if(preset.width>0&&preset.height>0) {
          SDL_SetWindowSize(state.window,preset.width,preset.height);
          state.video_status="Windowed output set to "+std::to_string(preset.width)+" x "+
              std::to_string(preset.height)+".";
        } else {
          state.video_status="Window size is user-resizable.";
        }
        save_settings(state);
      }
      ImGui::TextDisabled("Windowed presets go from 320 x 240 to 8K UHD. Fullscreen requests the exact monitor mode when available.");
      if(!state.video_status.empty()) ImGui::TextWrapped("%s",state.video_status.c_str());
      if(ImGui::Checkbox("Integer scaling",&state.settings.integer_scale)) {
        if(!state.settings.integer_scale) state.settings.upscale_mode=0;
        save_settings(state);
      }
      if(ImGui::Combo("Pixel upscale factor",&state.settings.upscale_mode,kUpscaleLabels)) {
        state.settings.integer_scale=true;
        state.settings.linear_filter=false;
        if(state.texture) SDL_SetTextureScaleMode(state.texture,SDL_SCALEMODE_NEAREST);
        save_settings(state);
      }
      ImGui::TextDisabled("Auto fit fills the largest integer scale that fits the selected resolution; fixed factors preserve crisp pixels.");
      if(ImGui::Checkbox("Smooth pixel filtering",&state.settings.linear_filter)) {
        if(state.texture) SDL_SetTextureScaleMode(state.texture,
          state.settings.linear_filter?SDL_SCALEMODE_LINEAR:SDL_SCALEMODE_NEAREST);
        save_settings(state);
      }
      if(ImGui::Checkbox("Scanline overlay",&state.settings.scanlines)) save_settings(state);
      if(ImGui::SliderFloat("Scanline strength",&state.settings.scanline_strength,0.0F,1.0F,"%.2f"))
        state.processed_frame_stamp=~std::uint64_t{0};
      if(ImGui::IsItemDeactivatedAfterEdit()) save_settings(state);
      if(ImGui::SliderFloat("Brightness",&state.settings.brightness,0.25F,2.0F,"%.2f"))
        state.processed_frame_stamp=~std::uint64_t{0};
      if(ImGui::IsItemDeactivatedAfterEdit()) save_settings(state);
      if(ImGui::SliderFloat("Contrast",&state.settings.contrast,0.25F,2.0F,"%.2f"))
        state.processed_frame_stamp=~std::uint64_t{0};
      if(ImGui::IsItemDeactivatedAfterEdit()) save_settings(state);
      if(ImGui::SliderFloat("Saturation",&state.settings.saturation,0.0F,2.0F,"%.2f"))
        state.processed_frame_stamp=~std::uint64_t{0};
      if(ImGui::IsItemDeactivatedAfterEdit()) save_settings(state);
      if(ImGui::Combo("Color palette",&state.settings.palette_mode,"Original\0Grayscale\0Amber\0Green\0Cool\0")) {
        state.processed_frame_stamp=~std::uint64_t{0};
        save_settings(state);
      }
      if(ImGui::Checkbox("Phosphor persistence / motion trails",&state.settings.phosphor_persistence)) {
        state.processed_frame_stamp=~std::uint64_t{0};
        state.previous_pixels.clear();
        save_settings(state);
      }
      if(ImGui::Checkbox("Fullscreen",&state.settings.fullscreen)) {
        if(state.settings.fullscreen) {
          (void)apply_fullscreen_resolution(state.window,state.settings.resolution_mode,state.video_status);
          SDL_SetWindowFullscreen(state.window,true);
        } else {
          SDL_SetWindowFullscreen(state.window,false);
          if(state.settings.resolution_mode>0) {
            const auto& preset=kResolutionPresets[static_cast<std::size_t>(state.settings.resolution_mode)];
            SDL_SetWindowSize(state.window,preset.width,preset.height);
          }
        }
        save_settings(state);
      }
      ImGui::TextDisabled("Optional post-processing and output upscaling are applied by the launcher; the generated game framebuffer remains unchanged.");
      ImGui::EndTabItem();
    }
    if(ImGui::BeginTabItem("Audio")) {
      ImGui::Spacing();
      if(ImGui::Checkbox("Mute game audio",&state.settings.muted)) save_settings(state);
      if(ImGui::SliderFloat("Volume",&state.settings.volume,0.0F,2.0F,"%.0f%%")) save_settings(state);
      if(std::abs(state.settings.speed_multiplier-1.0F)>=0.01F)
        ImGui::TextDisabled("Audio is muted automatically while slow motion or fast-forward is active.");
      ImGui::EndTabItem();
    }
    if(ImGui::BeginTabItem("Game")) {
      ImGui::BeginChild("##launcher_game_options_scroll",ImVec2(0,0),ImGuiChildFlags_None);
      ImGui::Spacing();
      if(ImGui::Button("Reset game",ImVec2(180,42))) restart_game(state);
      if(state.reset_frames_remaining>0) {
        ImGui::TextDisabled("Atari RESET switch pulse: waiting for the game to read SWCHB.");
      } else if(state.startup_reset_delay_frames>0) {
        ImGui::TextDisabled("Game startup: the Atari RESET switch will be pressed after initialization.");
      } else if(state.reset_timed_out) {
        ImGui::TextColored(ImVec4(1.0F,0.55F,0.28F,1.0F),
          "The game did not read the Atari RESET switch during the pulse.");
      }
      ImGui::SameLine();
      if(ImGui::Button("Step one frame",ImVec2(180,42))) state.step_requested=true;
      ImGui::TextDisabled("RESET and MODE remain visible during gameplay. F2 resets; Tab selects the next game mode.");
      ImGui::Separator();
      ImGui::TextUnformatted("SAVE STATES & REWIND");
      const char* save_slots[]={"Slot 1","Slot 2","Slot 3","Slot 4","Slot 5",
                                "Slot 6","Slot 7","Slot 8","Slot 9","Slot 10"};
      ImGui::Combo("Save slot",&state.save_slot,save_slots,10);
      if(ImGui::Button("Save state",ImVec2(150,36))) save_game_state(state,state.save_slot);
      ImGui::SameLine();
      if(ImGui::Button("Load state",ImVec2(150,36))) load_game_state(state,state.save_slot);
      ImGui::TextWrapped("%s",state.save_status.c_str());
      if(ImGui::SliderInt("Rewind history (seconds)",&state.settings.rewind_seconds,1,8))
        trim_rewind_history(state);
      if(ImGui::IsItemDeactivatedAfterEdit()) save_settings(state);
      ImGui::TextDisabled("Hold F9 while playing to rewind. History is kept in memory and capped at 64 MiB.");
      ImGui::TextWrapped("%s",state.rewind_status.c_str());
      if(ImGui::Checkbox("Turbo fire (both players)",&state.settings.turbo_fire)) save_settings(state);
      if(ImGui::Checkbox("Black and white mode",&state.settings.black_white)) save_settings(state);
      for(std::size_t player=0;player<2;++player) {
        const std::string label=std::string("Player ")+std::to_string(player+1)+
            " difficulty switch: "+(state.settings.difficulty_b[player]?"B":"A");
        if(ImGui::Button(label.c_str(),ImVec2(230,34))) {
          state.settings.difficulty_b[player]=!state.settings.difficulty_b[player];
          save_settings(state);
        }
        if(player==0) ImGui::SameLine();
      }
      ImGui::Separator();
      ImGui::Text("Session frames: %llu",static_cast<unsigned long long>(state.total_frames));
      const auto seconds=state.playtime_ns/1000000000ULL;
      ImGui::Text("Play time: %llu h %02llu m %02llu s",
          static_cast<unsigned long long>(seconds/3600ULL),
          static_cast<unsigned long long>((seconds/60ULL)%60ULL),
          static_cast<unsigned long long>(seconds%60ULL));
      if(ImGui::Checkbox("Pause when window loses focus",&state.settings.pause_on_focus_loss))
        save_settings(state);
      if(ImGui::Checkbox("Show performance overlay",&state.settings.show_performance))
        save_settings(state);
      if(ImGui::Checkbox("Show live input overlay (F10)",&state.settings.show_input_overlay))
        save_settings(state);
      if(ImGui::Checkbox("Use widescreen dashboard layout",&state.settings.widescreen_layout))
        save_settings(state);
      ImGui::TextDisabled("Uses a 4:3 game viewport with a live status/controller panel filling the 16:9 side area; the game pixels are not stretched.");
      if(ImGui::Checkbox("Show gameplay HUD",&state.settings.show_game_hud))
        save_settings(state);
      if(ImGui::Checkbox("Use mouse as paddle 1",&state.settings.mouse_paddle))
        save_settings(state);
      if(ImGui::Checkbox("Show on-screen virtual controllers",&state.settings.show_on_screen_controls))
        save_settings(state);
      if(ImGui::Checkbox("Controller rumble on fire",&state.settings.controller_rumble))
        save_settings(state);
      if(ImGui::Checkbox("Loop input playback",&state.settings.loop_replay))
        save_settings(state);
      if(ImGui::Checkbox("Keep launcher window on top",&state.settings.always_on_top)) {
        SDL_SetWindowAlwaysOnTop(state.window,state.settings.always_on_top);
        save_settings(state);
      }
      if(ImGui::SliderInt("Turbo-fire period (frames)",&state.settings.turbo_period_frames,2,30))
        save_settings(state);
      if(ImGui::Checkbox("Auto-save and resume next time",&state.settings.auto_save_resume))
        save_settings(state);
      if(ImGui::SliderInt("Auto-save interval (seconds)",&state.settings.auto_save_interval_seconds,10,300))
        state.last_auto_save_tick_ns=SDL_GetTicksNS();
      if(ImGui::IsItemDeactivatedAfterEdit()) save_settings(state);
      ImGui::TextDisabled("Auto-resume is stored separately from your three manual save slots and is periodically refreshed while playing.");
      ImGui::SliderFloat("Game speed",&state.settings.speed_multiplier,
                         0.25F,4.0F,"%.2fx");
      if(ImGui::IsItemDeactivatedAfterEdit()) save_settings(state);
      const std::array<std::pair<const char*,float>,4> speed_presets{{
        {"0.5x",0.5F},{"1x",1.0F},{"2x",2.0F},{"4x",4.0F}}};
      for(std::size_t i=0;i<speed_presets.size();++i) {
        const auto& [label,value]=speed_presets[i];
        if(ImGui::Button(label)) {
          state.settings.speed_multiplier=value;
          save_settings(state);
        }
        if(i+1U<speed_presets.size()) ImGui::SameLine();
      }
      ImGui::TextDisabled("Fast-forward and slow motion mute audio to avoid a delayed audio queue.");
      ImGui::Separator();
      ImGui::TextUnformatted("INPUT RECORDING & REPLAY");
      if(state.recording) {
        ImGui::Text("Recording %zu frames",state.replay_frames.size());
        if(ImGui::Button("Stop and save recording",ImVec2(240,38))) {
          state.recording=false;
          save_input_replay(state);
        }
      } else if(ImGui::Button("Record a new session",ImVec2(240,38))) {
        start_input_recording(state);
      }
      if(!state.recording) {
        ImGui::SameLine();
        if(ImGui::Button("Play last recording",ImVec2(220,38))) start_input_playback(state);
      }
      ImGui::TextWrapped("%s",state.replay_status.c_str());
      if(ImGui::Button("Save current recording",ImVec2(220,34))&&!state.replay_frames.empty())
        save_input_replay(state);
      ImGui::SameLine();
      if(ImGui::Button("Clear recording",ImVec2(180,34))) {
        state.replay_frames.clear();
        state.replaying=false;
        state.replay_position=0;
        state.replay_status="Recording cleared.";
      }
      ImGui::Separator();
      ImGui::TextUnformatted("SCREENSHOTS");
      if(ImGui::Button("Capture screenshot (BMP)",ImVec2(240,38))) capture_screenshot(state);
      ImGui::TextWrapped("%s",state.screenshot_status.c_str());
      ImGui::TextDisabled("Screenshots and the last input recording are stored in this game's application-data folder.");
      if(!state.runtime_error.empty()) {
        ImGui::Separator();
        ImGui::TextColored(ImVec4(1.0F,0.35F,0.25F,1.0F),"%s",state.runtime_error.c_str());
      }
      ImGui::EndChild();
      ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
  }
  ImGui::End();
  ImGui::PopStyleVar(3);
}

void draw_game_hud(AppState& state) {
  // Keep quick actions available without covering much of the game picture.
  ImGui::SetNextWindowPos(ImVec2(18,18),ImGuiCond_Always);
  ImGui::SetNextWindowBgAlpha(0.84F);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,8.0F);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(10,8));
  ImGui::Begin("##generated_game_controls",nullptr,
    ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoDecoration|
    ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoNavInputs|
    ImGuiWindowFlags_NoNavFocus|ImGuiWindowFlags_NoMove);
  if(!state.settings.show_game_hud) {
    ImGui::End();
    ImGui::PopStyleVar(2);
    return;
  }
  if(ImGui::Button("RESET",ImVec2(72,36))) restart_game(state);
  ImGui::SameLine();
  if(ImGui::Button("MODE",ImVec2(72,36))) {
    state.pending_select_pulse=true;
    state.paused=false;
    state.game_started=true;
  }
  ImGui::SameLine();
  const std::string p1_diff=std::string("P1 ")+(state.settings.difficulty_b[0]?"B":"A");
  if(ImGui::Button(p1_diff.c_str(),ImVec2(64,36))) {
    state.settings.difficulty_b[0]=!state.settings.difficulty_b[0];
    save_settings(state);
  }
  ImGui::SameLine();
  const std::string p2_diff=std::string("P2 ")+(state.settings.difficulty_b[1]?"B":"A");
  if(ImGui::Button(p2_diff.c_str(),ImVec2(64,36))) {
    state.settings.difficulty_b[1]=!state.settings.difficulty_b[1];
    save_settings(state);
  }
  ImGui::SameLine();
  if(ImGui::Button(state.settings.black_white?"B/W":"COLOR",ImVec2(72,36))) {
    state.settings.black_white=!state.settings.black_white;
    save_settings(state);
  }
  ImGui::SameLine();
  if(ImGui::Button("SAVE",ImVec2(64,36))) save_game_state(state,state.save_slot);
  ImGui::SameLine();
  if(ImGui::Button("LOAD",ImVec2(64,36))) load_game_state(state,state.save_slot);
  ImGui::SameLine();
  if(ImGui::Button(state.paused?"RESUME":"PAUSE",ImVec2(88,36))) {
    state.paused=!state.paused;
    state.last_playtime_tick_ns=SDL_GetTicksNS();
    if(!state.paused) state.game_started=true;
  }
  ImGui::SameLine();
  if(ImGui::Button("SHOT",ImVec2(72,36))) capture_screenshot(state);
  ImGui::End();
  ImGui::PopStyleVar(2);
}

void draw_performance_overlay(const AppState& state) {
  if(!state.settings.show_performance||state.options_open) return;
  ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x-18.0F,18.0F),
                           ImGuiCond_Always,ImVec2(1.0F,0.0F));
  ImGui::SetNextWindowBgAlpha(0.78F);
  ImGui::Begin("##game_performance",nullptr,
      ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoDecoration|
      ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoInputs|
      ImGuiWindowFlags_NoNav|ImGuiWindowFlags_NoMove);
  ImGui::Text("FPS %.1f  |  %.2fx",state.measured_game_fps,
              state.settings.speed_multiplier);
  ImGui::Text("Frames %llu",static_cast<unsigned long long>(state.total_frames));
  if(state.rewind_held) ImGui::TextUnformatted("REWIND");
  if(state.settings.turbo_fire) ImGui::TextUnformatted("TURBO FIRE");
  ImGui::Text("SWCHA %llu  SWCHB %llu",
      static_cast<unsigned long long>(state.input_trace.swcha_reads),
      static_cast<unsigned long long>(state.input_trace.swchb_reads));
  ImGui::Text("RESET reads %llu  SELECT reads %llu",
      static_cast<unsigned long long>(state.input_trace.reset_asserted_reads),
      static_cast<unsigned long long>(state.input_trace.select_asserted_reads));
  if(state.recording) ImGui::TextUnformatted("REC");
  if(state.replaying) ImGui::Text("PLAYBACK %zu/%zu",
      state.replay_position,state.replay_frames.size());
  ImGui::End();
}

void draw_virtual_controller(AppState& state) {
  state.virtual_actions.fill(false);
  if(!state.settings.show_on_screen_controls||state.options_open) return;
  const ImVec2 display=ImGui::GetIO().DisplaySize;
  const float bottom=display.y-168.0F;
  ImGui::SetNextWindowPos(ImVec2(18.0F,bottom),ImGuiCond_Always);
  ImGui::SetNextWindowBgAlpha(0.68F);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,9.0F);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(10,8));
  ImGui::Begin("##virtual_atari_controls",nullptr,
      ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoDecoration|
      ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoNavInputs|
      ImGuiWindowFlags_NoNavFocus|ImGuiWindowFlags_NoMove);
  ImGui::TextDisabled("PLAYER 1 TOUCH / MOUSE CONTROLS");
  const auto button=[&state](const char* label,std::size_t action) {
    ImGui::Button(label,ImVec2(58.0F,42.0F));
    state.virtual_actions[action]=ImGui::IsItemActive();
  };
  ImGui::SetCursorPosX(76.0F);
  button("UP",0);
  button("LEFT",2); ImGui::SameLine(); button("DOWN",1); ImGui::SameLine(); button("RIGHT",3);
  ImGui::SameLine(270.0F);
  button("FIRE",4);
  ImGui::End();
  ImGui::PopStyleVar(2);
}

void draw_widescreen_panel(AppState& state) {
  if(!state.settings.widescreen_layout||state.options_open) return;
  const ImVec2 display=ImGui::GetIO().DisplaySize;
  if(display.x<1.55F*display.y) return;
  const float panel_x=display.x*0.75F;
  ImGui::SetNextWindowPos(ImVec2(panel_x,0.0F),ImGuiCond_Always);
  ImGui::SetNextWindowSize(ImVec2(display.x-panel_x,display.y),ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,0.0F);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(18.0F,16.0F));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(8.0F,8.0F));
  ImGui::SetNextWindowBgAlpha(0.96F);
  ImGui::Begin("##widescreen_game_dashboard",nullptr,
      ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|
      ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoScrollbar|
      ImGuiWindowFlags_NoNavInputs|ImGuiWindowFlags_NoNavFocus);
  ImGui::TextColored(ImVec4(0.98F,0.76F,0.32F,1.0F),"%s",GAME_LAUNCHER_PROJECT_NAME);
  ImGui::TextDisabled("ATARI 2600  /  WIDESCREEN DASHBOARD");
  ImGui::Separator();
  ImGui::TextColored(state.paused?ImVec4(1.0F,0.66F,0.32F,1.0F):
      ImVec4(0.35F,0.88F,0.54F,1.0F),"%s",state.paused?"PAUSED":"PLAYING");
  const auto seconds=state.playtime_ns/1000000000ULL;
  ImGui::Text("Play time  %llu:%02llu:%02llu",
      static_cast<unsigned long long>(seconds/3600ULL),
      static_cast<unsigned long long>((seconds/60ULL)%60ULL),
      static_cast<unsigned long long>(seconds%60ULL));
  ImGui::Text("Frames     %llu",static_cast<unsigned long long>(state.total_frames));
  ImGui::Text("Speed      %.2fx",state.settings.speed_multiplier);
  if(state.measured_game_fps>0.0)
    ImGui::Text("Game FPS   %.1f",state.measured_game_fps);
  ImGui::Separator();
  if(ImGui::Button("RESET GAME",ImVec2(-1,34))) restart_game(state);
  if(ImGui::Button(state.paused?"RESUME GAME":"PAUSE GAME",ImVec2(-1,34))) {
    state.paused=!state.paused;
    state.last_playtime_tick_ns=SDL_GetTicksNS();
    if(!state.paused) state.game_started=true;
  }
  if(ImGui::Button("SAVE CURRENT SLOT",ImVec2(-1,32)))
    save_game_state(state,state.save_slot);
  if(ImGui::Button("LOAD CURRENT SLOT",ImVec2(-1,32)))
    load_game_state(state,state.save_slot);
  if(ImGui::Button("TAKE SCREENSHOT",ImVec2(-1,32)))
    capture_screenshot(state);
  ImGui::Separator();
  ImGui::TextUnformatted("CONTROLLERS");
  const auto input=make_input(state);
  for(std::size_t player=0;player<input.joysticks.size();++player) {
    const auto& joy=input.joysticks[player];
    ImGui::Text("PLAYER %zu",player+1);
    ImGui::Text("U %s   D %s   L %s   R %s",
        joy.up?"ON":"--",joy.down?"ON":"--",joy.left?"ON":"--",joy.right?"ON":"--");
    ImGui::Text("FIRE %s   DIFFICULTY %s",
        joy.fire?"ON":"--",state.settings.difficulty_b[player]?"B":"A");
  }
  for(std::size_t paddle=0;paddle<input.paddles.size();++paddle) {
    const float value=static_cast<float>(input.paddles[paddle])/255.0F;
    const std::string label="PADDLE "+std::to_string(paddle+1)+"  "+
        std::to_string(static_cast<unsigned>(input.paddles[paddle]));
    ImGui::ProgressBar(value,ImVec2(-1,14),label.c_str());
  }
  ImGui::Separator();
  ImGui::TextUnformatted("SESSION");
  ImGui::Text("Save slot  %d / 10",state.save_slot+1);
  ImGui::Text("Recording  %s",state.recording?"YES":"NO");
  ImGui::Text("Playback   %s",state.replaying?"YES":"NO");
  ImGui::Text("Rewind     %s",state.rewind_held?"ACTIVE":"READY");
  ImGui::Text("Turbo fire %s",state.settings.turbo_fire?"ON":"OFF");
  ImGui::Text("Audio      %s",state.settings.muted?"MUTED":"ON");
  ImGui::Separator();
  ImGui::TextWrapped("F2 Reset   F3 Diagnostics   F4 Audio");
  ImGui::TextWrapped("F5 Record   F6 Replay   F7 Save   F8 Load");
  ImGui::TextWrapped("F9 Rewind   F10 Input   F11 Fullscreen   F12 Shot");
  ImGui::TextDisabled("ESC opens the full game settings.");
  ImGui::End();
  ImGui::PopStyleVar(3);
}

void draw_input_overlay(AppState& state) {
  if(!state.settings.show_input_overlay||state.options_open||!state.game||
     !state.rom_valid||!state.game->is_loaded()) return;
  const auto input=make_input(state);
  ImGui::SetNextWindowPos(ImVec2(18.0F,66.0F),ImGuiCond_Always);
  ImGui::SetNextWindowBgAlpha(0.76F);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,7.0F);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(10,8));
  ImGui::Begin("##live_input_monitor",nullptr,
      ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoDecoration|
      ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoNavInputs|
      ImGuiWindowFlags_NoNavFocus|ImGuiWindowFlags_NoMove);
  for(std::size_t player=0;player<input.joysticks.size();++player) {
    const auto& joy=input.joysticks[player];
    ImGui::Text("P%zu  U:%s D:%s L:%s R:%s FIRE:%s",player+1,
        joy.up?"ON":"--",joy.down?"ON":"--",joy.left?"ON":"--",
        joy.right?"ON":"--",joy.fire?"ON":"--");
  }
  for(std::size_t paddle=0;paddle<input.paddles.size();++paddle) {
    const float amount=static_cast<float>(input.paddles[paddle])/255.0F;
    const std::string label="Paddle "+std::to_string(paddle+1)+"  "+
        std::to_string(static_cast<unsigned>(input.paddles[paddle]));
    ImGui::ProgressBar(amount,ImVec2(190.0F,13.0F),label.c_str());
  }
  ImGui::End();
  ImGui::PopStyleVar(2);
}

} // namespace

int main(int argc,char** argv) {
  std::string requested_rom;
  std::string requested_user_dir;
  bool fullscreen_override=false,fullscreen_override_set=false;
  int resolution_override=-1,upscale_override=-1;
  bool mute_override=false,mute_override_set=false;
  bool scanlines_override=false,scanlines_override_set=false;
  bool auto_resume_override=false,auto_resume_override_set=false;
  bool input_overlay_override=false,input_overlay_override_set=false;
  bool integer_scale_override=false,integer_scale_override_set=false;
  bool linear_filter_override=false,linear_filter_override_set=false;
  bool speed_override_set=false,palette_override_set=false,rewind_override_set=false;
  bool auto_interval_override_set=false,volume_override_set=false,scanline_strength_override_set=false;
  bool brightness_override_set=false,contrast_override_set=false,saturation_override_set=false;
  bool deadzone_override_set=false,turbo_override_set=false,phosphor_override_set=false;
  bool performance_override_set=false;
  bool widescreen_override=false,widescreen_override_set=false;
  bool hud_override=true,hud_override_set=false,mouse_paddle_override=false,mouse_paddle_override_set=false;
  bool rumble_override=false,rumble_override_set=false,loop_replay_override=false,loop_replay_override_set=false;
  bool on_screen_override=false,on_screen_override_set=false;
  bool topmost_override=false,topmost_override_set=false;
  bool turbo_period_override_set=false;
  float speed_override=1.0F,volume_override=0.8F,scanline_strength_override=0.28F;
  float brightness_override=1.0F,contrast_override=1.0F,saturation_override=1.0F,deadzone_override=0.28F;
  bool turbo_override=false,phosphor_override=false,performance_override=false;
  int palette_override=0,rewind_override=2,auto_interval_override=60,turbo_period_override=4;
  for(int i=1;i<argc;++i) {
    const std::string argument=argv[i]?argv[i]:"";
    if(argument=="--rom"&&i+1<argc) requested_rom=argv[++i];
    else if(argument.rfind("--rom=",0)==0) requested_rom=argument.substr(6);
    else if(argument=="--user-dir"&&i+1<argc) requested_user_dir=argv[++i];
    else if(argument.rfind("--user-dir=",0)==0) requested_user_dir=argument.substr(11);
    else if(argument=="--fullscreen") { fullscreen_override=true; fullscreen_override_set=true; }
    else if(argument=="--windowed") { fullscreen_override=false; fullscreen_override_set=true; }
    else if(argument.rfind("--resolution=",0)==0) {
      const auto value=argument.substr(13);
      for(std::size_t mode=1;mode<kResolutionPresets.size();++mode) {
        const auto& preset=kResolutionPresets[mode];
        const std::string expected=std::to_string(preset.width)+"x"+std::to_string(preset.height);
        if(value==expected) { resolution_override=static_cast<int>(mode); break; }
      }
    }
    else if(argument.rfind("--upscale=",0)==0) {
      const auto value=argument.substr(10);
      if(value=="auto") upscale_override=0;
      else {
        try {
          const int factor=std::stoi(value);
          for(std::size_t mode=1;mode<kUpscaleFactors.size();++mode)
            if(kUpscaleFactors[mode]==factor) upscale_override=static_cast<int>(mode);
        } catch(...) {}
      }
    }
    else if(argument=="--mute-audio") { mute_override=true; mute_override_set=true; }
    else if(argument=="--audio") { mute_override=false; mute_override_set=true; }
    else if(argument=="--scanlines") { scanlines_override=true; scanlines_override_set=true; }
    else if(argument=="--no-scanlines") { scanlines_override=false; scanlines_override_set=true; }
    else if(argument=="--auto-resume") { auto_resume_override=true; auto_resume_override_set=true; }
    else if(argument=="--no-auto-resume") { auto_resume_override=false; auto_resume_override_set=true; }
    else if(argument=="--show-input-overlay") { input_overlay_override=true; input_overlay_override_set=true; }
    else if(argument=="--hide-input-overlay") { input_overlay_override=false; input_overlay_override_set=true; }
    else if(argument=="--widescreen") { widescreen_override=true; widescreen_override_set=true; }
    else if(argument=="--classic-layout") { widescreen_override=false; widescreen_override_set=true; }
    else if(argument=="--show-hud") { hud_override=true; hud_override_set=true; }
    else if(argument=="--hide-hud") { hud_override=false; hud_override_set=true; }
    else if(argument=="--mouse-paddle") { mouse_paddle_override=true; mouse_paddle_override_set=true; }
    else if(argument=="--no-mouse-paddle") { mouse_paddle_override=false; mouse_paddle_override_set=true; }
    else if(argument=="--on-screen-controls") { on_screen_override=true; on_screen_override_set=true; }
    else if(argument=="--no-on-screen-controls") { on_screen_override=false; on_screen_override_set=true; }
    else if(argument=="--rumble") { rumble_override=true; rumble_override_set=true; }
    else if(argument=="--no-rumble") { rumble_override=false; rumble_override_set=true; }
    else if(argument=="--loop-replay") { loop_replay_override=true; loop_replay_override_set=true; }
    else if(argument=="--no-loop-replay") { loop_replay_override=false; loop_replay_override_set=true; }
    else if(argument=="--always-on-top") { topmost_override=true; topmost_override_set=true; }
    else if(argument=="--normal-window") { topmost_override=false; topmost_override_set=true; }
    else if(argument.rfind("--turbo-period=",0)==0) {
      try { turbo_period_override=std::clamp(std::stoi(argument.substr(15)),2,30); turbo_period_override_set=true; } catch(...) {}
    }
    else if(argument=="--integer-scale") { integer_scale_override=true; integer_scale_override_set=true; }
    else if(argument=="--smooth-scale") { integer_scale_override=false; integer_scale_override_set=true; }
    else if(argument=="--linear-filter") { linear_filter_override=true; linear_filter_override_set=true; }
    else if(argument=="--nearest-filter") { linear_filter_override=false; linear_filter_override_set=true; }
    else if(argument.rfind("--rewind-seconds=",0)==0) {
      try { rewind_override=std::clamp(std::stoi(argument.substr(17)),1,8); rewind_override_set=true; } catch(...) {}
    }
    else if(argument.rfind("--autosave-interval=",0)==0) {
      try { auto_interval_override=std::clamp(std::stoi(argument.substr(20)),10,300); auto_interval_override_set=true; } catch(...) {}
    }
    else if(argument.rfind("--volume=",0)==0) {
      try { const float v=std::stof(argument.substr(9)); if(std::isfinite(v)){volume_override=std::clamp(v,0.0F,2.0F);volume_override_set=true;} } catch(...) {}
    }
    else if(argument.rfind("--scanline-strength=",0)==0) {
      try { const float v=std::stof(argument.substr(20)); if(std::isfinite(v)){scanline_strength_override=std::clamp(v,0.0F,1.0F);scanline_strength_override_set=true;} } catch(...) {}
    }
    else if(argument.rfind("--brightness=",0)==0) {
      try { const float v=std::stof(argument.substr(13)); if(std::isfinite(v)){brightness_override=std::clamp(v,0.25F,2.0F);brightness_override_set=true;} } catch(...) {}
    }
    else if(argument.rfind("--contrast=",0)==0) {
      try { const float v=std::stof(argument.substr(11)); if(std::isfinite(v)){contrast_override=std::clamp(v,0.25F,2.0F);contrast_override_set=true;} } catch(...) {}
    }
    else if(argument.rfind("--saturation=",0)==0) {
      try { const float v=std::stof(argument.substr(13)); if(std::isfinite(v)){saturation_override=std::clamp(v,0.0F,2.0F);saturation_override_set=true;} } catch(...) {}
    }
    else if(argument.rfind("--deadzone=",0)==0) {
      try { const float v=std::stof(argument.substr(11)); if(std::isfinite(v)){deadzone_override=std::clamp(v,0.05F,0.75F);deadzone_override_set=true;} } catch(...) {}
    }
    else if(argument=="--turbo-fire") { turbo_override=true; turbo_override_set=true; }
    else if(argument=="--no-turbo-fire") { turbo_override=false; turbo_override_set=true; }
    else if(argument=="--phosphor") { phosphor_override=true; phosphor_override_set=true; }
    else if(argument=="--no-phosphor") { phosphor_override=false; phosphor_override_set=true; }
    else if(argument=="--show-performance") { performance_override=true; performance_override_set=true; }
    else if(argument=="--hide-performance") { performance_override=false; performance_override_set=true; }
    else if(argument.rfind("--speed=",0)==0) {
      try {
        const float parsed=std::stof(argument.substr(8));
        if(std::isfinite(parsed)) { speed_override=std::clamp(parsed,0.25F,4.0F); speed_override_set=true; }
      } catch(...) {}
    } else if(argument.rfind("--palette=",0)==0) {
      const auto value=argument.substr(10);
      if(value=="original") { palette_override=0; palette_override_set=true; }
      else if(value=="grayscale") { palette_override=1; palette_override_set=true; }
      else if(value=="amber") { palette_override=2; palette_override_set=true; }
      else if(value=="green") { palette_override=3; palette_override_set=true; }
      else if(value=="cool") { palette_override=4; palette_override_set=true; }
    }
  }
  if(!requested_user_dir.empty()) g_user_data_override=std::filesystem::u8path(requested_user_dir);
  if (!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_AUDIO|SDL_INIT_GAMEPAD|SDL_INIT_JOYSTICK)) return 1;
  auto game=recomp::create_game();
  if (!game) {
    SDL_Log("Generated game factory returned no game instance.");
    SDL_Quit();
    return 1;
  }

  SDL_Window* window=SDL_CreateWindow(
      GAME_LAUNCHER_PROJECT_NAME,960,680,
      SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (!window) { SDL_Quit(); return 1; }
  SDL_SetWindowMinimumSize(window,320,240);
  SDL_Renderer* renderer=SDL_CreateRenderer(window,nullptr);
  if (!renderer) {
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }

  const SDL_AudioSpec audio_spec{SDL_AUDIO_F32,1,48000};
  SDL_AudioStream* audio=SDL_OpenAudioDeviceStream(
      SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&audio_spec,nullptr,nullptr);
  if (audio) SDL_ResumeAudioStreamDevice(audio);

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGui::StyleColorsDark();
  auto& io=ImGui::GetIO();
  io.FontGlobalScale=1.3F;
  auto& style=ImGui::GetStyle();
  style.ScaleAllSizes(1.25F);
  style.WindowRounding=10.0F;
  style.FrameRounding=6.0F;
  style.GrabRounding=6.0F;
  style.WindowBorderSize=0.0F;
  style.FramePadding=ImVec2(12,9);
  style.ItemSpacing=ImVec2(12,10);
  const ImGuiStyle base_style=style;
  constexpr float base_font_scale=1.3F;
  if (!ImGui_ImplSDL3_InitForSDLRenderer(window,renderer) ||
      !ImGui_ImplSDLRenderer3_Init(renderer)) {
    ImGui::DestroyContext();
    if (audio) SDL_DestroyAudioStream(audio);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }

  apply_display_scaling(window,renderer,base_style,base_font_scale);

  AppState state;
  state.game=std::move(game);
  state.window=window;
  load_settings(state);
  if(fullscreen_override_set) state.settings.fullscreen=fullscreen_override;
  if(resolution_override>=0) state.settings.resolution_mode=resolution_override;
  if(upscale_override>=0) state.settings.upscale_mode=upscale_override;
  if(mute_override_set) state.settings.muted=mute_override;
  if(scanlines_override_set) state.settings.scanlines=scanlines_override;
  if(auto_resume_override_set) state.settings.auto_save_resume=auto_resume_override;
  if(input_overlay_override_set) state.settings.show_input_overlay=input_overlay_override;
  if(integer_scale_override_set) state.settings.integer_scale=integer_scale_override;
  if(linear_filter_override_set) state.settings.linear_filter=linear_filter_override;
  if(rewind_override_set) state.settings.rewind_seconds=rewind_override;
  if(auto_interval_override_set) state.settings.auto_save_interval_seconds=auto_interval_override;
  if(volume_override_set) state.settings.volume=volume_override;
  if(scanline_strength_override_set) state.settings.scanline_strength=scanline_strength_override;
  if(brightness_override_set) state.settings.brightness=brightness_override;
  if(contrast_override_set) state.settings.contrast=contrast_override;
  if(saturation_override_set) state.settings.saturation=saturation_override;
  if(deadzone_override_set) state.settings.joystick_deadzone=deadzone_override;
  if(turbo_override_set) state.settings.turbo_fire=turbo_override;
  if(phosphor_override_set) state.settings.phosphor_persistence=phosphor_override;
  if(performance_override_set) state.settings.show_performance=performance_override;
  if(widescreen_override_set) state.settings.widescreen_layout=widescreen_override;
  if(hud_override_set) state.settings.show_game_hud=hud_override;
  if(mouse_paddle_override_set) state.settings.mouse_paddle=mouse_paddle_override;
  if(on_screen_override_set) state.settings.show_on_screen_controls=on_screen_override;
  if(rumble_override_set) state.settings.controller_rumble=rumble_override;
  if(loop_replay_override_set) state.settings.loop_replay=loop_replay_override;
  if(topmost_override_set) state.settings.always_on_top=topmost_override;
  if(turbo_period_override_set) state.settings.turbo_period_frames=turbo_period_override;
  if(speed_override_set) state.settings.speed_multiplier=speed_override;
  if(palette_override_set) state.settings.palette_mode=palette_override;
  if(resolution_override>=0) state.settings.resolution_mode=resolution_override;
  if(upscale_override>=0) {
    state.settings.upscale_mode=upscale_override;
    state.settings.integer_scale=true;
  }
  save_settings(state);
  if(!requested_rom.empty()) (void)load_rom_path(state,requested_rom);
  else {
    load_saved_rom(state);
    if(state.rom_valid&&state.settings.auto_save_resume) (void)load_auto_state(state);
  }
  if(!state.settings.fullscreen&&state.settings.resolution_mode>0) {
    const auto& preset=kResolutionPresets[static_cast<std::size_t>(state.settings.resolution_mode)];
    SDL_SetWindowSize(window,preset.width,preset.height);
    apply_display_scaling(window,renderer,base_style,base_font_scale);
    state.video_status="Windowed output set to "+std::to_string(preset.width)+" x "+
        std::to_string(preset.height)+".";
  }
  if (state.settings.fullscreen) {
    (void)apply_fullscreen_resolution(window,state.settings.resolution_mode,state.video_status);
    SDL_SetWindowFullscreen(window,true);
  }
  if (state.settings.always_on_top) SDL_SetWindowAlwaysOnTop(window,true);
  append_session_log(state,"Launcher started.");
  const auto open_controller=[&state]() {
    if(state.gamepad||state.joystick) return;
    int count=0;
    SDL_JoystickID* ids=SDL_GetGamepads(&count);
    if(ids&&count>0) state.gamepad=SDL_OpenGamepad(ids[0]);
    SDL_free(ids);
    if(state.gamepad) return;
    ids=SDL_GetJoysticks(&count);
    if(ids&&count>0) state.joystick=SDL_OpenJoystick(ids[0]);
    SDL_free(ids);
  };
  open_controller();

  Uint64 next_frame=SDL_GetTicksNS();
  constexpr Uint64 base_frame_period=1000000000ULL/60ULL;
  state.last_playtime_tick_ns=next_frame;
  while (state.running) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      ImGui_ImplSDL3_ProcessEvent(&event);
      if(event.type==SDL_EVENT_WINDOW_RESIZED||
         event.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED||
         event.type==SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED)
        apply_display_scaling(window,renderer,base_style,base_font_scale);
      if (event.type==SDL_EVENT_QUIT) state.running=false;
      if (event.type==SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        if (state.capture_key>=0) {
          state.settings.keys[static_cast<std::size_t>(state.capture_key)]=event.key.scancode;
          state.capture_key=-1;
          state.key_down.fill(false);
          state.action_pressed_latch.fill(false);
          save_settings(state);
        } else {
          if(event.key.key==SDLK_ESCAPE) {
            if(!state.rom_valid||!state.game||!state.game->is_loaded()) {
              state.options_open=true;
              state.paused=true;
            } else {
              state.options_open=!state.options_open;
              state.paused=state.options_open;
              if(!state.options_open) state.game_started=true;
            }
            state.action_pressed_latch.fill(false);
            if(state.options_open) state.pending_select_pulse=false;
          }
          if(event.key.key==SDLK_TAB&&!state.options_open) {
            state.pending_select_pulse=true;
          }
          if (event.key.key==SDLK_F2) restart_game(state);
          if(event.key.key==SDLK_F3) {
            state.settings.show_performance=!state.settings.show_performance;
            save_settings(state);
          }
          if(event.key.key==SDLK_F5) {
            if(state.recording) {
              state.recording=false;
              save_input_replay(state);
            } else start_input_recording(state);
          }
          if(event.key.key==SDLK_F6) start_input_playback(state);
          if(event.key.key==SDLK_F7) save_game_state(state,state.save_slot);
          if(event.key.key==SDLK_F8) load_game_state(state,state.save_slot);
          if(event.key.key==SDLK_F9&&!state.options_open&&!state.recording&&!state.replaying) {
            state.rewind_held=true;
            state.paused=false;
            state.game_started=true;
            next_frame=SDL_GetTicksNS();
          }
          if(event.key.key==SDLK_F10) {
            state.settings.show_input_overlay=!state.settings.show_input_overlay;
            save_settings(state);
          }
          if(event.key.key==SDLK_F4) {
            state.settings.muted=!state.settings.muted;
            save_settings(state);
          }
          if(event.key.key==SDLK_F12) capture_screenshot(state);
          if (event.key.key==SDLK_F11) {
            state.settings.fullscreen=!state.settings.fullscreen;
            SDL_SetWindowFullscreen(window,state.settings.fullscreen);
            save_settings(state);
          }
        }
      }
      if(event.type==SDL_EVENT_KEY_UP&&event.key.key==SDLK_F9) state.rewind_held=false;
      if (event.type==SDL_EVENT_KEY_UP || event.type==SDL_EVENT_KEY_DOWN) {
        if (state.capture_key<0) {
          const bool pressed=event.type==SDL_EVENT_KEY_DOWN;
          for (std::size_t i=0;i<kActionCount;++i) {
            if (state.settings.keys[i]!=event.key.scancode) continue;
            state.key_down[i]=pressed;
            if (pressed&&!state.paused&&!state.options_open)
              state.action_pressed_latch[i]=true;
          }
        }
      }
      if (event.type==SDL_EVENT_WINDOW_FOCUS_LOST) {
        state.key_down.fill(false);
        state.button_down.fill(false);
        state.action_pressed_latch.fill(false);
        state.rewind_held=false;
        if(state.settings.pause_on_focus_loss&&!state.paused) {
          state.paused=true;
          state.last_playtime_tick_ns=SDL_GetTicksNS();
        }
      }
      if(event.type==SDL_EVENT_GAMEPAD_ADDED) {
        if(!state.gamepad) {
          SDL_Gamepad* opened=SDL_OpenGamepad(event.gdevice.which);
          if(opened) {
            if(state.joystick) { SDL_CloseJoystick(state.joystick); state.joystick=nullptr; }
            state.gamepad=opened;
          }
        }
      } else if(event.type==SDL_EVENT_GAMEPAD_REMOVED&&state.gamepad&&
                SDL_GetGamepadID(state.gamepad)==event.gdevice.which) {
        SDL_CloseGamepad(state.gamepad);
        state.gamepad=nullptr;
        state.button_down.fill(false);
        state.action_pressed_latch.fill(false);
        open_controller();
      } else if(event.type==SDL_EVENT_JOYSTICK_ADDED) {
        open_controller();
      } else if(event.type==SDL_EVENT_JOYSTICK_REMOVED&&state.joystick&&
                SDL_GetJoystickID(state.joystick)==event.jdevice.which) {
        SDL_CloseJoystick(state.joystick);
        state.joystick=nullptr;
        open_controller();
      } else if(event.type==SDL_EVENT_JOYSTICK_BUTTON_DOWN&&state.joystick&&
                event.jbutton.which==SDL_GetJoystickID(state.joystick)) {
        if(state.capture_joystick_button>=0) {
          state.settings.joystick_buttons[static_cast<std::size_t>(state.capture_joystick_button)]=
            static_cast<int>(event.jbutton.button);
          state.capture_joystick_button=-1;
          save_settings(state);
        } else if(!state.paused&&!state.options_open) {
          for(std::size_t i=0;i<state.settings.joystick_buttons.size();++i)
            if(state.settings.joystick_buttons[i]==static_cast<int>(event.jbutton.button))
              state.action_pressed_latch[i]=true;
        }
      } else if ((event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
                  event.type==SDL_EVENT_GAMEPAD_BUTTON_UP) && state.gamepad &&
                 event.gbutton.which==SDL_GetGamepadID(state.gamepad)) {
        const bool pressed=event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        const auto button=static_cast<SDL_GamepadButton>(event.gbutton.button);
        if (pressed && state.capture_button>=0) {
          state.settings.buttons[static_cast<std::size_t>(state.capture_button)]=button;
          state.capture_button=-1;
          state.button_down.fill(false);
          save_settings(state);
        } else {
          for (std::size_t i=0;i<state.settings.buttons.size();++i) {
            if(state.settings.buttons[i]!=button) continue;
            state.button_down[i]=pressed;
            if(pressed&&!state.paused&&!state.options_open)
              state.action_pressed_latch[i]=true;
          }
        }
      }
    }

    process_file_dialog_result(state);
    const Uint64 now=SDL_GetTicksNS();
    if(!state.paused&&state.settings.auto_save_resume&&state.game&&state.game->is_loaded()) {
      const auto autosave_interval=static_cast<Uint64>(state.settings.auto_save_interval_seconds)*1000000000ULL;
      if(state.last_auto_save_tick_ns==0) state.last_auto_save_tick_ns=now;
      else if(now>=state.last_auto_save_tick_ns&&now-state.last_auto_save_tick_ns>=autosave_interval)
        (void)save_auto_state(state);
    }
    if(state.rewind_held&&!state.paused) {
      if(now>=next_frame) {
        if(!rewind_one_frame(state)) {
          state.rewind_held=false;
          state.paused=true;
        }
        next_frame=now+base_frame_period;
      }
    } else if (!state.paused) {
      const auto interval=static_cast<Uint64>(
          static_cast<double>(base_frame_period)/state.settings.speed_multiplier);
      unsigned frames_due=0;
      while (now>=next_frame&&frames_due<8U&&!state.paused) {
        run_emulated_frame(state,audio);
        next_frame+=interval;
        ++frames_due;
      }
      if(frames_due==8U&&now>=next_frame) next_frame=now+interval;
    } else {
      state.last_playtime_tick_ns=now;
      next_frame=now+base_frame_period;
    }
    if(state.step_requested) {
      run_emulated_frame(state,audio);
      state.paused=true;
      state.last_playtime_tick_ns=SDL_GetTicksNS();
    }
    const auto frame=state.game->video_frame();
    if (frame.width>0 && frame.height>0 && frame.argb_pixels.size()>=
        static_cast<std::size_t>(frame.width)*frame.height) {
      if (!state.texture || state.texture_width!=frame.width || state.texture_height!=frame.height) {
        if (state.texture) SDL_DestroyTexture(state.texture);
        state.texture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_ARGB8888,
            SDL_TEXTUREACCESS_STREAMING,static_cast<int>(frame.width),
            static_cast<int>(frame.height));
        state.texture_width=frame.width;
        state.texture_height=frame.height;
        if (state.texture) SDL_SetTextureScaleMode(
            state.texture,state.settings.linear_filter?SDL_SCALEMODE_LINEAR:SDL_SCALEMODE_NEAREST);
      }
      if (state.texture) {
        const auto& display_pixels=prepare_video_pixels(state,frame);
        SDL_UpdateTexture(state.texture,nullptr,display_pixels.data(),
            static_cast<int>(frame.width*sizeof(std::uint32_t)));
        SDL_SetRenderDrawColor(renderer,0,0,0,255);
        SDL_RenderClear(renderer);
        // SDL_RenderTexture coordinates are window coordinates. On HiDPI
        // displays SDL_GetRenderOutputSize returns physical pixels, which can
        // extend the destination beyond the client area and crop the bottom.
        int output_width=0,output_height=0;
        if (!SDL_GetWindowSize(window,&output_width,&output_height)) {
          SDL_Log("Could not query the launcher window size: %s",SDL_GetError());
          output_width=960;
          output_height=720;
        }
        constexpr float aspect=4.0F/3.0F;
        const bool widescreen_dashboard=state.settings.widescreen_layout&&
            static_cast<float>(output_width)/static_cast<float>(output_height)>=1.55F;
        const float game_area_width=widescreen_dashboard
            ?static_cast<float>(output_width)*0.75F:static_cast<float>(output_width);
        float width=game_area_width;
        float height=width/aspect;
        if (height>static_cast<float>(output_height)) {
          height=static_cast<float>(output_height);
          width=height*aspect;
        }
        if (state.settings.integer_scale) {
          // Atari pixels are 1.6:1; the visible 160x192 raster is 4:3.
          const int picture_width=(static_cast<int>(frame.width)*8)/5;
          const int max_scale=std::min(static_cast<int>(game_area_width)/picture_width,
                                       output_height/static_cast<int>(frame.height));
          const int requested_scale=state.settings.upscale_mode>0
              ?kUpscaleFactors[static_cast<std::size_t>(state.settings.upscale_mode)]
              :max_scale;
          const int scale=std::min(max_scale,requested_scale);
          if (scale>=1) {
            width=static_cast<float>(picture_width*scale);
            height=static_cast<float>(static_cast<int>(frame.height)*scale);
          }
        }
        const SDL_FRect destination{
          (game_area_width-width)*0.5F,
          (static_cast<float>(output_height)-height)*0.5F,width,height};
        SDL_RenderTexture(renderer,state.texture,nullptr,&destination);
        if (state.settings.scanlines) {
          SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
          const auto scanline_alpha=static_cast<std::uint8_t>(
              std::clamp(state.settings.scanline_strength,0.0F,1.0F)*255.0F);
          SDL_SetRenderDrawColor(renderer,0,0,0,scanline_alpha);
          for (float y=destination.y;y<destination.y+destination.h;y+=2.0F) {
            const SDL_FRect line{destination.x,y,destination.w,1.0F};
            SDL_RenderFillRect(renderer,&line);
          }
          SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
        }
      }
    } else {
      SDL_SetRenderDrawColor(renderer,0,0,0,255);
      SDL_RenderClear(renderer);
    }

    ImGui_ImplSDL3_NewFrame();
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui::NewFrame();
    if(state.options_open) draw_options(state);
    else {
      draw_game_hud(state);
      draw_performance_overlay(state);
      draw_input_overlay(state);
      draw_widescreen_panel(state);
      draw_virtual_controller(state);
    }
    ImGui::Render();
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(),renderer);
    SDL_RenderPresent(renderer);
    SDL_Delay(1);
  }

  const auto shutdown_now=SDL_GetTicksNS();
  if(!state.paused&&state.last_playtime_tick_ns!=0&&shutdown_now>=state.last_playtime_tick_ns)
    state.playtime_ns+=shutdown_now-state.last_playtime_tick_ns;
  if (state.recording) save_input_replay(state);
  if(state.settings.auto_save_resume) (void)save_auto_state(state);
  append_session_log(state,"Launcher closed.");
  save_settings(state);
  if (state.gamepad) SDL_CloseGamepad(state.gamepad);
  if (state.joystick) SDL_CloseJoystick(state.joystick);
  if (state.texture) SDL_DestroyTexture(state.texture);
  ImGui_ImplSDLRenderer3_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
  if (audio) SDL_DestroyAudioStream(audio);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
