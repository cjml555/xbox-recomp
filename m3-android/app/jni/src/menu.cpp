// MCLA - Menu System Implementation
// Renders via ReXGlue ImmediateDrawer (Vulkan). No OpenGL ES dependency.

#include <android/log.h>
#include <thread>
#include <functional>
#define IM_ASSERT(_EXPR) do { if (!(_EXPR)) { __android_log_print(ANDROID_LOG_ERROR, "MCLA_Menu", "IM_ASSERT FAILED: %s at line %d", #_EXPR, __LINE__); raise(SIGABRT); } } while(0)

#include "menu.h"
#include "config.h"
#include "gamepad_manager.h"
#include "vulkan_catalog.h"
#include "shader_generator.h"
#include "crash_logger.h"
#include "updater.h"

#include <android/log.h>
#include <android/asset_manager.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_events.h>
#include <cmath>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <filesystem>
#include <vector>

// stb_image for loading textures from memory
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"

#include <rex/ui/immediate_drawer.h>
#include <rex/ui/ui_drawer.h>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "MCLA_Menu", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "MCLA_Menu", __VA_ARGS__)

namespace mcla {

// Touch mapping is derived at runtime from the actual UI draw-target size
// reported by the presenter's UIDrawContext (the Vulkan swapchain extent),
// captured in Draw(). No hardcoded render-target dimensions: the previous
// 2306x950 constants produced a phantom (0,65) letterbox offset on devices
// whose swapchain matches the surface (e.g. 2400x1080).

MenuSystem::MenuSystem() = default;
MenuSystem::~MenuSystem() = default;

void MenuSystem::SetSize(int width, int height) {
    m_display_width = width;
    m_display_height = height;
    UpdateTouchMapping();
}

void MenuSystem::UpdateTouchMapping() {
    // The presenter draws UI directly into the swapchain at its full extent,
    // so the UI coordinate space == swapchain space. Map surface pixels into
    // that space with an aspect-fit (letterbox) transform; when the swapchain
    // matches the surface this is the identity (scale=1, offset=0).
    const int rt_w = m_rt_width > 0 ? m_rt_width : m_display_width;
    const int rt_h = m_rt_height > 0 ? m_rt_height : m_display_height;
    if (rt_w <= 0 || rt_h <= 0 || m_display_width <= 0 || m_display_height <= 0) {
        m_touch_scale = 1.0f;
        m_touch_offset_x = 0.0f;
        m_touch_offset_y = 0.0f;
        return;
    }
    const float sx = static_cast<float>(m_display_width) / static_cast<float>(rt_w);
    const float sy = static_cast<float>(m_display_height) / static_cast<float>(rt_h);
    // The presenter stretches the landscape UI to fill the portrait surface,
    // so use non-uniform scaling (aspect fit would map touch to the wrong y).
    m_touch_scale = std::min(sx, sy);
    m_touch_offset_x = 0.0f;
    m_touch_offset_y = 0.0f;
    LOGI("Touch mapping: surface=%dx%d rt=%dx%d scale_x=%.3f scale_y=%.3f",
         m_display_width, m_display_height, rt_w, rt_h, (double)(rt_w / (float)m_display_width),
         (double)(rt_h / (float)m_display_height));
}

void MenuSystem::Initialize(rex::ui::ImmediateDrawer* drawer) {
    if (m_initialized) return;

    m_immediate_drawer = drawer;

    // Touch mapping is derived from the real draw-target size (captured in
    // Draw()); until the first paint, assume identity surface->UI mapping.
    UpdateTouchMapping();

    // Setup Dear ImGui context
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    io.ConfigNavMoveSetMousePos = true;

    // Set initial display size (required before first NewFrame)
    io.DisplaySize = {(float)m_display_width, (float)m_display_height};

    // Setup style
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 7.0f;
    style.WindowPadding = ImVec2(12, 12);
    style.ItemSpacing = ImVec2(8, 6);
    style.ItemInnerSpacing = ImVec2(6, 4);
    style.ScrollbarRounding = 6.0f;
    style.ScrollbarSize = 14.0f;
    style.GrabMinSize = 12.0f;
    style.GrabRounding = 4.0f;

    // Load configuration
    GetConfig().Load();

    // Build + upload the font atlas so io.Fonts->TexIsBuilt is set before the
    // first NewFrame(). Replicate ImGuiDrawer::SetupFontTexture() using our own
    // ImmediateDrawer (the SDK ImGuiDrawer is not used here).
    if (m_immediate_drawer) {
        unsigned char* font_pixels = nullptr;
        int font_w = 0, font_h = 0;
        io.Fonts->GetTexDataAsRGBA32(&font_pixels, &font_w, &font_h);
        if (font_pixels) {
            auto font_tex = m_immediate_drawer->CreateTexture(
                static_cast<uint32_t>(font_w), static_cast<uint32_t>(font_h),
                rex::ui::ImmediateTextureFilter::kLinear,
                true,  // repeat
                font_pixels);
            if (font_tex) {
                io.Fonts->TexID = reinterpret_cast<ImTextureID>(font_tex.get());
                m_font_texture = std::move(font_tex);
                LOGI("Font atlas uploaded (%dx%d)", font_w, font_h);
            } else {
                LOGE("CreateTexture failed for font atlas");
            }
        }
    }

    m_initialized = true;
    LOGI("Menu system initialized (vulkan path)");
}

void MenuSystem::Shutdown() {
    if (!m_initialized) return;

    // Clean up owned textures
    m_textures.clear();
    m_font_texture.reset();

    ImGui::DestroyContext();
    m_initialized = false;
}

ImVec2 MenuSystem::MapTouchEventCoords(float screen_x, float screen_y) const {
    // Convert from surface-pixel coords into the UI draw-target space used by
    // ImGui (io.DisplaySize, set from the presenter's UIDrawContext in Draw()).
    // The UI is stretched to fill the surface, so scale each axis separately.
    const float sx = (m_display_width > 0 && m_rt_width > 0)
        ? static_cast<float>(m_rt_width) / static_cast<float>(m_display_width) : 1.0f;
    const float sy = (m_display_height > 0 && m_rt_height > 0)
        ? static_cast<float>(m_rt_height) / static_cast<float>(m_display_height) : 1.0f;
    ImVec2 out{screen_x * sx, screen_y * sy};
    // Clamp into [0, rt] so touches outside the active area don't leak in.
    const float max_x = static_cast<float>(m_rt_width > 0 ? m_rt_width : m_display_width);
    const float max_y = static_cast<float>(m_rt_height > 0 ? m_rt_height : m_display_height);
    out.x = std::max(0.0f, std::min(out.x, max_x));
    out.y = std::max(0.0f, std::min(out.y, max_y));
    return out;
}

void MenuSystem::Draw(rex::ui::UIDrawContext& ui_draw_context) {
    if (!m_initialized) return;

    // Align ImGui coordinate space with the actual Vulkan render target so
    // ImGui scaling/positioning matches what the ImmediateDrawer actually presents.
    ImGuiIO& io_ = ImGui::GetIO();
    io_.DisplaySize.x = static_cast<float>(ui_draw_context.render_target_width());
    io_.DisplaySize.y = static_cast<float>(ui_draw_context.render_target_height());

    // Track the real draw-target size so touch mapping matches what is
    // actually presented (refresh on swapchain/surface resize).
    const int rt_w = static_cast<int>(ui_draw_context.render_target_width());
    const int rt_h = static_cast<int>(ui_draw_context.render_target_height());
    if (rt_w != m_rt_width || rt_h != m_rt_height) {
        m_rt_width = rt_w;
        m_rt_height = rt_h;
        UpdateTouchMapping();
    }

    // Defer-inject the pending mouse UP across a frame boundary so that
    // Button()'s PressedOnClickRelease logic (which fires on the release) works
    // even when Android delivers DOWN+UP within the same SDL_PollEvent batch.
    if (m_up_defer_counter > 0) {
        m_up_defer_counter--;
        if (m_up_defer_counter == 0) {
            m_mouse_down = false;
            io_.AddMouseButtonEvent(0, false);
        }
    }

    // The virtual pad is only interactive while the game is running. When the
    // game is in the menu the pad is not drawn, but leaving it "visible"
    // makes HitTest() swallow touches that land on the pad's zones (e.g. the
    // right-hand menu buttons). Keep the hit-testing and drawing in sync.
    // Keep drawing AND hit-testing in sync with the user's "mostrar mando
    // virtual" setting: when disabled, pad zones must not swallow menu/game
    // touches or drive hidden virtual buttons.
    GetGamepadManager().SetVirtualGamepadVisible(
        m_game_running.load() && GetConfig().virtual_gamepad_enabled);

    // Gamepad A on the main menu is a shortcut for "JUGAR": synthesize a
    // click on the first item so the virtual pad starts the game without
    // touching the touchscreen or the START/MENU button.
    const bool gamepad_a_down = GetConfig().use_gamepad && GetGamepadManager().GetState().a;
    if (m_current_state == MenuState::MainMenu && !m_game_running.load()
        && gamepad_a_down && !m_last_gamepad_a) {
        const float margin = 30.0f;
        const float panelW = ImMin(640.0f, io_.DisplaySize.x - margin * 2.0f);
        const float pad = 34.0f;
        const float title_size = ImMin(30.0f, panelW / 18.0f);
        const float title_line = title_size + 10.0f;
        const float title_top = 46.0f;
        const float btn_top = title_top + title_line * 2.0f + 26.0f;
        const float version_h = 36.0f;
        const float gap = 14.0f;
        const float avail_h = io_.DisplaySize.y - margin * 2.0f - btn_top - version_h;
        const float btnH = ImMax(36.0f, ImMin(74.0f, (avail_h - 6.0f * gap) / 7.0f));
        const float px = io_.DisplaySize.x - panelW - margin;
        const float py = io_.DisplaySize.y
            - (btn_top + 7.0f * btnH + 6.0f * gap + version_h) - margin;
        const float bx = px + pad;
        const float by = py + btn_top;
        const float btnW = panelW - pad * 2.0f;
        const ImVec2 center(bx + btnW * 0.5f, by + btnH * 0.5f);
        io_.AddMousePosEvent(center.x, center.y);
        io_.AddMouseButtonEvent(0, true);
        m_gamepad_click_down = true;
        LOGI("Gamepad A -> JUGAR click at %.0f,%.0f", center.x, center.y);
    }
    m_last_gamepad_a = gamepad_a_down;

    // Start ImGui frame
    ImGui::NewFrame();

    // Release the synthetic button on the next frame so ImGui sees a clean
    // down/up pair; the click itself is processed by NewFrame above.
    if (m_gamepad_click_down) {
        io_.AddMouseButtonEvent(0, false);
        m_gamepad_click_down = false;
    }

    // Render current menu or HUD. The HUD is drawn last (on top of menus and
    // the virtual pad) so position/size changes are visible live while editing.
    if (m_game_running.load()) {
        RenderVirtualGamepad();
        if (m_pad_settings_open) RenderPadSettings();
    } else {
        switch (m_current_state) {
            case MenuState::MainMenu: RenderMainMenu(); break;
            case MenuState::LoadGame: RenderLoadGameMenu(); break;
            case MenuState::GraphicsSettings: RenderGraphicsMenu(); break;
            case MenuState::LanguageSettings: RenderLanguageMenu(); break;
            case MenuState::CheatsMenu: RenderCheatsMenu(); break;
            case MenuState::ModsMenu: RenderModsMenu(); break;
            case MenuState::VulkanCatalog: RenderVulkanCatalogMenu(); break;
            case MenuState::RendererSelector: RenderRendererSelectorMenu(); break;
            case MenuState::GraphicsQuality: RenderGraphicsQualityMenu(); break;
            case MenuState::Credits: RenderCreditsMenu(); break;
            case MenuState::CrashLogs: RenderCrashLogsMenu(); break;
            case MenuState::ShaderGenerator: RenderShaderGeneratorMenu(); break;
            case MenuState::LANMenu: RenderLANMenu(); break;
            case MenuState::DevelopmentMode: RenderDevelopmentModeMenu(); break;
            default: break;
        }
    }

    if (GetConfig().show_fps && m_fps > 0) {
        RenderHUD(m_fps);
    }

    // End frame — this builds ImGui draw data
    ImGui::Render();
    ImDrawData* draw_data = ImGui::GetDrawData();
    if (draw_data) {
        // Replicate ImGuiDrawer::RenderDrawLists exactly using ImmediateDrawer.
        ImGuiIO& io = ImGui::GetIO();

        m_immediate_drawer->Begin(ui_draw_context, io.DisplaySize.x, io.DisplaySize.y);

        for (int i = 0; i < draw_data->CmdListsCount; ++i) {
            const auto cmd_list = draw_data->CmdLists[i];

            rex::ui::ImmediateDrawBatch batch;
            batch.vertices = reinterpret_cast<rex::ui::ImmediateVertex*>(cmd_list->VtxBuffer.Data);
            batch.vertex_count = cmd_list->VtxBuffer.size();
            batch.indices = cmd_list->IdxBuffer.Data;
            batch.index_count = cmd_list->IdxBuffer.size();

            m_immediate_drawer->BeginDrawBatch(batch);

            for (int j = 0; j < cmd_list->CmdBuffer.size(); ++j) {
                const auto& cmd = cmd_list->CmdBuffer[j];

                rex::ui::ImmediateDraw draw;
                draw.primitive_type = rex::ui::ImmediatePrimitiveType::kTriangles;
                draw.count = cmd.ElemCount;
                draw.index_offset = cmd.IdxOffset;
                draw.base_vertex = 0;
                draw.texture = reinterpret_cast<rex::ui::ImmediateTexture*>(cmd.GetTexID());
                draw.scissor = true;
                draw.scissor_left = cmd.ClipRect.x;
                draw.scissor_top = cmd.ClipRect.y;
                draw.scissor_right = cmd.ClipRect.z;
                draw.scissor_bottom = cmd.ClipRect.w;

                m_immediate_drawer->Draw(draw);
            }

            m_immediate_drawer->EndDrawBatch();
        }

        m_immediate_drawer->End();
    }
}

void MenuSystem::SetState(MenuState state) {
    SwitchToState(state);
}

void MenuSystem::NavigateBack() {
    if (m_current_state == MenuState::MainMenu) {
        m_current_state = MenuState::Hidden;
    } else {
        SwitchToState(m_previous_state);
    }
}

void MenuSystem::GoToMain() {
    SwitchToState(MenuState::MainMenu);
}

bool MenuSystem::HandleEdgeSwipe(int action, float x, float y) {
    if (!m_game_running.load()) return false;

    // action: 0 = DOWN, 1 = UP, 2 = MOVE (Android AMOTION_EVENT_*).
    if (action == 0) {
        if (m_pad_settings_open) return false;
        if (x <= 70.0f) {
            m_swipe_tracking = true;
            m_swipe_start_x = x;
            m_swipe_start_y = y;
            m_swipe_max_x = x;
            m_swipe_start_ms = SDL_GetTicks();
            return true;
        }
        m_swipe_tracking = false;
        return false;
    }

    if (!m_swipe_tracking) return false;

    if (action == 2) {
        if (x > m_swipe_max_x) m_swipe_max_x = x;
        if (SDL_GetTicks() - m_swipe_start_ms > 2000) {
            m_swipe_tracking = false;
            return false;
        }
        if (m_swipe_max_x - m_swipe_start_x >= 220.0f) {
            m_pad_settings_open = true;
            m_swipe_tracking = false;
            LOGI("Pad settings opened by edge swipe from (%.0f, %.0f) to (%.0f, %.0f)",
                 (double)m_swipe_start_x, (double)m_swipe_start_y, (double)x, (double)y);
        }
        return true;
    }

    if (action == 1) {  // lift without completing the gesture
        m_swipe_tracking = false;
        return false;
    }
    return false;
}

void MenuSystem::HandleEvent(const SDL_Event* event) {
    if (!m_initialized) return;

    ImGuiIO& io = ImGui::GetIO();

    switch (event->type) {
        case SDL_EVENT_MOUSE_MOTION:
            io.AddMousePosEvent(event->motion.x, event->motion.y);
            { static int ml=0; if(ml<5){++ml; LOGI("MOUSE_MOTION: pos=(%.1f, %.1f)", (double)event->motion.x, (double)event->motion.y);} }
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            // Update mouse position BEFORE the button event
            io.AddMousePosEvent(event->button.x, event->button.y);
            { static int bl=0; if(bl<5){++bl; LOGI("MOUSE_BTN: type=%d btn=%d down=%d pos=(%.1f, %.1f)",
                  (int)event->type, (int)event->button.button, (int)event->button.down,
                  (double)event->button.x, (double)event->button.y);} }
            if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                m_mouse_down = true;
                // Queue the DOWN so ImGui knows the cursor source etc.
                // SDL uses 1-based button indices (1=left), ImGui uses 0-based (0=left)
                const int imgui_button = event->button.button - 1;
                io.AddMouseButtonEvent(imgui_button, true);
            } else {
                // Defer the UP across a frame boundary: schedule it for injection
                // at the start of the 2nd Draw after this one. This guarantees
                // the DOWN is observed for a full NewFrame first, so that Button()'s
                // PressedOnClickRelease logic (which fires on the release) triggers.
                m_up_defer_counter = 2;
            }
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL:
            io.AddMouseWheelEvent((float)event->wheel.y, 0.0f);
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            // Convert SDL keycode to ImGuiKey
            ImGuiKey key = ImGuiKey_None;
            SDL_Scancode scancode = event->key.scancode;

            switch (scancode) {
                case SDL_SCANCODE_KP_0: key = ImGuiKey_Keypad0; break;
                case SDL_SCANCODE_KP_1: key = ImGuiKey_Keypad1; break;
                case SDL_SCANCODE_KP_2: key = ImGuiKey_Keypad2; break;
                case SDL_SCANCODE_KP_3: key = ImGuiKey_Keypad3; break;
                case SDL_SCANCODE_KP_4: key = ImGuiKey_Keypad4; break;
                case SDL_SCANCODE_KP_5: key = ImGuiKey_Keypad5; break;
                case SDL_SCANCODE_KP_6: key = ImGuiKey_Keypad6; break;
                case SDL_SCANCODE_KP_7: key = ImGuiKey_Keypad7; break;
                case SDL_SCANCODE_KP_8: key = ImGuiKey_Keypad8; break;
                case SDL_SCANCODE_KP_9: key = ImGuiKey_Keypad9; break;
                case SDL_SCANCODE_SPACE: key = ImGuiKey_Space; break;
                case SDL_SCANCODE_RETURN: key = ImGuiKey_Enter; break;
                case SDL_SCANCODE_TAB: key = ImGuiKey_Tab; break;
                case SDL_SCANCODE_BACKSPACE: key = ImGuiKey_Backspace; break;
                case SDL_SCANCODE_ESCAPE: key = ImGuiKey_Escape; break;
                case SDL_SCANCODE_UP: key = ImGuiKey_UpArrow; break;
                case SDL_SCANCODE_DOWN: key = ImGuiKey_DownArrow; break;
                case SDL_SCANCODE_LEFT: key = ImGuiKey_LeftArrow; break;
                case SDL_SCANCODE_RIGHT: key = ImGuiKey_RightArrow; break;
                default:
                    if (event->key.key >= SDLK_A && event->key.key <= SDLK_Z) {
                        key = (ImGuiKey)(ImGuiKey_A + (event->key.key - SDLK_A));
                    } else if (event->key.key >= SDLK_0 && event->key.key <= SDLK_9) {
                        key = (ImGuiKey)(ImGuiKey_0 + (event->key.key - SDLK_0));
                    } else {
                        key = (ImGuiKey)event->key.key;
                    }
                    break;
            }

            if (key != ImGuiKey_None) {
                io.AddKeyEvent(key, event->type == SDL_EVENT_KEY_DOWN);
                io.SetKeyEventNativeData(key, (int)event->key.key, (int)scancode, (int)scancode);
            }
            if (event->type == SDL_EVENT_KEY_DOWN && key == ImGuiKey_Escape) {
                GetMenus().NavigateBack();
            }
            break;
        }
        default:
            break;
    }
}

void MenuSystem::SetVirtualGamepadVisible(bool visible) {
    m_virtual_gamepad_visible = visible;
}

// ============================================
// Texture loading
// ============================================

void MenuSystem::LoadTextures(AAssetManager* assetManager) {
    if (!m_immediate_drawer || !assetManager) {
        LOGE("Cannot load textures: no drawer or asset manager");
        return;
    }

    LOGI("Loading menu textures from assets...");

    auto load_one = [this, assetManager](const char* assetPath, ImTextureID& out_id) {
        AAsset* asset = AAssetManager_open(assetManager, assetPath, AASSET_MODE_BUFFER);
        if (!asset) {
            LOGE("Failed to open asset: %s", assetPath);
            return;
        }
        off_t assetSize = AAsset_getLength(asset);
        if (assetSize <= 0) {
            LOGE("Asset %s has invalid size: %ld", assetPath, (long)assetSize);
            AAsset_close(asset);
            return;
        }
        const void* assetData = AAsset_getBuffer(asset);
        if (!assetData) {
            LOGE("Failed to get buffer for asset: %s", assetPath);
            AAsset_close(asset);
            return;
        }
        int width, height, channels;
        stbi_uc* pixels = stbi_load_from_memory(
            static_cast<const stbi_uc*>(assetData),
            static_cast<int>(assetSize),
            &width, &height, &channels, 4);
        AAsset_close(asset);
        if (!pixels) {
            LOGE("stbi_load_from_memory failed for: %s", assetPath);
            return;
        }

        auto tex = m_immediate_drawer->CreateTexture(
            static_cast<uint32_t>(width),
            static_cast<uint32_t>(height),
            rex::ui::ImmediateTextureFilter::kLinear,
            false,  // not repeated
            pixels
        );
        stbi_image_free(pixels);
        if (!tex) {
            LOGE("CreateTexture failed for: %s", assetPath);
            return;
        }
        ImTextureID id = (ImTextureID)tex.get(); // raw pointer as ImTextureID
        m_textures.push_back({std::move(tex), id});
        out_id = id;
        LOGI("Loaded texture: %s (%dx%d)", assetPath, width, height);
    };

    load_one("menu_images/backdrop.png", m_backdrop_texture);
    load_one("menu_images/icon_jugar.png", m_icon_jugar);
    load_one("menu_images/icon_config.png", m_icon_config);
    load_one("menu_images/icon_controles.png", m_icon_controles);
    load_one("menu_images/icon_desarrollo.png", m_icon_desarrollo);
    load_one("menu_images/icon_creditos.png", m_icon_creditos);
    load_one("menu_images/icon_actualizar.png", m_icon_actualizar);
    load_one("menu_images/icon_salir.png", m_icon_salir);

    LOGI("Menu textures loaded: %zu textures", m_textures.size());
}

// ── Helpers ───────────────────────────────────────────────────────────
static void RequestExit() {
    LOGI("SALIR clicked");
    GetMenus().SetShouldExit(true);
}

// Back + exit bar drawn inside the ImGui window so it is always reachable.
static void RenderWindowButtons() {
    ImGui::Spacing();
    if (ImGui::Button("< Atrás")) {
        GetMenus().NavigateBack();
    }
    ImGui::SameLine();
    if (ImGui::Button("SALIR")) {
        RequestExit();
    }
    ImGui::Separator();
}

// Same bar, but with large fixed hit areas for touch devices.
static void RenderWindowButtonsTouch() {
    ImGui::Spacing();
    if (ImGui::Button("< Atrás", ImVec2(300.0f, 100.0f))) {
        GetMenus().NavigateBack();
    }
    ImGui::SameLine();
    if (ImGui::Button("SALIR", ImVec2(300.0f, 100.0f))) {
        RequestExit();
    }
    ImGui::Separator();
}

// Open a full-size, high-contrast window for touch. The default ImGui window
// is only ~300px wide, which is too small for finger taps on a 2400x1080 phone.
static bool BeginLargeWindow(const char* name) {
    ImGui::SetNextWindowPos(ImVec2(24.0f, 48.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(1500.0f, 1010.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.97f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f, 24.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(16.0f, 16.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(18.0f, 14.0f));
    const bool open = ImGui::Begin(name, nullptr, ImGuiWindowFlags_NoCollapse);
    if (open) ImGui::SetWindowFontScale(1.6f);
    return open;
}

static void EndLargeWindow() {
    ImGui::End();
    ImGui::PopStyleVar(3);
}

// ============================================
// Menu Rendering Functions
// ============================================

void MenuSystem::RenderMainMenu() {
    ImGuiIO& io = ImGui::GetIO();
    ImVec2 displaySize = io.DisplaySize;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    // ── Bottom-right panel with large touch targets ─────────────────────
    constexpr float kItemCount = 7.0f;
    const float margin = 30.0f;
    const float panelW = ImMin(640.0f, displaySize.x - margin * 2.0f);
    const float pad  = 34.0f;
    const float br   = 18.0f;

    const float title_size = ImMin(30.0f, panelW / 18.0f);
    const float title_line = title_size + 10.0f;
    const float title_top  = 46.0f;
    const float btn_top    = title_top + title_line * 2.0f + 26.0f;
    const float version_h  = 36.0f;
    const float gap        = 14.0f;
    // Only shrink buttons on displays too short for the full layout.
    const float avail_h = displaySize.y - margin * 2.0f - btn_top - version_h;
    const float btnH = ImMax(36.0f, ImMin(74.0f,
                         (avail_h - (kItemCount - 1.0f) * gap) / kItemCount));
    const float panelH = btn_top + kItemCount * btnH + (kItemCount - 1.0f) * gap + version_h;
    const float px = displaySize.x - panelW - margin;   // right edge
    const float py = displaySize.y - panelH - margin;   // bottom edge

    // ── Backdrop: keep the car art clearly visible (light scrim only) ───
    if (m_backdrop_texture) {
        dl->AddImage(m_backdrop_texture, ImVec2(0, 0), displaySize,
                     ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 255));
    }
    dl->AddRectFilled(ImVec2(0, 0), displaySize, IM_COL32(0, 0, 0, 80), 0);
    // Panel shadow
    dl->AddRectFilled(ImVec2(px + 6, py + 8), ImVec2(px + panelW + 6, py + panelH + 8),
                      IM_COL32(0, 0, 0, 140), br + 2);
    // Panel background (dark glass)
    dl->AddRectFilled(ImVec2(px, py), ImVec2(px + panelW, py + panelH),
                      IM_COL32(14, 14, 20, 235), br);
    // Subtle top-edge highlight
    dl->AddLine(ImVec2(px + br, py), ImVec2(px + panelW - br, py),
                IM_COL32(120, 130, 160, 90), 2.0f);

    // ── Title ────────────────────────────────────────────────────────────
    const float titleX = px + panelW * 0.5f;
    const float titleY = py + title_top;
    {
        static const char* sub[] = {"MIDNIGHT CLUB:", "LOS ANGELES"};
        static const ImVec4 col[] = {{0.2f, 1.0f, 1.0f, 1.0f},
                                     {1.0f, 0.22f, 0.85f, 1.0f}};
        int idx = 0;
        for (auto txt : sub) {
            ImFont* font = io.Fonts->Fonts.Size > 0 ? io.Fonts->Fonts[0] : nullptr;
            ImVec2 ts = font ? font->CalcTextSizeA(title_size, 9999, -1.0f, txt)
                             : ImVec2(strlen(txt) * title_size * 0.6f, title_size);
            dl->AddText(font, title_size, ImVec2(titleX - ts.x * 0.5f, titleY + idx * title_line),
                        IM_COL32((int)(col[idx].x*255),(int)(col[idx].y*255),(int)(col[idx].z*255),255), txt);
            idx++;
        }
    }

    // ── Buttons ──────────────────────────────────────────────────────────
    struct MenuItem {
        const char* label;
        std::function<void()> action;
    };
    static const MenuItem items[] = {
        {"JUGAR",          [&]{ LOGI("JUGAR clicked"); m_game_start_requested = true; SwitchToState(MenuState::GameRunning); }},
        {"CONFIGURACIÓN",  [&]{ SwitchToState(MenuState::GraphicsSettings); }},
        {"CONTROLES",      [&]{ SwitchToState(MenuState::LanguageSettings); }},
        {"DESARROLLO",     [&]{ SwitchToState(MenuState::DevelopmentMode); }},
        {"CRÉDITOS",       [&]{ SwitchToState(MenuState::Credits); }},
        {"ACTUALIZAR",     [&]{ /* TODO */ }},
        {"SALIR",          [&]{ RequestExit(); }},
    };

    const int N = sizeof(items) / sizeof(items[0]);
    const float btnW = panelW - pad * 2.0f;
    const float label_size = ImMin(26.0f, btnH * 0.40f);
    const ImVec4 col_text    = ImVec4(0.92f, 0.92f, 0.95f, 1.0f);
    const ImVec4 col_dim     = ImVec4(0.55f, 0.55f, 0.60f, 1.0f);
    const ImU32  col_btn_n   = IM_COL32(32,  32,  42,  230);
    const ImU32  col_btn_h   = IM_COL32(55,  55,  72,  245);
    const ImU32  col_accent  = IM_COL32(0,   179, 68,  255);  // Xbox green
    const ImU32  col_border  = IM_COL32(80,  85,  100, 180);
    const ImU32  col_border_h= IM_COL32(140, 150, 180, 220);

    float curY = py + btn_top;

    {
        // Una vez: los rectángulos reales de los botones, en píxeles del lienzo.
        static bool logged_rects = false;
        if (!logged_rects) {
            logged_rects = true;
            LOGI("Menu rects: display=%.0fx%.0f px=%.0f py=%.0f btnH=%.0f gap=%.0f pad=%.0f btnW=%.0f",
                 displaySize.x, displaySize.y, px, py, btnH, gap, pad, btnW);
            for (int i = 0; i < N; ++i) {
                const float by = curY + i * (btnH + gap);
                LOGI("  [%d] %s: x %.0f..%.0f  y %.0f..%.0f", i, items[i].label,
                     px + pad, px + pad + btnW, by, by + btnH);
            }
        }
    }

    // Pre-calc hover rect each frame so we know which item is hovered.
    ImVec2 mouse = io.MousePos;
    int hover_idx = -1;
    for (int i = 0; i < N; ++i) {
        float bx = px + pad;
        float by = curY + i * (btnH + gap);
        if (mouse.x >= bx && mouse.x <= bx + btnW &&
            mouse.y >= by && mouse.y <= by + btnH) {
            hover_idx = i;
        }
    }

    for (int i = 0; i < N; ++i) {
        float bx = px + pad;
        float by = curY + i * (btnH + gap);
        bool hovered = (hover_idx == i);
        bool pressed = hovered && io.WantCaptureMouse && io.MouseDown[0];

        // Button bg
        ImU32 bg = pressed ? col_btn_h : (hovered ? col_btn_h : col_btn_n);
        dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + btnW, by + btnH), bg, 14.0f);

        // Left accent bar (green for JUGAR, subtle for others)
        ImU32 accent_col = (items[i].label[0] == 'J') ? col_accent : col_border;
        if (hovered) accent_col = col_border_h;
        dl->AddRectFilled(ImVec2(bx, by + 10), ImVec2(bx + 7, by + btnH - 10), accent_col, 3);

        // Border
        dl->AddRect(ImVec2(bx, by), ImVec2(bx + btnW, by + btnH),
                    hovered ? col_border_h : IM_COL32(20, 20, 28, 120),
                    14.0f, 0, 1.5f);

        // Label
        ImFont* font = io.Fonts->Fonts.Size > 0 ? io.Fonts->Fonts[0] : nullptr;
        ImVec2 ts = font ? font->CalcTextSizeA(label_size, 9999, -1.0f, items[i].label)
                         : ImVec2(strlen(items[i].label) * label_size * 0.6f, label_size);
        ImVec4 lblCol = pressed ? col_dim : col_text;
        dl->AddText(font, label_size, ImVec2(bx + 28, by + (btnH - ts.y) * 0.5f),
                    IM_COL32((int)(lblCol.x*255),(int)(lblCol.y*255),(int)(lblCol.z*255),255),
                    items[i].label);

        // Click handling
        if (hovered && io.MouseClicked[0]) {
            LOGI("Menu: item %d (%s) pulsado en %.0f,%.0f", i, items[i].label, mouse.x, mouse.y);
            items[i].action();
        }
    }

    // ── Version / info line at bottom ────────────────────────────────────
    {
        ImFont* font = io.Fonts->Fonts.Size > 0 ? io.Fonts->Fonts[0] : nullptr;
        const char* ver = "v0.1.0 — MCLA Android Recompilation";
        const float ver_size = 16.0f;
        ImVec2 vs = font ? font->CalcTextSizeA(ver_size, 9999, -1.0f, ver)
                         : ImVec2(strlen(ver) * ver_size * 0.6f, ver_size);
        dl->AddText(font, ver_size, ImVec2(px + (panelW - vs.x) * 0.5f, py + panelH - 30),
                    IM_COL32(110, 110, 125, 200), ver);
    }
}

// Number of xarchive_*.rpf archives a full install is expected to carry.
static constexpr int kRequiredArchives = 6;

// Validates whether a directory contains a loadable MCLA game install.
static bool IsValidGameDir(const std::filesystem::path& dir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return false;
    bool has_xex = false;
    int rpf_count = 0;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::string name = entry.path().filename().string();
        std::string lower;
        lower.reserve(name.size());
        for (char c : name) lower += (char)::tolower(c);
        if (lower == "default.xex") has_xex = true;
        else if (lower.find("xarchive_") == 0 && lower.rfind(".rpf") == lower.size() - 4) ++rpf_count;
    }
    return has_xex && rpf_count >= kRequiredArchives;
}

// Counts the required game files present in a directory (for the validator UI).
static int CountGameFiles(const std::filesystem::path& dir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    int present = 0;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::string name = entry.path().filename().string();
        std::string lower;
        lower.reserve(name.size());
        for (char c : name) lower += (char)::tolower(c);
        if (lower == "default.xex" || (lower.find("xarchive_") == 0 && lower.rfind(".rpf") == lower.size() - 4) ||
            lower == "nxeart" || lower.rfind(".bik") == lower.size() - 4)
            ++present;
    }
    return present;
}

void MenuSystem::RenderGameFileSelector() {
    if (ImGui::Begin("Seleccionar Carpeta de Juego")) {
        ImGui::TextWrapped("Busca la carpeta donde est\u00e1n los datos del juego "
                           "(debe contener default.xex y los xarchive_*.rpf).");

        // Current browse directory. Seed from the configured path or a sane default.
        static std::string s_browse_dir;
        if (s_browse_dir.empty()) {
            const std::string& cur = GetConfig().game_data_path;
            s_browse_dir = cur.empty() ? "/" : cur;
        }

        namespace fs = std::filesystem;

        ImGui::Text("Ruta:");
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.7f, 0.8f, 1.0f, 1.0f), "%s", s_browse_dir.c_str());
        ImGui::Separator();

        // ── Directory navigation ───────────────────────────────────────────
        if (ImGui::BeginChild("dir_browser", ImVec2(0, 260), true)) {
            std::error_code ec;
            if (fs::is_directory(s_browse_dir, ec)) {
                if (ImGui::Selectable("..  (subir)", false, ImGuiSelectableFlags_DontClosePopups)) {
                    fs::path parent = fs::path(s_browse_dir).parent_path();
                    s_browse_dir = parent.empty() ? "/" : parent.string();
                }
                ImGui::Separator();

                // Subdirectories first
                std::vector<std::string> dirs, files;
                for (const auto& entry : fs::directory_iterator(s_browse_dir, ec)) {
                    if (ec) break;
                    std::string name = entry.path().filename().string();
                    if (name.empty()) continue;
                    if (entry.is_directory(ec)) dirs.push_back(name);
                    else if (entry.is_regular_file(ec)) {
                        std::string lower;
                        for (char c : name) lower += (char)::tolower(c);
                        if (lower == "default.xex" || lower.find("xarchive_") == 0) files.push_back(name);
                    }
                }
                std::sort(dirs.begin(), dirs.end());
                std::sort(files.begin(), files.end());

                for (const auto& d : dirs) {
                    if (ImGui::Selectable(("[DIR] " + d).c_str(), false, ImGuiSelectableFlags_DontClosePopups)) {
                        s_browse_dir = (fs::path(s_browse_dir) / d).string();
                    }
                }
                for (const auto& f : files) {
                    bool is_xex = f.size() >= 4 && f.compare(f.size() - 4, 4, ".xex") == 0;
                    ImGui::Selectable(((is_xex ? "[XEX] " : "[RPF] ") + f).c_str(), false, ImGuiSelectableFlags_Disabled);
                }

                // Validation banner for the current folder
                bool valid = IsValidGameDir(s_browse_dir);
                int present = CountGameFiles(s_browse_dir);
                ImGui::Separator();
                if (valid) {
                    ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.4f, 1.0f), "\u2713 Carpeta v\u00e1lida (%d archivos encontrados)", present);
                } else if (!s_browse_dir.empty() && s_browse_dir != "/") {
                    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "(%d archivos \u2014 falta default.xex o un xarchive)", present);
                }
            } else {
                ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Ruta inv\u00e1lida o inaccesible.");
            }
        }
        ImGui::EndChild();

        ImGui::Spacing();
        bool valid = IsValidGameDir(s_browse_dir);
        if (valid) {
            if (ImGui::Button("Usar esta carpeta", ImVec2(220, 36))) {
                GetConfig().game_data_path = s_browse_dir;
                GetConfig().Save();
                SwitchToState(MenuState::LoadGame);
            }
            ImGui::SameLine();
        }
        if (ImGui::Button("Cancelar", ImVec2(120, 36))) {
            NavigateBack();
        }
    }
    ImGui::End();
}

void MenuSystem::RenderLoadGameMenu() {
    if (ImGui::Begin("Cargar Juego")) {
        ImGui::Text("Carpeta de datos: %s", GetConfig().game_data_path.empty() ? "(no configurada)" : GetConfig().game_data_path.c_str());
        ImGui::Separator();

        namespace fs = std::filesystem;
        std::error_code ecL;

        // Save dir: the runtime's save path, or <game>/saves
        static std::string s_save_dir;
        if (s_save_dir.empty()) {
            s_save_dir = GetConfig().save_path.empty()
                ? (GetConfig().game_data_path.empty() ? std::string("/") : (fs::path(GetConfig().game_data_path) / "saves").string())
                : GetConfig().save_path;
        }

        ImGui::Text("Carpeta de partidas: %s", s_save_dir.c_str());
        if (ImGui::SmallButton("Cambiar carpeta")) {
            s_save_dir = s_save_dir == "/" ? "/data/data/com.mcla.recomp/files/saves" : "/";
        }

        ImGui::Spacing();
        ImGui::Text("Partidas guardadas:");
        if (ImGui::BeginChild("save_list", ImVec2(0, 180), true)) {
            bool any = false;
            if (fs::is_directory(s_save_dir, ecL)) {
                for (const auto& entry : fs::directory_iterator(s_save_dir, ecL)) {
                    if (!entry.is_regular_file(ecL)) continue;
                    std::string name = entry.path().filename().string();
                    std::string lower;
                    for (char c : name) lower += (char)::tolower(c);
                    if (lower.rfind(".sav") == lower.size() - 4 || lower.rfind(".dat") == lower.size() - 4) {
                        any = true;
                        if (ImGui::Selectable(name.c_str())) {
                            LOGI("Seleccionada partida: %s", name.c_str());
                        }
                    }
                }
            }
            if (!any) ImGui::TextDisabled("No se encontraron partidas guardadas (.sav / .dat)");
        }
        ImGui::EndChild();

        ImGui::Spacing();
        if (ImGui::Button("Iniciar juego", ImVec2(200, 40))) {
            m_game_start_requested = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("< Atr\u00e1s")) {
            NavigateBack();
        }
    }
    ImGui::End();
}

// ============================================
// Gráficos, con el aspecto del menú del propio juego (DISPLAY): panel oscuro,
// título amarillo en mayúsculas, etiquetas a la izquierda, el valor a la derecha
// entre flechas, marca para los interruptores y la fila elegida en barra
// turquesa, con el pie VOLVER / ACEPTAR.
//
// Se dibuja a mano con la lista de dibujo en vez de con widgets: es la única
// forma de clonar el aspecto, y de paso el toque se resuelve con rectángulos
// grandes, que en un móvil es lo que se agradece.
//
// Todo lo que se mueve va con io.DeltaTime y un tiempo en milisegundos, así que
// el ritmo no depende de los FPS: el cursor se desliza hasta la fila nueva, el
// valor entra deslizándose, las flechas dan un pulso, la casilla destella, la
// fila pulsada se hunde y el panel aparece con un fundido corto al entrar.
// ============================================
namespace {

// Una fila: `value` vacío = interruptor (se dibuja la marca). `change` recibe
// -1 para la flecha izquierda y +1 para la derecha.
struct GameRow {
    const char* label;
    std::string value;
    bool is_bool = false;
    bool on = false;
    std::function<void(int)> change;
};

// ── Duraciones de las animaciones (ms) ──────────────────────────────────────
constexpr float kEnterMs  = 200.0f;  // aparición del panel al entrar
constexpr float kCursorMs = 130.0f;  // deslizamiento de la barra turquesa
constexpr float kValueMs  = 140.0f;  // entrada del valor nuevo
constexpr float kArrowMs  = 120.0f;  // pulso de las flechas
constexpr float kCheckMs  = 170.0f;  // destello de la casilla
constexpr float kPressMs  = 90.0f;   // hundido de la fila bajo el dedo
constexpr float kScrollMs = 120.0f;  // desplazamiento suave de la lista

// Suavizado exponencial: en `ms` se recorre ~63 % del camino. Es una
// interpolación que no acumula error si un frame se retrasa, y con dt grande
// (pantalla que no repinta) simplemente llega antes, nunca se queda a medias.
inline float SmoothTo(float current, float target, float dt, float ms) {
    const float k = 1.0f - std::exp(-dt / (ms * 0.001f));
    return current + (target - current) * k;
}

inline float EaseOut(float t) {
    const float u = 1.0f - ImClamp(t, 0.0f, 1.0f);
    return 1.0f - u * u;
}

// Multiplica el alfa de un color (fundidos).
inline ImU32 Fade(ImU32 color, float alpha) {
    const float a = float((color >> IM_COL32_A_SHIFT) & 0xFF) * ImClamp(alpha, 0.0f, 1.0f);
    return (color & ~IM_COL32_A_MASK) | (ImU32(ImClamp(a, 0.0f, 255.0f)) << IM_COL32_A_SHIFT);
}

// Mezcla dos colores: t = 0 → a, t = 1 → b.
inline ImU32 MixColour(ImU32 a, ImU32 b, float t) {
    t = ImClamp(t, 0.0f, 1.0f);
    auto ch = [t](ImU32 x, ImU32 y, int shift) {
        const float cx = float((x >> shift) & 0xFF);
        const float cy = float((y >> shift) & 0xFF);
        return ImU32(cx + (cy - cx) * t) << shift;
    };
    return ch(a, b, IM_COL32_R_SHIFT) | ch(a, b, IM_COL32_G_SHIFT) |
           ch(a, b, IM_COL32_B_SHIFT) | ch(a, b, IM_COL32_A_SHIFT);
}

inline ImVec2 TextMeasure(ImFont* font, float size, const char* text) {
    return font ? font->CalcTextSizeA(size, 9999.0f, -1.0f, text)
                : ImVec2(float(strlen(text)) * size * 0.6f, size);
}

}  // namespace

void MenuSystem::RenderGraphicsMenu() {
    {
        static bool logged = false;
        if (!logged) {
            logged = true;
            LOGI("Menu: RenderGraphicsMenu en pantalla");
        }
    }
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 display = io.DisplaySize;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    ImFont* font = io.Fonts->Fonts.Size > 0 ? io.Fonts->Fonts[0] : nullptr;
    Config& cfg = GetConfig();

    // ── Tiempo ──────────────────────────────────────────────────────────────
    // dt acotado: si la pantalla estuvo parada, no queremos saltos de animación.
    const float dt = ImClamp(io.DeltaTime, 0.0f, 0.1f);
    m_screen_enter = ImMin(1.0f, m_screen_enter + dt * 1000.0f / kEnterMs);
    const float enter = EaseOut(m_screen_enter);
    auto tick = [dt](float& t, float ms) { t = ImMax(0.0f, t - dt * 1000.0f / ms); };
    tick(m_gfx.value_t, kValueMs);
    tick(m_gfx.arrow_t, kArrowMs);
    tick(m_gfx.check_t, kCheckMs);
    m_gfx.press_t = SmoothTo(m_gfx.press_t, m_gfx.press_row >= 0 ? 1.0f : 0.0f, dt, kPressMs);

    // Colores tomados de la captura del menú del juego.
    const ImU32 col_panel  = IM_COL32(8, 8, 10, 235);
    const ImU32 col_edge   = IM_COL32(160, 160, 170, 80);
    const ImU32 col_title  = IM_COL32(242, 214, 38, 255);
    const ImU32 col_label  = IM_COL32(240, 240, 244, 255);
    const ImU32 col_dim    = IM_COL32(140, 142, 152, 255);
    const ImU32 col_sel    = IM_COL32(0, 163, 163, 255);
    const ImU32 col_sel_hi = IM_COL32(0, 208, 200, 255);
    const ImU32 col_sel_tx = IM_COL32(4, 22, 24, 255);
    const ImU32 col_foot   = IM_COL32(6, 6, 8, 245);

    if (m_backdrop_texture) {
        dl->AddImage(m_backdrop_texture, ImVec2(0, 0), display, ImVec2(0, 0), ImVec2(1, 1),
                     IM_COL32(255, 255, 255, 255));
    }
    dl->AddRectFilled(ImVec2(0, 0), display, Fade(IM_COL32(0, 0, 0, 160), 0.35f + 0.65f * enter), 0);

    // ── Las filas ───────────────────────────────────────────────────────────
    static int quality_idx = static_cast<int>(cfg.quality);
    static const char* kQuality[] = {"BAJO", "MEDIO", "ALTO", "ULTRA", "PERSONALIZADO"};
    static const int kFps[] = {30, 60, 90, 120, 0};
    static const char* kFpsLabel[] = {"30", "60", "90", "120", "SIN LIMITE"};

    std::vector<GameRow> rows;

    {
        GameRow r{"CALIDAD", kQuality[quality_idx], false, false, nullptr};
        r.change = [&cfg](int step) {
            quality_idx = (quality_idx + step + 5) % 5;
            cfg.quality = static_cast<GraphicsQuality>(quality_idx);
            switch (cfg.quality) {
                case GraphicsQuality::Low:
                    cfg.msaa_enabled = false;
                    cfg.motion_blur = false;
                    cfg.imposter_shadows = false;
                    break;
                case GraphicsQuality::High:
                    cfg.msaa_enabled = true;
                    cfg.msaa_samples = 4;
                    break;
                case GraphicsQuality::Ultra:
                    cfg.msaa_enabled = true;
                    cfg.msaa_samples = 8;
                    break;
                default: break;
            }
        };
        rows.push_back(r);
    }
    {
        int idx = 0;
        for (int i = 0; i < 5; ++i) if (kFps[i] == cfg.target_fps) idx = i;
        GameRow r{"LIMITE DE FPS", kFpsLabel[idx], false, false, nullptr};
        r.change = [&cfg](int step) {
            int cur = 0;
            for (int i = 0; i < 5; ++i) if (kFps[i] == cfg.target_fps) cur = i;
            cfg.target_fps = kFps[(cur + step + 5) % 5];
        };
        rows.push_back(r);
    }
    auto bool_row = [&rows](const char* label, bool& field) {
        GameRow r{label, "", true, field, nullptr};
        r.change = [&field](int) { field = !field; };
        rows.push_back(r);
    };
    bool_row("VSYNC", cfg.vsync);
    bool_row("MOTION BLUR", cfg.motion_blur);
    bool_row("IMPOSTOR SHADOWS", cfg.imposter_shadows);
    bool_row("DESENFOQUE DE FONDO", cfg.dof_enabled);
    bool_row("SOMBRAS", cfg.shadows);
    bool_row("SIN IMPOSTORES", cfg.no_impostors);
    bool_row("TRAFICO AMBIENTAL", cfg.ambient_traffic);
    bool_row("RUBBER BANDING", cfg.rubber_banding);

    auto percent_row = [&rows](const char* label, int& field, int lo, int hi, int step) {
        GameRow r{label, std::to_string(field) + " %", false, false, nullptr};
        r.change = [&field, lo, hi, step](int dir) {
            field += dir * step;
            if (field < lo) field = lo;
            if (field > hi) field = hi;
        };
        rows.push_back(r);
    };
    percent_row("DETALLE DEL TRAFICO", cfg.traffic_lod_pct, 50, 100, 10);
    percent_row("DENSIDAD AMBIENTAL", cfg.ambient_density_pct, 25, 300, 25);

    auto scale_row = [&rows](const char* label, float& field, float lo, float hi, float step) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%.2fx", field);
        GameRow r{label, buf, false, false, nullptr};
        r.change = [&field, lo, hi, step](int dir) {
            field += dir * step;
            if (field < lo) field = lo;
            if (field > hi) field = hi;
        };
        rows.push_back(r);
    };
    scale_row("DISTANCIA DE DIBUJO", cfg.draw_distance, 0.5f, 2.0f, 0.25f);

    auto plain_row = [&rows](const char* label, float& field, float lo, float hi, float step) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%.2f", field);
        GameRow r{label, buf, false, false, nullptr};
        r.change = [&field, lo, hi, step](int dir) {
            field += dir * step;
            if (field < lo) field = lo;
            if (field > hi) field = hi;
        };
        rows.push_back(r);
    };
    plain_row("CAMPO DE VISION", cfg.fov_scale, 0.75f, 1.5f, 0.05f);
    plain_row("GAMMA", cfg.gamma, 0.75f, 1.5f, 0.05f);

    {
        GameRow r{"SELECTOR DE RENDERIZADOR", "", false, false, nullptr};
        r.change = [this](int) { SwitchToState(MenuState::RendererSelector); };
        rows.push_back(r);
        GameRow v{"CATALOGO VULKAN", "", false, false, nullptr};
        v.change = [this](int) { SwitchToState(MenuState::VulkanCatalog); };
        rows.push_back(v);
    }

    // ── Medidas del panel ───────────────────────────────────────────────────
    const int row_count = int(rows.size());
    if (m_gfx.selected_row >= row_count) m_gfx.selected_row = row_count - 1;
    if (m_gfx.selected_row < 0) m_gfx.selected_row = 0;

    const float margin = 24.0f;
    const float panelW = ImMin(1180.0f, display.x - margin * 2.0f);
    const float px = (display.x - panelW) * 0.5f;
    const float pad = 34.0f;
    const float title_h = 68.0f;
    const float footer_h = 58.0f;
    const float py_base = 44.0f;
    const float py = py_base + (1.0f - enter) * 26.0f;  // entra deslizando desde abajo
    // El alto útil se calcula con el panel ya bajado (py_base), no con la
    // posición animada, para que las filas no cambien de tamaño al entrar.
    const float avail_h = display.y - py_base - title_h - footer_h - 18.0f - margin;
    // 44 px de alto como mínimo: el dedo tiene que acertar la fila. Si no caben
    // todas, la lista se desplaza (abajo) en vez de encogerlas.
    const float row_h = ImClamp(avail_h / float(ImMax(row_count, 1)), 44.0f, 58.0f);
    const float content_h = row_h * float(row_count);
    const bool scrollable = content_h > avail_h + 0.5f;
    const float view_h = scrollable ? avail_h : content_h;
    const float list_top = py + title_h + 6.0f;
    // El pie va dentro del panel, como en el menú DISPLAY del juego.
    const float fy = list_top + view_h + 6.0f;
    const float panelH = (fy - py) + footer_h + 12.0f;

    // ── Desplazamiento suave ────────────────────────────────────────────────
    if (scrollable) {
        const float max_scroll = ImMax(0.0f, content_h - view_h);
        if (io.MouseWheel != 0.0f) {
            m_gfx.scroll_target -= io.MouseWheel * row_h * 2.0f;
        }
        const float top = float(m_gfx.selected_row) * row_h;
        if (top < m_gfx.scroll_target) m_gfx.scroll_target = top;
        else if (top + row_h > m_gfx.scroll_target + view_h)
            m_gfx.scroll_target = top + row_h - view_h;
        m_gfx.scroll_target = ImClamp(m_gfx.scroll_target, 0.0f, max_scroll);
    } else {
        m_gfx.scroll_target = 0.0f;
    }
    m_gfx.scroll_y = SmoothTo(m_gfx.scroll_y, m_gfx.scroll_target, dt, kScrollMs);
    if (std::fabs(m_gfx.scroll_y - m_gfx.scroll_target) < 0.4f) m_gfx.scroll_y = m_gfx.scroll_target;

    // ── Panel ───────────────────────────────────────────────────────────────
    dl->AddRectFilled(ImVec2(px + 5, py + 7), ImVec2(px + panelW + 5, py + panelH + 7),
                      Fade(IM_COL32(0, 0, 0, 150), enter), 16.0f);
    dl->AddRectFilled(ImVec2(px, py), ImVec2(px + panelW, py + panelH), Fade(col_panel, enter), 16.0f);
    dl->AddRect(ImVec2(px, py), ImVec2(px + panelW, py + panelH), Fade(col_edge, enter), 16.0f, 0, 2.0f);

    // ── Título ──────────────────────────────────────────────────────────────
    const float title_size = 42.0f;
    {
        const float tx = px + pad + (1.0f - enter) * 14.0f;
        const ImVec2 ts = TextMeasure(font, title_size, "II");
        const float ty = py + (title_h - ts.y) * 0.5f;
        dl->AddText(font, title_size, ImVec2(tx, ty), Fade(col_title, enter), "II");
        dl->AddText(font, title_size, ImVec2(tx + ts.x + 22.0f, ty), Fade(col_title, enter), "GRAFICOS");
        dl->AddRectFilled(ImVec2(tx, py + title_h - 4.0f),
                          ImVec2(px + panelW - pad, py + title_h - 1.0f), Fade(col_title, enter), 1.0f);
    }

    // ── Toque y selección (se resuelve antes de dibujar) ────────────────────
    const ImVec2 mouse = io.MousePos;
    const bool tapped = io.MouseClicked[0];
    const bool down = io.MouseDown[0];
    const float token_size = ImMin(30.0f, row_h * 0.55f);

    int hovered = -1;
    int activated = -1;
    int direction = 1;
    if (mouse.y >= list_top && mouse.y <= list_top + view_h &&
        mouse.x >= px + 10.0f && mouse.x <= px + panelW - 10.0f) {
        for (int i = 0; i < row_count; ++i) {
            const float y = list_top + float(i) * row_h - m_gfx.scroll_y;
            if (mouse.y >= y && mouse.y <= y + row_h) {
                hovered = i;
                break;
            }
        }
    }
    if (hovered >= 0 && tapped) {
        m_gfx.selected_row = hovered;
        activated = hovered;
        const GameRow& row = rows[hovered];
        if (!row.is_bool && !row.value.empty()) {
            // Zona del valor: a la izquierda del texto se resta, a la derecha se suma.
            const ImVec2 vs = TextMeasure(font, token_size, row.value.c_str());
            const float val_left = (px + panelW - 10.0f) - 48.0f - vs.x;
            direction = (mouse.x < val_left - 8.0f) ? -1 : 1;
        }
    }
    // Realimentación al pulsar: la fila bajo el dedo se hunde mientras se toca.
    m_gfx.press_row = (hovered >= 0 && down) ? hovered : -1;

    // El cambio se aplica antes de dibujar para que el valor nuevo sea el que
    // entre deslizándose en este mismo frame.
    if (activated >= 0 && rows[activated].change) {
        rows[activated].change(direction);
        if (rows[activated].is_bool) {
            m_gfx.check_t = 1.0f;
            m_gfx.check_row = activated;
        } else if (!rows[activated].value.empty()) {
            m_gfx.value_t = 1.0f;
            m_gfx.value_dir = direction;
            m_gfx.value_row = activated;
            m_gfx.arrow_t = 1.0f;
        }
    }

    // ── Cursor: se desliza hasta la fila elegida (no salta) ─────────────────
    const float cursor_target = list_top + float(m_gfx.selected_row) * row_h - m_gfx.scroll_y;
    if (m_gfx.cursor_y < 0.0f) m_gfx.cursor_y = cursor_target;  // primer frame: aparece ya puesto
    else m_gfx.cursor_y = SmoothTo(m_gfx.cursor_y, cursor_target, dt, kCursorMs);
    if (std::fabs(m_gfx.cursor_y - cursor_target) < 0.3f) m_gfx.cursor_y = cursor_target;

    // ── Filas ───────────────────────────────────────────────────────────────
    auto draw_arrow = [&](float cx, float cy, int dir, float pulse, ImU32 col) {
        const char* g = dir < 0 ? "<" : ">";
        const float size = token_size * (1.0f + 0.18f * pulse);
        const ImVec2 gs = TextMeasure(font, size, g);
        dl->AddText(font, size, ImVec2(cx - gs.x * 0.5f, cy - gs.y * 0.5f), col, g);
    };

    dl->PushClipRect(ImVec2(px, list_top), ImVec2(px + panelW, list_top + view_h), true);

    {
        const float sink = 2.0f * m_gfx.press_t;
        const ImU32 bar = MixColour(col_sel, col_sel_hi, m_gfx.press_t);
        dl->AddRectFilled(ImVec2(px + 10.0f + sink, m_gfx.cursor_y + sink),
                          ImVec2(px + panelW - 10.0f - sink, m_gfx.cursor_y + row_h - sink),
                          Fade(bar, enter), 4.0f);
    }

    for (int i = 0; i < row_count; ++i) {
        const GameRow& row = rows[i];
        const float row_y = list_top + float(i) * row_h - m_gfx.scroll_y;
        if (row_y + row_h < list_top - 2.0f || row_y > list_top + view_h + 2.0f) continue;

        const bool selected = (i == m_gfx.selected_row);
        const ImU32 text_col = Fade(selected ? col_sel_tx : col_label, enter);
        const float mid_y = row_y + row_h * 0.5f;

        const ImVec2 ls = TextMeasure(font, token_size, row.label);
        dl->AddText(font, token_size, ImVec2(px + 32.0f, mid_y - ls.y * 0.5f), text_col, row.label);

        if (row.is_bool) {
            // La casilla del juego: cuadro con la marca dentro.
            const float bx = px + panelW - 66.0f;
            const float by = mid_y - 15.0f;
            // Destello al marcar/desmarcar: un marco que crece y se apaga.
            if (m_gfx.check_row == i && m_gfx.check_t > 0.0f) {
                const float k = m_gfx.check_t;
                const float grow = 10.0f * (1.0f - k);
                dl->AddRect(ImVec2(bx - grow, by - grow),
                            ImVec2(bx + 30.0f + grow, by + 30.0f + grow),
                            Fade(IM_COL32(255, 255, 255, 200), k), 8.0f, 0, 2.0f);
                dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + 30.0f, by + 30.0f),
                                  Fade(IM_COL32(255, 255, 255, 90), k), 4.0f);
            }
            const ImU32 box_col = selected ? Fade(col_sel_tx, enter)
                                           : Fade(IM_COL32(200, 200, 208, 220), enter);
            dl->AddRect(ImVec2(bx, by), ImVec2(bx + 30.0f, by + 30.0f), box_col, 4.0f, 0, 2.0f);
            if (row.on) {
                const ImU32 tick = selected ? Fade(col_sel_tx, enter)
                                            : Fade(IM_COL32(235, 235, 240, 255), enter);
                dl->AddLine(ImVec2(bx + 7, by + 16), ImVec2(bx + 13, by + 22), tick, 3.5f);
                dl->AddLine(ImVec2(bx + 13, by + 22), ImVec2(bx + 24, by + 8), tick, 3.5f);
            }
        } else if (!row.value.empty()) {
            // Valor a la derecha, con las flechas a los lados.
            const ImVec2 vs = TextMeasure(font, token_size, row.value.c_str());
            const float val_right = (px + panelW - 10.0f) - 38.0f;
            float vx = val_right - vs.x;
            ImU32 vcol = text_col;
            if (m_gfx.value_row == i && m_gfx.value_t > 0.0f) {
                // Entrada deslizante: llega desde el lado al que se cambió y se
                // asienta en 140 ms, mientras el alfa sube de 15 % a 100 %.
                const float k = EaseOut(1.0f - m_gfx.value_t);
                vx += float(m_gfx.value_dir) * 26.0f * (1.0f - k);
                vcol = Fade(text_col, 0.15f + 0.85f * k);
            }
            const float pulse = (m_gfx.value_row == i) ? m_gfx.arrow_t : 0.0f;
            ImU32 arrow_col = selected ? col_sel_tx : col_dim;
            if (pulse > 0.0f) {
                arrow_col = MixColour(arrow_col,
                                      selected ? IM_COL32(240, 255, 255, 255) : col_title, pulse);
            }
            draw_arrow(vx - 18.0f, mid_y, -1, pulse, Fade(arrow_col, enter));
            dl->AddText(font, token_size, ImVec2(vx, mid_y - vs.y * 0.5f), vcol, row.value.c_str());
            draw_arrow(val_right + 18.0f, mid_y, 1, pulse, Fade(arrow_col, enter));
        }
    }
    dl->PopClipRect();

    // ── Barra de posición (solo si la lista no cabe) ────────────────────────
    if (scrollable) {
        const float track_x = px + panelW - 13.0f;
        const float track_top = list_top + 2.0f;
        const float track_h = view_h - 4.0f;
        const float thumb_h = ImMax(30.0f, track_h * (view_h / content_h));
        const float range = ImMax(1.0f, content_h - view_h);
        const float thumb_y = track_top + (track_h - thumb_h) * ImClamp(m_gfx.scroll_y / range, 0.0f, 1.0f);
        dl->AddRectFilled(ImVec2(track_x, track_top), ImVec2(track_x + 4.0f, track_top + track_h),
                          Fade(IM_COL32(140, 144, 156, 45), enter), 2.0f);
        dl->AddRectFilled(ImVec2(track_x, thumb_y), ImVec2(track_x + 4.0f, thumb_y + thumb_h),
                          Fade(IM_COL32(0, 200, 200, 170), enter), 2.0f);
    }

    // ── Pie: VOLVER / ACEPTAR, como el juego (dentro del panel) ─────────────
    const float back_x = px + pad;
    const float accept_x = px + panelW - pad - 250.0f;
    const bool back_hover = mouse.x >= back_x - 10.0f && mouse.x <= back_x + 200.0f &&
                            mouse.y >= fy && mouse.y <= fy + footer_h;
    const bool accept_hover = mouse.x >= accept_x - 10.0f && mouse.x <= px + panelW - pad &&
                              mouse.y >= fy && mouse.y <= fy + footer_h;

    dl->AddRectFilled(ImVec2(px + 2.0f, fy), ImVec2(px + panelW - 2.0f, fy + footer_h),
                      Fade(col_foot, enter), 12.0f);
    auto square = [&](float x, const char* glyph, const char* text, ImU32 colour, bool pressed) {
        const float cy = fy + footer_h * 0.5f;
        const ImU32 c = pressed ? MixColour(colour, IM_COL32(255, 255, 255, 255), 0.25f) : colour;
        const float grow = pressed ? 1.5f : 0.0f;
        dl->AddRectFilled(ImVec2(x - grow, cy - 15.0f - grow),
                          ImVec2(x + 30.0f + grow, cy + 15.0f + grow), Fade(c, enter), 6.0f);
        if (font) {
            const ImVec2 gs = TextMeasure(font, 26.0f, glyph);
            dl->AddText(font, 26.0f, ImVec2(x + 15.0f - gs.x * 0.5f, cy - gs.y * 0.5f),
                        Fade(IM_COL32(10, 10, 12, 255), enter), glyph);
        }
        dl->AddText(font, 28.0f, ImVec2(x + 40.0f, cy - 15.0f), Fade(col_label, enter), text);
    };
    square(back_x, "B", "VOLVER", IM_COL32(214, 48, 48, 255), back_hover && down);
    square(accept_x, "A", "ACEPTAR", IM_COL32(60, 190, 80, 255), accept_hover && down);

    if (back_hover && tapped) {
        NavigateBack();
    } else if (accept_hover && tapped) {
        GetConfig().Save();
        NavigateBack();
    }
}

// ============================================
// Ventanas sencillas con el lenguaje visual de Gráficos
// ============================================
// Créditos, Desarrollo e Idioma eran ventanas de ImGui con la barra de botones
// pequeña; ahora comparten el panel del menú del juego (oscuro y centrado,
// título amarillo con el icono de pausa y línea fina, pie VOLVER / ACEPTAR) y
// entran con el mismo fundido corto. Los widgets siguen siendo de ImGui, pero
// con la paleta del juego: fondo casi negro, marca y resaltados en turquesa.
namespace {

constexpr int kGameWindowStyleVars = 7;
constexpr int kGameWindowColours = 15;
constexpr float kGameWindowPad = 34.0f;
constexpr float kGameWindowTitleH = 78.0f;
constexpr float kGameWindowFooterH = 58.0f;

}  // namespace

void MenuSystem::BeginGameWindow(const char* title, float want_h) {
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 display = io.DisplaySize;

    // Misma entrada que Gráficos: 200 ms de fundido y un deslizamiento corto.
    const float dt = ImClamp(io.DeltaTime, 0.0f, 0.1f);
    m_screen_enter = ImMin(1.0f, m_screen_enter + dt * 1000.0f / kEnterMs);
    const float enter = EaseOut(m_screen_enter);

    const float w = ImMin(1180.0f, display.x - 48.0f);
    const float h = ImMin(want_h, display.y - 150.0f);
    const ImVec2 pos((display.x - w) * 0.5f, 56.0f + (1.0f - enter) * 22.0f);

    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, enter);  // fundido de entrada
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(14.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(16.0f, 12.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.031f, 0.031f, 0.039f, 0.95f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.63f, 0.63f, 0.67f, 0.35f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.941f, 0.941f, 0.957f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImVec4(0.55f, 0.56f, 0.60f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.11f, 0.11f, 0.14f, 0.85f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.16f, 0.16f, 0.20f, 0.95f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.20f, 0.20f, 0.24f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_CheckMark, ImVec4(0.0f, 0.639f, 0.639f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.13f, 0.13f, 0.17f, 0.95f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.0f, 0.45f, 0.45f, 0.95f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.0f, 0.639f, 0.639f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.0f, 0.36f, 0.36f, 0.85f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.0f, 0.45f, 0.45f, 0.95f));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0.0f, 0.639f, 0.639f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Separator, ImVec4(0.5f, 0.5f, 0.55f, 0.4f));

    ImGui::Begin(title, nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBringToFrontOnFocus |
                 ImGuiWindowFlags_NoSavedSettings);

    const ImVec2 wp = ImGui::GetWindowPos();
    const ImVec2 ws = ImGui::GetWindowSize();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();

    // Título a mano: icono de pausa + nombre en mayúsculas + línea fina, igual
    // que en Gráficos.
    std::string upper = title ? title : "";
    for (char& c : upper) c = char(::toupper(static_cast<unsigned char>(c)));
    const float title_size = 40.0f;
    const ImVec2 pausa = TextMeasure(font, title_size, "II");
    const float tx = wp.x + kGameWindowPad;
    const float ty = wp.y + (kGameWindowTitleH - pausa.y) * 0.5f;
    const ImU32 col_title = IM_COL32(242, 214, 38, 255);
    dl->AddText(font, title_size, ImVec2(tx, ty), col_title, "II");
    dl->AddText(font, title_size, ImVec2(tx + pausa.x + 20.0f, ty), col_title, upper.c_str());
    dl->AddRectFilled(ImVec2(tx, wp.y + kGameWindowTitleH - 4.0f),
                      ImVec2(wp.x + ws.x - kGameWindowPad, wp.y + kGameWindowTitleH - 1.0f),
                      col_title, 1.0f);

    // Cuerpo: un hijo aparte para que el contenido scrollee sin pisar el pie.
    ImGui::SetCursorPos(ImVec2(kGameWindowPad, kGameWindowTitleH + 8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
    ImGui::BeginChild("##cuerpo",
                      ImVec2(ws.x - kGameWindowPad * 2.0f,
                             ws.y - kGameWindowTitleH - kGameWindowFooterH - 34.0f),
                      ImGuiChildFlags_None, ImGuiWindowFlags_None);
    ImGui::PopStyleVar();
    // Texto legible en el móvil (el tamaño por defecto son ~13 px).
    ImGui::SetWindowFontScale(2.0f);
}

void MenuSystem::EndGameWindow() {
    ImGui::EndChild();

    const ImVec2 wp = ImGui::GetWindowPos();
    const ImVec2 ws = ImGui::GetWindowSize();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();

    const float fy = wp.y + ws.y - kGameWindowFooterH - 14.0f;
    const float back_x = wp.x + 12.0f + 22.0f;

    // Botón real (invisible) encima del pie: el toque necesario para volver.
    ImGui::SetCursorPos(ImVec2(12.0f, ws.y - kGameWindowFooterH - 14.0f));
    const bool back_clicked = ImGui::InvisibleButton("##volver", ImVec2(280.0f, kGameWindowFooterH));

    dl->AddRectFilled(ImVec2(wp.x + 12.0f, fy), ImVec2(wp.x + ws.x - 12.0f, fy + kGameWindowFooterH),
                      IM_COL32(6, 6, 8, 245), 10.0f);
    const float cy = fy + kGameWindowFooterH * 0.5f;
    dl->AddRectFilled(ImVec2(back_x, cy - 15.0f), ImVec2(back_x + 30.0f, cy + 15.0f),
                      IM_COL32(214, 48, 48, 255), 6.0f);
    if (font) {
        const ImVec2 gs = TextMeasure(font, 26.0f, "B");
        dl->AddText(font, 26.0f, ImVec2(back_x + 15.0f - gs.x * 0.5f, cy - gs.y * 0.5f),
                    IM_COL32(10, 10, 12, 255), "B");
    }
    dl->AddText(font, 28.0f, ImVec2(back_x + 40.0f, cy - 15.0f),
                IM_COL32(240, 240, 244, 255), "VOLVER");

    ImGui::End();
    ImGui::PopStyleColor(kGameWindowColours);
    ImGui::PopStyleVar(kGameWindowStyleVars);

    if (back_clicked) NavigateBack();
}

void MenuSystem::RenderLanguageMenu() {
    const char* languages[] = {"Español", "English", "Francés", "Deutsch", "日本語", "中文"};
    const int current = static_cast<int>(GetConfig().language);

    BeginGameWindow("Controles / Idioma", 660.0f);
    for (int i = 0; i < 6; ++i) {
        // Filas grandes (58 px) como las del juego: se acierta con el dedo.
        if (ImGui::Selectable(languages[i], i == current, ImGuiSelectableFlags_None,
                              ImVec2(0.0f, 58.0f))) {
            GetConfig().language = static_cast<Language>(i);
        }
    }
    EndGameWindow();
}

void MenuSystem::RenderCheatsMenu() {
    static bool infinite_health = false;
    static bool infinite_ammunition = false;
    static bool no_ads = false;

    if (ImGui::Begin("Trucos")) {
        RenderWindowButtons();
        ImGui::Checkbox("Salud Ilimitada", &infinite_health);
        ImGui::Checkbox("Armas Ilimitadas", &infinite_ammunition);
        ImGui::Checkbox("Sin Publicidad", &no_ads);
        ImGui::Checkbox("Activar Trucos", &GetConfig().cheats_enabled);
    }
    ImGui::End();
}

void MenuSystem::RenderModsMenu() {
    if (ImGui::Begin("Mods")) {
        RenderWindowButtons();
        if (ImGui::Button("Instalar Mod")) {
            // File dialog
        }

        ImGui::Checkbox("Mods Activados", &GetConfig().mods_enabled);

        if (ImGui::BeginListBox("Mods Activos", ImVec2(300, 200))) {
            for (const auto& mod : GetConfig().active_mods) {
                ImGui::Selectable(mod.c_str());
            }
            ImGui::EndListBox();
        }
    }
    ImGui::End();
}

void MenuSystem::RenderVulkanCatalogMenu() {
    const auto& drivers = GetVulkanCatalog().GetDrivers();
    static int selected_driver = 0;

    if (ImGui::Begin("Catálogo Vulkan Drivers")) {
        RenderWindowButtons();
        ImGui::Text("Drivers Vulkan disponibles:");
        ImGui::Spacing();

        if (ImGui::BeginListBox("Drivers Instalados", ImVec2(0, 200))) {
            for (size_t i = 0; i < drivers.size(); i++) {
                bool is_selected = (selected_driver == static_cast<int>(i));
                if (ImGui::Selectable(drivers[i].name.c_str(), is_selected)) {
                    selected_driver = static_cast<int>(i);
                    GetConfig().vulkan_driver = drivers[i].name;
                }
            }
            ImGui::EndListBox();
        }

        ImGui::Spacing();
        if (ImGui::Button("Agregar Driver Custom")) {
            SwitchToState(MenuState::VulkanCatalog);
        }
    }
    ImGui::End();
}

void MenuSystem::RenderRendererSelectorMenu() {
    RendererType current = GetConfig().renderer;

    if (ImGui::Begin("Selector de Renderizador")) {
        RenderWindowButtons();
        if (ImGui::RadioButton("Xenia (Recompilado)", current == RendererType::XeniaBased)) {
            GetConfig().renderer = RendererType::XeniaBased;
        }
        ImGui::Spacing();

        if (ImGui::RadioButton("Vulkan Nativo", current == RendererType::NativeVulkan)) {
            GetConfig().renderer = RendererType::NativeVulkan;
        }
        ImGui::Spacing();

        if (ImGui::RadioButton("OpenGL (Fallback)", current == RendererType::OpenGL)) {
            GetConfig().renderer = RendererType::OpenGL;
        }

        ImGui::Spacing();
        ImGui::TextColored(ImVec4(1, 1, 0, 1), "Vulkan recomendado para mejor rendimiento");
    }
    ImGui::End();
}

void MenuSystem::RenderGraphicsQualityMenu() {
    if (ImGui::Begin("Calidad Gráfica Personalizada")) {
        RenderWindowButtons();
        ImGui::SliderInt("Resolución interna", &GetConfig().resolution_width, 480, 1920);
        GetConfig().resolution_height = static_cast<int>(GetConfig().resolution_width * 0.5625f);
        ImGui::TextDisabled("El juego renderiza a %dx%d y se escala a la pantalla",
                            GetConfig().resolution_width, GetConfig().resolution_height);
        // El encuadre ancho (screen_aspect) NO se ofrece todavía: el guest
        // admite un objetivo de 20:9 dentro de su tope (1280x576), pero su
        // frontbuffer sigue naciendo a 1280x720 y el presenter lo presenta a
        // 16:9, así que el panel no se llena y la escena sale estirada dentro
        // del marco. Hace falta que el frontbuffer siga al tamaño nuevo y, para
        // el HUD, los sitios de UI. Ver docs/team/opciones-graficas.md.
        ImGui::SliderFloat("Distancia de dibujo", &GetConfig().draw_distance, 0.5f, 2.0f, "%.2fx");
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("1.00x es la distancia del juego; menos recorta tráfico y ciudad lejana");
        }

        ImGui::SliderInt("MSAA Samples", &GetConfig().msaa_samples, 0, 16);
        ImGui::Checkbox("Motion Blur", &GetConfig().motion_blur);
        ImGui::Checkbox("Impostor Shadows", &GetConfig().imposter_shadows);
        ImGui::SliderFloat("FOV", &GetConfig().fov_scale, 0.5f, 1.5f);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Multiplica el campo de visión del jugador (1.00 = el del juego)");
        }
    }
    ImGui::End();
}

void MenuSystem::RenderCreditsMenu() {
    BeginGameWindow("Créditos", 640.0f);
    ImGui::Text("Midnight Club: Los Angeles - Xbox 360 Emulation");
    ImGui::Spacing();
    ImGui::Text("Desarrollado por:");
    ImGui::Text("- Xbox Recomp Team");
    ImGui::Spacing();
    ImGui::Text("Agradecimientos:");
    ImGui::Text("- Xbox 360 Community");
    ImGui::Text("- Dolphin Devs");
    ImGui::Text("- ReXGlue SDK Contributors");
    EndGameWindow();
}

void MenuSystem::RenderCrashLogsMenu() {
    if (ImGui::Begin("Logs de Error")) {
        RenderWindowButtons();
        ImGui::Text("Últimos errores:");
        ImGui::BeginChild("logs", ImVec2(0, 0), true);
        ImGui::Text("No hay errores registrados");
        ImGui::EndChild();

        if (ImGui::Button("Enviar Log al Desarrollador")) {
            // Email/Send intent
        }
        ImGui::SameLine();
        if (ImGui::Button("Borrar Logs")) {
            // Clear
        }
    }
    ImGui::End();
}

void MenuSystem::RenderShaderGeneratorMenu() {
    static bool generate_all = false;

    if (ImGui::Begin("Generador de Shaders")) {
        RenderWindowButtons();
        ImGui::Text("Herramienta para generar shaders optimizados para múltiples dispositivos");
        ImGui::Spacing();

        if (ImGui::Button("Generar Shaders para este dispositivo")) {
            generate_all = true;
        }
        ImGui::Spacing();

        if (ImGui::Button("Exportar Shaders personalizados")) {
            // Export
        }
        ImGui::Spacing();

        if (ImGui::Button("Limpiar Caché")) {
            // Clear cache
        }

        (void)generate_all;
    }
    ImGui::End();
}

void MenuSystem::RenderLANMenu() {
    ImGui::Checkbox("Habilitar LAN Mode", &GetConfig().lan_mode_enabled);

    if (ImGui::Begin("Modo LAN")) {
        RenderWindowButtons();
        if (GetConfig().lan_mode_enabled) {
            static char game_tag[64] = "";
            ImGui::InputText("Game Tag", game_tag, 64);
            ImGui::SameLine();
            ImGui::Text("ID: %s", game_tag);

            if (ImGui::Button("Buscar Juegos")) {
                // LAN discovery
            }
            if (ImGui::Button("Crear Sala")) {
                // Host
            }
        }

        ImGui::Spacing();
        ImGui::TextColored(ImVec4(1, 1, 0, 1), "Nota: Requiere conexión WiFi");
    }
    ImGui::End();
}

void MenuSystem::RenderHudControls() {
    Config& cfg = GetConfig();
    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.35f, 0.85f, 1.0f, 1.0f), "HUD MangoHUD");
    ImGui::Checkbox("Mostrar FPS", &cfg.show_fps);

    int corner = static_cast<int>(cfg.hud_corner);
    const char* corner_labels[] = {"Sup. izquierda", "Sup. derecha", "Inf. izquierda", "Inf. derecha"};
    if (ImGui::Combo("Ubicación HUD", &corner, corner_labels, 4)) {
        cfg.hud_corner = static_cast<HudCorner>(corner);
    }
    ImGui::SliderFloat("Tamaño HUD", &cfg.hud_scale, 0.6f, 2.5f, "%.2fx");
    ImGui::SliderFloat("Margen X", &cfg.hud_offset_x, 0.0f, 400.0f, "%.0f px");
    ImGui::SliderFloat("Margen Y", &cfg.hud_offset_y, 0.0f, 400.0f, "%.0f px");
    if (ImGui::Button("Restablecer HUD")) {
        cfg.hud_corner = HudCorner::TopRight;
        cfg.hud_scale = 1.0f;
        cfg.hud_offset_x = 0.0f;
        cfg.hud_offset_y = 0.0f;
    }
    ImGui::TextColored(ImVec4(0.62f, 0.62f, 0.68f, 1.0f),
                       "Cambios en vivo. Usa Guardar Configuración para conservarlos.");
}

void MenuSystem::RenderDevelopmentModeMenu() {
    BeginGameWindow("Modo Desarrollo", 800.0f);
    ImGui::Checkbox("Modo Dev", &GetConfig().dev_mode);
    ImGui::Checkbox("Debug Info", &GetConfig().show_debug_info);
    RenderHudControls();

    ImGui::Spacing();
    if (ImGui::Button("Ver Registry", ImVec2(0.0f, 52.0f))) {
        SDL_Log("Registered functions: %d", 30000);
    }
    ImGui::Spacing();
    if (ImGui::Button("Forzar Recompilación", ImVec2(0.0f, 52.0f))) {
        // JIT cache clear
    }
    ImGui::Spacing();

    if (ImGui::Button("Guardar Configuración", ImVec2(0.0f, 52.0f))) {
        GetConfig().Save();
    }
    ImGui::Spacing();
    if (ImGui::Button("Recargar Configuración", ImVec2(0.0f, 52.0f))) {
        GetConfig().Load();
    }
    EndGameWindow();
}

// Reads "MemAvailable" and "MemTotal" kB from /proc/meminfo; returns {total_kb, avail_kb}.
static std::pair<long, long> ReadMemInfo() {
    std::pair<long, long> result = {0, 0};
    std::ifstream f("/proc/meminfo");
    if (!f.is_open()) return result;
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind("MemTotal:", 0) == 0 || line.rfind("MemAvailable:", 0) == 0) {
            long kb = 0;
            if (sscanf(line.c_str(), "%*s %ld", &kb) == 1) {
                if (line.find("MemTotal:") == 0) result.first = kb;
                else result.second = kb;
            }
        }
    }
    return result;
}

void MenuSystem::RenderPadSettings() {
    Config& cfg = GetConfig();
    // Large, high-contrast drawer: 1.6x font and generous spacing so the
    // controls are readable at arm's length on a 2400x1080 phone screen.
    ImGui::SetNextWindowPos(ImVec2(30.0f, 55.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(1000.0f, 970.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.96f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22.0f, 22.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(14.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14.0f, 10.0f));
    if (!ImGui::Begin("Mando virtual", &m_pad_settings_open, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        ImGui::PopStyleVar(3);
        return;
    }
    ImGui::SetWindowFontScale(1.6f);

    ImGui::TextColored(ImVec4(0.35f, 0.85f, 1.0f, 1.0f), "Ajustes del mando — vista previa en vivo");
    ImGui::Checkbox("Usar mando", &cfg.use_gamepad);
    ImGui::Checkbox("Mostrar mando virtual", &cfg.virtual_gamepad_enabled);
    GamepadManager& gp = GetGamepadManager();
    ImGui::Checkbox("Modo edici\u00f3n (arrastrar para reubicar)", &m_pad_edit_mode);
    if (m_pad_edit_mode != gp.IsEditMode()) gp.SetEditMode(m_pad_edit_mode);
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.62f, 0.62f, 0.68f, 1.0f), "Toca un control y arrástralo para moverlo.");
    ImGui::Checkbox("Vibración", &cfg.vibration_enabled);
    ImGui::SliderFloat("Sensibilidad stick", &cfg.gamepad_sensitivity, 0.25f, 3.0f, "%.2fx");
    const char* raw_layouts[] = {"Automático", "Xbox", "PlayStation", "Genérico"};
    ImGui::Combo("Mapeo mando sin perfil", &cfg.raw_joystick_layout, raw_layouts, 4);
    ImGui::Checkbox("Trazas de entrada (debug)", &cfg.debug_input_log);

    ImGui::Separator();
    ImGui::TextUnformatted("Tamaño");
    ImGui::SliderFloat("Botones A/B/X/Y", &cfg.pad.face_scale, 0.6f, 1.8f, "%.2fx");
    ImGui::SliderFloat("Joysticks", &cfg.pad.stick_scale, 0.6f, 1.8f, "%.2fx");
    ImGui::SliderFloat("Cruceta D-pad", &cfg.pad.dpad_scale, 0.6f, 1.8f, "%.2fx");

    ImGui::Separator();
    ImGui::TextUnformatted("Deadzone y viaje del stick");
    ImGui::SliderFloat("Deadzone stick", &cfg.pad.stick_deadzone, 0.0f, 0.5f, "%.2f");
    ImGui::SliderFloat("Viaje stick", &cfg.pad.stick_travel, 0.5f, 1.5f, "%.2fx");

    ImGui::Separator();
    ImGui::TextUnformatted("Auto-hide del mando virtual");
    ImGui::Checkbox("Auto-hide (ocultar sin tocar)", &cfg.virtual_gamepad_auto_hide_enabled);
    float auto_hide_s = cfg.virtual_gamepad_auto_hide_ms / 1000.0f;
    if (ImGui::SliderFloat("Auto-hide (segundos)", &auto_hide_s, 0.0f, 30.0f, "%.1f s"))
        cfg.virtual_gamepad_auto_hide_ms = (int64_t)(auto_hide_s * 1000.0f);
    ImGui::Checkbox("Ocultar con mando físico", &cfg.virtual_gamepad_hide_with_physical);

    ImGui::Separator();
    ImGui::TextUnformatted("Pedales de carreras (GAS/BRK analógicos)");
    ImGui::Checkbox("Pedales verticales analógicos", &cfg.pad.racing_pedals);
    ImGui::SliderFloat("Pedales", &cfg.pad.pedal_scale, 0.6f, 1.8f, "%.2fx");

    ImGui::Separator();
    ImGui::TextUnformatted("Ubicación (desplazamiento en píxeles)");
    ImGui::SliderFloat("Botones X", &cfg.pad.face_x, -500.0f, 500.0f, "%.0f px");
    ImGui::SliderFloat("Botones Y", &cfg.pad.face_y, -500.0f, 500.0f, "%.0f px");
    ImGui::SliderFloat("Stick izq. X", &cfg.pad.stick_left_x, -500.0f, 500.0f, "%.0f px");
    ImGui::SliderFloat("Stick izq. Y", &cfg.pad.stick_left_y, -500.0f, 500.0f, "%.0f px");
    ImGui::SliderFloat("Stick der. X", &cfg.pad.stick_right_x, -500.0f, 500.0f, "%.0f px");
    ImGui::SliderFloat("Stick der. Y", &cfg.pad.stick_right_y, -500.0f, 500.0f, "%.0f px");
    ImGui::SliderFloat("D-pad X", &cfg.pad.dpad_x, -500.0f, 500.0f, "%.0f px");
    ImGui::SliderFloat("D-pad Y", &cfg.pad.dpad_y, -500.0f, 500.0f, "%.0f px");
    if (cfg.pad.racing_pedals) {
        ImGui::SliderFloat("Pedales X", &cfg.pad.pedal_x, -500.0f, 500.0f, "%.0f px");
        ImGui::SliderFloat("Pedales Y", &cfg.pad.pedal_y, -500.0f, 500.0f, "%.0f px");
    }

    ImGui::Separator();
    if (ImGui::Button("Restablecer mando")) {
        cfg.pad = VirtualPadConfig();
        LOGI("Pad layout reset");
    }
    ImGui::SameLine();
    if (ImGui::Button("Guardar")) {
        cfg.Save();
        LOGI("Pad layout saved");
    }
    ImGui::SameLine();
    if (ImGui::Button("Cerrar")) {
        cfg.Save();
        m_pad_settings_open = false;
        LOGI("Pad settings closed");
    }
    ImGui::TextColored(ImVec4(0.62f, 0.62f, 0.68f, 1.0f),
                       "Desliza desde el borde izquierdo hacia la derecha para abrir.");
    ImGui::End();
    ImGui::PopStyleVar(3);
}

void MenuSystem::RenderHUD(float fps) {
    if (fps <= 0.0f) return;

    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    ImFont* font = io.Fonts->Fonts.Size > 0 ? io.Fonts->Fonts[0] : nullptr;
    const Config& cfg = GetConfig();

    // Every dimension derives from one scale so the overlay keeps its
    // proportions no matter where it is anchored or how large it is drawn.
    const float s      = ImClamp(cfg.hud_scale, 0.5f, 3.0f);
    const float margin = 12.0f * s;
    const float pad    = 9.0f * s;
    const float gap    = 4.0f * s;
    const float fsz    = 26.0f * s;   // big FPS number
    const float small  = 12.0f * s;   // frametime / RAM
    const float tiny   = 11.0f * s;   // "FPS" unit
    const float graph_h = 44.0f * s;

    auto text_size = [&](float size, const char* t) -> ImVec2 {
        return font ? font->CalcTextSizeA(size, 9999.0f, -1.0f, t)
                    : ImVec2(strlen(t) * size * 0.6f, size);
    };
    auto draw_text = [&](float size, const ImVec2& at, ImU32 col, const char* t) {
        dl->AddText(font, size, at, col, t);
    };

    // ── Values ────────────────────────────────────────────────────────
    char fps_buf[16], ft_buf[32], mem_buf[64];
    snprintf(fps_buf, sizeof(fps_buf), "%3.0f", fps);
    snprintf(ft_buf, sizeof(ft_buf), "FRAME  %.1f ms", 1000.0f / fps);
    auto [mem_total_kb, mem_avail_kb] = ReadMemInfo();
    if (mem_total_kb > 0) {
        snprintf(mem_buf, sizeof(mem_buf), "RAM %ld / %ld MB",
                 (mem_total_kb - mem_avail_kb) / 1024L, mem_total_kb / 1024L);
    } else {
        mem_buf[0] = '\0';
    }

    const ImVec2 fps_sz = text_size(fsz, fps_buf);
    const ImVec2 ft_sz  = text_size(small, ft_buf);
    const ImVec2 mem_sz = text_size(small, mem_buf);
    const ImVec2 unit_sz = text_size(tiny, "FPS");

    float content_w = ImMax(fps_sz.x + unit_sz.x + 6.0f * s, ImMax(ft_sz.x, mem_sz.x));
    content_w = ImMax(content_w, 120.0f * s);
    const float panel_w = content_w + pad * 2.0f;
    const float panel_h = pad * 2.0f + fps_sz.y + gap + ft_sz.y + gap + graph_h + gap + mem_sz.y;

    // ── Anchor: corner + inward offsets, then clamp inside the display ─
    const ImVec2 display = io.DisplaySize;
    const bool left   = cfg.hud_corner == HudCorner::TopLeft || cfg.hud_corner == HudCorner::BottomLeft;
    const bool top    = cfg.hud_corner == HudCorner::TopLeft || cfg.hud_corner == HudCorner::TopRight;
    float px = left ? margin + cfg.hud_offset_x
                    : display.x - panel_w - margin - cfg.hud_offset_x;
    float py = top  ? margin + cfg.hud_offset_y
                    : display.y - panel_h - margin - cfg.hud_offset_y;
    px = ImClamp(px, 4.0f, ImMax(4.0f, display.x - panel_w - 4.0f));
    py = ImClamp(py, 4.0f, ImMax(4.0f, display.y - panel_h - 4.0f));
    const ImVec2 origin(px, py);

    // ── Panel ─────────────────────────────────────────────────────────
    dl->AddRectFilled(origin, ImVec2(px + panel_w, py + panel_h),
                      IM_COL32(10, 12, 18, 210), 8.0f * s);
    dl->AddRect(origin, ImVec2(px + panel_w, py + panel_h),
                IM_COL32(90, 100, 125, 110), 8.0f * s, 0, 1.0f * s);

    float x = px + pad;
    float y = py + pad;

    // FPS, coloured by threshold; unit sits beside the number, never on top.
    const ImU32 fps_col = fps >= 60.0f ? IM_COL32(80, 235, 90, 255)
                        : fps >= 30.0f ? IM_COL32(245, 215, 70, 255)
                                       : IM_COL32(245, 75, 75, 255);
    draw_text(fsz, ImVec2(x, y), fps_col, fps_buf);
    draw_text(tiny, ImVec2(x + fps_sz.x + 6.0f * s,
                           y + (fps_sz.y - unit_sz.y) * 0.5f),
              IM_COL32(150, 155, 170, 210), "FPS");
    y += fps_sz.y + gap;

    // Frametime readout, on its own row.
    draw_text(small, ImVec2(x, y), IM_COL32(190, 195, 210, 230), ft_buf);
    y += ft_sz.y + gap;

    // ── Rolling frametime graph ───────────────────────────────────────
    const float min_ft = 8.0f, max_ft = 50.0f;
    const float gx = x, gy = y, gw = content_w, gh = graph_h;
    auto ft_to_y = [&](float t) {
        return gy + gh - (ImClamp(t, min_ft, max_ft) - min_ft) / (max_ft - min_ft) * gh;
    };
    dl->AddRectFilled(ImVec2(gx, gy), ImVec2(gx + gw, gy + gh),
                      IM_COL32(24, 26, 34, 190), 3.0f * s);
    // 60 / 30 FPS reference lines.
    dl->AddLine(ImVec2(gx, ft_to_y(16.67f)), ImVec2(gx + gw, ft_to_y(16.67f)),
                IM_COL32(0, 190, 60, 110), 1.0f * s);
    dl->AddLine(ImVec2(gx, ft_to_y(33.33f)), ImVec2(gx + gw, ft_to_y(33.33f)),
                IM_COL32(210, 150, 40, 100), 1.0f * s);

    const float bar_w = ImMax(1.0f, gw / static_cast<float>(kFtBufSize));
    for (int i = 0; i < kFtBufSize; ++i) {
        const int idx = (m_ft_idx + i) & (kFtBufSize - 1);
        const float val = m_ft[idx];
        if (val <= 0.1f) continue;
        const float by = ft_to_y(val);
        const ImU32 col = val <= 16.67f ? IM_COL32(0, 205, 60, 230)
                        : val <= 33.33f ? IM_COL32(220, 185, 40, 225)
                                        : IM_COL32(220, 55, 55, 225);
        dl->AddRectFilled(ImVec2(gx + i * bar_w, by),
                          ImVec2(gx + (i + 1) * bar_w - 1.0f, gy + gh), col, 1.0f);
    }
    dl->AddRect(ImVec2(gx, gy), ImVec2(gx + gw, gy + gh),
                IM_COL32(70, 75, 90, 170), 3.0f * s, 0, 1.0f * s);
    y += gh + gap;

    // RAM on the final row; no longer collides with the graph or its label.
    if (mem_buf[0] != '\0') {
        draw_text(small, ImVec2(x, y), IM_COL32(150, 175, 215, 220), mem_buf);
    }
}

void MenuSystem::RenderVirtualGamepad() {
    if (!GetConfig().virtual_gamepad_enabled) return;
    GamepadManager& gp = GetGamepadManager();
    if (!gp.IsVirtualGamepadVisible() || gp.IsPhysicalConnected()) return;

    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const VirtualPadLayout L = gp.GetLayout();
    const auto state = gp.GetState();
    ImFont* font = io.Fonts->Fonts.Size > 0 ? io.Fonts->Fonts[0] : nullptr;
    const float k = L.face_r / 62.0f;

    // Modo edición de reubicación: leer toques activos y mover el control
    // que esté bajo el dedo mientras se arrastra.
    Config& cfg = GetConfig();
    if (m_pad_edit_mode) {
        auto touches = gp.GetActiveTouches();
        for (auto& t : touches) {
            int idx = t.pointer_id;
            if (idx < 0 || idx >= 8) continue;
            VirtualZone z = gp.HitTestVirtual(t.x, t.y);
            bool movable = (z == VirtualZone::LeftStick || z == VirtualZone::RightStick ||
                            z == VirtualZone::A || z == VirtualZone::B ||
                            z == VirtualZone::X || z == VirtualZone::Y ||
                            z == VirtualZone::DPadUp || z == VirtualZone::DPadDown ||
                            z == VirtualZone::DPadLeft || z == VirtualZone::DPadRight ||
                            z == VirtualZone::LT || z == VirtualZone::RT);
            if (movable && m_edit_touch_active[idx]) {
                float dx = t.x - m_edit_touch_pos[idx].x;
                float dy = t.y - m_edit_touch_pos[idx].y;
                if (std::fabs(dx) > 0.5f || std::fabs(dy) > 0.5f) {
                    switch (z) {
                    case VirtualZone::LeftStick:
                        cfg.pad.stick_left_x += dx; cfg.pad.stick_left_y += dy;
                        break;
                    case VirtualZone::RightStick:
                        cfg.pad.stick_right_x += dx; cfg.pad.stick_right_y += dy;
                        break;
                    case VirtualZone::A: case VirtualZone::B:
                    case VirtualZone::X: case VirtualZone::Y:
                        cfg.pad.face_x += dx; cfg.pad.face_y += dy;
                        break;
                    case VirtualZone::DPadUp: case VirtualZone::DPadDown:
                    case VirtualZone::DPadLeft: case VirtualZone::DPadRight:
                        cfg.pad.dpad_x += dx; cfg.pad.dpad_y += dy;
                        break;
                    case VirtualZone::LT: case VirtualZone::RT:
                        cfg.pad.pedal_x += dx; cfg.pad.pedal_y += dy;
                        break;
                    default: break;
                    }
                    gp.InvalidateLayout();
                }
            }
            m_edit_touch_pos[idx] = ImVec2(t.x, t.y);
            m_edit_touch_active[idx] = true;
        }
        // Marcar como inactivos los toques que ya no están presentes.
        for (auto it = m_edit_touch_active.begin(); it != m_edit_touch_active.end();) {
            bool still_active = false;
            for (auto& t : touches) {
                if (t.pointer_id == it->first) { still_active = true; break; }
            }
            if (!still_active) {
                it = m_edit_touch_active.erase(it);
                m_edit_touch_pos.erase(it->first);
            } else {
                ++it;
            }
        }
    }

    // Xbox-style palette; every control uses the same shared layout as hit-test.
    const ImU32 col_A = IM_COL32(0, 179, 68, 235),   col_Ap = IM_COL32(60, 235, 110, 255);
    const ImU32 col_B = IM_COL32(230, 0, 35, 235),   col_Bp = IM_COL32(255, 55, 80, 255);
    const ImU32 col_X = IM_COL32(0, 90, 230, 235),   col_Xp = IM_COL32(60, 140, 255, 255);
    const ImU32 col_Y = IM_COL32(255, 185, 0, 235),  col_Yp = IM_COL32(255, 215, 60, 255);
    const ImU32 col_dark = IM_COL32(16, 18, 24, 230);
    const ImU32 col_panel = IM_COL32(28, 30, 38, 240);
    const ImU32 col_ring = IM_COL32(115, 120, 138, 255);
    const ImU32 col_text = IM_COL32(240, 242, 248, 255);
    const ImU32 col_dim = IM_COL32(175, 180, 195, 235);
    const ImU32 col_shadow = IM_COL32(0, 0, 0, 115);
    const ImU32 col_green = IM_COL32(0, 179, 68, 255);

    auto P = [](VirtualPadLayout::Point p) { return ImVec2(p.x, p.y); };

    auto text = [&](const char* s, float x, float y, float size, ImU32 col) {
        ImVec2 ts = font ? font->CalcTextSizeA(size, 9999.0f, -1.0f, s)
                         : ImVec2(strlen(s) * size * 0.6f, size);
        dl->AddText(font, size, ImVec2(x - ts.x * 0.5f, y - ts.y * 0.55f), col, s);
    };

    // Rounded Xbox face button with "jewel" look: translucent coloured base,
    // upper gloss highlight, thin metallic rim and white letter.
    auto face_button = [&](VirtualPadLayout::Point c, float r, ImU32 base, ImU32 pressed_col,
                           const char* label, bool pressed) {
        const float rr = pressed ? r * 0.90f : r;
        // Shadow.
        dl->AddCircleFilled(ImVec2(c.x + 3 * k, c.y + 4 * k), rr + 3 * k, col_shadow, 32);
        // Jewel base: coloured translucent disc with a slightly darker rim so it
        // looks like a convex plastic gem.
        dl->AddCircleFilled(ImVec2(c.x, c.y), rr, pressed ? pressed_col : base, 32);
        dl->AddCircleFilled(ImVec2(c.x, c.y), rr * 0.78f,
                            pressed ? IM_COL32(0, 0, 0, 60) : IM_COL32(0, 0, 0, 30), 32);
        // Upper gloss highlight (the "jewel" reflection).
        dl->AddCircleFilled(ImVec2(c.x, c.y - rr * 0.28f), rr * 0.62f,
                            IM_COL32(255, 255, 255, pressed ? 30 : 90), 32);
        // Metallic rim.
        dl->AddCircle(ImVec2(c.x, c.y), rr, IM_COL32(150, 155, 165, 220), 32, 2.0f * k);
        dl->AddCircle(ImVec2(c.x, c.y), rr * 0.92f, IM_COL32(255, 255, 255, 60), 32, 1.0f * k);
        // White letter.
        text(label, c.x, c.y, 36.0f * k, IM_COL32(255, 255, 255, 245));
    };

    // Small rounded button (bumpers, View, Menu).
    auto small_button = [&](VirtualPadLayout::Point c, float w, float h, const char* label,
                            bool pressed, float label_size = 21.0f) {
        ImVec2 a(c.x - w * 0.5f, c.y - h * 0.5f), b(c.x + w * 0.5f, c.y + h * 0.5f);
        dl->AddRectFilled(ImVec2(a.x + 2 * k, a.y + 3 * k), ImVec2(b.x + 2 * k, b.y + 3 * k), col_shadow, 12 * k);
        dl->AddRectFilled(a, b, pressed ? col_green : col_panel, 12 * k);
        dl->AddRectFilled(ImVec2(a.x + 5 * k, a.y + 3 * k), ImVec2(b.x - 5 * k, c.y),
                          IM_COL32(255, 255, 255, pressed ? 35 : 50), 10 * k);
        dl->AddRect(a, b, pressed ? col_green : col_ring, 12 * k, 0, 2.0f * k);
        text(label, c.x, c.y, label_size * k, pressed ? col_text : col_dim);
    };

    // Trigger: rounded bar with a live fill level from the analog value.
    auto trigger = [&](VirtualPadLayout::Point c, float w, float h, const char* label,
                       float fill, bool pressed) {
        ImVec2 a(c.x - w * 0.5f, c.y - h * 0.5f), b(c.x + w * 0.5f, c.y + h * 0.5f);
        dl->AddRectFilled(ImVec2(a.x + 3 * k, a.y + 4 * k), ImVec2(b.x + 3 * k, b.y + 4 * k), col_shadow, 14 * k);
        dl->AddRectFilled(a, b, pressed ? col_green : col_dark, 14 * k);
        if (fill > 0.01f) {
            const float top = b.y - 5 * k - (h - 10 * k) * fill;
            dl->AddRectFilled(ImVec2(a.x + 5 * k, top), ImVec2(b.x - 5 * k, b.y - 5 * k),
                              IM_COL32(0, 179, 68, 200), 10 * k);
        }
        dl->AddRect(a, b, col_ring, 14 * k, 0, 2.0f * k);
        text(label, c.x, c.y, 23.0f * k, col_text);
    };

    // Racing pedal: a tall vertical analog pedal (GAS/BRK) with a live pressure
    // fill rising from the bottom (0%) to the top (100%), a percentage pill
    // above it, and a colour-coded accent (green = gas, red = brake).
    auto racing_pedal = [&](VirtualPadLayout::Point c, float w, float h,
                            const char* role, const char* pct,
                            float fill, ImU32 accent) {
        ImVec2 a(c.x - w * 0.5f, c.y - h * 0.5f), b(c.x + w * 0.5f, c.y + h * 0.5f);
        const float corner = w * 0.22f;
        // Metallic housing.
        dl->AddRectFilled(ImVec2(a.x + 3 * k, a.y + 4 * k), ImVec2(b.x + 3 * k, b.y + 4 * k), col_shadow, corner * k);
        dl->AddRectFilled(a, b, col_dark, corner * k);
        // Live vertical fill: 0% at the bottom, 100% at the top.
        if (fill > 0.01f) {
            const float pad = std::max(4.0f, 5.0f * k);
            const float inner_top = a.y + pad;
            const float inner_bottom = b.y - pad;
            const float fill_top = inner_bottom - (inner_bottom - inner_top) * fill;
            ImU32 fill_col = IM_COL32((accent >> 16) & 255, (accent >> 8) & 255, accent & 255, 215);
            dl->AddRectFilled(ImVec2(a.x + pad, fill_top), ImVec2(b.x - pad, inner_bottom), fill_col, corner * 0.8f * k);
        }
        // Brushed grip treads.
        const int treads = 5;
        for (int t = 1; t <= treads; ++t) {
            const float ty = a.y + h * (float(t) / float(treads + 1));
            dl->AddLine(ImVec2(c.x - w * 0.32f, ty), ImVec2(c.x + w * 0.32f, ty),
                        IM_COL32(148, 163, 184, 90), 2.0f * k);
        }
        // Rim.
        dl->AddRect(a, b, fill > 0.01f ? accent : col_ring, corner * k, 0, 2.0f * k);
        // Percentage pill above the pedal.
        const float pill_h = 22.0f * k;
        const float pill_top = a.y - pill_h - 6.0f * k;
        dl->AddRectFilled(ImVec2(c.x - w * 0.46f, pill_top), ImVec2(c.x + w * 0.46f, pill_top + pill_h),
                          fill > 0.01f ? IM_COL32(7, 13, 20, 235) : IM_COL32(7, 13, 20, 180), pill_h * 0.5f * k);
        dl->AddRect(ImVec2(c.x - w * 0.46f, pill_top), ImVec2(c.x + w * 0.46f, pill_top + pill_h),
                    fill > 0.01f ? accent : col_ring, pill_h * 0.5f * k, 0, 1.5f * k);
        text(pct, c.x, pill_top + pill_h * 0.5f, 22.0f * k, fill > 0.01f ? col_text : col_dim);
        // Role label near the bottom.
        text(role, c.x, b.y - 16.0f * k, 24.0f * k, fill > 0.01f ? col_text : col_dim);
    };

    // D-pad dish: Xbox 360-style round plate with four sunken directions.
    // `pressed_dir` is one of 0..3 (up/down/left/right) or -1 when none.
    auto dpad_dish = [&](float cx, float cy, float r, int pressed_dir) {
        // Base plate: metallic silver disc with a raised outer rim.
        const float plate_r = r * 2.05f;   // same overall span as the old cross
        dl->AddCircleFilled(ImVec2(cx + 2 * k, cy + 3 * k), plate_r + 2 * k, col_shadow, 10 * k);
        dl->AddCircleFilled(ImVec2(cx, cy), plate_r, IM_COL32(170, 175, 185, 235), 40);
        dl->AddCircleFilled(ImVec2(cx, cy), plate_r * 0.82f, IM_COL32(140, 145, 155, 220), 40);
        dl->AddCircle(ImVec2(cx, cy), plate_r, IM_COL32(110, 115, 125, 255), 40, 2.0f * k);
        dl->AddCircle(ImVec2(cx, cy), plate_r * 0.90f, IM_COL32(255, 255, 255, 70), 40, 1.0f * k);
        // Sunken directional arms on the four cardinal points.
        const float arm_r = plate_r * 0.62f;
        const struct { float dx, dy; const char* glyph; } dirs[4] = {
            { 0.0f, -1.0f, "^" },
            { 0.0f,  1.0f, "v" },
            { -1.0f, 0.0f, "<" },
            { 1.0f,  0.0f, ">" },
        };
        for (int i = 0; i < 4; ++i) {
            const bool pressed = (pressed_dir == i);
            const float ax = cx + dirs[i].dx * (plate_r * 0.55f);
            const float ay = cy + dirs[i].dy * (plate_r * 0.55f);
            // Sunken recess.
            dl->AddCircleFilled(ImVec2(ax + 2 * k, ay + 3 * k), arm_r + 2 * k, col_shadow, 16);
            dl->AddCircleFilled(ImVec2(ax, ay), arm_r,
                                pressed ? IM_COL32(0, 179, 68, 235) : IM_COL32(110, 115, 125, 190), 16);
            dl->AddCircleFilled(ImVec2(ax, ay - arm_r * 0.25f), arm_r * 0.55f,
                                IM_COL32(255, 255, 255, pressed ? 40 : 60), 16);
            dl->AddCircle(ImVec2(ax, ay), arm_r,
                          pressed ? IM_COL32(0, 179, 68, 255) : IM_COL32(80, 85, 95, 220),
                          16, 1.5f * k);
            text(dirs[i].glyph, ax, ay, 26.0f * k, pressed ? col_text : IM_COL32(200, 205, 215, 235));
        }
    };

    auto stick = [&](VirtualPadLayout::Point c, float ax, float ay) {
        const ImVec2 cp = P(c);
        const float travel = std::max(0.1f, cfg.pad.stick_travel);
        // Outer metallic ring.
        dl->AddCircleFilled(cp, L.stick_r + 10 * k, col_shadow, 48);
        dl->AddCircleFilled(cp, L.stick_r + 6 * k, IM_COL32(150, 155, 165, 230), 48);
        dl->AddCircle(cp, L.stick_r + 6 * k, IM_COL32(110, 115, 125, 255), 48, 2.0f * k);
        dl->AddCircle(cp, L.stick_r * 0.92f, IM_COL32(255, 255, 255, 60), 48, 1.0f * k);
        // Concave top surface: darker disc in the centre simulates a pressed-in
        // (concave) Xbox 360 thumbstick.
        dl->AddCircleFilled(cp, L.stick_r * 0.72f, IM_COL32(55, 60, 70, 220), 40);
        dl->AddCircleFilled(cp, L.stick_r * 0.55f, IM_COL32(35, 40, 48, 200), 40);
        dl->AddCircle(cp, L.stick_r * 0.72f, IM_COL32(80, 85, 95, 170), 40, 1.5f * k);
        // Live knob offset: ax/ay are already post-deadzone/post-travel in
        // [-1, 1], so ax * stick_r * travel places the knob exactly at the
        // edge of the travel zone when input is full scale.
        ImVec2 knob(c.x + ax * L.stick_r * travel, c.y - ay * L.stick_r * travel);
        dl->AddCircleFilled(ImVec2(knob.x + 2 * k, knob.y + 3 * k), 30 * k, col_shadow, 32);
        dl->AddCircleFilled(knob, 27 * k, IM_COL32(210, 212, 220, 250), 32);
        dl->AddCircleFilled(ImVec2(knob.x - 4 * k, knob.y - 5 * k), 15 * k, IM_COL32(160, 164, 176, 240), 32);
        dl->AddCircle(knob, 27 * k, IM_COL32(120, 124, 138, 220), 32, 2.0f * k);
    };

    // Backing plates lift the controls off bright game frames.
    dl->AddCircleFilled(P(L.left_stick), L.stick_r * 1.35f, IM_COL32(0, 0, 0, 45), 48);
    dl->AddCircleFilled(P(L.right_stick), L.stick_r * 1.35f, IM_COL32(0, 0, 0, 45), 48);
    dl->AddCircleFilled(P(L.dpad), L.dpad_r * 3.0f, IM_COL32(0, 0, 0, 45), 40);
    dl->AddCircleFilled(P(L.face), L.face_r * 3.4f, IM_COL32(0, 0, 0, 45), 40);

    // Triggers / bumpers. In racing mode LT/RT are tall vertical pedals on the
    // right (BRK left of GAS) with a live pressure gauge; otherwise they are
    // the classic horizontal top bars.
    if (L.racing_pedals) {
        // Cache del porcentaje por pedal: evita snprintf cada frame cuando el
        // valor entero no cambió.
        static int last_brk_pct = -1;
        static char brk_pct_buf[8] = {};
        static int last_gas_pct = -1;
        static char gas_pct_buf[8] = {};
        auto fmt_pct = [](int pct_int, int& last, char (&buf)[8]) -> const char* {
            if (pct_int != last) {
                snprintf(buf, sizeof(buf), "%d%%", pct_int);
                last = pct_int;
            }
            return buf;
        };
        const int brk_pct = (int)(state.left_trigger * 100.0f + 0.5f);
        const int gas_pct = (int)(state.right_trigger * 100.0f + 0.5f);
        racing_pedal(L.lt, L.pedal_w, L.pedal_h, "BRK",
                     fmt_pct(brk_pct, last_brk_pct, brk_pct_buf),
                     state.left_trigger, IM_COL32(244, 63, 94, 255));
        racing_pedal(L.rt, L.pedal_w, L.pedal_h, "GAS",
                     fmt_pct(gas_pct, last_gas_pct, gas_pct_buf),
                     state.right_trigger, IM_COL32(34, 197, 94, 255));
    } else {
        trigger(L.lt, L.trigger_w, L.trigger_h, "LT", state.left_trigger, state.left_trigger > 0.5f);
        trigger(L.rt, L.trigger_w, L.trigger_h, "RT", state.right_trigger, state.right_trigger > 0.5f);
    }
    small_button(L.lb, L.bumper_w, L.bumper_h, "LB", state.lb);
    small_button(L.rb, L.bumper_w, L.bumper_h, "RB", state.rb);

    // Xbox Guide and View/Menu cluster.
    dl->AddCircleFilled(P(L.guide), L.guide_r + 8 * k, IM_COL32(0, 179, 68, 75), 40);
    dl->AddCircleFilled(P(L.guide), L.guide_r, state.guide ? col_green : col_dark, 40);
    dl->AddCircle(P(L.guide), L.guide_r, col_green, 40, 3.0f * k);
    const float gs = 11 * k;
    dl->AddLine(ImVec2(L.guide.x - gs, L.guide.y - gs), ImVec2(L.guide.x + gs, L.guide.y + gs), col_green, 4 * k);
    dl->AddLine(ImVec2(L.guide.x - gs, L.guide.y + gs), ImVec2(L.guide.x + gs, L.guide.y - gs), col_green, 4 * k);
    small_button(L.view, L.vm_w, L.vm_h, "VIEW", state.back, 18.0f);
    small_button(L.menu, L.vm_w, L.vm_h, "MENU", state.start, 18.0f);

    // Analog sticks with live knob position.
    stick(L.left_stick, state.left_x, state.left_y);
    stick(L.right_stick, state.right_x, state.right_y);

    // D-pad dish: round plate with four sunken directions.
    const float dr = L.dpad_r;
    const int dpad_pressed =
        (state.dpad_y > 0) ? 0 : (state.dpad_y < 0) ? 1 :
        (state.dpad_x < 0) ? 2 : (state.dpad_x > 0) ? 3 : -1;
    dpad_dish(L.dpad.x, L.dpad.y, dr, dpad_pressed);

    // Face buttons: A bottom (green), B right (red), X left (blue), Y top (yellow).
    const float fg = L.face_r * L.face_gap;
    face_button({L.face.x, L.face.y - fg}, L.face_r, col_Y, col_Yp, "Y", state.y);
    face_button({L.face.x + fg, L.face.y}, L.face_r, col_B, col_Bp, "B", state.b);
    face_button({L.face.x, L.face.y + fg}, L.face_r, col_A, col_Ap, "A", state.a);
    face_button({L.face.x - fg, L.face.y}, L.face_r, col_X, col_Xp, "X", state.x);

    // En modo edición, dibujar puntos de agarre en los controles movibles.
    if (m_pad_edit_mode) {
        const ImU32 col_handle = IM_COL32(0, 200, 255, 230);
        const float hr = 7.0f * k;
        auto handle = [&](VirtualPadLayout::Point p) {
            dl->AddCircleFilled(P(p), hr + 2 * k, IM_COL32(0, 0, 0, 120), 16);
            dl->AddCircleFilled(P(p), hr, col_handle, 16);
            dl->AddCircle(P(p), hr, IM_COL32(255, 255, 255, 180), 16, 1.5f * k);
        };
        handle(L.left_stick);
        handle(L.right_stick);
        handle(L.face);
        handle(L.dpad);
        if (L.racing_pedals) {
            handle(L.lt);
            handle(L.rt);
        } else {
            handle(L.lt);
            handle(L.rt);
        }
    }
}

void MenuSystem::DrawButton(const std::string& label, float width) {
    if (width > 0) {
        ImGui::SetNextItemWidth(width);
    }
    ImGui::Button(label.c_str());
}

MenuSystem& GetMenus() {
    static MenuSystem instance;
    return instance;
}

} // namespace mcla