// MCLA - Gamepad Manager Implementation
#include "gamepad_manager.h"
#include "config.h"
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_joystick.h>
#include <android/log.h>
#include <algorithm>
#include <cmath>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "MCLA_GPAD", __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, "MCLA_GPAD", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "MCLA_GPAD", __VA_ARGS__)

namespace mcla {

namespace {

// High-frequency input diagnostics are opt-in (config.json: debug_input_log),
// so gameplay logcat stays readable without losing the traces when debugging
// a pad or the guest's slow input polling.
bool InputTrace() { return GetConfig().debug_input_log; }

constexpr float kStickDeadzone = 0.15f;
constexpr float kVirtualStickDeadzone = 0.08f;
constexpr float kTriggerDeadzone = 0.05f;

// Radial deadzone with linear rescaling: small stick drift becomes exactly 0
// while full deflection still reaches 1.0.
void ApplyStickDeadzone(float& x, float& y, float dz) {
    const float mag = std::hypot(x, y);
    if (mag <= dz) {
        x = 0.0f;
        y = 0.0f;
    } else {
        const float scale = (mag - dz) / (mag * (1.0f - dz));
        x *= scale;
        y *= scale;
    }
}

float ApplyTriggerDeadzone(float v, float dz) {
    return v <= dz ? 0.0f : (v - dz) / (1.0f - dz);
}

}  // namespace

GamepadManager::GamepadManager() {
    m_current_state.type = GamepadType::Virtual;
    m_virtual_gamepad_visible = true;
    SetDisplaySize(1, 1);
}

void GamepadManager::Initialize() {
    if (m_initialized) return;
    SDL_Log("GamepadManager initialized");
    m_initialized = true;
}

void GamepadManager::Shutdown() {
    std::lock_guard<std::mutex> lk(m_mutex);
    if (m_gamepad) {
        SDL_CloseGamepad(m_gamepad);
        m_gamepad = nullptr;
    }
    SDL_Log("GamepadManager shutdown");
    m_initialized = false;
}

void GamepadManager::SetDisplaySize(int w, int h) {
    m_display_width.store(w > 0 ? w : 2400, std::memory_order_relaxed);
    m_display_height.store(h > 0 ? h : 1080, std::memory_order_relaxed);
}

GamepadState GamepadManager::GetState() const {
    std::lock_guard<std::mutex> lk(m_mutex);
    return m_current_state;
}

bool GamepadManager::IsPhysicalConnected() const {
    std::lock_guard<std::mutex> lk(m_mutex);
    return m_current_state.type == GamepadType::Physical;
}

bool GamepadManager::IsVirtualGamepadVisible() const {
    std::lock_guard<std::mutex> lk(m_mutex);
    return m_virtual_gamepad_visible;
}

void GamepadManager::SetVirtualGamepadVisible(bool visible) {
    std::lock_guard<std::mutex> lk(m_mutex);
    m_virtual_gamepad_visible = visible;
}

void GamepadManager::ToggleVirtualGamepad() {
    std::lock_guard<std::mutex> lk(m_mutex);
    m_virtual_gamepad_visible = !m_virtual_gamepad_visible;
    LOGI("Virtual gamepad %s", m_virtual_gamepad_visible ? "VISIBLE" : "hidden");
}

static SDL_Gamepad* FindFirstGamepad(int* joystick_count, int* gamepad_count,
                                      SDL_Gamepad** owned) {
    if (joystick_count) {
        SDL_JoystickID* joysticks = SDL_GetJoysticks(joystick_count);
        SDL_free(joysticks);
    }
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (!ids) return nullptr;

    // Drop the cached controller if it was unplugged. SDL_GetGamepadFromID
    // only returns a pointer for already-open gamepads, so open the first
    // available one here; otherwise the manager would see gamepads=1 but
    // still have no handle and fall back to the virtual pad.
    if (*owned) {
        bool still_connected = false;
        for (int i = 0; i < count; ++i) {
            if (SDL_GetGamepadFromID(ids[i]) == *owned) {
                still_connected = true;
                break;
            }
        }
        if (!still_connected) {
            SDL_CloseGamepad(*owned);
            *owned = nullptr;
        }
    }

    if (InputTrace()) {
        static int find_dbg = 0;
        if ((++find_dbg % 300) == 0) {
            LOGI("GamepadManager: find dbg count=%d owned=%p ids=%p", count, (void*)*owned, (void*)ids);
        }
    }

    SDL_Gamepad* found = *owned;
    for (int i = 0; i < count && !found; ++i) {
        found = SDL_GetGamepadFromID(ids[i]);
        if (!found) found = SDL_OpenGamepad(ids[i]);
    }
    if (found) {
        if (found != *owned) {
            if (*owned) SDL_CloseGamepad(*owned);
            *owned = found;
            const char* mapping = SDL_GetGamepadMapping(found);
            LOGI("GamepadManager: opened gamepad name=%s mapping=%s",
                 SDL_GetGamepadName(found), mapping ? mapping : "(none)");
        }
    }
    SDL_free(ids);
    if (gamepad_count) *gamepad_count = count;
    return found;
}

void GamepadManager::Update() {
    std::lock_guard<std::mutex> lk(m_mutex);
    // SDL3 only refreshes the gamepad/joystick state when events are pumped
    // or the joysticks are updated. The app's loop may not call SDL_PollEvent
    // every frame, so force the update here: without it the gamepad stays at
    // zero even though /dev/uinput events are arriving (verified with the
    // uinput harness reader: RDEV: type=1 code=188 val=1).
    // Pump the SDL event loop so the gamepad/joystick state is refreshed
    // before we read it. SDL_UpdateJoysticks alone doesn't update the gamepad
    // state (this is why phys dbg stayed A=0 while the menu saw the event).
    SDL_PumpEvents();
    SDL_UpdateJoysticks();
    ClearState();
    FlushExpiredReleases();
    static int ucount = 0;
    ++ucount;

    int joystick_count = 0;
    int gamepad_count = 0;
    SDL_Gamepad* gp = FindFirstGamepad(&joystick_count, &gamepad_count, &m_gamepad);

    if (gp) {
        if (!m_physical_active) {
            LOGI("GamepadManager: physical gamepad detected (joysticks=%d gamepads=%d)",
                 joystick_count, gamepad_count);
        }
        UpdatePhysicalState(gp, m_current_state);
        m_current_state.type = GamepadType::Physical;
        m_current_state.connected = true;
        m_physical_active = true;
    } else {
        if (m_physical_active) {
            ClearButtons();
            m_physical_active = false;
            LOGI("GamepadManager: physical gamepad disconnected");
        }
        if (joystick_count > 0) {
            // SDL sees a joystick but has no gamepad mapping for it. Do NOT
            // mark the state Physical with zeroed buttons: that both makes the
            // overlay dead (input routing treats touches as physical) and hides
            // the only working controller. Keep the virtual pad active.
            static int unmapped_dbg = 0;
            if (unmapped_dbg < 3) {
                ++unmapped_dbg;
                LOGW("GamepadManager: unmapped joystick (joysticks=%d gamepads=%d); virtual pad stays active",
                     joystick_count, gamepad_count);
            }
        }
        m_current_state.type = GamepadType::Virtual;
        if (m_virtual_gamepad_visible) UpdateVirtualState();
        m_current_state.connected = true;
    }

    if (InputTrace() && ucount % 30 == 0) {
        __android_log_print(ANDROID_LOG_INFO, "MCLA_UPDATE",
            "Update #%d type=%d joysticks=%d gamepads=%d physical=%d visible=%d",
            ucount, static_cast<int>(m_current_state.type),
            joystick_count, gamepad_count, m_physical_active,
            m_virtual_gamepad_visible);
    }
}

static bool IsLatchZone(VirtualZone z);
static bool SetZoneButton(GamepadState& s, VirtualZone z, bool on);

int64_t GamepadManager::NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

void GamepadManager::FlushExpiredReleases() {
    const int64_t now = NowMs();
    for (size_t i = 0; i < kZoneCount; ++i) {
        int64_t& deadline = m_release_at_ms[i];
        if (!deadline || now < deadline) continue;
        // Keep the button latched while the guest has not yet observed the
        // press, up to the absolute cap from the moment it went down.
        if (m_latch_pending[i] && !m_press_seen[i] && now < m_press_cap_at_ms[i]) {
            deadline = std::min(m_press_cap_at_ms[i], now + kPollRetryMs);
            continue;
        }
        bool still_held = false;
        for (const auto& t : m_touches) {
            if (t.down && static_cast<size_t>(t.zone) == i) {
                still_held = true;
                break;
            }
        }
        if (!still_held) {
            SetZoneButtonLocked(static_cast<VirtualZone>(i), false);
        }
        deadline = 0;
        m_latch_pending[i] = false;
        m_press_seen[i] = false;
        m_press_cap_at_ms[i] = 0;
    }
}

void GamepadManager::QueueReleaseLocked(VirtualZone z) {
    if (z == VirtualZone::None) return;
    if (!IsLatchZone(z)) {
        SetZoneButtonLocked(z, false);
        return;
    }
    QueueKey(z, false);
    const size_t idx = static_cast<size_t>(z);
    const int64_t now = NowMs();
    m_latch_pending[idx] = true;
    // Hold at least kMinPressMs so a short tap is not lost between polls;
    // NotifyGuestPoll shortens this as soon as the guest sees the press.
    m_release_at_ms[idx] = std::max(m_release_at_ms[idx], now + kMinPressMs);
    if (m_press_cap_at_ms[idx] == 0)
        m_press_cap_at_ms[idx] = now + kMaxLatchMs;
}

void GamepadManager::NotifyGuestPoll(uint16_t buttons, uint8_t left_trigger,
                                     uint8_t right_trigger) {
    std::lock_guard<std::mutex> lk(m_mutex);
    const int64_t now = NowMs();
    for (size_t i = 0; i < kZoneCount; ++i) {
        if (!m_latch_pending[i] || !m_release_at_ms[i]) continue;
        bool seen = false;
        switch (static_cast<VirtualZone>(i)) {
        case VirtualZone::A:         seen = (buttons & rex::input::X_INPUT_GAMEPAD_A) != 0; break;
        case VirtualZone::B:         seen = (buttons & rex::input::X_INPUT_GAMEPAD_B) != 0; break;
        case VirtualZone::X:         seen = (buttons & rex::input::X_INPUT_GAMEPAD_X) != 0; break;
        case VirtualZone::Y:         seen = (buttons & rex::input::X_INPUT_GAMEPAD_Y) != 0; break;
        case VirtualZone::LB:        seen = (buttons & rex::input::X_INPUT_GAMEPAD_LEFT_SHOULDER) != 0; break;
        case VirtualZone::RB:        seen = (buttons & rex::input::X_INPUT_GAMEPAD_RIGHT_SHOULDER) != 0; break;
        case VirtualZone::View:      seen = (buttons & rex::input::X_INPUT_GAMEPAD_BACK) != 0; break;
        case VirtualZone::Menu:      seen = (buttons & rex::input::X_INPUT_GAMEPAD_START) != 0; break;
        case VirtualZone::Guide:     seen = (buttons & rex::input::X_INPUT_GAMEPAD_GUIDE) != 0; break;
        case VirtualZone::DPadUp:    seen = (buttons & rex::input::X_INPUT_GAMEPAD_DPAD_UP) != 0; break;
        case VirtualZone::DPadDown:  seen = (buttons & rex::input::X_INPUT_GAMEPAD_DPAD_DOWN) != 0; break;
        case VirtualZone::DPadLeft:  seen = (buttons & rex::input::X_INPUT_GAMEPAD_DPAD_LEFT) != 0; break;
        case VirtualZone::DPadRight: seen = (buttons & rex::input::X_INPUT_GAMEPAD_DPAD_RIGHT) != 0; break;
        case VirtualZone::LT:        seen = left_trigger >= 128; break;
        case VirtualZone::RT:        seen = right_trigger >= 128; break;
        default: break;
        }
        if (seen) {
            m_press_seen[i] = true;
            const int64_t shortly = now + kReleaseAfterSeenMs;
            if (shortly < m_release_at_ms[i]) m_release_at_ms[i] = shortly;
        }
    }
}

void GamepadManager::ClearState() {
    // Only clear the per-frame recomputed analog/directional inputs. Button
    // states are latched persistently by FeedTouch so the guest always sees a
    // stable press even though Update() runs ~30 Hz while the guest polls at
    // kHz rates. Clearing buttons here was the bug: they flickered on/off.
    m_current_state.left_x = 0.0f;
    m_current_state.left_y = 0.0f;
    m_current_state.right_x = 0.0f;
    m_current_state.right_y = 0.0f;
    m_current_state.left_trigger = 0.0f;
    m_current_state.right_trigger = 0.0f;
    // dpad_x/dpad_y are latched by SetZoneButton like the buttons; clearing
    // them here wiped the D-pad state right after every press.
    m_current_state.type = GamepadType::Unknown;
    m_current_state.connected = false;
}

void GamepadManager::ClearButtons() {
    m_current_state.a = false;
    m_current_state.b = false;
    m_current_state.x = false;
    m_current_state.y = false;
    m_current_state.lb = false;
    m_current_state.rb = false;
    m_current_state.back = false;
    m_current_state.start = false;
    m_current_state.guide = false;
    m_current_state.lstick = false;
    m_current_state.rstick = false;
    m_current_state.left_trigger = 0.0f;
    m_current_state.right_trigger = 0.0f;
    m_current_state.left_motor = 0.0f;
    m_current_state.right_motor = 0.0f;
    m_release_at_ms.fill(0);
    m_press_cap_at_ms.fill(0);
    m_latch_pending.fill(false);
    m_press_seen.fill(false);
    m_zone_pressed.fill(false);
}

static bool IsLatchZone(VirtualZone z) {
    // A..Menu plus the D-pad arms: every button/direction latches until the
    // pointer lifts, then stays down for kMinPressMs (the guest polls at only a
    // few Hz, so a plain 300 ms tap on a non-latched D-pad could be missed).
    return z >= VirtualZone::A && z <= VirtualZone::DPadRight;
}

// Map a virtual zone to its persistent button flag and set it on/off. Returns
// true if the zone is a latching button (so callers know a touch "owns" it).
static bool SetZoneButton(GamepadState& s, VirtualZone z, bool on) {
    switch (z) {
    case VirtualZone::A:       s.a = on; return true;
    case VirtualZone::B:       s.b = on; return true;
    case VirtualZone::X:       s.x = on; return true;
    case VirtualZone::Y:       s.y = on; return true;
    case VirtualZone::LB:      s.lb = on; return true;
    case VirtualZone::RB:      s.rb = on; return true;
    case VirtualZone::Guide:   s.guide = on; return true;
    case VirtualZone::View:    s.back = on; return true;
    case VirtualZone::Menu:    s.start = on; return true;
    case VirtualZone::DPadUp:    s.dpad_y = on ?  1 : 0; return true;
    case VirtualZone::DPadDown:  s.dpad_y = on ? -1 : 0; return true;
    case VirtualZone::DPadLeft:  s.dpad_x = on ? -1 : 0; return true;
    case VirtualZone::DPadRight: s.dpad_x = on ?  1 : 0; return true;
    case VirtualZone::LT:      s.left_trigger  = on ? 1.0f : 0.0f; return true;
    case VirtualZone::RT:      s.right_trigger = on ? 1.0f : 0.0f; return true;
    default: return false;
    }
}

bool GamepadManager::SetZoneButtonLocked(VirtualZone z, bool on) {
    if (!IsLatchZone(z)) return SetZoneButton(m_current_state, z, on);
    const size_t idx = static_cast<size_t>(z);
    m_zone_pressed[idx] = on;
    // D-pad arms on the same axis share one X_INPUT bit; derive the axis from
    // both directions so releasing one never clears the other while it is held.
    if (z == VirtualZone::DPadUp || z == VirtualZone::DPadDown) {
        m_current_state.dpad_y =
            (m_zone_pressed[static_cast<size_t>(VirtualZone::DPadUp)] ? 1 : 0) -
            (m_zone_pressed[static_cast<size_t>(VirtualZone::DPadDown)] ? 1 : 0);
        return true;
    }
    if (z == VirtualZone::DPadLeft || z == VirtualZone::DPadRight) {
        m_current_state.dpad_x =
            (m_zone_pressed[static_cast<size_t>(VirtualZone::DPadRight)] ? 1 : 0) -
            (m_zone_pressed[static_cast<size_t>(VirtualZone::DPadLeft)] ? 1 : 0);
        return true;
    }
    return SetZoneButton(m_current_state, z, on);
}

void GamepadManager::FeedTouch(int pointer_id, bool down, float x, float y) {
    std::lock_guard<std::mutex> lk(m_mutex);
    if (!GetConfig().virtual_gamepad_enabled || !m_virtual_gamepad_visible ||
        m_current_state.type == GamepadType::Physical) {
        // Pad disabled or a physical controller owns the state: never feed
        // touches into hidden zones, and release anything this pointer latched
        // before the pad went away.
        for (auto& t : m_touches) {
            if (t.pointer_id == pointer_id) {
                QueueReleaseLocked(t.zone);
                t = VirtualTouch{};
                t.pointer_id = -1;
                break;
            }
        }
        return;
    }
    if (InputTrace()) {
        __android_log_print(ANDROID_LOG_INFO, "MCLA_TOUCH", "feed id=%d down=%d x=%.0f y=%.0f",
                            pointer_id, down ? 1 : 0, x, y);
    }
    int slot = -1;
    for (int i = 0; i < (int)m_touches.size(); ++i) {
        if (m_touches[i].pointer_id == pointer_id) { slot = i; break; }
    }
    if (slot < 0) {
        for (int i = 0; i < (int)m_touches.size(); ++i) {
            if (m_touches[i].pointer_id == -1) { slot = i; break; }
        }
    }
    if (slot < 0) {
        slot = 0;
        m_touches[slot].pointer_id = -1;
    }
    VirtualTouch& t = m_touches[slot];

    if (down) {
        // Release any button this slot previously owned, in case it moved.
        QueueReleaseLocked(t.zone);
        t.pointer_id = pointer_id;
        t.x = x;
        t.y = y;
        t.down = true;
        VirtualZone z = HitTestInternal(x, y);
        t.zone = z;
        if (IsLatchZone(z)) {
            const size_t idx = static_cast<size_t>(z);
            const int64_t now = NowMs();
            m_release_at_ms[idx] = 0;  // cancel a pending auto-release
            m_latch_pending[idx] = false;
            m_press_seen[idx] = false;
            m_press_cap_at_ms[idx] = now + kMaxLatchMs;
        }
        if (InputTrace() && z != VirtualZone::None &&
            z != VirtualZone::LeftStick && z != VirtualZone::RightStick)
            __android_log_print(ANDROID_LOG_INFO, "MCLA_TOUCH",
                                "down zone=%d t=(%.0f,%.0f)", (int)z, x, y);
        // Latch the button immediately — persists until this pointer lifts and
        // the guest observes it (or the cap expires).
        SetZoneButtonLocked(z, true);
        QueueKey(z, true);
    } else {
        QueueReleaseLocked(t.zone);
        t.pointer_id = -1;
        t.x = 0.f; t.y = 0.f;
        t.down = false;
        t.zone = VirtualZone::None;
    }
}

void GamepadManager::MoveTouch(int pointer_id, float x, float y) {
    std::lock_guard<std::mutex> lk(m_mutex);
    if (!GetConfig().virtual_gamepad_enabled || !m_virtual_gamepad_visible ||
        m_current_state.type == GamepadType::Physical) return;
    // ACTION_MOVE is not a lift. Only refresh the pointer position: the
    // stick/D-pad state is recomputed from it by UpdateVirtualState(), and the
    // latch button this pointer owns stays down until it actually lifts.
    for (auto& t : m_touches) {
        if (t.pointer_id == pointer_id && t.down) {
            t.x = x;
            t.y = y;
            return;
        }
    }
}

VirtualPadLayout VirtualPadLayout::Make(int width, int height) {
    const VirtualPadConfig defaults;
    return Make(width, height, defaults);
}

VirtualPadLayout VirtualPadLayout::Make(int width, int height, const VirtualPadConfig& cfg) {
    VirtualPadLayout L;
    const float w = width  > 0 ? static_cast<float>(width)  : 2400.0f;
    const float h = height > 0 ? static_cast<float>(height) : 1080.0f;
    const float k = std::clamp(std::min(w / 2400.0f, h / 1080.0f), 0.65f, 1.30f);

    // Clamp again here so the draw and hit-test are safe even for config
    // written by an older build or edited by hand on the device.
    const auto scale = [](float v) { return std::clamp(v, 0.6f, 1.8f); };
    L.stick_r = 96.0f * k * scale(cfg.stick_scale);
    L.stick_hit_r = L.stick_r * (112.0f / 96.0f);
    L.face_r  = 62.0f * k * scale(cfg.face_scale);
    L.face_gap = 2.10f;
    L.dpad_r  = 44.0f * k * scale(cfg.dpad_scale);
    L.dpad_gap = 2.05f;
    L.dpad_hit_r = L.dpad_r * (34.0f / 44.0f);
    L.trigger_w = 130.0f * k;   L.trigger_h = 62.0f * k;
    L.bumper_w  = 140.0f * k;   L.bumper_h  = 54.0f * k;
    L.guide_r   = 34.0f * k;
    L.vm_w = 84.0f * k;         L.vm_h = 44.0f * k;

    const float top = 26.0f * k;
    L.lt = {w * 0.14f, top + L.trigger_h * 0.5f};
    L.rt = {w * 0.86f, top + L.trigger_h * 0.5f};
    L.lb = {w * 0.14f, top + L.trigger_h + 12.0f * k + L.bumper_h * 0.5f};
    L.rb = {w * 0.86f, L.lb.y};
    L.guide = {w * 0.5f, L.lb.y + L.bumper_h * 0.5f + 16.0f * k + L.guide_r};
    L.view = {L.guide.x - 112.0f * k, L.guide.y};
    L.menu = {L.guide.x + 112.0f * k, L.guide.y};

    // Asymmetric Xbox layout: stick top-left, D-pad below it; face buttons
    // high on the right, right stick low on the right so they never overlap.
    L.left_stick  = {w * 0.18f, h * 0.62f};
    L.right_stick = {w * 0.80f, h * 0.72f};
    L.face        = {w * 0.90f, h * 0.52f};
    L.dpad        = {w * 0.18f, L.left_stick.y + L.stick_r + 100.0f * k};

    // User offsets are applied last and equally to drawing and hit-testing.
    const auto off = [](float v) { return std::clamp(v, -600.0f, 600.0f); };
    L.left_stick.x  += off(cfg.stick_left_x);  L.left_stick.y  += off(cfg.stick_left_y);
    L.right_stick.x += off(cfg.stick_right_x); L.right_stick.y += off(cfg.stick_right_y);
    L.face.x += off(cfg.face_x);               L.face.y += off(cfg.face_y);
    L.dpad.x += off(cfg.dpad_x);               L.dpad.y += off(cfg.dpad_y);
    return L;
}

VirtualPadLayout GamepadManager::GetLayout() const {
    return VirtualPadLayout::Make(m_display_width, m_display_height, GetConfig().pad);
}

VirtualZone GamepadManager::HitTestInternal(float sx, float sy) const {
    if (InputTrace()) {
        static int htc = 0;
        if (htc < 6) { htc++;
          __android_log_print(ANDROID_LOG_INFO, "MCLA_TOUCH",
                              "hit x=%.0f y=%.0f vis=%d dw=%d dh=%d", sx, sy,
                              m_virtual_gamepad_visible ? 1 : 0, m_display_width.load(),
                              m_display_height.load());
        }
    }
    if (m_display_width.load() <= 0 || m_display_height.load() <= 0)
        return VirtualZone::None;

    const VirtualPadLayout L = GetLayout();
    auto in_circ = [](float px, float py, VirtualPadLayout::Point c, float r) {
        return std::hypot(px - c.x, py - c.y) <= r;
    };
    auto in_rect = [](float px, float py, VirtualPadLayout::Point c, float w, float h) {
        return std::fabs(px - c.x) <= w * 0.5f && std::fabs(py - c.y) <= h * 0.5f;
    };

    // Face buttons first: they are drawn on top of every other control.
    const float fr = L.face_r, fg = L.face_r * L.face_gap;
    if (in_circ(sx, sy, {L.face.x, L.face.y - fg}, fr)) return VirtualZone::Y;
    if (in_circ(sx, sy, {L.face.x + fg, L.face.y}, fr)) return VirtualZone::B;
    if (in_circ(sx, sy, {L.face.x, L.face.y + fg}, fr)) return VirtualZone::A;
    if (in_circ(sx, sy, {L.face.x - fg, L.face.y}, fr)) return VirtualZone::X;

    // D-pad arms (same centres and radii used when drawing).
    const float dg = L.dpad_r * L.dpad_gap, dr = L.dpad_hit_r;
    if (in_circ(sx, sy, {L.dpad.x, L.dpad.y - dg}, dr)) return VirtualZone::DPadUp;
    if (in_circ(sx, sy, {L.dpad.x, L.dpad.y + dg}, dr)) return VirtualZone::DPadDown;
    if (in_circ(sx, sy, {L.dpad.x - dg, L.dpad.y}, dr)) return VirtualZone::DPadLeft;
    if (in_circ(sx, sy, {L.dpad.x + dg, L.dpad.y}, dr)) return VirtualZone::DPadRight;

    // Sticks.
    if (in_circ(sx, sy, L.left_stick, L.stick_hit_r))  return VirtualZone::LeftStick;
    if (in_circ(sx, sy, L.right_stick, L.stick_hit_r)) return VirtualZone::RightStick;

    // Triggers and bumpers are rectangles: hit-test the actual drawn shape.
    if (in_rect(sx, sy, L.lt, L.trigger_w, L.trigger_h)) return VirtualZone::LT;
    if (in_rect(sx, sy, L.rt, L.trigger_w, L.trigger_h)) return VirtualZone::RT;
    if (in_rect(sx, sy, L.lb, L.bumper_w, L.bumper_h)) return VirtualZone::LB;
    if (in_rect(sx, sy, L.rb, L.bumper_w, L.bumper_h)) return VirtualZone::RB;

    if (in_circ(sx, sy, L.guide, L.guide_r)) return VirtualZone::Guide;
    if (in_rect(sx, sy, L.view, L.vm_w, L.vm_h)) return VirtualZone::View;
    if (in_rect(sx, sy, L.menu, L.vm_w, L.vm_h)) return VirtualZone::Menu;

    return VirtualZone::None;
}

VirtualZone GamepadManager::HitTest(float sx, float sy) const {
    // Input only comes from the virtual pad while no physical controller is
    // present. When a physical pad is connected, touches must not feed the
    // virtual button state even if the layout geometry matches.
    std::lock_guard<std::mutex> lk(m_mutex);
    if (m_current_state.type == GamepadType::Physical)
        return VirtualZone::None;
    return HitTestInternal(sx, sy);
}

VirtualZone GamepadManager::HitTestVirtual(float sx, float sy) const {
    // Geometry-only variant for input routing: used while the pad is inactive
    // so touches inside its old bounds are not delivered to ImGui as clicks.
    return HitTestInternal(sx, sy);
}

static uint16_t ZoneVirtualKey(VirtualZone z) {
    // XInput virtual-key codes (VK_PAD_*): A..Y = 0x5800..0x5803,
    // RSHOULDER 0x5804, LSHOULDER 0x5805, triggers 0x5806/0x5807,
    // D-pad 0x5808..0x580B, START 0x580C, BACK 0x580D, thumbs 0x580E/0x580F,
    // GUIDE 0x5810.
    switch (z) {
        case VirtualZone::A: return 0x5800;
        case VirtualZone::B: return 0x5801;
        case VirtualZone::X: return 0x5802;
        case VirtualZone::Y: return 0x5803;
        case VirtualZone::RB: return 0x5804;
        case VirtualZone::LB: return 0x5805;
        case VirtualZone::LT: return 0x5806;
        case VirtualZone::RT: return 0x5807;
        case VirtualZone::DPadUp: return 0x5808;
        case VirtualZone::DPadDown: return 0x5809;
        case VirtualZone::DPadLeft: return 0x580A;
        case VirtualZone::DPadRight: return 0x580B;
        case VirtualZone::Menu: return 0x580C;
        case VirtualZone::View: return 0x580D;
        case VirtualZone::Guide: return 0x5810;
        default: return 0;
    }
}

void GamepadManager::QueueKey(VirtualZone zone, bool down) {
    const uint16_t vk = ZoneVirtualKey(zone);
    if (!vk) return;
    std::lock_guard<std::mutex> lk(m_key_mutex);
    if (m_pending_keys.size() < 64) m_pending_keys.push_back({vk, down});
}

bool GamepadManager::PopKey(PendingKey& out) {
    std::lock_guard<std::mutex> lk(m_key_mutex);
    if (m_pending_keys.empty()) return false;
    out = m_pending_keys.front();
    m_pending_keys.pop_front();
    return true;
}

void GamepadManager::UpdateVirtualState() {
    const VirtualPadLayout L = GetLayout();

    // D-pad directions are latched by SetZoneButton (FeedTouch/FlushExpiredReleases)
    // so that a short tap survives the guest's slow input polling; do not reset
    // them here.

    for (const auto& t : m_touches) {
        if (t.pointer_id < 0 || !t.down) continue;
        float tx = t.x, ty = t.y;

        VirtualZone z = HitTestInternal(tx, ty);
        if (z == VirtualZone::None) continue;
        if (InputTrace() && z != VirtualZone::LeftStick && z != VirtualZone::RightStick)
          __android_log_print(ANDROID_LOG_INFO, "MCLA_TOUCH",
                              "zone=%d t=(%.0f,%.0f)", (int)z, tx, ty);

        switch (z) {
        case VirtualZone::LeftStick: {
            float dx = (tx - L.left_stick.x) / L.stick_r;
            float dy = (ty - L.left_stick.y) / L.stick_r;
            dx = std::clamp(dx, -1.f, 1.f);
            dy = std::clamp(dy, -1.f, 1.f);
            ApplyStickDeadzone(dx, dy, kVirtualStickDeadzone);
            m_current_state.left_x  = dx;
            m_current_state.left_y  = -dy;
            break;
        }
        case VirtualZone::RightStick: {
            float dx = (tx - L.right_stick.x) / L.stick_r;
            float dy = (ty - L.right_stick.y) / L.stick_r;
            dx = std::clamp(dx, -1.f, 1.f);
            dy = std::clamp(dy, -1.f, 1.f);
            ApplyStickDeadzone(dx, dy, kVirtualStickDeadzone);
            m_current_state.right_x  = dx;
            m_current_state.right_y  = -dy;
            break;
        }
        case VirtualZone::A:       m_current_state.a = true;  break;
        case VirtualZone::B:       m_current_state.b = true;  break;
        case VirtualZone::X:       m_current_state.x = true;  break;
        case VirtualZone::Y:       m_current_state.y = true;  break;
        case VirtualZone::LB:      m_current_state.lb = true; break;
        case VirtualZone::RB:      m_current_state.rb = true; break;
        case VirtualZone::LT:      m_current_state.left_trigger  = 1.0f; break;
        case VirtualZone::RT:      m_current_state.right_trigger = 1.0f; break;
        case VirtualZone::Guide:   m_current_state.guide = true; break;
        case VirtualZone::View:    m_current_state.back = true; break;
        case VirtualZone::Menu:    m_current_state.start = true; break;
        default: break;
        }
    }
}

void GamepadManager::UpdatePhysicalState(SDL_Gamepad* gamepad, GamepadState& state) {
    if (!gamepad) return;

    int16_t lx = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX);
    int16_t ly = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY);
    state.left_x  = lx / 32767.0f;
    state.left_y  = -ly / 32767.0f;
    ApplyStickDeadzone(state.left_x, state.left_y, kStickDeadzone);

    int16_t rx = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHTX);
    int16_t ry = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHTY);
    state.right_x = rx / 32767.0f;
    state.right_y = -ry / 32767.0f;
    ApplyStickDeadzone(state.right_x, state.right_y, kStickDeadzone);

    int16_t lt_raw = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    int16_t rt_raw = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    state.left_trigger  = ApplyTriggerDeadzone(
        std::clamp(static_cast<float>(lt_raw) / 32767.0f, 0.0f, 1.0f), kTriggerDeadzone);
    state.right_trigger = ApplyTriggerDeadzone(
        std::clamp(static_cast<float>(rt_raw) / 32767.0f, 0.0f, 1.0f), kTriggerDeadzone);

    state.a    = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_SOUTH);
    state.b    = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_EAST);
    state.x    = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_WEST);
    state.y    = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_NORTH);
    state.lb   = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    state.rb   = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    state.back = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_BACK);
    state.start= SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_START);
    state.guide= SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_GUIDE);
    state.lstick=SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_LEFT_STICK);
    state.rstick=SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_RIGHT_STICK);

    // Read the real D-pad buttons instead of inferring directions from the
    // left stick: pushing the stick to steer must not also press D-pad buttons.
    int dpad_x = 0, dpad_y = 0;
    if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_UP))    dpad_y += 1;
    if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_DOWN))  dpad_y -= 1;
    if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_LEFT))  dpad_x -= 1;
    if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) dpad_x += 1;
    state.dpad_x = dpad_x;
    state.dpad_y = dpad_y;

    if (InputTrace()) {
        static int dbg = 0;
        if ((++dbg % 60) == 0) {
            LOGI("GamepadManager: phys dbg A=%d B=%d X=%d Y=%d LB=%d RB=%d start=%d axes=(%d,%d,%d,%d)",
                 state.a, state.b, state.x, state.y, state.lb, state.rb, state.start,
                 SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX),
                 SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY),
                 SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHTX),
                 SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHTY));
        }
    }
}

bool GamepadManager::IsPressed(SDL_Scancode key) const {
    const GamepadState s = GetState();
    switch (key) {
        case SDL_SCANCODE_W: return s.left_y > 0.5f;
        case SDL_SCANCODE_S: return s.left_y < -0.5f;
        case SDL_SCANCODE_A: return s.left_x < -0.5f;
        case SDL_SCANCODE_D: return s.left_x > 0.5f;
        case SDL_SCANCODE_UP:    return s.dpad_y > 0;
        case SDL_SCANCODE_DOWN:  return s.dpad_y < 0;
        case SDL_SCANCODE_LEFT:  return s.dpad_x < 0;
        case SDL_SCANCODE_RIGHT: return s.dpad_x > 0;
        default: return false;
    }
}

void GamepadManager::SetVibration(float left, float right) {
    if (!GetConfig().vibration_enabled || !GetConfig().use_gamepad) {
        left = 0.0f;
        right = 0.0f;
    }
    left  = std::clamp(left,  0.0f, 1.0f);
    right = std::clamp(right, 0.0f, 1.0f);
    std::lock_guard<std::mutex> lk(m_mutex);
    m_current_state.left_motor  = left;
    m_current_state.right_motor = right;

    int joystick_count = 0;
    int gamepad_count = 0;
    SDL_Gamepad* gp = FindFirstGamepad(&joystick_count, &gamepad_count, &m_gamepad);
    if (gp) {
        SDL_RumbleGamepad(gp,
            static_cast<uint16_t>(left  * 0xFFFF),
            static_cast<uint16_t>(right * 0xFFFF),
            1000);
    }
}

GamepadManager& GetGamepadManager() {
    static GamepadManager instance;
    return instance;
}

void RegisterMclaInputDriver(rex::input::InputSystem* system) {
    if (!system) return;
    system->AddDriver(std::make_unique<MclaInputDriver>());
    LOGI("Registered MCLA virtual gamepad input driver");
}

} // namespace mcla