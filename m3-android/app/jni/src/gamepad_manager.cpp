// MCLA - Gamepad Manager Implementation
#include "gamepad_manager.h"
#include "config.h"
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_joystick.h>
#include <android/log.h>
#include <algorithm>
#include <cctype>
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
// Uses squared-length comparison to avoid std::hypot (sqrt) when the stick is
// inside the deadzone — the common case when the finger is at rest.
void ApplyStickDeadzone(float& x, float& y, float dz) {
    const float mag2 = x * x + y * y;
    const float dz2 = dz * dz;
    if (mag2 <= dz2) {
        x = 0.0f;
        y = 0.0f;
    } else {
        const float mag = std::sqrt(mag2);
        const float scale = (mag - dz) / (mag * (1.0f - dz));
        x *= scale;
        y *= scale;
    }
}

float ApplyTriggerDeadzone(float v, float dz) {
    return v <= dz ? 0.0f : (v - dz) / (1.0f - dz);
}

// ── Joysticks sin perfil SDL ────────────────────────────────────────────────
// SDL3 solo crea un SDL_Gamepad cuando el dispositivo tiene un mapping (base
// interna, SDL_GameControllerDB o SDL_AddGamepadMapping) y no entra en su lista
// negra de nombres (p. ej. "uinput-"). Para esos mandos leemos el SDL_Joystick
// en crudo con una disposición estándar seleccionable desde el menú.
enum class RawPadLayout { Xbox, PlayStation, Generic };

struct RawButtonMap {
    int a, b, x, y;
    int lb, rb, back, start, guide, lstick, rstick;
    int lt, rt;
    int dpad_up, dpad_down, dpad_left, dpad_right;  // -1 = usar el hat 0
};

RawPadLayout PickRawLayout(SDL_Joystick* joy) {
    const int cfg = std::clamp(GetConfig().raw_joystick_layout, 0, 3);
    if (cfg == 1) return RawPadLayout::Xbox;
    if (cfg == 2) return RawPadLayout::PlayStation;
    if (cfg == 3) return RawPadLayout::Generic;
    const char* raw_name = SDL_GetJoystickName(joy);
    std::string name = raw_name ? raw_name : "";
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (name.find("xbox") != std::string::npos || name.find("xinput") != std::string::npos)
        return RawPadLayout::Xbox;
    if (name.find("playstation") != std::string::npos || name.find("dualshock") != std::string::npos ||
        name.find("dualsense") != std::string::npos || name.find("ps3") != std::string::npos ||
        name.find("ps4") != std::string::npos || name.find("ps5") != std::string::npos)
        return RawPadLayout::PlayStation;
    return RawPadLayout::Generic;
}

RawButtonMap RawButtonsFor(RawPadLayout layout, bool has_hat, int num_buttons) {
    RawButtonMap m{};
    if (layout == RawPadLayout::PlayStation) {
        // Cross=b1, circle=b2, square=b0, triangle=b3, L1/R1=b4/b5,
        // Share/Options/PS=b8/b9/b10, L3/R3=b11/b12, L2/R2=b6/b7.
        m = {1, 2, 0, 3, 4, 5, 8, 9, 10, 11, 12, 6, 7, -1, -1, -1, -1};
        if (!has_hat && num_buttons > 16) {
            m.dpad_up = 13; m.dpad_down = 14; m.dpad_left = 15; m.dpad_right = 16;
        }
    } else {
        // Xbox / genérico: A=b0, B=b1, X=b2, Y=b3, LB/RB=b4/b5,
        // BACK/START/GUIDE=b6/b7/b8, L3/R3=b9/b10, cruceta=h0 o b11..b14.
        m = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, -1, -1, 11, 12, 13, 14};
        if (has_hat) {
            m.dpad_up = -1; m.dpad_down = -1; m.dpad_left = -1; m.dpad_right = -1;
        }
    }
    return m;
}

bool UpdateRawJoystickState(SDL_Joystick* joy, GamepadState& state) {
    if (!joy) return false;
    const int axes = SDL_GetNumJoystickAxes(joy);
    const int buttons = SDL_GetNumJoystickButtons(joy);
    const int hats = SDL_GetNumJoystickHats(joy);
    if (axes < 2 || buttons < 4) return false;  // no parece un mando

    const RawPadLayout layout = PickRawLayout(joy);
    const RawButtonMap m = RawButtonsFor(layout, hats > 0, buttons);
    const auto axis = [&](int i) -> float {
        return (i >= 0 && i < axes) ? SDL_GetJoystickAxis(joy, i) / 32767.0f : 0.0f;
    };
    const auto btn = [&](int i) -> bool {
        return i >= 0 && i < buttons && SDL_GetJoystickButton(joy, i);
    };

    // Orden habitual: a0/a1 stick izquierdo, a2/a3 stick derecho, a4/a5
    // gatillos. Xbox usa a2=LT, a3/a4=stick derecho, a5=RT; PlayStation usa
    // a2=RX, a3=LT, a4=RT, a5=RY (DualShock/DualSense).
    int lx = 0, ly = 1, rx = 2, ry = 3, lt_axis = 4, rt_axis = 5;
    if (axes >= 6) {
        if (layout == RawPadLayout::Xbox) {
            rx = 3; ry = 4; lt_axis = 2; rt_axis = 5;
        } else if (layout == RawPadLayout::PlayStation) {
            ry = 5; lt_axis = 3; rt_axis = 4;
        }
    }
    state.left_x  = axis(lx);
    state.left_y  = -axis(ly);
    state.right_x = axis(rx);
    state.right_y = -axis(ry);
    ApplyStickDeadzone(state.left_x, state.left_y, kStickDeadzone);
    ApplyStickDeadzone(state.right_x, state.right_y, kStickDeadzone);

    state.left_trigger = lt_axis < axes
        ? ApplyTriggerDeadzone(std::clamp(axis(lt_axis), 0.0f, 1.0f), kTriggerDeadzone)
        : (btn(m.lt) ? 1.0f : 0.0f);
    state.right_trigger = rt_axis < axes
        ? ApplyTriggerDeadzone(std::clamp(axis(rt_axis), 0.0f, 1.0f), kTriggerDeadzone)
        : (btn(m.rt) ? 1.0f : 0.0f);

    state.a = btn(m.a);
    state.b = btn(m.b);
    state.x = btn(m.x);
    state.y = btn(m.y);
    state.lb = btn(m.lb);
    state.rb = btn(m.rb);
    state.back = btn(m.back);
    state.start = btn(m.start);
    state.guide = btn(m.guide);
    state.lstick = btn(m.lstick);
    state.rstick = btn(m.rstick);

    const uint8_t hat = hats > 0 ? SDL_GetJoystickHat(joy, 0) : 0;
    const bool up    = (hat & SDL_HAT_UP)    != 0 || btn(m.dpad_up);
    const bool down  = (hat & SDL_HAT_DOWN)  != 0 || btn(m.dpad_down);
    const bool left  = (hat & SDL_HAT_LEFT)  != 0 || btn(m.dpad_left);
    const bool right = (hat & SDL_HAT_RIGHT) != 0 || btn(m.dpad_right);
    state.dpad_y = (up ? 1 : 0) - (down ? 1 : 0);
    state.dpad_x = (right ? 1 : 0) - (left ? 1 : 0);

    static int raw_dbg = 0;
    if (raw_dbg < 3) {
        ++raw_dbg;
        LOGI("GamepadManager: unmapped joystick fallback name=%s axes=%d buttons=%d hats=%d layout=%d",
             SDL_GetJoystickName(joy) ? SDL_GetJoystickName(joy) : "(none)",
             axes, buttons, hats, static_cast<int>(layout));
    }
    return true;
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
    {
        // m_gamepad belongs to m_sdl_mutex (see the header).
        std::lock_guard<std::mutex> slk(m_sdl_mutex);
        if (m_gamepad) {
            SDL_CloseGamepad(m_gamepad);
            m_gamepad = nullptr;
        }
        if (m_raw_joystick) {
            SDL_CloseJoystick(m_raw_joystick);
            m_raw_joystick = nullptr;
        }
    }
    std::lock_guard<std::mutex> lk(m_mutex);
    SDL_Log("GamepadManager shutdown");
    m_initialized = false;
}

void GamepadManager::SetDisplaySize(int w, int h) {
    m_display_width.store(w > 0 ? w : 2400, std::memory_order_relaxed);
    m_display_height.store(h > 0 ? h : 1080, std::memory_order_relaxed);
    // Las dimensiones cambiaron: el layout debe reconstruirse en la próxima
    // consulta (GetCachedLayout/GetLayout).
    m_layout_dirty = true;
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
    // "Visible" means actually on screen: the user/game asked for it AND no
    // physical pad has taken over. Before, the physical connection was only
    // checked by the drawer, so this reported 1 (and FeedTouch accepted touches)
    // while nothing was drawn — the MCLA_UPDATE line said visible=1 with a pad
    // that was not there.
    return IsVirtualGamepadVisibleLocked();
}

void GamepadManager::SetVirtualGamepadVisible(bool visible) {
    std::lock_guard<std::mutex> lk(m_mutex);
    SetVirtualGamepadVisibleLocked(visible);
}

void GamepadManager::SetVirtualGamepadVisibleLocked(bool visible) {
    if (m_virtual_gamepad_visible.load() && !visible) {
        // The pad just left the screen. A finger may still be holding one of its
        // buttons, and nothing releases it from now on: FeedTouch refuses the
        // touches and Update() skips UpdateVirtualState(), so the latch armed at
        // press time stayed down for ever. Clear everything so the guest does not
        // see a stuck button next time the pad appears.
        for (auto& t : m_touches) {
            t = VirtualTouch{};   // forget the pointers; the key-ups are queued below
        }
        ReleaseAllButtonsLocked(true);
    }
    m_virtual_gamepad_visible.store(visible);
}

void GamepadManager::ToggleVirtualGamepad() {
    const bool next = !IsVirtualGamepadVisible();
    SetVirtualGamepadVisible(next);
    LOGI("Virtual gamepad %s", next ? "VISIBLE" : "hidden");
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

static SDL_Joystick* FindFirstRawJoystick(int* count, SDL_Joystick** owned) {
    SDL_JoystickID* ids = SDL_GetJoysticks(count);
    if (!ids) return nullptr;
    const int total = count ? *count : 0;
    SDL_Joystick* found = *owned;
    if (found) {
        bool still_connected = false;
        for (int i = 0; i < total; ++i) {
            if (SDL_GetJoystickFromID(ids[i]) == found) {
                still_connected = true;
                break;
            }
        }
        if (!still_connected) {
            SDL_CloseJoystick(found);
            found = nullptr;
            *owned = nullptr;
        }
    }
    for (int i = 0; i < total && !found; ++i) {
        found = SDL_GetJoystickFromID(ids[i]);
        if (!found) found = SDL_OpenJoystick(ids[i]);
    }
    SDL_free(ids);
    *owned = found;
    return found;
}

void GamepadManager::Update() {
    // SDL side first, WITHOUT the state lock. SDL3 only refreshes the
    // gamepad/joystick state when events are pumped or the joysticks updated,
    // and the app's loop may not call SDL_PollEvent every frame, so force it
    // here: without it the gamepad stays at zero even though /dev/uinput events
    // arrive (verified with the uinput harness: RDEV: type=1 code=188 val=1).
    // SDL_PumpEvents alone was not enough — the gamepad state is only refreshed
    // by SDL_UpdateJoysticks (phys dbg stayed A=0 without it).
    //
    // Pumping and opening a device can take milliseconds, so it must not happen
    // while holding m_mutex: the guest thread reads the state from
    // XInputGetState (2-5 Hz) and the UI thread draws the pad, and both stalled
    // behind this every frame.
    SDL_PumpEvents();
    SDL_UpdateJoysticks();

    GamepadState physical;
    bool have_physical = false;
    int joystick_count = 0;
    int gamepad_count = 0;
    {
        std::lock_guard<std::mutex> slk(m_sdl_mutex);
        SDL_Gamepad* gp = FindFirstGamepad(&joystick_count, &gamepad_count, &m_gamepad);
        if (gp) {
            if (m_raw_joystick) {
                SDL_CloseJoystick(m_raw_joystick);
                m_raw_joystick = nullptr;
            }
            UpdatePhysicalState(gp, physical);
            have_physical = true;
        } else if (joystick_count > 0) {
            // Sin mapping de gamepad (o nombre en la lista negra de SDL):
            // intenta leer el joystick en crudo antes de volver al pad táctil.
            SDL_Joystick* joy = FindFirstRawJoystick(nullptr, &m_raw_joystick);
            if (joy && UpdateRawJoystickState(joy, physical)) {
                have_physical = true;
            }
        }
    }

    std::lock_guard<std::mutex> lk(m_mutex);
    ClearState();
    FlushExpiredReleases();
    static int ucount = 0;
    ++ucount;

    // Auto-hide del mando virtual: oculta tras X ms sin interacción táctil.
    const bool auto_hide_enabled = GetConfig().virtual_gamepad_auto_hide_enabled &&
                                   GetConfig().virtual_gamepad_auto_hide_ms > 0;
    const int64_t auto_hide_ms = GetConfig().virtual_gamepad_auto_hide_ms;
    m_auto_hide_ms = auto_hide_ms;
    const bool hide_with_physical = GetConfig().virtual_gamepad_hide_with_physical;
    const int64_t now = NowMs();

    // Auto-hide: ocultar si ha pasado el umbral sin tocar y el pad está visible.
    if (auto_hide_enabled && m_last_touch_ms > 0 && m_virtual_gamepad_visible.load() &&
        (now - m_last_touch_ms) >= auto_hide_ms) {
        SetVirtualGamepadVisibleLocked(false);
        LOGI("Virtual gamepad auto-hidden after %lld ms without touch",
             (long long)auto_hide_ms);
    }

    // Ocultar el virtual cuando hay un mando físico conectado (si el config lo
    // permite). IsVirtualGamepadVisible() ya retorna false en este caso, pero
    // bajamos el flag "wanted" para que no reaparezca al desconectar el físico.
    if (have_physical && hide_with_physical && m_virtual_gamepad_visible.load()) {
        SetVirtualGamepadVisibleLocked(false);
    }

    if (have_physical) {
        if (!m_physical_active) {
            LOGI("GamepadManager: physical gamepad detected (joysticks=%d gamepads=%d)",
                 joystick_count, gamepad_count);
            // Any virtual press latched before the pad appeared would keep
            // shadowing the physical buttons that replace it.
            ReleaseAllButtonsLocked(true);
        }
        const float left_motor = m_current_state.left_motor;
        const float right_motor = m_current_state.right_motor;
        m_current_state = physical;
        m_current_state.left_motor = left_motor;
        m_current_state.right_motor = right_motor;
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
            // Ni mapping SDL ni lectura cruda útil: no marcar el estado como
            // Physical con botones a cero (eso dejaría el pad táctil muerto).
            static int unmapped_dbg = 0;
            if (unmapped_dbg < 3) {
                ++unmapped_dbg;
                LOGW("GamepadManager: unmapped joystick unusable (joysticks=%d gamepads=%d); virtual pad stays active",
                     joystick_count, gamepad_count);
            }
        }
        m_current_state.type = GamepadType::Virtual;
        if (m_virtual_gamepad_visible.load()) UpdateVirtualState();
        m_current_state.connected = true;
    }

    if (InputTrace() && ucount % 30 == 0) {
        // visible = what the guest and the routing see (pad on screen);
        // wanted  = what the menu/config asked for, before the physical pad and
        //           the game state are taken into account.
        __android_log_print(ANDROID_LOG_INFO, "MCLA_UPDATE",
            "Update #%d type=%d joysticks=%d gamepads=%d physical=%d visible=%d wanted=%d poll_ms=%lld",
            ucount, static_cast<int>(m_current_state.type),
            joystick_count, gamepad_count, m_physical_active,
            IsVirtualGamepadVisibleLocked() ? 1 : 0,
            m_virtual_gamepad_visible.load() ? 1 : 0,
            (long long)m_guest_poll_ms);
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
    // Hold for at least two of the guest's own poll periods so the lift cannot
    // fall between two samples; NotifyGuestPoll shortens this as soon as the
    // guest sees the press, so a control does not feel sticky.
    m_release_at_ms[idx] = std::max(m_release_at_ms[idx], now + PressHoldMs());
    // Re-arm the "keep it down until the guest sees it" cap from the lift: a
    // press held longer than kMaxLatchMs had its cap expire while it was still
    // down, so the lift was left with no retry at all.
    m_press_cap_at_ms[idx] = std::max(m_press_cap_at_ms[idx], now + kMaxLatchMs);
}

int64_t GamepadManager::PressHoldMs() const {
    // The guest samples the pad at 2-5 Hz (its frame is 200-400 ms), so the old
    // fixed 250 ms latch could expire before its next look: the press went down
    // and up entirely between two samples and was never reported. Two measured
    // poll periods cover the gap; the floor covers the first polls (before any
    // interval has been measured) and the cap keeps a fast guest from making the
    // buttons feel stuck.
    const int64_t two_periods = m_guest_poll_ms * 2;
    return std::clamp<int64_t>(two_periods, kPressHoldFloorMs, kPressHoldMaxMs);
}

void GamepadManager::PressZoneLocked(VirtualZone z) {
    if (!IsLatchZone(z)) return;
    const size_t idx = static_cast<size_t>(z);
    const int64_t now = NowMs();
    m_release_at_ms[idx] = 0;  // cancel a pending auto-release
    m_latch_pending[idx] = false;
    m_press_seen[idx] = false;
    m_press_cap_at_ms[idx] = now + kMaxLatchMs;
}

void GamepadManager::ReleaseAllButtonsLocked(bool emit_keyup) {
    for (size_t i = 0; i < kZoneCount; ++i) {
        const VirtualZone z = static_cast<VirtualZone>(i);
        if (!IsLatchZone(z)) continue;
        // Only report a key-up for a button that was actually down: clearing a
        // pad with nothing pressed must not queue releases nobody asked for.
        if (emit_keyup && m_zone_pressed[i]) QueueKey(z, false);
        // SetZoneButtonLocked() also recomputes the D-pad axis from both arms,
        // so clearing every arm leaves dpad_x/dpad_y at 0.
        SetZoneButtonLocked(z, false);
    }
    m_release_at_ms.fill(0);
    m_press_cap_at_ms.fill(0);
    m_latch_pending.fill(false);
    m_press_seen.fill(false);
}

void GamepadManager::NotifyGuestPoll(uint16_t buttons, uint8_t left_trigger,
                                     uint8_t right_trigger) {
    std::lock_guard<std::mutex> lk(m_mutex);
    const int64_t now = NowMs();

    // Measure the guest's real sampling cadence: it decides how long a lifted
    // button must stay down to be seen (PressHoldMs). Smoothed so one slow frame
    // does not make every control feel sticky, and bounded to ignore bursts of
    // back-to-back reads (the guest reads the pad more than once per frame for
    // capabilities/other users) and long pauses (loading screens).
    if (m_last_poll_ms != 0) {
        const int64_t dt = now - m_last_poll_ms;
        if (dt >= 20 && dt <= 1000) {
            m_guest_poll_ms = m_guest_poll_ms == 0 ? dt : (m_guest_poll_ms * 7 + dt) / 8;
        }
    }
    m_last_poll_ms = now;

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
    // Latches, deadlines and the per-zone "pressed" flags first: without this
    // the D-pad axis is recomputed below from stale arms.
    ReleaseAllButtonsLocked(false);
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
    m_current_state.left_motor = 0.0f;
    m_current_state.right_motor = 0.0f;
    m_current_state.left_trigger = 0.0f;
    m_current_state.right_trigger = 0.0f;
    m_current_state.dpad_x = 0;
    m_current_state.dpad_y = 0;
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
    // Racing pedals are analog: the pressure is recomputed every frame from the
    // touch Y by UpdateVirtualState(). Keep the latch bookkeeping (so the
    // release logic still works) but do not force a binary 1.0 here — that
    // would flash full throttle for one frame before the analog value lands.
    if (GetConfig().pad.racing_pedals &&
        (z == VirtualZone::LT || z == VirtualZone::RT)) {
        return true;
    }
    return SetZoneButton(m_current_state, z, on);
}

void GamepadManager::FeedTouch(int pointer_id, bool down, float x, float y) {
    std::lock_guard<std::mutex> lk(m_mutex);
    // Modo edición de reubicación: solo registrar la posición del toque para
    // que el menú pueda mover controles. No alimentar el estado del juego.
    if (m_edit_mode) {
        for (auto& t : m_touches) {
            if (t.pointer_id == pointer_id) {
                t = VirtualTouch{};
                t.pointer_id = pointer_id;
                t.x = x;
                t.y = y;
                t.down = down;
                t.zone = HitTestInternal(x, y);
                break;
            }
        }
        // Registrar un slot libre si el pointer es nuevo.
        bool found = false;
        for (const auto& t : m_touches) {
            if (t.pointer_id == pointer_id) { found = true; break; }
        }
        if (!found) {
            for (auto& t : m_touches) {
                if (t.pointer_id == -1) {
                    t = VirtualTouch{};
                    t.pointer_id = pointer_id;
                    t.x = x;
                    t.y = y;
                    t.down = down;
                    t.zone = HitTestInternal(x, y);
                    found = true;
                    break;
                }
            }
        }
        return;
    }
    m_last_touch_ms = NowMs();
    if (!GetConfig().virtual_gamepad_enabled || !m_virtual_gamepad_visible.load() ||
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
        t.last_hit_x = -1.f;  t.last_hit_y = -1.f;  // force hit-test on first frame
        VirtualZone z = HitTestInternal(x, y);
        t.zone = z;
        // Fresh press: cancel any pending auto-release of the same button and
        // re-arm its "keep it down until the guest sees it" cap.
        if (IsLatchZone(z)) PressZoneLocked(z);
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
        t.last_hit_x = -1.f;  t.last_hit_y = -1.f;  // force hit-test on next press
    }
}

void GamepadManager::MoveTouch(int pointer_id, float x, float y) {
    std::lock_guard<std::mutex> lk(m_mutex);
    // Modo edición de reubicación: solo actualizar la posición del toque.
    if (m_edit_mode) {
        for (auto& t : m_touches) {
            if (t.pointer_id == pointer_id && t.down) {
                t.x = x;
                t.y = y;
                t.zone = HitTestInternal(x, y);
                return;
            }
        }
        return;
    }
    m_last_touch_ms = NowMs();
    if (!GetConfig().virtual_gamepad_enabled || !m_virtual_gamepad_visible.load() ||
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
    const auto off = [](float v) { return std::clamp(v, -600.0f, 600.0f); };
    L.racing_pedals = cfg.racing_pedals;
    L.pedal_w = 100.0f * k * scale(cfg.pedal_scale);
    L.pedal_h = 300.0f * k * scale(cfg.pedal_scale);

    if (L.racing_pedals) {
        // Racing layout (mcla-recomp-rv style): vertical analog pedals at the
        // bottom-right (BRK left, GAS far right, like a real pedal box). The
        // right stick and face cluster move up/left so nothing overlaps them.
        L.lt = {w * 0.845f, h * 0.76f};   // BRK
        L.rt = {w * 0.935f, h * 0.73f};   // GAS — furthest right, most reachable
        L.lb = {w * 0.14f, top + L.trigger_h + 12.0f * k + L.bumper_h * 0.5f};
        L.rb = {w * 0.86f, L.lb.y};
        L.guide = {w * 0.5f, L.lb.y + L.bumper_h * 0.5f + 16.0f * k + L.guide_r};
        L.view = {L.guide.x - 112.0f * k, L.guide.y};
        L.menu = {L.guide.x + 112.0f * k, L.guide.y};
        L.left_stick  = {w * 0.18f, h * 0.62f};
        L.right_stick = {w * 0.62f, h * 0.70f};
        L.face        = {w * 0.80f, h * 0.38f};
        L.dpad        = {w * 0.18f, L.left_stick.y + L.stick_r + 100.0f * k};
        // User pedal offsets move the whole pedal box together.
        L.lt.x += off(cfg.pedal_x);  L.lt.y += off(cfg.pedal_y);
        L.rt.x += off(cfg.pedal_x);  L.rt.y += off(cfg.pedal_y);
    } else {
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
    }

    // User offsets are applied last and equally to drawing and hit-testing.
    L.left_stick.x  += off(cfg.stick_left_x);  L.left_stick.y  += off(cfg.stick_left_y);
    L.right_stick.x += off(cfg.stick_right_x); L.right_stick.y += off(cfg.stick_right_y);
    L.face.x += off(cfg.face_x);               L.face.y += off(cfg.face_y);
    L.dpad.x += off(cfg.dpad_x);               L.dpad.y += off(cfg.dpad_y);
    return L;
}

VirtualPadLayout GamepadManager::GetLayout() const {
    return GetCachedLayout();
}

VirtualPadLayout GamepadManager::GetCachedLayout() const {
    const int w = m_display_width.load(std::memory_order_relaxed);
    const int h = m_display_height.load(std::memory_order_relaxed);
    const VirtualPadConfig& cfg = GetConfig().pad;

    // Reconstruir sólo si cambiaron dimensiones o campos de config que afectan
    // al layout (racing_pedals, pedal_scale, face_scale, stick_scale, dpad_scale).
    bool config_changed =
        m_layout_racing_pedals != cfg.racing_pedals ||
        m_layout_pedal_scale != cfg.pedal_scale ||
        m_layout_face_scale != cfg.face_scale ||
        m_layout_stick_scale != cfg.stick_scale ||
        m_layout_dpad_scale != cfg.dpad_scale;

    if (!m_layout_dirty && w == m_layout_w && h == m_layout_h && !config_changed) {
        return m_layout;
    }

    m_layout = VirtualPadLayout::Make(w, h, cfg);
    m_layout_w = w;
    m_layout_h = h;
    m_layout_racing_pedals = cfg.racing_pedals;
    m_layout_pedal_scale = cfg.pedal_scale;
    m_layout_face_scale = cfg.face_scale;
    m_layout_stick_scale = cfg.stick_scale;
    m_layout_dpad_scale = cfg.dpad_scale;
    m_layout_dirty = false;
    return m_layout;
}

VirtualZone GamepadManager::HitTestInternal(float sx, float sy) const {
    if (InputTrace()) {
        static int htc = 0;
        if (htc < 6) { htc++;
          __android_log_print(ANDROID_LOG_INFO, "MCLA_TOUCH",
                              "hit x=%.0f y=%.0f vis=%d dw=%d dh=%d", sx, sy,
                              m_virtual_gamepad_visible.load() ? 1 : 0, m_display_width.load(),
                              m_display_height.load());
        }
    }
    if (m_display_width.load() <= 0 || m_display_height.load() <= 0)
        return VirtualZone::None;

    const VirtualPadLayout L = GetLayout();
    auto in_circ = [](float px, float py, VirtualPadLayout::Point c, float r) {
        // Comparación al cuadrado: evita la raíz cuadrada de std::hypot.
        const float dx = px - c.x, dy = py - c.y;
        return dx * dx + dy * dy <= r * r;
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

    // D-pad arms: hit-test the exact rectangles RenderVirtualGamepad draws
    // (short side dpad_r*1.7, long side dpad_r*2.0, centred on the arm position).
    // The old circular test used dpad_hit_r = 0.77*dpad_r, so the outer part of
    // every drawn arm — including the whole tip — was dead: the player pressed
    // the visible arm and the direction did not register.
    const float dg = L.dpad_r * L.dpad_gap;
    const float arm_long = L.dpad_r * 2.0f, arm_short = L.dpad_r * 1.7f;
    if (in_rect(sx, sy, {L.dpad.x, L.dpad.y - dg}, arm_short, arm_long)) return VirtualZone::DPadUp;
    if (in_rect(sx, sy, {L.dpad.x, L.dpad.y + dg}, arm_short, arm_long)) return VirtualZone::DPadDown;
    if (in_rect(sx, sy, {L.dpad.x - dg, L.dpad.y}, arm_long, arm_short)) return VirtualZone::DPadLeft;
    if (in_rect(sx, sy, {L.dpad.x + dg, L.dpad.y}, arm_long, arm_short)) return VirtualZone::DPadRight;

    // Sticks.
    if (in_circ(sx, sy, L.left_stick, L.stick_hit_r))  return VirtualZone::LeftStick;
    if (in_circ(sx, sy, L.right_stick, L.stick_hit_r)) return VirtualZone::RightStick;

    // Triggers and bumpers are rectangles: hit-test the actual drawn shape.
    // In racing mode the LT/RT are tall vertical pedals on the right, so use
    // their (inflated) pedal box instead of the classic top trigger bars.
    if (L.racing_pedals) {
        const float pw = L.pedal_w * L.pedal_hit_pad;
        const float ph = L.pedal_h * L.pedal_hit_pad;
        if (in_rect(sx, sy, L.lt, pw, ph)) return VirtualZone::LT;
        if (in_rect(sx, sy, L.rt, pw, ph)) return VirtualZone::RT;
    } else {
        if (in_rect(sx, sy, L.lt, L.trigger_w, L.trigger_h)) return VirtualZone::LT;
        if (in_rect(sx, sy, L.rt, L.trigger_w, L.trigger_h)) return VirtualZone::RT;
    }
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

void GamepadManager::SetEditMode(bool enabled) {
    std::lock_guard<std::mutex> lk(m_mutex);
    m_edit_mode = enabled;
    if (!enabled) {
        // Soltar todos los toques en edición al desactivar el modo.
        for (auto& t : m_touches) {
            t = VirtualTouch{};
            t.pointer_id = -1;
        }
    }
}

bool GamepadManager::IsEditMode() const {
    std::lock_guard<std::mutex> lk(m_mutex);
    return m_edit_mode;
}

std::vector<VirtualTouch> GamepadManager::GetActiveTouches() const {
    std::lock_guard<std::mutex> lk(m_mutex);
    std::vector<VirtualTouch> out;
    for (const auto& t : m_touches) {
        if (t.pointer_id >= 0 && t.down) out.push_back(t);
    }
    return out;
}

void GamepadManager::InvalidateLayout() const {
    m_layout_dirty = true;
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
    // Modo edición de reubicación: no alimentar el estado del juego con los
    // toques virtuales (el menú los usa para mover controles).
    if (m_edit_mode) return;

    const VirtualPadLayout L = GetLayout();
    const auto& cfg = GetConfig().pad;

    // D-pad directions are latched by SetZoneButton (FeedTouch/FlushExpiredReleases)
    // so that a short tap survives the guest's slow input polling; do not reset
    // them here.

    for (auto& t : m_touches) {
        if (t.pointer_id < 0 || !t.down) continue;
        float tx = t.x, ty = t.y;

        VirtualZone z;
        if (tx == t.last_hit_x && ty == t.last_hit_y) {
            // Toque quieto desde el último frame: reusar la zona sin hacer hit-test.
            z = t.zone;
        } else {
            z = HitTestInternal(tx, ty);
            t.last_hit_x = tx;
            t.last_hit_y = ty;
        }
        // A latched button is only released by the lift, so when this pointer
        // slides onto or off a button the bookkeeping has to follow: otherwise a
        // button that was pressed and then dragged away (or one reached by
        // dragging off a stick) stayed down until the finger lifted — a stuck
        // accelerate/brake/handbrake in game.
        if (z != t.zone && (IsLatchZone(t.zone) || IsLatchZone(z))) {
            if (IsLatchZone(t.zone)) QueueReleaseLocked(t.zone);
            t.zone = z;
            if (IsLatchZone(z)) {
                PressZoneLocked(z);
                SetZoneButtonLocked(z, true);
                QueueKey(z, true);
            }
        }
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
            // Travel: stick_r * travel is full scale. Beyond it, clamp to 1.0.
            const float travel = std::max(0.1f, cfg.stick_travel);
            dx /= travel;  dy /= travel;
            dx = std::clamp(dx, -1.f, 1.f);
            dy = std::clamp(dy, -1.f, 1.f);
            ApplyStickDeadzone(dx, dy, cfg.stick_deadzone);
            m_current_state.left_x  = dx;
            m_current_state.left_y  = -dy;
            break;
        }
        case VirtualZone::RightStick: {
            float dx = (tx - L.right_stick.x) / L.stick_r;
            float dy = (ty - L.right_stick.y) / L.stick_r;
            dx = std::clamp(dx, -1.f, 1.f);
            dy = std::clamp(dy, -1.f, 1.f);
            // Travel: stick_r * travel is full scale. Beyond it, clamp to 1.0.
            const float travel = std::max(0.1f, cfg.stick_travel);
            dx /= travel;  dy /= travel;
            dx = std::clamp(dx, -1.f, 1.f);
            dy = std::clamp(dy, -1.f, 1.f);
            ApplyStickDeadzone(dx, dy, cfg.stick_deadzone);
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
        case VirtualZone::LT: {
            if (L.racing_pedals) {
                // Vertical analog pedal: pressure from the touch's Y position
                // inside the pedal box (higher on the pedal = stronger). This is
                // how a real throttle/brake feels, instead of a binary on/off.
                const float top = L.lt.y - L.pedal_h * 0.5f;
                const float bottom = L.lt.y + L.pedal_h * 0.5f;
                const float span = std::max(1.0f, bottom - top);
                float p = (bottom - ty) / span;  // 1.0 at top, 0.0 at bottom
                p = std::clamp(p, 0.0f, 1.0f);
                if (p < 0.02f) p = 0.0f;         // dead zone at the very bottom
                m_current_state.left_trigger = std::max(m_current_state.left_trigger, p);
            } else {
                m_current_state.left_trigger = 1.0f;
            }
            break;
        }
        case VirtualZone::RT: {
            if (L.racing_pedals) {
                const float top = L.rt.y - L.pedal_h * 0.5f;
                const float bottom = L.rt.y + L.pedal_h * 0.5f;
                const float span = std::max(1.0f, bottom - top);
                float p = (bottom - ty) / span;
                p = std::clamp(p, 0.0f, 1.0f);
                if (p < 0.02f) p = 0.0f;
                m_current_state.right_trigger = std::max(m_current_state.right_trigger, p);
            } else {
                m_current_state.right_trigger = 1.0f;
            }
            break;
        }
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
    {
        // Only publish the values here. This runs on the guest thread
        // (XInputSetState) while the UI thread draws and the host loop updates:
        // scanning for devices here —SDL_GetJoysticks/SDL_GetGamepads and, worse,
        // SDL_OpenGamepad when none was open yet— held the state lock across SDL
        // work on every vibration call and could stall both. It also "worked"
        // with no pad at all, reporting success to the guest.
        std::lock_guard<std::mutex> lk(m_mutex);
        m_current_state.left_motor  = left;
        m_current_state.right_motor = right;
    }

    // Rumble only an already-open physical pad or raw joystick. Both handles
    // are opened/closed by Update() under m_sdl_mutex; off the pad this is a
    // no-op and the SDL call is made outside both locks.
    SDL_Gamepad* gamepad = nullptr;
    SDL_Joystick* raw = nullptr;
    {
        std::lock_guard<std::mutex> slk(m_sdl_mutex);
        gamepad = m_gamepad;
        raw = m_raw_joystick;
    }
    const uint16_t low = static_cast<uint16_t>(left * 0xFFFF);
    const uint16_t high = static_cast<uint16_t>(right * 0xFFFF);
    const uint32_t duration = (left > 0.0f || right > 0.0f) ? 1000 : 0;
    if (gamepad) {
        SDL_RumbleGamepad(gamepad, low, high, duration);
    } else if (raw) {
        SDL_RumbleJoystick(raw, low, high, duration);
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