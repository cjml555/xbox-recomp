// MCLA - Gamepad Manager Header
// Manages physical and virtual gamepad support for Android

#pragma once

#include <android/log.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
#include <cstdint>

#include <rex/input/input_driver.h>
#include <rex/input/input_system.h>
#include <rex/system/xtypes.h>

#include "config.h"

namespace mcla {

using rex::X_RESULT;
using rex::X_STATUS;

enum class GamepadType {
    Unknown,
    Physical,
    Virtual
};

struct GamepadState {
    GamepadType type = GamepadType::Unknown;
    bool connected = false;

    // Analog sticks (-1.0 to 1.0)
    float left_x = 0.0f;
    float left_y = 0.0f;
    float right_x = 0.0f;
    float right_y = 0.0f;

    // Triggers (0.0 to 1.0)
    float left_trigger = 0.0f;
    float right_trigger = 0.0f;

    // D-pad
    int dpad_x = 0;
    int dpad_y = 0;

    // Buttons
    bool a = false;
    bool b = false;
    bool x = false;
    bool y = false;
    bool lb = false;
    bool rb = false;
    bool back = false;
    bool start = false;
    bool guide = false;
    bool lstick = false;
    bool rstick = false;

    // Rumble
    float left_motor = 0.0f;
    float right_motor = 0.0f;
};

// Single source of truth for the virtual pad geometry. Both HitTest() and
// MenuSystem::RenderVirtualGamepad() use this so drawn controls and touch
// zones can never drift apart. Coordinates are surface pixels.
struct VirtualPadLayout {
    struct Point { float x = 0.0f, y = 0.0f; };
    Point left_stick, right_stick, face, dpad, lt, rt, lb, rb, guide, view, menu;

    float stick_r = 96.0f;        // drawn base radius
    float stick_hit_r = 112.0f;   // touch radius
    float face_r = 62.0f;         // face button radius
    float face_gap = 2.1f;        // multiplier of face_r
    float dpad_r = 44.0f;         // arm half-size
    float dpad_gap = 2.05f;       // multiplier of dpad_r
    float dpad_hit_r = 34.0f;
    float trigger_w = 130.0f, trigger_h = 62.0f;
    float bumper_w = 140.0f, bumper_h = 54.0f;
    float guide_r = 34.0f;
    float vm_w = 84.0f, vm_h = 44.0f;

    // Racing pedals: vertical analog GAS (RT) / BRK (LT) on the right side.
    bool racing_pedals = false;
    float pedal_w = 100.0f, pedal_h = 300.0f;   // full pedal box
    float pedal_hit_pad = 1.15f;                // hit-test inflation

    // Build for a given surface size, scaled from the 2400x1080 design and
    // with the user's live size/position overrides applied.
    static VirtualPadLayout Make(int width, int height, const VirtualPadConfig& cfg);
    static VirtualPadLayout Make(int width, int height);
};

// Logical control zones on the virtual gamepad (in surface-pixel space).
enum class VirtualZone {
    None,
    LeftStick,      // top-left drag region -> left analog
    RightStick,     // bottom-right drag region -> right analog
    A, B, X, Y,     // face buttons (diamond, right side)
    LB, RB,         // bumpers
    LT, RT,         // triggers
    Guide,          // Xbox guide button
    View,           // View / Back button
    Menu,           // Menu / Start button
    DPadUp, DPadDown, DPadLeft, DPadRight,
};

// A single active virtual-gamepad touch point (surface-pixel space).
struct VirtualTouch {
    int pointer_id = -1;   // -1 = inactive
    float x = 0.0f;
    float y = 0.0f;
    bool down = false;
    VirtualZone zone = VirtualZone::None;  // zone the pointer currently maps to
    float last_hit_x = 0.0f;  // last x tested by HitTestInternal
    float last_hit_y = 0.0f;  // last y tested by HitTestInternal
};

class GamepadManager {
public:
    GamepadManager();
    ~GamepadManager() = default;

    void Initialize();
    void Shutdown();
    void Update();

    // Accessors — GetState returns an atomic snapshot because the guest input
    // thread reads it while the UI thread writes touches and the game thread
    // calls Update().
    GamepadState GetState() const;
    bool IsPhysicalConnected() const;
    // Called by MclaInputDriver::GetDeviceState with the buttons/triggers the
    // guest actually observed, so a latched press can be released as soon as
    // it has been seen (instead of waiting for a fixed multi-second timeout).
    void NotifyGuestPoll(uint16_t buttons, uint8_t left_trigger, uint8_t right_trigger);

    // Virtual gamepad
    void ToggleVirtualGamepad();
    bool IsVirtualGamepadVisible() const;
    void SetVirtualGamepadVisible(bool visible);

    // Touch input from JNI (surface-pixel coords).
    void FeedTouch(int pointer_id, bool down, float x, float y);
    // Pointer moved while held: update its position (and stick zone) without
    // releasing latch buttons. ACTION_MOVE is not a lift.
    void MoveTouch(int pointer_id, float x, float y);

    // Control geometry (surface pixels) — used by menu to draw + map touches.
    void SetDisplaySize(int w, int h);
    // Devuelve el layout con caché: sólo se reconstruye cuando cambian las
    // dimensiones de pantalla o la configuración del pad, no en cada test de
    // toque. GetLayout() mantiene la firma pública; internamente usa el caché.
    VirtualPadLayout GetLayout() const;
    VirtualPadLayout GetCachedLayout() const;
    // Invalida el caché de layout para forzar su reconstrucción en la próxima
    // consulta (útil tras editar offsets de reubicación).
    void InvalidateLayout() const;
    VirtualZone HitTest(float x, float y) const;
    // Raw hit-test on the virtual pad layout, ignoring both the physical
    // connection and the visibility flag. Used only to decide whether a touch
    // must be swallowed while the pad is inactive (e.g. physical gamepad
    // connected), not to drive the gamepad state.
    VirtualZone HitTestVirtual(float x, float y) const;
    static float GetStickRadius() { return 96.0f; }

    // Edición de reubicación (drag & drop de controles). Cuando está activa,
    // FeedTouch/MoveTouch solo registran la posición del toque (no alimentan
    // el estado del gamepad al juego) y GetActiveTouches() permite leer la
    // posición de los toques activos para mover controles en el menú.
    void SetEditMode(bool enabled);
    bool IsEditMode() const;
    std::vector<VirtualTouch> GetActiveTouches() const;

    // Keyboard mapping to virtual gamepad
    bool IsPressed(SDL_Scancode key) const;

    // Vibration
    void SetVibration(float left, float right);

private:
    // Protects every field read by the guest input thread / UI thread / game
    // thread. Public methods lock around their reads and writes; private
    // helpers ending in Locked assume the lock is already held.
    mutable std::mutex m_mutex;
    GamepadState m_current_state;
    bool m_initialized = false;
    // "The user wants the pad on screen" (set by the menu every frame). Whether
    // it is *actually* drawn is IsVirtualGamepadVisible(), which also checks for
    // a physical pad. Atomic because HitTestInternal() reads it from the input
    // thread while the UI thread rewrites it every frame.
    std::atomic<bool> m_virtual_gamepad_visible{false};
    // True while a physical gamepad owns the state. Used to clear its
    // buttons/triggers when it disappears so they cannot stick to the guest.
    // Cached SDL gamepad handle. SDL_GetGamepadFromID only returns handles for
    // gamepads that were opened with SDL_OpenGamepad, so the manager opens
    // and owns the first connected gamepad itself.
    //
    // m_gamepad is owned by m_sdl_mutex, not by m_mutex: Update() would
    // otherwise hold the state lock while pumping SDL and opening devices,
    // blocking the guest's XInputGetState and the pad drawing.
    SDL_Gamepad* m_gamepad = nullptr;
    // Fallback para joysticks sin mapping SDL (o con nombre en la lista negra
    // de SDL, p. ej. dispositivos uinput): se lee en crudo bajo m_sdl_mutex.
    SDL_Joystick* m_raw_joystick = nullptr;
    mutable std::mutex m_sdl_mutex;

    bool m_physical_active = false;

    std::array<VirtualTouch, 8> m_touches;
    // Button latches stay down after lift only until the guest polls at least
    // once (NotifyGuestPoll), with a hard cap for the case where it never
    // polls. This keeps quick taps visible without sticky controls.
    //
    // The hold is derived from the guest's measured poll period (2-5 Hz in this
    // title = 200-400 ms between samples): a fixed 250 ms was shorter than the
    // gap between two polls, so a short tap could go down and up entirely
    // between two samples and never be observed.
    static constexpr int64_t kPressHoldFloorMs = 300;
    static constexpr int64_t kPressHoldMaxMs = 1200;
    static constexpr int64_t kMaxLatchMs = 3000;
    static constexpr int64_t kReleaseAfterSeenMs = 80;
    static constexpr int64_t kPollRetryMs = 250;
    static constexpr size_t kZoneCount = static_cast<size_t>(VirtualZone::DPadRight) + 1;
    std::array<int64_t, kZoneCount> m_release_at_ms{};
    std::array<int64_t, kZoneCount> m_press_cap_at_ms{};
    std::array<bool, kZoneCount> m_latch_pending{};
    std::array<bool, kZoneCount> m_press_seen{};
    std::array<bool, kZoneCount> m_zone_pressed{};
    // Period between guest polls, measured in NotifyGuestPoll (m_mutex).
    int64_t m_guest_poll_ms = 0;
    int64_t m_last_poll_ms = 0;
    // How long a lifted button must stay latched. Caller holds m_mutex.
    int64_t PressHoldMs() const;
    static int64_t NowMs();

    std::atomic<int> m_display_width{0};
    std::atomic<int> m_display_height{0};

    // Caché del layout del pad virtual. Invalidado (m_layout_dirty) cuando
    // cambian las dimensiones de pantalla o la configuración del pad, para no
    // reconstruir VirtualPadLayout::Make() en cada test de toque.
    mutable VirtualPadLayout m_layout{};
    mutable bool m_layout_dirty = true;
    mutable int m_layout_w = 0, m_layout_h = 0;
    // Snapshot de los campos de config que afectan al layout, para detectar
    // cambios sin tener que comparar todo el objeto Config.
    mutable bool m_layout_racing_pedals = false;
    mutable float m_layout_pedal_scale = 0.0f;
    mutable float m_layout_face_scale = 0.0f;
    mutable float m_layout_stick_scale = 0.0f;
    mutable float m_layout_dpad_scale = 0.0f;

    // Modo edición de reubicación (drag & drop de controles del pad).
    bool m_edit_mode = false;

    // Auto-hide del mando virtual: se oculta tras X ms sin interacción táctil.
    int64_t m_last_touch_ms = 0;        // 0 = nunca hubo interacción táctil
    int64_t m_auto_hide_ms = 6500;      // leído del config en cada Update()
    bool m_auto_hide_enabled = true;

    void UpdatePhysicalState(SDL_Gamepad* gamepad, GamepadState& state);
    void UpdateVirtualState();
    void FlushExpiredReleases();
    void ClearState();
    void ClearButtons();
    // Drops every latched button/trigger/D-pad direction now (optionally emitting
    // the matching VK_PAD key-up), without touching the analog sticks. Caller
    // holds m_mutex.
    void ReleaseAllButtonsLocked(bool emit_keyup);
    // Sets the "wanted visible" flag; caller holds m_mutex. Also clears latched
    // touches/buttons when hiding so nothing stays stuck.
    void SetVirtualGamepadVisibleLocked(bool visible);
    void QueueReleaseLocked(VirtualZone z);
    // Arms a latch for a fresh press on a button zone (cancels any pending
    // auto-release of the same zone). Caller holds m_mutex.
    void PressZoneLocked(VirtualZone z);
    bool SetZoneButtonLocked(VirtualZone z, bool on);
    // Physical-pad-aware visibility; caller holds m_mutex (the public getter is
    // just this plus the lock).
    bool IsVirtualGamepadVisibleLocked() const {
        return m_virtual_gamepad_visible.load() &&
               m_current_state.type != GamepadType::Physical;
    }
    VirtualZone HitTestInternal(float sx, float sy) const;

 public:
    struct PendingKey { uint16_t vk; bool down; };
    void QueueKey(VirtualZone zone, bool down);
    bool PopKey(PendingKey& out);

 private:
    // Separate mutex so QueueKey/PopKey can be called from inside FeedTouch
    // (which already holds m_mutex) without deadlocking.
    std::mutex m_key_mutex;
    std::deque<PendingKey> m_pending_keys;
};

GamepadManager& GetGamepadManager();

// Bridges the mcla virtual/physical gamepad state into the rexglue InputSystem
// that feeds XInputGetState on the guest. The default rexglue SDL input driver
// requires a real window (SDL_INIT_GAMEPAD) which is absent on Android, so we
// register our own driver that reads GetGamepadManager().GetState() directly.
class MclaInputDriver final : public rex::input::InputDriver {
 public:
  MclaInputDriver() : InputDriver(nullptr, 0) {}
  ~MclaInputDriver() override = default;

  rex::X_STATUS Setup() override { return X_STATUS_SUCCESS; }

  void EnumerateDevices(std::vector<rex::input::DeviceInfo>& out) override {
    rex::input::DeviceInfo info;
    info.id = kMclaDevice;
    info.name = "MCLA Virtual Gamepad";
    info.synthetic = false;
    out.push_back(info);
  }

  rex::X_RESULT GetDeviceCapabilities(
      rex::input::DeviceId id, uint32_t flags,
      rex::input::X_INPUT_CAPABILITIES* out_caps) override {
    if (id != kMclaDevice) return X_ERROR_DEVICE_NOT_CONNECTED;
    if (out_caps) {
      std::memset(out_caps, 0, sizeof(*out_caps));
      out_caps->type = 0x01;      // XINPUT_DEVTYPE_GAMEPAD
      out_caps->sub_type = 0x01;  // XINPUT_DEVSUBTYPE_GAMEPAD
      out_caps->flags = 0;
      out_caps->gamepad.buttons = 0xFFFF;
      out_caps->gamepad.left_trigger = 0xFF;
      out_caps->gamepad.right_trigger = 0xFF;
      out_caps->gamepad.thumb_lx = static_cast<int16_t>(0x7FFF);
      out_caps->gamepad.thumb_ly = static_cast<int16_t>(0x7FFF);
      out_caps->gamepad.thumb_rx = static_cast<int16_t>(0x7FFF);
      out_caps->gamepad.thumb_ry = static_cast<int16_t>(0x7FFF);
      out_caps->vibration.left_motor_speed = 0xFFFF;
      out_caps->vibration.right_motor_speed = 0xFFFF;
    }
    return X_ERROR_SUCCESS;
  }

  rex::X_RESULT GetDeviceState(rex::input::DeviceId id,
                                      rex::input::X_INPUT_STATE* out_state) override {
    if (id != kMclaDevice) return X_ERROR_DEVICE_NOT_CONNECTED;
    if (!out_state) return X_ERROR_SUCCESS;
    std::memset(out_state, 0, sizeof(*out_state));
    if (!GetConfig().use_gamepad) return X_ERROR_SUCCESS;

    static std::atomic<uint32_t> packet{1};
    const auto s = GetGamepadManager().GetState();
    const float sens = std::clamp(GetConfig().gamepad_sensitivity, 0.25f, 3.0f);

    static std::atomic<uint32_t> polls{0};
    static std::atomic<uint16_t> last_buttons{0xFFFF};
    const uint32_t poll_no = polls.fetch_add(1, std::memory_order_relaxed) + 1;
    const bool trace = GetConfig().debug_input_log;
    if (trace && (poll_no % 5 == 0 || poll_no <= 3))
      __android_log_print(ANDROID_LOG_INFO, "MCLA_GPAD",
                          "GetDeviceState #%u id=%llu s.a=%d", poll_no,
                          (unsigned long long)id, s.a ? 1 : 0);

    uint16_t buttons = 0;
    if (s.a)       buttons |= rex::input::X_INPUT_GAMEPAD_A;
    if (s.b)       buttons |= rex::input::X_INPUT_GAMEPAD_B;
    if (s.x)       buttons |= rex::input::X_INPUT_GAMEPAD_X;
    if (s.y)       buttons |= rex::input::X_INPUT_GAMEPAD_Y;
    if (s.lb)      buttons |= rex::input::X_INPUT_GAMEPAD_LEFT_SHOULDER;
    if (s.rb)      buttons |= rex::input::X_INPUT_GAMEPAD_RIGHT_SHOULDER;
    if (s.back)    buttons |= rex::input::X_INPUT_GAMEPAD_BACK;
    if (s.start)   buttons |= rex::input::X_INPUT_GAMEPAD_START;
    if (s.guide)   buttons |= rex::input::X_INPUT_GAMEPAD_GUIDE;
    if (s.lstick)  buttons |= rex::input::X_INPUT_GAMEPAD_LEFT_THUMB;
    if (s.rstick)  buttons |= rex::input::X_INPUT_GAMEPAD_RIGHT_THUMB;
    if (s.dpad_y > 0)  buttons |= rex::input::X_INPUT_GAMEPAD_DPAD_UP;
    if (s.dpad_y < 0)  buttons |= rex::input::X_INPUT_GAMEPAD_DPAD_DOWN;
    if (s.dpad_x < 0)  buttons |= rex::input::X_INPUT_GAMEPAD_DPAD_LEFT;
    if (s.dpad_x > 0)  buttons |= rex::input::X_INPUT_GAMEPAD_DPAD_RIGHT;

    out_state->gamepad.buttons = buttons;
    uint16_t prev_buttons = last_buttons.exchange(buttons, std::memory_order_relaxed);
    if (trace && buttons != prev_buttons) {
      __android_log_print(ANDROID_LOG_INFO, "MCLA_GPAD",
                          "BTN_CHANGE buttons=0x%04X", buttons);
    }
    out_state->gamepad.left_trigger =
        static_cast<uint8_t>(s.left_trigger * 255.0f);
    out_state->gamepad.right_trigger =
        static_cast<uint8_t>(s.right_trigger * 255.0f);
    out_state->gamepad.thumb_lx =
        static_cast<int16_t>(std::clamp(s.left_x * sens, -1.0f, 1.0f) * 32767.0f);
    out_state->gamepad.thumb_ly =
        static_cast<int16_t>(std::clamp(-s.left_y * sens, -1.0f, 1.0f) * 32767.0f);
    out_state->gamepad.thumb_rx =
        static_cast<int16_t>(std::clamp(s.right_x * sens, -1.0f, 1.0f) * 32767.0f);
    out_state->gamepad.thumb_ry =
        static_cast<int16_t>(std::clamp(-s.right_y * sens, -1.0f, 1.0f) * 32767.0f);
    // XInput changes packet_number only when the reported state changes; the
    // guest uses that to decide "there is new input". Bumping it on every poll
    // made a single 600 ms press look like fresh input on each of the guest's
    // 2-5 Hz samples, so it could act on the same press several times.
    uint64_t state_hash = 1469598103934665603ull;
    const auto mix = [&state_hash](uint64_t v) {
      state_hash = (state_hash ^ v) * 1099511628211ull;
    };
    mix(buttons);
    mix(out_state->gamepad.left_trigger);
    mix(out_state->gamepad.right_trigger);
    mix(static_cast<uint16_t>(out_state->gamepad.thumb_lx));
    mix(static_cast<uint16_t>(out_state->gamepad.thumb_ly));
    mix(static_cast<uint16_t>(out_state->gamepad.thumb_rx));
    mix(static_cast<uint16_t>(out_state->gamepad.thumb_ry));
    static std::atomic<uint64_t> last_state_hash{0};
    if (last_state_hash.exchange(state_hash, std::memory_order_relaxed) != state_hash) {
      packet.fetch_add(1, std::memory_order_relaxed);
    }
    out_state->packet_number = packet.load(std::memory_order_relaxed);
    GetGamepadManager().NotifyGuestPoll(out_state->gamepad.buttons,
                                        out_state->gamepad.left_trigger,
                                        out_state->gamepad.right_trigger);
    return X_ERROR_SUCCESS;
  }

  rex::X_RESULT SetDeviceVibration(rex::input::DeviceId id,
                                          rex::input::X_INPUT_VIBRATION* vibration) override {
    if (id != kMclaDevice) return X_ERROR_DEVICE_NOT_CONNECTED;
    if (vibration) {
      GetGamepadManager().SetVibration(
          static_cast<float>(vibration->left_motor_speed) / 65535.0f,
          static_cast<float>(vibration->right_motor_speed) / 65535.0f);
    }
    return X_ERROR_SUCCESS;
  }

  rex::X_RESULT GetDeviceKeystroke(rex::input::DeviceId id, uint32_t flags,
                                          rex::input::X_INPUT_KEYSTROKE* out_keystroke) override {
    if (id != kMclaDevice) return X_ERROR_DEVICE_NOT_CONNECTED;
    if (!out_keystroke) return X_ERROR_BAD_ARGUMENTS;
    GamepadManager::PendingKey key;
    if (!GetConfig().use_gamepad) {
        // Drain queued keystrokes so re-enabling the pad does not replay them.
        while (GetGamepadManager().PopKey(key)) {}
        return X_ERROR_EMPTY;
    }
    if (!GetGamepadManager().PopKey(key)) return X_ERROR_EMPTY;
    out_keystroke->virtual_key = key.vk;
    out_keystroke->unicode = 0;
    out_keystroke->flags = key.down ? rex::input::X_INPUT_KEYSTROKE_KEYDOWN
                                    : rex::input::X_INPUT_KEYSTROKE_KEYUP;
    out_keystroke->user_index = 0;
    out_keystroke->hid_code = 0;
    if (GetConfig().debug_input_log) {
      __android_log_print(ANDROID_LOG_INFO, "MCLA_GPAD",
                          "KEYSTROKE vk=0x%04X down=%d", key.vk, key.down ? 1 : 0);
    }
    return X_ERROR_SUCCESS;
  }

 private:
  static constexpr rex::input::DeviceId kMclaDevice =
      static_cast<rex::input::DeviceId>(0x4D434C41);  // "MCLA"
};

// Register the MCLA input driver into the given rexglue InputSystem.
void RegisterMclaInputDriver(rex::input::InputSystem* system);

} // namespace mcla