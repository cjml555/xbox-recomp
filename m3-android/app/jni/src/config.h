// MCLA - Configuration System
// Stores all user preferences and settings

#pragma once

#include <SDL3/SDL.h>
#include <string>
#include <vector>
#include <filesystem>
#include <cstdint>

// Include nlohmann json from the SDK
#include <nlohmann/json.hpp>

namespace mcla {

// User-tunable geometry for the virtual pad. All sizes are multipliers of the
// design radii; offsets are raw surface pixels added inward/right/down.
struct VirtualPadConfig {
    float face_scale  = 1.0f;
    float stick_scale = 1.0f;
    float dpad_scale  = 1.0f;
    float face_x = 0.0f, face_y = 0.0f;
    float stick_left_x = 0.0f, stick_left_y = 0.0f;
    float stick_right_x = 0.0f, stick_right_y = 0.0f;
    float dpad_x = 0.0f, dpad_y = 0.0f;

    // Racing pedals: vertical analog GAS (RT) / BRK (LT) with a live pressure
    // gauge, like the mcla-recomp-rv touch HUD. The classic horizontal top
    // trigger bars remain available by turning this off.
    bool racing_pedals = true;
    float pedal_scale = 1.0f;
    float pedal_x = 0.0f, pedal_y = 0.0f;

    // Virtual stick: deadzone and travel. Deadzone is a radial deadzone
    // (center drift becomes exactly 0); travel is the fraction of stick_r at
    // which input reaches full scale (1.0). Setting travel < 1.0 makes the
    // stick reach full input before the finger reaches the outer edge, like a
    // real analog stick with limited throw. travel = 1.0 means the outer edge
    // is full scale.
    float stick_deadzone = 0.08f;
    float stick_travel   = 1.0f;
};

enum class RendererType : uint8_t {
    XeniaBased = 0,   // Xenia-style recompiled renderer
    NativeVulkan = 1, // Native Vulkan renderer
    OpenGL = 2        // OpenGL fallback
};

enum class GraphicsQuality : uint8_t {
    Low = 0,
    Medium = 1,
    High = 2,
    Ultra = 3,
    Custom = 4
};

enum class Language : uint8_t {
    English = 0,
    Spanish = 1,
    French = 2,
    German = 3,
    Japanese = 4,
    Chinese = 5
};

// Corner the MangoHUD-style overlay is anchored to. Offsets in Config are
// measured inward from the two edges meeting at that corner.
enum class HudCorner : uint8_t {
    TopLeft = 0,
    TopRight = 1,
    BottomLeft = 2,
    BottomRight = 3
};

struct Config {
    // Game settings
    std::string game_data_path;
    std::string save_path;
    bool skip_intro = false;

    // Graphics settings
    RendererType renderer = RendererType::NativeVulkan;
    GraphicsQuality quality = GraphicsQuality::High;
    // Resolución INTERNA del juego (la del guest), no la de la pantalla: el
    // port la impone en el arranque del renderer (Patch_ScreenSize) y el
    // presenter escala al panel. Bajarla reduce lo que cuesta cada pase de
    // render, que es el cuello medido (docs/team/diagnostico-gpu-24dic.md).
    int resolution_width = 1280;
    int resolution_height = 720;
    // Aspecto del encuadre: 0 = el 16:9 del juego; si no, el aspecto a usar
    // (2.2222 = 20:9, el del panel). El ancho de la resolución interna sale de
    // aquí y los cuatro sitios del juego que traen el 16:9 a fuego reciben este
    // número: el encuadre se abre a los lados sin tocar el ángulo vertical.
    float screen_aspect = 0.0f;
    bool vsync = true;
    // Frame pace cap for the game loop; 0 = uncapped. 60 keeps heat and one-core
    // saturation in check on phones while still feeling smooth.
    int target_fps = 60;
    // MSAA del juego (Patch_DisableMSAA). Apagado por defecto en Android: con 4
    // muestras la escena no cabe en la EDRAM, el tiling predicado la parte en dos
    // pasadas y la GPU paga casi el doble. Medido en el título, ventanas de 95 s:
    // con MSAA el tick mediano es 536 ms y el reloj del mundo avanza al 34 %;
    // sin MSAA, 113-191 ms y 60-82 %. El interruptor de Gráficos manda.
    bool msaa_enabled = false;
    int msaa_samples = 4;
    bool motion_blur = true;
    bool imposter_shadows = true;
    // Desenfoque de campo (DoF). Apagado por defecto, como en LARecomp: el
    // composite se lleva por delante el vector de círculo de confusión del
    // objeto DoF (dofObj+0xF0) y la escena queda nítida sin tocar nada más.
    bool dof_enabled = false;
    bool rubber_banding = true;

    // Las dos palancas gordas de rendimiento, y las dos que el jugador quiere
    // tocar: sombras del juego y aparición de tráfico/peatones. Medido en free
    // roam, apagar las sombras quita un 47 % de los draws y casi dobla la
    // velocidad de simulación (docs/team/diagnostico-gpu-24dic.md).
    bool shadows = true;
    bool ambient_traffic = true;
    int traffic_lod_pct = 100;
    // Densidad ambiental (peatones, aparcados y tráfico) en porcentaje sobre lo
    // que trae el juego. Por debajo del 100 % hay menos gente; por encima, más.
    // Con el valor de fábrica las calles se ven vacías: al 150 % ya aparece
    // tráfico (ver docs/team/diagnostico-gpu-24dic.md).
    int ambient_density_pct = 100;
    // Sin impostores lejanos: deja de crear sus cuatro render targets (medido:
    // -5 % de draws y -3,8 % de pases, ver docs/team/diagnostico-gpu-24dic.md #15).
    bool no_impostors = false;
    // Distancia de dibujo del juego: escala del LOD de la ciudad y del tráfico
    // (1.0 = lo que trae el juego). Se escribe en el guest desde
    // Patch_ScaleTrafficLOD y ApplyDrawDistance (game_hooks.cpp).
    float draw_distance = 1.0f;
    // Ajustes del host: cvars del SDK aplicados antes de abrir el renderer, en
    // formato "nombre=valor". Permiten probar sin recompilar y son la base del
    // menú Avanzado; los que no existan quedan anotados en el log.
    std::vector<std::string> cvar_overrides;
    float fov_scale = 1.0f;
    float gamma = 1.0f;

    // Vulkan settings
    std::string vulkan_driver;
    bool use_custom_vulkan_driver = false;
    std::string custom_vulkan_driver_path;

    // Audio settings
    float master_volume = 1.0f;
    float music_volume = 0.8f;
    float sfx_volume = 0.9f;
    float voice_volume = 0.8f;

    // Input settings
    bool use_gamepad = true;
    float gamepad_sensitivity = 1.0f;
    bool vibration_enabled = true;
    bool virtual_gamepad_enabled = true;
    // Interruptor del auto-ocultado del mando virtual (por defecto activo).
    bool virtual_gamepad_auto_hide_enabled = true;
    // Oculta el mando virtual automáticamente tras este tiempo (ms) sin
    // interacción táctil. 0 = desactivado. Default: 6500 (6,5 s).
    int64_t virtual_gamepad_auto_hide_ms = 6500;
    // Oculta el mando virtual cuando se conecta un mando físico. Default: true.
    bool virtual_gamepad_hide_with_physical = true;
    bool debug_input_log = false;  // opt-in verbose touch/pad/guest-poll traces
    // Disposición de botones para joysticks sin perfil SDL (0=auto, 1=Xbox,
    // 2=PlayStation, 3=genérico). Permite corregir A/B intercambiados sin
    // recompilar ni depender de la base de mappings de SDL.
    int raw_joystick_layout = 0;
    VirtualPadConfig pad;   // virtual pad size/position, edited in-game

    // Language
    Language language = Language::English;

    // Network
    std::string lan_game_tag;
    bool lan_mode_enabled = false;

    // Cheats
    bool cheats_enabled = false;

    // Mods
    bool mods_enabled = false;
    std::vector<std::string> active_mods;

    // Development
    // Upper bound (ms) on the simulation step fed to the guest each frame.
    // Reference default is 125; raise it when the recompiler cannot sustain a
    // short frame, otherwise the world runs in slow motion.
    float frame_step_cap_ms = 125.0f;
    bool dev_mode = false;
    bool show_fps = true;
    bool show_debug_info = false;

    // MangoHUD-style overlay: anchor corner, uniform size and edge insets (px).
    // Offsets are added inward from the anchor's edges; clamp keeps it on screen.
    HudCorner hud_corner = HudCorner::TopRight;
    float hud_scale = 1.0f;
    float hud_offset_x = 0.0f;
    float hud_offset_y = 0.0f;

    // Paths
    std::string config_path;
    std::string log_path;
    std::string cache_path;

    Config() = default;

    // Load/save
    bool Save(const std::string& path);
    bool Load(const std::string& path);
    void Save();  // Save to default location
    void Load();  // Load from default location

    // Reset to defaults
    void Reset();
};

// Global config instance
Config& GetConfig();

} // namespace mcla