// MCLA - Menu System
// Dear ImGui-based menus for startup, settings, and HUD.
// Renders via the ReXGlue ImmediateDrawer (Vulkan) instead of OpenGL ES.

#pragma once

#include <SDL3/SDL.h>
#include <unordered_map>
#include <optional>
#include <string>
#include <atomic>
#include <memory>
#include <imgui.h>

// ReXGlue UI headers for UIDrawer derivation and texture storage.
#include <rex/ui/ui_drawer.h>
#include <rex/ui/immediate_drawer.h>
namespace rex { namespace ui {
    class UIDrawContext;
}}

// Forward declare AAssetManager for texture loading
struct AAssetManager;

namespace mcla {

enum class MenuState {
    MainMenu,
    LoadGame,
    GraphicsSettings,
    LanguageSettings,
    CheatsMenu,
    ModsMenu,
    VulkanCatalog,
    RendererSelector,
    GraphicsQuality,
    Credits,
    CrashLogs,
    ShaderGenerator,
    LANMenu,
    DevelopmentMode,
    Hidden,
    GameRunning  // Only HUD visible
};

struct MenuItem {
    std::string label;
    MenuState target_state;
    bool visible = true;
};

class MenuSystem final : public rex::ui::UIDrawer {
public:
    MenuSystem();
    ~MenuSystem();

    void Initialize(rex::ui::ImmediateDrawer* drawer);
    void Shutdown();

    // UIDrawer interface: called by Presenter on each paint pass.
    void Draw(rex::ui::UIDrawContext&) override;

    void SetState(MenuState state);
    MenuState GetState() const { return m_current_state; }

    void HandleEvent(const SDL_Event* event);

    bool IsGameRunning() const { return m_game_running.load(); }
    void SetGameRunning(bool running) { m_game_running.store(running); }

    bool IsInitialized() const { return m_initialized; }

    // Menu navigation
    void NavigateBack();
    void GoToMain();

    // FPS / HUD
    void SetFPS(float fps) { m_fps = fps; }
    float GetFPS() const { return m_fps; }

    // In-game edge-swipe -> virtual pad settings drawer.
    // Returns true when the touch belongs to the gesture and must not feed
    // the virtual gamepad.
    bool HandleEdgeSwipe(int action, float x, float y);
    bool IsPadSettingsOpen() const { return m_pad_settings_open; }
    void AddFrametimeSample(float ms) { m_ft[m_ft_idx] = ms; m_ft_idx = (m_ft_idx + 1) & (kFtBufSize - 1); }
    // Exit request (from "SALIR" button)
    bool ShouldExit() const { return m_should_exit; }
    void SetShouldExit(bool exit) { m_should_exit = exit; }

    // Game start request (from "JUGAR" button)
    bool GameStartRequested() const { return m_game_start_requested; }
    void ConsumeGameStartRequest() { m_game_start_requested = false; }

    // Virtual gamepad control (touch)
    void SetVirtualGamepadVisible(bool visible);
    bool IsVirtualGamepadVisible() const { return m_virtual_gamepad_visible; }

    // Display size (updated by Android surface callbacks)
    void SetSize(int width, int height);
    int GetWidth() const { return m_display_width; }
    int GetHeight() const { return m_display_height; }

    // Touch coordinate mapping (converts screen coords to render-target coords)
    void SetTouchOffset(float ox, float oy) { m_touch_offset_x = ox; m_touch_offset_y = oy; }
    ImVec2 MapTouchEventCoords(float screen_x, float screen_y) const;

    // Texture loading from assets
    void LoadTextures(AAssetManager* assetManager);

private:
    MenuState m_current_state = MenuState::MainMenu;
    MenuState m_previous_state = MenuState::MainMenu;
    bool m_initialized = false;
    std::atomic<bool> m_game_running{false};

    float m_fps = 0.0f;
    // Rolling frametime ring buffer for the HUD graph (MangoHUD-style).
    static constexpr int kFtBufSize = 64;
    float m_ft[kFtBufSize] = {0};
    int   m_ft_idx = 0;
    bool m_should_exit = false;
    bool m_game_start_requested = false;
    // Gamepad A acts as "JUGAR" on the main menu, so the virtual pad starts
    // the game without touching the touchscreen or the START/MENU button.
    bool m_last_gamepad_a = false;
    bool m_gamepad_click_down = false;
    bool m_virtual_gamepad_visible = false;

    // Edge-swipe drawer: swipe right from the left edge while in game.
    bool m_pad_settings_open = false;
    // Modo edición de reubicación: permite arrastrar controles del gamepad
    // virtual para reubicarlos (se persisten los offsets en Config).
    bool m_pad_edit_mode = false;
    // Última posición conocida de cada toque en modo edición (indexado por
    // pointer_id de Android, no asume ser 0..7) para detectar el arrastre.
    std::unordered_map<int, ImVec2> m_edit_touch_pos;
    std::unordered_map<int, bool> m_edit_touch_active;
    bool m_swipe_tracking = false;
    float m_swipe_start_x = 0.0f, m_swipe_start_y = 0.0f, m_swipe_max_x = 0.0f;
    Uint32 m_swipe_start_ms = 0;
    bool m_mouse_down = false;       // Set on DOWN, cleared on pending UP injection
    int m_up_defer_counter = 0;      // Defer-inject the mouse UP after a frame boundary
    int m_display_width = 0;
    int m_display_height = 0;
    // Actual UI draw-target size reported by the presenter's UIDrawContext
    // (the Vulkan swapchain extent). Captured in Draw(); drives touch mapping.
    int m_rt_width = 0;
    int m_rt_height = 0;
    float m_touch_scale = 1.0f;      // Surface -> render-target scale
    float m_touch_offset_x = 0.0f;   // Letterbox X offset in surface pixels
    float m_touch_offset_y = 0.0f;   // Letterbox Y offset in surface pixels
    void UpdateTouchMapping();

    // ImmediateDrawer owned reference — used only as the renderer target.
    rex::ui::ImmediateDrawer* m_immediate_drawer = nullptr;

    // Owned textures — storing unique_ptr lets us set ImTextureID
    // to the raw ImmediateTexture* pointer.
    struct TextureEntry {
        std::unique_ptr<rex::ui::ImmediateTexture> tex;
        ImTextureID id = 0;
    };
    std::vector<TextureEntry> m_textures;

    // Owned font atlas texture (kept alive for the lifetime of the menu).
    std::unique_ptr<rex::ui::ImmediateTexture> m_font_texture;

    // Menu texture handles (ImTextureID = raw ImmediateTexture*).
    ImTextureID m_backdrop_texture = 0;
    ImTextureID m_icon_jugar = 0;
    ImTextureID m_icon_config = 0;
    ImTextureID m_icon_controles = 0;
    ImTextureID m_icon_desarrollo = 0;
    ImTextureID m_icon_creditos = 0;
    ImTextureID m_icon_actualizar = 0;
    ImTextureID m_icon_salir = 0;

    // ── Animaciones del menú dibujado a mano ────────────────────────────────
    // El estado vive aquí (y no en `static` de la función) para que sea un solo
    // sitio, sin reservar memoria por frame y sin sorpresas entre pantallas.
    struct HandDrawnAnim {
        int selected_row = 0;   // fila del cursor
        float cursor_y = -1.0f; // Y de la barra turquesa; <0 = aún sin situar
        float value_t = 0.0f;   // 1→0: entrada deslizante del valor (kValueMs)
        int value_dir = 1;      // hacia dónde entró el valor (-1 / +1)
        int value_row = -1;
        float arrow_t = 0.0f;   // 1→0: pulso de las flechas
        float check_t = 0.0f;   // 1→0: destello de la casilla
        int check_row = -1;
        float scroll_y = 0.0f;      // desplazamiento real (suavizado)
        float scroll_target = 0.0f; // desplazamiento pedido
        float press_t = 0.0f;       // 1 = fila hundida bajo el dedo
        int press_row = -1;
    };
    HandDrawnAnim m_gfx;
    float m_screen_enter = 1.0f;  // 0→1 al entrar en una pantalla (kEnterMs)

    // Reinicia las animaciones de entrada al cambiar de pantalla.
    void StartScreenEnter() {
        m_screen_enter = 0.0f;
        m_gfx.cursor_y = -1.0f;
        m_gfx.press_row = -1;
        m_gfx.press_t = 0.0f;
        m_gfx.scroll_y = 0.0f;
        m_gfx.scroll_target = 0.0f;
    }

    void SwitchToState(MenuState state) {
        if (state != m_current_state) StartScreenEnter();
        m_previous_state = m_current_state;
        m_current_state = state;
    }

    void RenderMainMenu();
    void RenderLoadGameMenu();
    void RenderGraphicsMenu();
    void RenderLanguageMenu();
    void RenderCheatsMenu();
    void RenderModsMenu();
    void RenderVulkanCatalogMenu();
    void RenderRendererSelectorMenu();
    void RenderGraphicsQualityMenu();
    void RenderCreditsMenu();
    void RenderCrashLogsMenu();
    void RenderShaderGeneratorMenu();
    void RenderLANMenu();
    void RenderDevelopmentModeMenu();
    void RenderHudControls();
    void RenderPadSettings();
    void RenderHUD(float fps);

    void RenderVirtualGamepad();
    void RenderGameFileSelector();
    void RenderSaveLoadMenu();

    void DrawMenuItem(const std::string& label, bool* selected, const MenuItem& item);
    void DrawButton(const std::string& label, float width = 0);

    // Ventanas sencillas (Créditos, Desarrollo, Idioma) con el mismo lenguaje
    // visual que el menú de Gráficos: panel oscuro centrado, título amarillo con
    // el icono de pausa, y el pie VOLVER / ACEPTAR. Solo cambian los widgets de
    // dentro, que se dibujan con la paleta del juego.
    void BeginGameWindow(const char* title, float want_h = 700.0f);
    void EndGameWindow();
};

// Global menu instance
MenuSystem& GetMenus();

} // namespace mcla
