// MCLA - Configuration System Implementation
#include "config.h"
#include "updater.h"
#include <algorithm>
#include <cmath>
#include <fstream>

namespace mcla {

static std::string ConfigPath = "";

Config& GetConfig() {
    static Config instance;
    return instance;
}

bool Config::Save(const std::string& path) {
    try {
        nlohmann::json j;
        j["game_data_path"] = game_data_path;
        j["save_path"] = save_path;
        j["skip_intro"] = skip_intro;
        
        // Graphics settings
        j["renderer"] = static_cast<int>(renderer);
        j["quality"] = static_cast<int>(quality);
        j["resolution_width"] = resolution_width;
        j["resolution_height"] = resolution_height;
        j["screen_aspect"] = screen_aspect;
        j["vsync"] = vsync;
        j["target_fps"] = target_fps;
        j["msaa_enabled"] = msaa_enabled;
        j["msaa_samples"] = msaa_samples;
        j["motion_blur"] = motion_blur;
        j["imposter_shadows"] = imposter_shadows;
        j["dof_enabled"] = dof_enabled;
        j["rubber_banding"] = rubber_banding;
        j["shadows"] = shadows;
        j["ambient_traffic"] = ambient_traffic;
        j["traffic_lod_pct"] = traffic_lod_pct;
        j["ambient_density_pct"] = ambient_density_pct;
        j["no_impostors"] = no_impostors;
        j["draw_distance"] = draw_distance;
        j["cvar_overrides"] = cvar_overrides;
        j["fov_scale"] = fov_scale;
        j["gamma"] = gamma;
        
        // Vulkan settings
        j["vulkan_driver"] = vulkan_driver;
        j["use_custom_vulkan_driver"] = use_custom_vulkan_driver;
        
        // Audio settings
        j["master_volume"] = master_volume;
        j["music_volume"] = music_volume;
        j["sfx_volume"] = sfx_volume;
        j["voice_volume"] = voice_volume;
        
        // Input settings
        j["use_gamepad"] = use_gamepad;
        j["gamepad_sensitivity"] = gamepad_sensitivity;
        j["vibration_enabled"] = vibration_enabled;
        j["virtual_gamepad_enabled"] = virtual_gamepad_enabled;
        j["virtual_gamepad_auto_hide_enabled"] = virtual_gamepad_auto_hide_enabled;
        j["virtual_gamepad_auto_hide_ms"] = virtual_gamepad_auto_hide_ms;
        j["virtual_gamepad_hide_with_physical"] = virtual_gamepad_hide_with_physical;
        j["debug_input_log"] = debug_input_log;
        j["raw_joystick_layout"] = raw_joystick_layout;

        // Virtual pad geometry (edited in-game from the edge-swipe drawer)
        j["pad_face_scale"] = pad.face_scale;
        j["pad_stick_scale"] = pad.stick_scale;
        j["pad_dpad_scale"] = pad.dpad_scale;
        j["pad_face_x"] = pad.face_x;   j["pad_face_y"] = pad.face_y;
        j["pad_stick_left_x"] = pad.stick_left_x;   j["pad_stick_left_y"] = pad.stick_left_y;
        j["pad_stick_right_x"] = pad.stick_right_x; j["pad_stick_right_y"] = pad.stick_right_y;
        j["pad_dpad_x"] = pad.dpad_x;   j["pad_dpad_y"] = pad.dpad_y;
        j["pad_racing_pedals"] = pad.racing_pedals;
        j["pad_pedal_scale"] = pad.pedal_scale;
        j["pad_pedal_x"] = pad.pedal_x; j["pad_pedal_y"] = pad.pedal_y;
        j["pad_stick_deadzone"] = pad.stick_deadzone;
        j["pad_stick_travel"] = pad.stick_travel;
        
        // Language
        j["language"] = static_cast<int>(language);
        
        // Network
        j["lan_game_tag"] = lan_game_tag;
        j["lan_mode_enabled"] = lan_mode_enabled;
        
        // Cheats
        j["cheats_enabled"] = cheats_enabled;
        
        // Mods
        j["mods_enabled"] = mods_enabled;
        j["active_mods"] = active_mods;
        
        // Development
        j["frame_step_cap_ms"] = frame_step_cap_ms;
        j["dev_mode"] = dev_mode;
        j["show_fps"] = show_fps;
        j["show_debug_info"] = show_debug_info;

        // HUD (MangoHUD-style)
        j["hud_corner"] = static_cast<int>(hud_corner);
        j["hud_scale"] = hud_scale;
        j["hud_offset_x"] = hud_offset_x;
        j["hud_offset_y"] = hud_offset_y;
        
        std::ofstream file(path);
        file << j.dump(4);
        return true;
    } catch (const std::exception& e) {
        SDL_Log("Failed to save config: %s", e.what());
        return false;
    }
}

bool Config::Load(const std::string& path) {
    try {
        std::ifstream file(path);
        if (!file.is_open()) {
            return false;
        }
        
        nlohmann::json j;
        file >> j;
        
        game_data_path = j.value("game_data_path", game_data_path);
        save_path = j.value("save_path", save_path);
        skip_intro = j.value("skip_intro", skip_intro);
        
        renderer = static_cast<RendererType>(j.value("renderer", static_cast<int>(renderer)));
        quality = static_cast<GraphicsQuality>(j.value("quality", static_cast<int>(quality)));
        resolution_width = j.value("resolution_width", resolution_width);
        resolution_height = j.value("resolution_height", resolution_height);
        screen_aspect = std::clamp(j.value("screen_aspect", screen_aspect), 0.0f, 4.0f);
        vsync = j.value("vsync", vsync);
        target_fps = std::clamp(j.value("target_fps", target_fps), 0, 240);
        msaa_enabled = j.value("msaa_enabled", msaa_enabled);
        msaa_samples = j.value("msaa_samples", msaa_samples);
        motion_blur = j.value("motion_blur", motion_blur);
        imposter_shadows = j.value("imposter_shadows", imposter_shadows);
        dof_enabled = j.value("dof_enabled", dof_enabled);
        shadows = j.value("shadows", shadows);
        ambient_traffic = j.value("ambient_traffic", ambient_traffic);
        traffic_lod_pct = std::clamp(j.value("traffic_lod_pct", traffic_lod_pct), 50, 100);
        ambient_density_pct = std::clamp(j.value("ambient_density_pct", ambient_density_pct), 25, 300);
        no_impostors = j.value("no_impostors", no_impostors);
        rubber_banding = j.value("rubber_banding", rubber_banding);
        draw_distance = std::clamp(j.value("draw_distance", draw_distance), 0.25f, 3.0f);
        cvar_overrides.clear();
        if (j.contains("cvar_overrides") && j["cvar_overrides"].is_array()) {
            for (const auto& e : j["cvar_overrides"]) {
                if (e.is_string()) cvar_overrides.push_back(e.get<std::string>());
            }
        }
        fov_scale = j.value("fov_scale", fov_scale);
        gamma = j.value("gamma", gamma);
        
        vulkan_driver = j.value("vulkan_driver", vulkan_driver);
        use_custom_vulkan_driver = j.value("use_custom_vulkan_driver", use_custom_vulkan_driver);
        
        master_volume = j.value("master_volume", master_volume);
        music_volume = j.value("music_volume", music_volume);
        sfx_volume = j.value("sfx_volume", sfx_volume);
        voice_volume = j.value("voice_volume", voice_volume);
        
        use_gamepad = j.value("use_gamepad", use_gamepad);
        gamepad_sensitivity = j.value("gamepad_sensitivity", gamepad_sensitivity);
        vibration_enabled = j.value("vibration_enabled", vibration_enabled);
        virtual_gamepad_enabled = j.value("virtual_gamepad_enabled", virtual_gamepad_enabled);
        virtual_gamepad_auto_hide_enabled = j.value("virtual_gamepad_auto_hide_enabled", virtual_gamepad_auto_hide_enabled);
        virtual_gamepad_auto_hide_ms = std::max<int64_t>(0, j.value("virtual_gamepad_auto_hide_ms", virtual_gamepad_auto_hide_ms));
        virtual_gamepad_hide_with_physical = j.value("virtual_gamepad_hide_with_physical", virtual_gamepad_hide_with_physical);
        debug_input_log = j.value("debug_input_log", debug_input_log);
        raw_joystick_layout = std::clamp(j.value("raw_joystick_layout", raw_joystick_layout), 0, 3);

        // A hand-edited or stale config must not push controls off-screen.
        auto clampf = [](float v, float lo, float hi, float fallback) {
            return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
        };
        pad.face_scale  = clampf(j.value("pad_face_scale", pad.face_scale), 0.6f, 1.8f, 1.0f);
        pad.stick_scale = clampf(j.value("pad_stick_scale", pad.stick_scale), 0.6f, 1.8f, 1.0f);
        pad.dpad_scale  = clampf(j.value("pad_dpad_scale", pad.dpad_scale), 0.6f, 1.8f, 1.0f);
        pad.face_x       = clampf(j.value("pad_face_x", pad.face_x), -600.f, 600.f, 0.f);
        pad.face_y       = clampf(j.value("pad_face_y", pad.face_y), -600.f, 600.f, 0.f);
        pad.stick_left_x = clampf(j.value("pad_stick_left_x", pad.stick_left_x), -600.f, 600.f, 0.f);
        pad.stick_left_y = clampf(j.value("pad_stick_left_y", pad.stick_left_y), -600.f, 600.f, 0.f);
        pad.stick_right_x = clampf(j.value("pad_stick_right_x", pad.stick_right_x), -600.f, 600.f, 0.f);
        pad.stick_right_y = clampf(j.value("pad_stick_right_y", pad.stick_right_y), -600.f, 600.f, 0.f);
        pad.dpad_x       = clampf(j.value("pad_dpad_x", pad.dpad_x), -600.f, 600.f, 0.f);
        pad.dpad_y       = clampf(j.value("pad_dpad_y", pad.dpad_y), -600.f, 600.f, 0.f);
        pad.racing_pedals = j.value("pad_racing_pedals", pad.racing_pedals);
        pad.pedal_scale  = clampf(j.value("pad_pedal_scale", pad.pedal_scale), 0.6f, 1.8f, 1.0f);
        pad.pedal_x      = clampf(j.value("pad_pedal_x", pad.pedal_x), -600.f, 600.f, 0.f);
        pad.pedal_y      = clampf(j.value("pad_pedal_y", pad.pedal_y), -600.f, 600.f, 0.f);
        pad.stick_deadzone = clampf(j.value("pad_stick_deadzone", pad.stick_deadzone), 0.0f, 0.5f, 0.08f);
        pad.stick_travel   = clampf(j.value("pad_stick_travel", pad.stick_travel), 0.5f, 1.5f, 1.0f);
        
        language = static_cast<Language>(j.value("language", static_cast<int>(language)));
        
        lan_game_tag = j.value("lan_game_tag", lan_game_tag);
        lan_mode_enabled = j.value("lan_mode_enabled", lan_mode_enabled);
        
        cheats_enabled = j.value("cheats_enabled", cheats_enabled);
        mods_enabled = j.value("mods_enabled", mods_enabled);
        active_mods = j.value("active_mods", active_mods);
        
        dev_mode = j.value("dev_mode", dev_mode);
        frame_step_cap_ms = j.value("frame_step_cap_ms", frame_step_cap_ms);
        if (!std::isfinite(frame_step_cap_ms) || frame_step_cap_ms < 50.0f ||
            frame_step_cap_ms > 1000.0f) {
            frame_step_cap_ms = 125.0f;
        }
        show_fps = j.value("show_fps", show_fps);
        show_debug_info = j.value("show_debug_info", show_debug_info);

        int corner = j.value("hud_corner", static_cast<int>(hud_corner));
        hud_corner = static_cast<HudCorner>(corner >= 0 && corner <= 3 ? corner : static_cast<int>(HudCorner::TopRight));
        hud_scale = j.value("hud_scale", hud_scale);
        hud_offset_x = j.value("hud_offset_x", hud_offset_x);
        hud_offset_y = j.value("hud_offset_y", hud_offset_y);
        
        return true;
    } catch (const std::exception& e) {
        SDL_Log("Failed to load config: %s", e.what());
        return false;
    }
}

void Config::Reset() {
    *this = Config();
}

void Config::Save() {
    // Save to default location
    char* pref_path = SDL_GetPrefPath("xboxrecomp", "mcla");
    if (pref_path) {
        std::string path = std::string(pref_path) + "config.json";
        Save(path);
        SDL_free(pref_path);
    }
}

void Config::Load() {
    // Load from default location
    char* pref_path = SDL_GetPrefPath("xboxrecomp", "mcla");
    if (pref_path) {
        std::string path = std::string(pref_path) + "config.json";
        if (std::filesystem::exists(path)) {
            Load(path);
        }
        SDL_free(pref_path);
    }
}

} // namespace mcla