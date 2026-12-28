// MCLA - Game Hook Stubs Implementation
// Generated for M3 milestone
// Stub implementations that allow the app to run on Android
// Real implementations ported from LARecomp/mcla-recomp reference source

#include "game_hooks.h"
#include "config.h"
#include "gamepad_manager.h"
#include "guest_memory.h"
#include <SDL3/SDL.h>
#include <rex/runtime.h>
#include <rex/cvar.h>
#include <rex/memory.h>
#include <rex/system/xtypes.h>
#include <rex/chrono/clock.h>
#include <rex/system/thread_state.h>
#include <array>
#include <atomic>
#include <algorithm>
#include <cstdio>
#include <map>
#include <filesystem>
#include <mutex>
#include <chrono>
#include <utility>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <thread>
#include <unordered_set>
#include <vector>
#include <string>

// Interruptor de rendimiento: apaga las fases de sombra del juego (cascadas del
// sol y la sombra de noche/mezcla) limpiando su máscara de fases del renderer.
// Se enciende desde `cvar_overrides` en config.json o, cuando esté cableado,
// desde el menú de Gráficos.
REXCVAR_DEFINE_BOOL(mcla_no_shadows, false, "MCLA",
                    "Apagar las fases de sombra del juego (menos draws por frame)");

// Opciones de desarrollo del juego (tabla de 541 nodos) portadas de LAReComp.
// Se leen en inicio o al cargar el mundo, así que se reafirman cada frame.
REXCVAR_DEFINE_BOOL(mcla_no_trees, false, "MCLA",
                    "Sin vegetacion: salta el parseo de arboles y arbustos (menos draws)");
REXCVAR_DEFINE_BOOL(mcla_no_impostors, false, "MCLA",
                    "Sin objetivos de impostores (ahorra 4 render targets y sus pases)");
REXCVAR_DEFINE_BOOL(mcla_fast_vehicle_shadows, false, "MCLA",
                    "Sombra barata de los coches (se lee en cada draw de sombra de coche)");
REXCVAR_DEFINE_BOOL(mcla_no_race_shadows, false, "MCLA",
                    "Sin sombras de los sistemas de carrera");
REXCVAR_DEFINE_BOOL(mcla_no_fs_blur, false, "MCLA",
                    "Sin el objeto de desenfoque a pantalla completa");
REXCVAR_DEFINE_BOOL(mcla_no_ao, false, "MCLA",
                    "Sin oclusion ambiental (opcion de desarrollo 'noao')");
REXCVAR_DEFINE_BOOL(mcla_no_particles, false, "MCLA",
                    "Sin particulas (opcion de desarrollo 'noparticles')");
REXCVAR_DEFINE_BOOL(mcla_no_props, false, "MCLA",
                    "Sin props de escena (opcion de desarrollo 'noprops')");
REXCVAR_DEFINE_BOOL(mcla_no_ambient_layer, false, "MCLA",
                    "Sin capa ambiental (opcion de desarrollo 'noambientlayer')");

// Cierra las tres compuertas de aparición ambiental (tráfico, peatones y coches
// aparcados). Menos coches y viandantes es menos geometría que dibujar.
REXCVAR_DEFINE_BOOL(mcla_no_ambient_spawn, false, "MCLA",
                    "No dejar aparecer tráfico, peatones ni coches aparcados");

// Escala de la distancia de LOD de los coches de tráfico, en porcentaje. 100 no
// toca nada; por debajo, los coches pasan antes a su modelo pobre (menos draws).
REXCVAR_DEFINE_UINT32(mcla_traffic_lod_pct, 100, "MCLA",
                      "Distancia de LOD del tráfico en porcentaje (100 = la del juego)");

// Diagnóstico: cada ~2 s vuelca lo que el juego tiene en las zonas ambientales.
REXCVAR_DEFINE_BOOL(mcla_ambient_probe, false, "MCLA",
                    "Volcar las zonas ambientales (densidades y compuertas) al log");

// Densidad ambiental de las zonas (peatones, aparcados, tráfico), en porcentaje
// sobre lo que trae el juego. 100 no toca nada; por encima hay más gente y más
// coches, por debajo menos.
REXCVAR_DEFINE_UINT32(mcla_ambient_density_pct, 100, "MCLA",
                      "Densidad ambiental en porcentaje (100 = la del juego)");

// Trazas de audio (MCLA_AudioTrace / MCLA_VoiceTrace / MCLA_WaitTrace):
// apagadas por defecto; con la cvar en 1 salen los logs de siempre.
REXCVAR_DEFINE_BOOL(mcla_audio_trace, false, "MCLA",
                    "Logs de traza del motor de audio y esperas (MCLA_AudioTrace/VoiceTrace)");
static bool MclaAudioTraceOn() { return REXCVAR_GET(mcla_audio_trace); }
// Mapa de senales por hilo/handle (MCLA_Signals2s): caro por llamada, apagado.
REXCVAR_DEFINE_BOOL(mcla_signal_trace, false, "MCLA",
                    "Recuento por hilo/handle de rex_sub_821C9108 (candado + mapa + gettid por llamada)");

// Logs each stub hook name at most once. Stub hooks are called from the guest
// hot path (sometimes every frame); a plain SDL_Log here floods logcat and
// hides real diagnostics. This keeps a one-line "stub installed" trace per hook.
static void LogStubOnce(const char* name) {
    static std::mutex m;
    static std::unordered_set<std::string> seen;
    std::lock_guard<std::mutex> lk(m);
    if (seen.emplace(name).second) {
        SDL_Log("[Stub] %s (no-op on Android)", name);
    }
}

// ── Android guest input bridge ─────────────────────────────────────────────
// Addresses and register roles come from m2-codegen/larecomp_config.toml and
// the LARecomp reference (src/mc_engine/keyboard_native.cpp,
// src/mc_engine/hooks/script_input.cpp). The guest's ioMapper reads
// byte_82905538[256] (published from byte_82905738[256] by sub_82614C70) for
// type-0 keyboard entries, and each pad record at 0x82905388 + 64 * padIndex
// holds a 32-bit button mask at +8. Android key events are fed through
// FeedGuestKey() from jni_bridge.cpp; GamepadManager supplies the virtual /
// physical pad state.

namespace {

constexpr uint32_t kGuestVkToScancode = 0x82825050u;  // byte_82825050[256]
constexpr uint32_t kGuestKeysPending = 0x82905738u;   // byte_82905738[256]
constexpr uint32_t kGuestPadBase = 0x82905388u;       // 0x82905388 + 64 * pad
constexpr uint32_t kGuestPadBits = 8u;                // +8: button mask
constexpr uint32_t kGuestScriptThread = 0x828DA3BCu;  // scrThread::Run thread
constexpr uint32_t kGuestScriptThreadPc = 16u;

// Guest heap range (same as LARecomp's HeapPtr): the Xbox 360 heap is not
// confined to the XEX image range checked by mcla::IsGuestPtr().
bool GuestHeapPtr(uint32_t ea) { return ea >= 0x40000000u && ea < 0xE0000000u; }

// Guest pad button bits (rage's mask, NOT XInput's bit order).
constexpr uint32_t kPadLT = 0x0001u, kPadRT = 0x0002u;
constexpr uint32_t kPadLB = 0x0004u, kPadRB = 0x0008u;
constexpr uint32_t kPadY = 0x0010u, kPadB = 0x0020u, kPadA = 0x0040u, kPadX = 0x0080u;
constexpr uint32_t kPadBack = 0x0100u, kPadLThumb = 0x0200u, kPadRThumb = 0x0400u;
constexpr uint32_t kPadStart = 0x0800u;
constexpr uint32_t kPadUp = 0x1000u, kPadRight = 0x2000u, kPadDown = 0x4000u, kPadLeft = 0x8000u;

// Windows VK codes for the Android keys MapAndroidKey() accepts.
constexpr uint16_t kVkUp = 0x26u, kVkDown = 0x28u, kVkLeft = 0x25u, kVkRight = 0x27u;
constexpr uint16_t kVkReturn = 0x0Du, kVkEscape = 0x1Bu;
constexpr uint16_t kVkLShift = 0xA0u, kVkRShift = 0xA1u;
constexpr uint16_t kVkTab = 0x09u, kVkBackspace = 0x08u, kVkSpace = 0x20u;

// PS/2 set-1 (DirectInput) scancodes for A..Z, used when the guest's
// byte_82825050 table has no entry for a hardware keyboard key.
constexpr uint8_t kLetterScancodes[26] = {
    0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32,
    0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C,
};

uint8_t DefaultScancode(uint16_t vk) {
    switch (vk) {
        case kVkUp: return 0x48;
        case kVkDown: return 0x50;
        case kVkLeft: return 0x4B;
        case kVkRight: return 0x4D;
        case kVkReturn: return 0x1C;
        case kVkEscape: return 0x01;
        case kVkTab: return 0x0F;
        case kVkBackspace: return 0x0E;
        case kVkSpace: return 0x39;
        case kVkLShift: return 0x2A;
        case kVkRShift: return 0x36;
        default: break;
    }
    if (vk == '0') return 0x0B;
    if (vk >= '1' && vk <= '9') return static_cast<uint8_t>(0x02 + (vk - '1'));
    if (vk >= 'A' && vk <= 'Z') return kLetterScancodes[vk - 'A'];
    return 0;
}

uint8_t GuestScancode(uint16_t vk) {
    if (vk >= 256) return 0;
    const uint8_t mapped = mcla::ReadGuestU8(kGuestVkToScancode + vk);
    return mapped ? mapped : DefaultScancode(vk);
}

struct GuestKeyLatch {
    std::mutex mutex;
    std::array<uint8_t, 256> held{};
    std::array<uint8_t, 256> tap{};       // down since the last poll (survives quick taps)
    std::array<uint8_t, 256> published{}; // last value written to byte_82905738
    std::array<uint8_t, 256> just{};      // went down in this poll (for key capture)
};

GuestKeyLatch& GetGuestKeyLatch() {
    static GuestKeyLatch latch;
    return latch;
}

std::atomic<bool> g_game_entered{false};

// Publish the held keys and taps into the guest's pending-key table. Called
// from Hook_KeyboardFeed just before sub_82614C70 copies it for the ioMapper.
void PublishGuestKeys(uint8_t* base) {
    auto& k = GetGuestKeyLatch();
    std::lock_guard<std::mutex> lk(k.mutex);
    for (uint8_t& j : k.just) j = 0;
    std::array<bool, 256> now{};
    for (uint16_t vk = 1; vk < 256; ++vk) {
        if (!k.held[vk] && !k.tap[vk]) continue;
        k.tap[vk] = 0;
        const uint8_t sc = GuestScancode(vk);
        if (sc) now[sc] = true;
    }
    for (int sc = 1; sc < 256; ++sc) {
        const bool down = now[sc];
        if (down && !k.published[sc]) k.just[sc] = 1;
        if (down != (k.published[sc] != 0)) {
            base[kGuestKeysPending + sc] = down ? 0x80 : 0;
            k.published[sc] = down ? 1 : 0;
        }
    }
}

// Menu key bits contributed by the host keyboard before the game is entered:
// title/sign-in screens read the raw pad bits instead of a UI mapper.
uint32_t HostMenuKeyBits() {
    uint32_t bits = 0;
    auto& k = GetGuestKeyLatch();
    std::lock_guard<std::mutex> lk(k.mutex);
    auto pressed = [&](uint16_t vk) { return k.held[vk] || k.tap[vk]; };
    if (pressed(kVkReturn)) bits |= kPadA;
    if (pressed(kVkEscape)) bits |= kPadB;
    if (pressed(kVkUp)) bits |= kPadUp;
    if (pressed(kVkDown)) bits |= kPadDown;
    if (pressed(kVkLeft)) bits |= kPadLeft;
    if (pressed(kVkRight)) bits |= kPadRight;
    return bits;
}

uint32_t HostPadBits(const mcla::GamepadState& s) {
    uint32_t bits = 0;
    if (s.a) bits |= kPadA;
    if (s.b) bits |= kPadB;
    if (s.x) bits |= kPadX;
    if (s.y) bits |= kPadY;
    if (s.lb) bits |= kPadLB;
    if (s.rb) bits |= kPadRB;
    if (s.back) bits |= kPadBack;
    if (s.start) bits |= kPadStart;
    if (s.lstick) bits |= kPadLThumb;
    if (s.rstick) bits |= kPadRThumb;
    if (s.dpad_y > 0) bits |= kPadUp;
    if (s.dpad_y < 0) bits |= kPadDown;
    if (s.dpad_x < 0) bits |= kPadLeft;
    if (s.dpad_x > 0) bits |= kPadRight;
    return bits;
}

int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Script press latch: a script thread looks at the pad every few updates, so a
// press that lands in an update it skips is gone before its next look. Each
// (thread, pc, object, button/action) remembers the last look; a button that is
// down now, was up then and was not reported pressed is told once.
struct ScriptLook {
    uint32_t thread = 0;
    uint32_t pc = 0;
    uint32_t object = 0;
    uint32_t what = 0;
    bool down = false;
    int64_t at_ms = 0;
};
constexpr int kScriptLooks = 128;
constexpr int64_t kScriptLatchMs = 500;  // covers the slow Android guest frame step

struct ScriptLatch {
    std::mutex mutex;
    std::array<ScriptLook, kScriptLooks> looks{};
    int next = 0;
};

ScriptLatch& GetScriptLatch() {
    static ScriptLatch latch;
    return latch;
}

void ScriptRefused() {
    const uint8_t* base = mcla::GetMembase();
    if (!base) return;
    const uint32_t thread = mcla::ReadGuestBE32(kGuestScriptThread);
    const uint32_t pc = thread ? mcla::ReadGuestBE32(thread + kGuestScriptThreadPc) : 0;
    auto& s = GetScriptLatch();
    std::lock_guard<std::mutex> lk(s.mutex);
    for (ScriptLook& l : s.looks) {
        if (l.at_ms != 0 && l.thread == thread && l.pc == pc) l.at_ms = 0;
    }
}

bool ScriptLookLatch(uint32_t object, uint32_t what, bool down, bool pressed) {
    const uint8_t* base = mcla::GetMembase();
    if (!base) return false;
    const uint32_t thread = mcla::ReadGuestBE32(kGuestScriptThread);
    const uint32_t pc = thread ? mcla::ReadGuestBE32(thread + kGuestScriptThreadPc) : 0;
    const int64_t now = NowMs();
    auto& s = GetScriptLatch();
    std::lock_guard<std::mutex> lk(s.mutex);
    ScriptLook* look = nullptr;
    for (ScriptLook& l : s.looks) {
        if (l.at_ms != 0 && l.thread == thread && l.pc == pc &&
            l.object == object && l.what == what) {
            look = &l;
            break;
        }
    }
    if (!look) {
        look = &s.looks[s.next];
        s.next = (s.next + 1) % kScriptLooks;
        look->thread = thread;
        look->pc = pc;
        look->object = object;
        look->what = what;
        look->down = down;
        look->at_ms = now;
        return false;
    }
    const bool tell = !pressed && down && !look->down && (now - look->at_ms) <= kScriptLatchMs;
    look->down = down;
    look->at_ms = now;
    return tell;
}

void AnswerScriptButton(rex::ppc::Register& answer, uint32_t object,
                        uint32_t button, uint32_t new_mask) {
    const bool down = button < 32 && ((new_mask >> button) & 1u) != 0;
    const uint32_t host_bits = g_game_entered.load(std::memory_order_relaxed)
                                   ? 0u : HostMenuKeyBits();
    const bool key_down = button < 32 && ((host_bits >> button) & 1u) != 0;
    if (ScriptLookLatch(object, button, down || key_down, answer.u32 != 0)) {
        answer.u64 = 1;
    }
}

thread_local uint32_t t_script_controls = 0;
thread_local uint32_t t_script_action = 0;

void ActionAnswered(rex::ppc::Register& answer) {
    const uint32_t controls = t_script_controls;
    const uint32_t action = t_script_action;
    t_script_controls = 0;
    if (!controls) return;
    const uint8_t* base = mcla::GetMembase();
    if (!base) return;
    const uint32_t records = mcla::ReadGuestBE32(controls + 12);
    if (!GuestHeapPtr(records)) return;
    const uint32_t rec = records + 12u * action;
    if (!GuestHeapPtr(rec)) return;
    const bool down = ((base[rec + 0] ^ base[rec + 2]) & 0x80u) != 0;
    if (ScriptLookLatch(controls, action, down, (answer.u32 & 0xFFu) != 0)) {
        answer.u64 = 1;
    }
}

}  // namespace

void FeedGuestKey(uint16_t vk, bool down) {
    if (vk == 0 || vk >= 256) return;
    auto& k = GetGuestKeyLatch();
    std::lock_guard<std::mutex> lk(k.mutex);
    if (down) {
        k.held[vk] = 1;
        k.tap[vk] = 1;
    } else {
        k.held[vk] = 0;
    }
}

// ── Voice-object flag watch ────────────────────────────────────────────────
// ctx_setup (0x823EDF00) returns 1 immediately when bit 0x20000 of voice+4 is
// already set. Watch writes to that word and report the guest LR so we can
// find the caller that sets it before create_context runs.
struct WatchedVoiceWord {
    uint32_t guest_address = 0;
    uint32_t physical_address = 0;
    uint32_t last_value = 0;
};
struct VoiceFlagWatchState {
    rex::memory::Memory* memory = nullptr;
    uint32_t physical_page = 0;
    std::atomic<uint32_t> hits{0};
    std::vector<WatchedVoiceWord> words;
};
static VoiceFlagWatchState g_voice_watch;

static std::pair<uint32_t, uint32_t> VoiceFlagWriteWatch(void* context_ptr,
                                                         uint32_t physical_start,
                                                         uint32_t length, bool exact_range) {
    (void)exact_range;
    auto* watch = static_cast<VoiceFlagWatchState*>(context_ptr);
    if (!watch) return {0, UINT32_MAX};
    auto* thread = rex::runtime::ThreadState::Get();
    const uint32_t lr = thread ? static_cast<uint32_t>(thread->context()->lr) : 0;
    for (auto& word : watch->words) {
        if ((word.physical_address & ~0xFFFu) != physical_start) continue;
        const uint32_t value = mcla::ReadGuestBE32(word.guest_address);
        if (value == word.last_value) continue;
        word.last_value = value;
        if (watch->hits++ < 80) {
            SDL_Log("[MCLA_VoiceWatch] HIT guest=0x%08X val=0x%08X lr=0x%08X len=%u",
                    word.guest_address, value, lr, length);
        }
    }
    return {0, UINT32_MAX};
}

static void ArmVoiceFlagWatch(uint32_t guest_address, const char* from) {
    if (g_voice_watch.hits.load(std::memory_order_relaxed) >= 80) return;
    auto* runtime = rex::Runtime::instance();
    if (!runtime || !mcla::IsGuestPtr(guest_address)) return;
    auto* memory = runtime->memory();
    if (!memory) return;
    if (!g_voice_watch.memory) {
        g_voice_watch.memory = memory;
        memory->RegisterPhysicalMemoryInvalidationCallback(VoiceFlagWriteWatch, &g_voice_watch);
        SDL_Log("[MCLA_VoiceWatch] armed by %s", from);
    }
    for (const auto& word : g_voice_watch.words) {
        if (word.guest_address == guest_address) return;
    }
    const uint32_t physical = memory->GetPhysicalAddress(guest_address);
    if (physical == UINT32_MAX) return;
    g_voice_watch.words.push_back(
        {guest_address, physical, mcla::ReadGuestBE32(guest_address)});
    SDL_Log("[MCLA_VoiceWatch] add guest=0x%08X phys=0x%08X value=0x%08X", guest_address,
            physical, g_voice_watch.words.back().last_value);
    const uint32_t page = physical & ~0xFFFu;
    if (page != g_voice_watch.physical_page) {
        g_voice_watch.physical_page = page;
        memory->EnablePhysicalMemoryAccessCallbacks(physical, 4, true, false);
    }
}

// Inclusive per-second timing of the frame tick chain (821BD7C0 -> 82131790 ->
// 82131508 -> 82305D00 -> 823057E8 -> 821C90C0) to see which call eats the
// ~590 ms per guest frame.
#define MCLA_TIMED_WRAPPER(fn)                                                        \
    extern "C" void __imp__##fn(PPCContext& ctx, uint8_t* base);                      \
    extern "C" void fn(PPCContext& ctx, uint8_t* base) {                              \
        static double sum_ms = 0.0, max_ms = 0.0;                                     \
        static uint32_t calls = 0;                                                    \
        static auto last = std::chrono::steady_clock::now();                          \
        const auto t0 = std::chrono::steady_clock::now();                             \
        __imp__##fn(ctx, base);                                                       \
        const double ms =                                                             \
            std::chrono::duration<double, std::milli>(                                \
                std::chrono::steady_clock::now() - t0).count();                       \
        sum_ms += ms;                                                                 \
        if (ms > max_ms) max_ms = ms;                                                 \
        ++calls;                                                                      \
        const auto now = std::chrono::steady_clock::now();                            \
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count() >= 2000) { \
            SDL_Log("[MCLA_TickProf] %s calls=%u avg=%.3f ms max=%.2f ms", #fn,       \
                    calls, sum_ms / calls, max_ms);                                   \
            sum_ms = 0.0; max_ms = 0.0; calls = 0; last = now;                        \
        }                                                                             \
    }

MCLA_TIMED_WRAPPER(rex_sub_821BD7C0)
MCLA_TIMED_WRAPPER(rex_sub_82131790)
MCLA_TIMED_WRAPPER(rex_sub_82131508)
MCLA_TIMED_WRAPPER(rex_sub_82305D00)
MCLA_TIMED_WRAPPER(rex_sub_822A39C8)
MCLA_TIMED_WRAPPER(rex_sub_821CE490)
MCLA_TIMED_WRAPPER(rex_sub_8260EBB8)
MCLA_TIMED_WRAPPER(rex_sub_8260D8C8)
MCLA_TIMED_WRAPPER(rex_sub_82322DE0)
MCLA_TIMED_WRAPPER(rex_sub_82322C78)
MCLA_TIMED_WRAPPER(rex_sub_82313F38)
MCLA_TIMED_WRAPPER(rex_sub_823078D8)
MCLA_TIMED_WRAPPER(rex_sub_82135DB8)
// Llamadas por frame del bucle principal 82131508 (el update).
MCLA_TIMED_WRAPPER(rex_sub_82304708)
MCLA_TIMED_WRAPPER(rex_sub_822BF880)
MCLA_TIMED_WRAPPER(rex_sub_822C2EA8)
MCLA_TIMED_WRAPPER(rex_sub_822BF970)
MCLA_TIMED_WRAPPER(rex_sub_821FFC28)
MCLA_TIMED_WRAPPER(rex_sub_822C4EB8)
MCLA_TIMED_WRAPPER(rex_sub_822C4EC8)
MCLA_TIMED_WRAPPER(rex_sub_821776B8)
MCLA_TIMED_WRAPPER(rex_sub_821BDD28)
MCLA_TIMED_WRAPPER(rex_sub_821C0750)
MCLA_TIMED_WRAPPER(rex_sub_821C2FD8)
MCLA_TIMED_WRAPPER(rex_sub_821C31B8)
MCLA_TIMED_WRAPPER(rex_sub_821F9900)
MCLA_TIMED_WRAPPER(rex_sub_8226FD30)
MCLA_TIMED_WRAPPER(rex_sub_822BF110)
MCLA_TIMED_WRAPPER(rex_sub_822C1FA8)
MCLA_TIMED_WRAPPER(rex_sub_822C4BD8)
MCLA_TIMED_WRAPPER(rex_sub_822C52C8)
MCLA_TIMED_WRAPPER(rex_sub_822E5B00)
MCLA_TIMED_WRAPPER(rex_sub_823042D8)
MCLA_TIMED_WRAPPER(rex_sub_82304330)
MCLA_TIMED_WRAPPER(rex_sub_82305690)
MCLA_TIMED_WRAPPER(rex_sub_82305740)
// 826ED250 -> 826E0438 (bucle de estados) y callees.
MCLA_TIMED_WRAPPER(rex_sub_826E0438)
MCLA_TIMED_WRAPPER(rex_sub_826DEAF8)
MCLA_TIMED_WRAPPER(rex_sub_826DE7F8)
MCLA_TIMED_WRAPPER(rex_sub_826DFCF8)
MCLA_TIMED_WRAPPER(rex_sub_826DE670)
MCLA_TIMED_WRAPPER(rex_sub_826E0248)
MCLA_TIMED_WRAPPER(rex_sub_826DF260)
MCLA_TIMED_WRAPPER(rex_sub_826DEC48)
MCLA_TIMED_WRAPPER(rex_sub_826DE730)
MCLA_TIMED_WRAPPER(rex_sub_826E02F0)
MCLA_TIMED_WRAPPER(rex_sub_826DED18)
MCLA_TIMED_WRAPPER(rex_sub_826DE5E0)
MCLA_TIMED_WRAPPER(rex_sub_826DEE58)
MCLA_TIMED_WRAPPER(rex_sub_826DEEC8)
MCLA_TIMED_WRAPPER(rex_sub_826DEF48)
MCLA_TIMED_WRAPPER(rex_sub_826E0390)
// 826E8EC8 (2078 llamadas, 106,9 ms) y sus callees.
MCLA_TIMED_WRAPPER(rex_sub_826E8EC8)
MCLA_TIMED_WRAPPER(rex_sub_826E5AB8)
MCLA_TIMED_WRAPPER(rex_sub_826FB758)
MCLA_TIMED_WRAPPER(rex_sub_826E5950)
MCLA_TIMED_WRAPPER(rex_sub_826E7BA8)
MCLA_TIMED_WRAPPER(rex_sub_826E8A88)
MCLA_TIMED_WRAPPER(rex_sub_826E8BF0)
MCLA_TIMED_WRAPPER(rex_sub_826E6D90)
// 826D75D8 (12,4 ms/llamada) y sus callees.
MCLA_TIMED_WRAPPER(rex_sub_826D5AC8)
MCLA_TIMED_WRAPPER(rex_sub_826D72C8)
MCLA_TIMED_WRAPPER(rex_sub_826D7318)
MCLA_TIMED_WRAPPER(rex_sub_8257FCE0)
MCLA_TIMED_WRAPPER(rex_sub_822F10D0)
MCLA_TIMED_WRAPPER(rex_sub_826DBAA0)
MCLA_TIMED_WRAPPER(rex_sub_826F05C8)
MCLA_TIMED_WRAPPER(rex_sub_8273E2F8)
MCLA_TIMED_WRAPPER(rex_sub_8273E7E8)
MCLA_TIMED_WRAPPER(rex_sub_826D60A0)
MCLA_TIMED_WRAPPER(rex_sub_826ED250)
MCLA_TIMED_WRAPPER(rex_sub_826F0240)
MCLA_TIMED_WRAPPER(rex_sub_826F79F0)
MCLA_TIMED_WRAPPER(rex_sub_826D5B30)
MCLA_TIMED_WRAPPER(rex_sub_826E98A8)
MCLA_TIMED_WRAPPER(rex_sub_82576978)
MCLA_TIMED_WRAPPER(rex_sub_826DC630)
// 822C7870 -> virtual 8258D1A0 y sus callees directos.
MCLA_TIMED_WRAPPER(rex_sub_8258D1A0)
MCLA_TIMED_WRAPPER(rex_sub_8258B388)
MCLA_TIMED_WRAPPER(rex_sub_8258A788)
MCLA_TIMED_WRAPPER(rex_sub_8258D0E8)
// 8258D1A0 -> virtual 8258E4D0 -> 8258D9F0 / 82588278 / 82588220.
MCLA_TIMED_WRAPPER(rex_sub_8258E4D0)
MCLA_TIMED_WRAPPER(rex_sub_8258D9F0)
MCLA_TIMED_WRAPPER(rex_sub_82588278)
MCLA_TIMED_WRAPPER(rex_sub_82588220)
// 8258D9F0 (1381 líneas): callees directos.
MCLA_TIMED_WRAPPER(rex_sub_82587E60)
MCLA_TIMED_WRAPPER(rex_sub_8258D3F8)
MCLA_TIMED_WRAPPER(rex_sub_8258D388)
MCLA_TIMED_WRAPPER(rex_sub_8256CC60)
MCLA_TIMED_WRAPPER(rex_sub_8261E890)
MCLA_TIMED_WRAPPER(rex_sub_8261E810)
MCLA_TIMED_WRAPPER(rex_sub_825D9B60)
MCLA_TIMED_WRAPPER(rex_sub_825D80E0)
MCLA_TIMED_WRAPPER(rex_sub_8258D5F0)
MCLA_TIMED_WRAPPER(rex_sub_8258B210)
MCLA_TIMED_WRAPPER(rex_sub_8244D150)
// 8258D5F0 -> 821C4338 -> 8244EDF8 / 821C4278.
MCLA_TIMED_WRAPPER(rex_sub_821C4338)
MCLA_TIMED_WRAPPER(rex_sub_8244EDF8)
MCLA_TIMED_WRAPPER(rex_sub_821C4278)
// 825BFD20 (531 líneas, virtual de 8258D9F0) y sus callees.
MCLA_TIMED_WRAPPER(rex_sub_825BFD20)
MCLA_TIMED_WRAPPER(rex_sub_821C8F70)
MCLA_TIMED_WRAPPER(rex_sub_821C8F08)
MCLA_TIMED_WRAPPER(rex_sub_82130528)
MCLA_TIMED_WRAPPER(sub_82130000)
MCLA_TIMED_WRAPPER(rex_sub_825BF438)
MCLA_TIMED_WRAPPER(rex_sub_825BF040)
MCLA_TIMED_WRAPPER(rex_sub_8256F958)
MCLA_TIMED_WRAPPER(rex_sub_8256CCB0)
MCLA_TIMED_WRAPPER(rex_sub_82203388)
MCLA_TIMED_WRAPPER(rex_sub_821C4B00)
// 826E5AB8 -> 826EA968 (491 líneas) / 826E4DB0 / 826F9EA8 y sus callees.
MCLA_TIMED_WRAPPER(rex_sub_826EA968)
MCLA_TIMED_WRAPPER(rex_sub_826E4DB0)
MCLA_TIMED_WRAPPER(rex_sub_826F9EA8)
MCLA_TIMED_WRAPPER(rex_sub_826D50E8)
MCLA_TIMED_WRAPPER(rex_sub_82796BA8)
MCLA_TIMED_WRAPPER(rex_sub_826EDF18)
MCLA_TIMED_WRAPPER(rex_sub_826EA240)
MCLA_TIMED_WRAPPER(rex_sub_826EA190)
MCLA_TIMED_WRAPPER(rex_sub_826E9AD0)
MCLA_TIMED_WRAPPER(rex_sub_826E9A40)
MCLA_TIMED_WRAPPER(rex_sub_826E98D8)
MCLA_TIMED_WRAPPER(rex_sub_826E94E8)
MCLA_TIMED_WRAPPER(rex_sub_826E9468)
MCLA_TIMED_WRAPPER(rex_sub_826F9E50)
MCLA_TIMED_WRAPPER(rex_sub_82588D90)
// Hilo de render (82305E38): lo que hace por frame y lo que espera.
MCLA_TIMED_WRAPPER(rex_sub_82178950)
MCLA_TIMED_WRAPPER(rex_sub_82178990)
MCLA_TIMED_WRAPPER(rex_sub_8217C658)
MCLA_TIMED_WRAPPER(rex_sub_821C3048)
MCLA_TIMED_WRAPPER(rex_sub_821C91B8)
MCLA_TIMED_WRAPPER(rex_sub_8218A4E8)
MCLA_TIMED_WRAPPER(rex_sub_8217BE78)
MCLA_TIMED_WRAPPER(rex_sub_8217BDE8)
MCLA_TIMED_WRAPPER(rex_sub_82179950)
// Frame de render: 82131008 (destino de 821C3048) y sus callees.
MCLA_TIMED_WRAPPER(rex_sub_82131008)
MCLA_TIMED_WRAPPER(rex_sub_823043F8)
MCLA_TIMED_WRAPPER(rex_sub_82304398)
MCLA_TIMED_WRAPPER(rex_sub_82304348)
MCLA_TIMED_WRAPPER(rex_sub_822C0980)
MCLA_TIMED_WRAPPER(rex_sub_822BF208)
MCLA_TIMED_WRAPPER(rex_sub_821FC008)
// Callees de 82304398 y 822C0980 (los dos trozos del frame de render).
MCLA_TIMED_WRAPPER(rex_sub_82189E80)
MCLA_TIMED_WRAPPER(rex_sub_822F24B0)
MCLA_TIMED_WRAPPER(rex_sub_8217F768)
MCLA_TIMED_WRAPPER(rex_sub_822C5348)
MCLA_TIMED_WRAPPER(rex_sub_82371368)
MCLA_TIMED_WRAPPER(rex_sub_8236FCE8)
MCLA_TIMED_WRAPPER(rex_sub_8236F910)
MCLA_TIMED_WRAPPER(rex_sub_823061D0)
MCLA_TIMED_WRAPPER(rex_sub_82305A00)
MCLA_TIMED_WRAPPER(rex_sub_82304620)
MCLA_TIMED_WRAPPER(rex_sub_82304610)
MCLA_TIMED_WRAPPER(rex_sub_823045E0)
MCLA_TIMED_WRAPPER(rex_sub_82304428)
MCLA_TIMED_WRAPPER(rex_sub_822E6408)
MCLA_TIMED_WRAPPER(rex_sub_822CC8C8)
MCLA_TIMED_WRAPPER(rex_sub_822CC5E0)
MCLA_TIMED_WRAPPER(rex_sub_821FD640)
MCLA_TIMED_WRAPPER(rex_sub_821F7D68)
MCLA_TIMED_WRAPPER(rex_sub_8217FFF8)
// grcDevice_EndFrame (el frame de render cierra aqui: 41,9 ms/frame).
MCLA_TIMED_WRAPPER(grcDevice_EndFrame)
MCLA_TIMED_WRAPPER(grcDevice_EndTiledRendering)
MCLA_TIMED_WRAPPER(rex_sub_82415DC8)
MCLA_TIMED_WRAPPER(rex_sub_82419E90)
MCLA_TIMED_WRAPPER(rex_sub_82417E88)
MCLA_TIMED_WRAPPER(rex_sub_82417C70)
MCLA_TIMED_WRAPPER(rex_sub_824179B8)
MCLA_TIMED_WRAPPER(rex_sub_82415EE8)
MCLA_TIMED_WRAPPER(rex_sub_82410F88)
MCLA_TIMED_WRAPPER(rex_sub_8218BAA0)
MCLA_TIMED_WRAPPER(rex_sub_82189CE0)
// 822E6408 (37 ms/frame): sus cuatro callees y descendencia.
MCLA_TIMED_WRAPPER(rex_sub_82612348)
MCLA_TIMED_WRAPPER(rex_sub_82612C70)
MCLA_TIMED_WRAPPER(sub_82179288)
MCLA_TIMED_WRAPPER(rex_sub_822F0F38)
MCLA_TIMED_WRAPPER(rex_sub_8218AEF8)
MCLA_TIMED_WRAPPER(rex_sub_822F4E60)
MCLA_TIMED_WRAPPER(rex_sub_8241E428)
MCLA_TIMED_WRAPPER(rex_sub_824225E0)
MCLA_TIMED_WRAPPER(rex_sub_822E60E0)
MCLA_TIMED_WRAPPER(rex_sub_82189E20)
MCLA_TIMED_WRAPPER(rex_sub_82189EE0)
MCLA_TIMED_WRAPPER(rex_sub_82177DF0)
// Resto de callees de 822E6408 (750 líneas, 5 indirectas).
MCLA_TIMED_WRAPPER(rex_sub_8241CB08)
MCLA_TIMED_WRAPPER(rex_sub_8241C7C0)
MCLA_TIMED_WRAPPER(rex_sub_822F7570)
MCLA_TIMED_WRAPPER(rex_sub_822F7550)
MCLA_TIMED_WRAPPER(rex_sub_822E5ED8)
MCLA_TIMED_WRAPPER(rex_sub_822E55D0)
MCLA_TIMED_WRAPPER(rex_sub_8217C088)
// Virtual de 822E6408: 822DABE8 (2,3 ms x9/frame) y 8230F8E0 (4,3 ms/frame).
MCLA_TIMED_WRAPPER(rex_sub_822DABE8)
MCLA_TIMED_WRAPPER(rex_sub_822DAAC8)
MCLA_TIMED_WRAPPER(rex_sub_822D5468)
MCLA_TIMED_WRAPPER(rex_sub_8230F8E0)
MCLA_TIMED_WRAPPER(rex_sub_823112C0)
MCLA_TIMED_WRAPPER(rex_sub_8217FED0)
MCLA_TIMED_WRAPPER(rex_sub_82311450)
MCLA_TIMED_WRAPPER(rex_sub_8230F3A0)
MCLA_TIMED_WRAPPER(rex_sub_8230AC20)
MCLA_TIMED_WRAPPER(rex_sub_822F3BA8)
MCLA_TIMED_WRAPPER(rex_sub_8230F608)
MCLA_TIMED_WRAPPER(rex_sub_822F1678)
MCLA_TIMED_WRAPPER(rex_sub_822F1098)
// 822DABE8 -> 822D5468 -> 822D9078 -> 822D8E50 y 8230F3A0 (381 líneas).
MCLA_TIMED_WRAPPER(rex_sub_822D9078)
MCLA_TIMED_WRAPPER(rex_sub_822D8E50)
MCLA_TIMED_WRAPPER(rex_sub_82190890)
MCLA_TIMED_WRAPPER(rex_sub_822D87B8)
MCLA_TIMED_WRAPPER(rex_sub_822D66E8)
MCLA_TIMED_WRAPPER(rex_sub_8218F8D0)
MCLA_TIMED_WRAPPER(rex_sub_823DBF10)
MCLA_TIMED_WRAPPER(rex_sub_8230E598)
MCLA_TIMED_WRAPPER(rex_sub_8230CF50)
MCLA_TIMED_WRAPPER(rex_sub_8230BAF0)
MCLA_TIMED_WRAPPER(rex_sub_8230AFC8)
MCLA_TIMED_WRAPPER(rex_sub_8230AF18)
MCLA_TIMED_WRAPPER(rex_sub_822E5B30)
// 822D87B8 (597 líneas) y 8230E598 (457 líneas): sus callees directos.
MCLA_TIMED_WRAPPER(rex_sub_822E5AD0)
MCLA_TIMED_WRAPPER(rex_sub_82187BE0)
MCLA_TIMED_WRAPPER(rex_sub_822E62C0)
MCLA_TIMED_WRAPPER(rex_sub_822E59E8)
MCLA_TIMED_WRAPPER(rex_sub_822D8350)
MCLA_TIMED_WRAPPER(rex_sub_82190BD8)
MCLA_TIMED_WRAPPER(rex_sub_82187BF0)
MCLA_TIMED_WRAPPER(rex_sub_8230E880)
MCLA_TIMED_WRAPPER(rex_sub_8230D2C0)
MCLA_TIMED_WRAPPER(rex_sub_8230B190)
// 822D8350 (656 líneas) y 8230E880 -> 8230BF50.
MCLA_TIMED_WRAPPER(rex_sub_822D7338)
MCLA_TIMED_WRAPPER(rex_sub_82190870)
MCLA_TIMED_WRAPPER(rex_sub_822F7338)
MCLA_TIMED_WRAPPER(rex_sub_822D69F0)
MCLA_TIMED_WRAPPER(rex_sub_8233A5A0)
MCLA_TIMED_WRAPPER(rex_sub_822F74F0)
MCLA_TIMED_WRAPPER(rex_sub_822F3918)
MCLA_TIMED_WRAPPER(rex_sub_82190880)
MCLA_TIMED_WRAPPER(rex_sub_822F7480)
MCLA_TIMED_WRAPPER(rex_sub_822DACF0)
MCLA_TIMED_WRAPPER(rex_sub_822DACC8)
MCLA_TIMED_WRAPPER(rex_sub_821908A8)
MCLA_TIMED_WRAPPER(rex_sub_8230BF50)
// grcDevice_EndFrame: sus llamadas con nombre (D3DDevice_*) y callees.
MCLA_TIMED_WRAPPER(D3DDevice_BlockUntilIdle)
MCLA_TIMED_WRAPPER(D3DDevice_Swap)
MCLA_TIMED_WRAPPER(D3DDevice_Resolve)
MCLA_TIMED_WRAPPER(D3DDevice_BlockOnFence)
MCLA_TIMED_WRAPPER(D3DDevice_BlockOnFenceGlobal)
MCLA_TIMED_WRAPPER(D3DDevice_KickCommandBuffer)
MCLA_TIMED_WRAPPER(D3DDevice_WriteRegisterBlock)
MCLA_TIMED_WRAPPER(D3DDevice_AcquireCommandBufferBlock)
MCLA_TIMED_WRAPPER(D3DDevice_SubmitCommandBuffer)
MCLA_TIMED_WRAPPER(D3DDevice_RingBufferAlloc)
MCLA_TIMED_WRAPPER(D3DResource_BlockUntilNotBusy)
MCLA_TIMED_WRAPPER(rex_sub_82412EA0)
MCLA_TIMED_WRAPPER(rex_sub_82412ED0)
MCLA_TIMED_WRAPPER(rex_sub_82412F98)
MCLA_TIMED_WRAPPER(rex_sub_823DA950)
MCLA_TIMED_WRAPPER(rex_sub_824294E0)
MCLA_TIMED_WRAPPER(rex_sub_8242EAB0)
MCLA_TIMED_WRAPPER(rex_sub_8242C570)
MCLA_TIMED_WRAPPER(rex_sub_8242C540)
MCLA_TIMED_WRAPPER(rex_sub_8242A6E8)
MCLA_TIMED_WRAPPER(rex_sub_824296E8)
MCLA_TIMED_WRAPPER(rex_sub_824231B0)
MCLA_TIMED_WRAPPER(rex_sub_82413660)
MCLA_TIMED_WRAPPER(rex_sub_82420AD0)
MCLA_TIMED_WRAPPER(rex_sub_82420588)
MCLA_TIMED_WRAPPER(rex_sub_82420428)
MCLA_TIMED_WRAPPER(rex_sub_8241A630)
MCLA_TIMED_WRAPPER(rex_sub_82411DC0)
MCLA_TIMED_WRAPPER(rex_sub_82411B10)
// 822C52C8 -> 822C7870 / 822D3C20 / 822CB350 y callees.
MCLA_TIMED_WRAPPER(rex_sub_822C7870)
MCLA_TIMED_WRAPPER(rex_sub_822D3C20)
MCLA_TIMED_WRAPPER(rex_sub_822CB350)
MCLA_TIMED_WRAPPER(rex_sub_822A43C8)
MCLA_TIMED_WRAPPER(rex_sub_822B7C90)
MCLA_TIMED_WRAPPER(rex_sub_822E9B38)
MCLA_TIMED_WRAPPER(rex_sub_82476238)
MCLA_TIMED_WRAPPER(rex_sub_825883C0)
MCLA_TIMED_WRAPPER(rex_sub_82588428)
MCLA_TIMED_WRAPPER(rex_sub_826D75D8)
MCLA_TIMED_WRAPPER(rex_sub_8270AE38)
MCLA_TIMED_WRAPPER(rex_sub_82743E28)
// 823C9360 -> 8246CAF0 y callees.
MCLA_TIMED_WRAPPER(rex_sub_8246CAF0)
MCLA_TIMED_WRAPPER(rex_sub_821C8FE0)
MCLA_TIMED_WRAPPER(rex_sub_8246C960)
MCLA_TIMED_WRAPPER(rex_sub_821C9030)
MCLA_TIMED_WRAPPER(rex_sub_821C8FB8)
// 8232A1B0 (destino del thunk sub_82327278) y sus callees.
MCLA_TIMED_WRAPPER(rex_sub_8232A1B0)
MCLA_TIMED_WRAPPER(rex_sub_8234F9A0)
MCLA_TIMED_WRAPPER(rex_sub_823279C8)
MCLA_TIMED_WRAPPER(rex_sub_82327E18)
MCLA_TIMED_WRAPPER(rex_sub_823267E8)
MCLA_TIMED_WRAPPER(rex_sub_82326A78)
MCLA_TIMED_WRAPPER(rex_sub_82326C10)
MCLA_TIMED_WRAPPER(rex_sub_82329E00)
MCLA_TIMED_WRAPPER(rex_sub_82328078)
MCLA_TIMED_WRAPPER(rex_sub_823298A0)
MCLA_TIMED_WRAPPER(rex_sub_82328230)
MCLA_TIMED_WRAPPER(rex_sub_82328E70)
MCLA_TIMED_WRAPPER(rex_sub_825584F0)
MCLA_TIMED_WRAPPER(rex_sub_82558520)
MCLA_TIMED_WRAPPER(rex_sub_821F3628)
MCLA_TIMED_WRAPPER(rex_sub_821F1D58)
MCLA_TIMED_WRAPPER(rex_sub_823262E0)
// 82335AA8 (destino de la indirecta de 822AA040) y sus callees.
MCLA_TIMED_WRAPPER(rex_sub_82335AA8)
MCLA_TIMED_WRAPPER(rex_sub_82567508)
MCLA_TIMED_WRAPPER(rex_sub_8238EFB8)
MCLA_TIMED_WRAPPER(rex_sub_8235C410)
MCLA_TIMED_WRAPPER(rex_sub_82351FC0)
MCLA_TIMED_WRAPPER(rex_sub_82353488)
MCLA_TIMED_WRAPPER(rex_sub_82353568)
MCLA_TIMED_WRAPPER(rex_sub_82353420)
MCLA_TIMED_WRAPPER(rex_sub_8235CBD0)
MCLA_TIMED_WRAPPER(rex_sub_823404E0)
MCLA_TIMED_WRAPPER(rex_sub_8235C4B8)
MCLA_TIMED_WRAPPER(rex_sub_82354A38)
MCLA_TIMED_WRAPPER(rex_sub_8232D270)
MCLA_TIMED_WRAPPER(rex_sub_8232C428)
MCLA_TIMED_WRAPPER(rex_sub_823424F0)
MCLA_TIMED_WRAPPER(rex_sub_8238EFA0)
// Destino de la llamada virtual del bucle 24e0 (VirtCalls) y su callee.
MCLA_TIMED_WRAPPER(rex_sub_822AA040)
MCLA_TIMED_WRAPPER(rex_sub_822A9930)
// Callees de 822C1FA8 (el update, 44,7 ms/frame).
MCLA_TIMED_WRAPPER(rex_sub_822A3998)
MCLA_TIMED_WRAPPER(rex_sub_821BD910)
MCLA_TIMED_WRAPPER(rex_sub_82387A18)
MCLA_TIMED_WRAPPER(rex_sub_822A8108)
MCLA_TIMED_WRAPPER(rex_sub_82172428)
MCLA_TIMED_WRAPPER(rex_sub_82172188)
MCLA_TIMED_WRAPPER(rex_sub_82730C88)
MCLA_TIMED_WRAPPER(rex_sub_8272A130)
MCLA_TIMED_WRAPPER(rex_sub_827010E8)
MCLA_TIMED_WRAPPER(rex_sub_82701080)
MCLA_TIMED_WRAPPER(rex_sub_826D95B0)
MCLA_TIMED_WRAPPER(rex_sub_826D9578)
MCLA_TIMED_WRAPPER(rex_sub_826BD890)
MCLA_TIMED_WRAPPER(rex_sub_826AAA40)
MCLA_TIMED_WRAPPER(rex_sub_8260C4D0)
MCLA_TIMED_WRAPPER(rex_sub_8260B990)
MCLA_TIMED_WRAPPER(rex_sub_825F3720)
MCLA_TIMED_WRAPPER(rex_sub_825F3178)
MCLA_TIMED_WRAPPER(rex_sub_823C98A0)
MCLA_TIMED_WRAPPER(rex_sub_823C9370)
MCLA_TIMED_WRAPPER(rex_sub_823C9360)
MCLA_TIMED_WRAPPER(rex_sub_823058F8)
MCLA_TIMED_WRAPPER(rex_sub_82305870)
MCLA_TIMED_WRAPPER(rex_sub_823045B0)
MCLA_TIMED_WRAPPER(rex_sub_822ECB08)
MCLA_TIMED_WRAPPER(rex_sub_822E8BA8)
MCLA_TIMED_WRAPPER(rex_sub_822CC590)
MCLA_TIMED_WRAPPER(rex_sub_822C1BF0)
MCLA_TIMED_WRAPPER(rex_sub_822C0320)
MCLA_TIMED_WRAPPER(rex_sub_822BFA58)
MCLA_TIMED_WRAPPER(rex_sub_822BF2E8)
MCLA_TIMED_WRAPPER(rex_sub_822BF018)
MCLA_TIMED_WRAPPER(rex_sub_822623E8)
MCLA_TIMED_WRAPPER(rex_sub_82260CF0)
MCLA_TIMED_WRAPPER(rex_sub_822545C8)
MCLA_TIMED_WRAPPER(rex_sub_821FC588)
MCLA_TIMED_WRAPPER(rex_sub_821F7D00)

// ── Reparto del tick ───────────────────────────────────────────────────────
// El tick (823057E8) desciende hasta la espera de semáforo 821C90C0, que es
// donde se van los ~350 ms. Los contadores son thread_local para que un tick
// solo vea sus propias esperas, y cada tick lento publica su reparto: total,
// tiempo dentro de 90C0, número de esperas, lo que queda y el detalle de cada
// espera (handle y ms). Además, un resumen por hilo cada 2 s.
static thread_local double tl_90c0_ms = 0;
extern "C" uint64_t g_loop_hits[12] = {};

// Perfil de las llamadas virtuales del bucle loc_822C24E0 (822C1FA8): destino y ns.

// ── Muestreo de PC a nivel de instruccion (SIGPROF ~1 kHz) con mapa de modulos ──
#include <signal.h>
#include <sys/time.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <ucontext.h>
#include <dlfcn.h>
static const int kPcN = 4096;
static uint64_t g_pc_key[kPcN];
static uint32_t g_pc_tid[kPcN];
static uint32_t g_pc_cnt[kPcN];
static uint64_t g_pc_lr[kPcN];  // LR de la primera muestra de ese PC (quien llamo)
// Reparto de muestras por hilo (tid, cuenta); para saber que hilo consume la CPU.
static uint32_t g_tid_key[256];
static uint32_t g_tid_cnt[256];
static struct { uint64_t start, end; char name[28]; } g_mods[256];
static int g_mods_n = 0;
static void mcla_pc_maps() {
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) return;
    char line[512];
    g_mods_n = 0;
    while (fgets(line, sizeof(line), f) && g_mods_n < 256) {
        uint64_t a = 0, b = 0;
        char perms[8] = {}, nm[256] = {};
        if (sscanf(line, "%llx-%llx %7s %*s %*s %*s %255s", (unsigned long long*)&a,
                   (unsigned long long*)&b, perms, nm) < 3) continue;
        if (perms[2] != 'x') continue;              // solo ejecutables
        const char* base = strrchr(nm, '/');
        base = base ? base + 1 : nm;
        int dup = 0;
        for (int k = 0; k < g_mods_n; ++k)
            if (!strcmp(g_mods[k].name, base)) { if (b > g_mods[k].end) g_mods[k].end = b; dup = 1; break; }
        if (dup) continue;
        g_mods[g_mods_n].start = a; g_mods[g_mods_n].end = b;
        snprintf(g_mods[g_mods_n].name, sizeof(g_mods[g_mods_n].name), "%s", base);
        ++g_mods_n;
    }
    fclose(f);
}
static void mcla_pc_sig(int, siginfo_t*, void* uc) {
    const uint64_t pc = (uint64_t)((ucontext_t*)uc)->uc_mcontext.pc;
    const uint64_t lr = (uint64_t)((ucontext_t*)uc)->uc_mcontext.regs[30];
    const uint32_t tid = uint32_t(syscall(SYS_gettid));
    for (int t = 0; t < 256; ++t) {
        if (g_tid_key[t] == tid) { ++g_tid_cnt[t]; break; }
        if (!g_tid_key[t]) { g_tid_key[t] = tid; g_tid_cnt[t] = 1; break; }
    }
    uint32_t h = (uint32_t)((pc * 2654435761ull) >> 32) & (kPcN - 1);
    for (int i = 0; i < 32; ++i) {
        const uint32_t j = (h + i) & (kPcN - 1);
        if (g_pc_key[j] == pc && g_pc_tid[j] == tid) { ++g_pc_cnt[j]; return; }
        if (!g_pc_key[j]) { g_pc_key[j] = pc; g_pc_tid[j] = tid; g_pc_lr[j] = lr; g_pc_cnt[j] = 1; return; }
    }
}
static void mcla_pc_init() __attribute__((constructor));
static void mcla_pc_init() {
    mcla_pc_maps();
    struct sigaction sa = {};
    sa.sa_sigaction = mcla_pc_sig;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigaction(SIGPROF, &sa, nullptr);
    struct itimerval it = {};
    it.it_interval.tv_usec = 1000; it.it_value.tv_usec = 1000;
    setitimer(ITIMER_PROF, &it, nullptr);
}
static void mcla_pc_dump() {
    char buf[2000] = {}; int o = 0; uint64_t tot = 0;
    for (int i = 0; i < kPcN; ++i) if (g_pc_key[i]) tot += g_pc_cnt[i];
    for (int k = 0; k < 12; ++k) {
        int best = -1;
        for (int i = 0; i < kPcN; ++i) if (g_pc_key[i] && (best < 0 || g_pc_cnt[i] > g_pc_cnt[best])) best = i;
        if (best < 0 || !g_pc_cnt[best]) break;
        const char* mn = "?"; uint64_t off = g_pc_key[best];
        for (int m = 0; m < g_mods_n; ++m)
            if (g_pc_key[best] >= g_mods[m].start && g_pc_key[best] < g_mods[m].end) { mn = g_mods[m].name; off = g_pc_key[best] - g_mods[m].start; break; }
        const char* lrmn = "?"; uint64_t lroff = g_pc_lr[best];
        for (int m = 0; m < g_mods_n; ++m)
            if (g_pc_lr[best] >= g_mods[m].start && g_pc_lr[best] < g_mods[m].end) { lrmn = g_mods[m].name; lroff = g_pc_lr[best] - g_mods[m].start; break; }
        o += snprintf(buf + o, sizeof(buf) - o, "%d)%s+0x%llx t%u %u %.1f%% lr=%s+0x%llx | ", k+1, mn,
                      (unsigned long long)off, g_pc_tid[best], g_pc_cnt[best], tot ? 100.0 * g_pc_cnt[best] / tot : 0.0,
                      lrmn, (unsigned long long)lroff);
        g_pc_key[best] = 0; g_pc_cnt[best] = 0; g_pc_tid[best] = 0; g_pc_lr[best] = 0;
    }
    SDL_Log("[MCLA_PC] total=%llu %s", (unsigned long long)tot, buf);
    char tbuf[600] = {}; int to = 0;
    for (int k = 0; k < 8; ++k) {
        int best = -1;
        for (int t = 0; t < 256; ++t) if (g_tid_key[t] && (best < 0 || g_tid_cnt[t] > g_tid_cnt[best])) best = t;
        if (best < 0 || !g_tid_cnt[best]) break;
        to += snprintf(tbuf + to, sizeof(tbuf) - to, "%u:%u %.1f%% | ", g_tid_key[best], g_tid_cnt[best],
                       tot ? 100.0 * g_tid_cnt[best] / tot : 0.0);
        g_tid_key[best] = 0; g_tid_cnt[best] = 0;
    }
    SDL_Log("[MCLA_PCtid] %s", tbuf);
    for (int i = 0; i < kPcN; ++i) { g_pc_key[i] = 0; g_pc_cnt[i] = 0; g_pc_tid[i] = 0; g_pc_lr[i] = 0; }
    for (int t = 0; t < 256; ++t) { g_tid_key[t] = 0; g_tid_cnt[t] = 0; }
}
struct MclaIndirectStat { uint32_t target; uint64_t ns; uint32_t count; };
static MclaIndirectStat g_indirect[256] = {};  // reparto agregado por destino
extern "C" uint64_t MclaNowNs() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}
extern "C" void MclaNoteIndirect(uint32_t target, uint64_t ns) {
    for (int i = 0; i < 256; ++i) {
        if (g_indirect[i].count && g_indirect[i].target == target) {
            g_indirect[i].ns += ns; ++g_indirect[i].count; return;
        }
        if (!g_indirect[i].count) {
            g_indirect[i].target = target; g_indirect[i].ns = ns; g_indirect[i].count = 1; return;
        }
    }
}
static thread_local uint32_t tl_90c0_calls = 0;
static thread_local uint32_t tl_90c0_last_handle = 0;
static thread_local uint32_t tl_tick_depth = 0;

struct TickWait {
    uint32_t handle = 0;
    double ms = 0;
};
struct TickDetail {
    double sum = 0;          // ms dentro de 90C0 en este tick
    uint32_t calls = 0;      // esperas de este tick
    double max_ms = 0;       // la espera mayor
    uint32_t max_handle = 0;
    uint32_t nw = 0;         // esperas >= 5 ms anotadas
    TickWait w[10] = {};
};
static thread_local TickDetail tl_tick;

static int TicTid() { return static_cast<int>(::syscall(SYS_gettid)); }

extern "C" void __imp__rex_sub_823057E8(PPCContext& ctx, uint8_t* base);
extern "C" void rex_sub_823057E8(PPCContext& ctx, uint8_t* base) {
    const bool outer = (tl_tick_depth++ == 0);
    if (outer) tl_tick = TickDetail{};
    const auto t0 = std::chrono::steady_clock::now();
    __imp__rex_sub_823057E8(ctx, base);
    const double ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    --tl_tick_depth;
    if (!outer) return;

    const TickDetail d = tl_tick;
    static thread_local uint32_t n = 0, logged = 0;
    ++n;
    if ((n <= 30 || ms >= 30.0) && logged < 250) {
        ++logged;
        char detail[160] = {};
        int off = 0;
        for (uint32_t i = 0; i < d.nw && off < 130; ++i) {
            off += snprintf(detail + off, sizeof(detail) - off, "0x%X:%.0f ", d.w[i].handle, d.w[i].ms);
        }
        SDL_Log("[MCLA_Tick] n=%u tid=%d total=%.1f wait90=%.1f waits=%u other=%.1f max=%.1f/h=0x%08X [%s]",
                n, TicTid(), ms, d.sum, d.calls, ms - d.sum, d.max_ms, d.max_handle, detail);
    }
    static thread_local double sum_ms = 0, sum_wait = 0, max_ms = 0;
    static thread_local uint32_t ticks = 0, waits = 0;
    static thread_local auto last = std::chrono::steady_clock::now();
    sum_ms += ms; sum_wait += d.sum; waits += d.calls; ++ticks;
    if (ms > max_ms) max_ms = ms;
    const auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count() >= 2000) {
        SDL_Log("[MCLA_LoopHits] 2448=%llu 24e0=%llu 25a4=%llu 263c=%llu 2664=%llu 297c=%llu 2aa4=%llu 2b68=%llu 2c38=%llu | d5f0=%llu l10=%llu l11=%llu",
                (unsigned long long)g_loop_hits[0], (unsigned long long)g_loop_hits[1],
                (unsigned long long)g_loop_hits[2], (unsigned long long)g_loop_hits[3],
                (unsigned long long)g_loop_hits[4], (unsigned long long)g_loop_hits[5],
                (unsigned long long)g_loop_hits[6], (unsigned long long)g_loop_hits[7],
                (unsigned long long)g_loop_hits[8], (unsigned long long)g_loop_hits[9],
                (unsigned long long)g_loop_hits[10], (unsigned long long)g_loop_hits[11]);
        {
            MclaIndirectStat top[10] = {};
            int distinct = 0;
            uint64_t total_ns = 0, total_calls = 0;
            for (int i = 0; i < 256; ++i) {
                if (!g_indirect[i].count) continue;
                ++distinct;
                total_ns += g_indirect[i].ns;
                total_calls += g_indirect[i].count;
                for (int k = 0; k < 10; ++k) {
                    if (g_indirect[i].ns > top[k].ns) {
                        for (int m = 9; m > k; --m) top[m] = top[m - 1];
                        top[k] = g_indirect[i];
                        break;
                    }
                }
            }
            uint64_t shown_ns = 0, shown_calls = 0;
            for (int k = 0; k < 10; ++k) { shown_ns += top[k].ns; shown_calls += top[k].count; }
            mcla_pc_dump();
        SDL_Log("[MCLA_VirtCalls] total %.1fms en %llu llamadas, %d destinos",
                    total_ns / 1e6, (unsigned long long)total_calls, distinct);
            char buf[700] = {};
            int off = 0;
            for (int k = 0; k < 10 && top[k].count; ++k) {
                off += snprintf(buf + off, sizeof(buf) - off, "%d)0x%08X %.1fms %ux %.1f%% | ", k + 1,
                                top[k].target, top[k].ns / 1e6, top[k].count,
                                total_ns ? 100.0 * double(top[k].ns) / double(total_ns) : 0.0);
            }
            SDL_Log("[MCLA_VirtCallsTop] %sresto %.1fms %.1f%% (%llu llamadas)", buf,
                    (total_ns - shown_ns) / 1e6,
                    total_ns ? 100.0 * double(total_ns - shown_ns) / double(total_ns) : 0.0,
                    (unsigned long long)(total_calls - shown_calls));
            for (int i = 0; i < 256; ++i) g_indirect[i] = {};
        }
        for (int i = 0; i < 12; ++i) g_loop_hits[i] = 0;
        SDL_Log("[MCLA_TickSum] tid=%d ticks=%u avg_total=%.1f max_total=%.1f avg_wait=%.1f waits_per_tick=%.1f handle=0x%08X",
                TicTid(), ticks, sum_ms / ticks, max_ms, sum_wait / ticks,
                ticks ? double(waits) / ticks : 0.0, tl_90c0_last_handle);
        sum_ms = 0; sum_wait = 0; max_ms = 0; ticks = 0; waits = 0; last = now;
    }
}

extern "C" void __imp__rex_sub_821CC800(PPCContext& ctx, uint8_t* base);
extern "C" void rex_sub_821CC800(PPCContext& ctx, uint8_t* base) {
    const auto t0 = std::chrono::steady_clock::now();
    __imp__rex_sub_821CC800(ctx, base);
    const double ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    static thread_local uint32_t n = 0;
    static thread_local double sum = 0;
    static thread_local auto last = std::chrono::steady_clock::now();
    ++n; sum += ms;
    const auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count() >= 2000) {
        SDL_Log("[MCLA_SignalCost] tid=%d signals=%u avg=%.2f ms", TicTid(), n, sum / n);
        n = 0; sum = 0; last = now;
    }
}


extern "C" void __imp__rex_sub_821C9108(PPCContext& ctx, uint8_t* base);
extern "C" void rex_sub_821C9108(PPCContext& ctx, uint8_t* base) {
    const uint32_t obj = static_cast<uint32_t>(ctx.r3.u32);
    __imp__rex_sub_821C9108(ctx, base);
    // Mapa productor/consumidor (MCLA_Signals2s). Ojo: era caro por llamada
    // (candado global + std::map + gettid por syscall en cada senal) y lo
    // pagaba el hilo que mas senaliza, el de audio; ahora va tras cvar (apagado).
    if (!REXCVAR_GET(mcla_signal_trace) || obj == 0) return;
    // Mapa productor/consumidor: quién señaliza qué handle y a qué ritmo. El
    // resumen sale cada 2 s, ordenado por número de señales.
    static std::mutex m;
    static std::map<std::pair<int, uint32_t>, uint32_t> counts;
    static auto last = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lk(m);
    ++counts[{TicTid(), obj}];
    const auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count() < 2000) return;
    static uint32_t windows = 0;
    if (++windows <= 25) {
        std::vector<std::pair<uint32_t, std::pair<int, uint32_t>>> v;
        for (const auto& kv : counts) v.push_back({kv.second, kv.first});
        std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        char buf[400] = {};
        int off = 0;
        for (size_t i = 0; i < v.size() && i < 10 && off < 330; ++i) {
            off += snprintf(buf + off, sizeof(buf) - off, "h=0x%X/tid=%d x%u  ",
                            v[i].second.second, v[i].second.first, v[i].first);
        }
        SDL_Log("[MCLA_Signals2s] %s", buf);
    }
    counts.clear();
    last = now;
}


// El compilador del juego materializa los "alloca" de tamaño variable con este
// ayudante, que va tocando páginas de la pila para que el sistema la crezca
// (sub_823DBFF4, llamado desde el generador de peatones). Registrarlo dice
// cuánto pide esa ruta y con qué puntero de pila llega: es la diferencia entre
// "el juego pide muchísimo" y "la pila del hilo es corta".
extern "C" void __imp__rex_sub_823DBFF4(PPCContext& ctx, uint8_t* base);
extern "C" void rex_sub_823DBFF4(PPCContext& ctx, uint8_t* base) {
    if (REXCVAR_GET(mcla_ambient_probe)) {
        static uint32_t n = 0;
        if (++n <= 40) {
            const int32_t neg = static_cast<int32_t>(ctx.r12.u32);
            SDL_Log("[MCLA_Alloca] #%u r1=0x%08X r12=0x%08X (pide %d bytes) r11=0x%08X", n,
                    ctx.r1.u32, ctx.r12.u32, -neg, ctx.r11.u32);
        }
    }
    __imp__rex_sub_823DBFF4(ctx, base);
}

extern "C" void __imp__rex_sub_82460F08(PPCContext& ctx, uint8_t* base);
extern "C" void rex_sub_82460F08(PPCContext& ctx, uint8_t* base) {
    static uint32_t n = 0;
    if (++n <= 60) {
        const uint32_t a = static_cast<uint32_t>(ctx.r3.u32);
        const uint32_t b = static_cast<uint32_t>(ctx.r4.u32);
        uint32_t w1 = 0, w2 = 0, w3 = 0, w4 = 0;
        if (mcla::IsGuestPtr(b)) {
            w1 = mcla::ReadGuestBE32(b + 0); w2 = mcla::ReadGuestBE32(b + 4);
            w3 = mcla::ReadGuestBE32(b + 8); w4 = mcla::ReadGuestBE32(b + 12);
        }
        SDL_Log("[MCLA_ThreadStart] 460F08 #%u r3=0x%08X r4=0x%08X [r4]=%08X %08X %08X %08X",
                n, a, b, w1, w2, w3, w4);
    }
    __imp__rex_sub_82460F08(ctx, base);
}


extern "C" void __imp__rex_sub_821C90C0(PPCContext& ctx, uint8_t* base);
extern "C" void rex_sub_821C90C0(PPCContext& ctx, uint8_t* base) {
    const uint32_t handle = static_cast<uint32_t>(ctx.r3.u32);
    const auto t0 = std::chrono::steady_clock::now();
    __imp__rex_sub_821C90C0(ctx, base);
    const double ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    tl_90c0_ms += ms;
    ++tl_90c0_calls;
    tl_90c0_last_handle = handle;
    if (tl_tick_depth > 0) {
        tl_tick.sum += ms;
        ++tl_tick.calls;
        if (ms > tl_tick.max_ms) {
            tl_tick.max_ms = ms;
            tl_tick.max_handle = handle;
        }
        if (ms >= 5.0 && tl_tick.nw < 10) {
            tl_tick.w[tl_tick.nw].handle = handle;
            tl_tick.w[tl_tick.nw].ms = ms;
            ++tl_tick.nw;
        }
    }
    static thread_local uint32_t n = 0, logged = 0;
    const uint32_t call = ++n;
    if (ms > 50.0 && logged < 30) {
        ++logged;
        SDL_Log("[MCLA_LongWait] 90C0 #%u tid=%d handle=0x%08X ms=%.1f", call, TicTid(), handle, ms);
    }
    static thread_local double sum = 0, mx = 0;
    static thread_local uint32_t cnt = 0;
    static thread_local auto last = std::chrono::steady_clock::now();
    sum += ms; if (ms > mx) mx = ms; ++cnt;
    const auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count() >= 2000) {
        SDL_Log("[MCLA_Wait90] tid=%d calls=%u avg=%.1f max=%.1f", TicTid(), cnt, sum / cnt, mx);
        sum = 0; mx = 0; cnt = 0; last = now;
    }
}

MCLA_TIMED_WRAPPER(rex_sub_822A39C0)
MCLA_TIMED_WRAPPER(rex_sub_823788C8)
MCLA_TIMED_WRAPPER(rex_sub_82322FA8)
MCLA_TIMED_WRAPPER(rex_sub_82205248)
MCLA_TIMED_WRAPPER(rex_sub_821C9078)
MCLA_TIMED_WRAPPER(rex_sub_8217D918)

namespace mcla {

// Trace the frame-tick wait: 0x82135DC0 wraps NtWaitForSingleObjectEx(handle,
// 1, alertable, timeout) and was where the game's main thread sat for ~590 ms
// per frame. Log the handle, the alertable flag, the guest return address and
// the result so the object and its (missing) signaler can be identified.
extern "C" void __imp__rex_sub_82135DC0(PPCContext& ctx, uint8_t* base);
extern "C" void rex_sub_82135DC0(PPCContext& ctx, uint8_t* base) {
    static uint32_t n = 0;
    const uint32_t call_no = ++n;
    const bool log = MclaAudioTraceOn() && (call_no <= 40 || (call_no % 200) == 0);
    if (log) {
        SDL_Log("[MCLA_WaitTrace] 35DC0 #%u handle=0x%08X alertable=%u lr=0x%08X r6=0x%08X",
                call_no, static_cast<uint32_t>(ctx.r3.u32),
                static_cast<unsigned>(ctx.r5.u32 & 0xFF),
                static_cast<uint32_t>(ctx.lr),
                static_cast<uint32_t>(ctx.r6.u32));
    }
    __imp__rex_sub_82135DC0(ctx, base);
    if (log) {
        SDL_Log("[MCLA_WaitTrace] 35DC0 #%u -> ret=0x%08X", call_no,
                static_cast<uint32_t>(ctx.r3.u32));
    }
}

// Log only the indirect call target from the XAudio callback body. No guest
// memory is dereferenced here.
extern "C" void __imp__rex_sub_823ECA40(PPCContext& ctx, uint8_t* base);
extern "C" void rex_sub_823ECA40(PPCContext& ctx, uint8_t* base) {
    static uint32_t n = 0;
    const uint32_t cn = ++n; const bool log = MclaAudioTraceOn() && (cn <= 4 || (cn % 1000) == 0);
    if (log) {
        const uint32_t obj = static_cast<uint32_t>(ctx.r3.u32);
        uint32_t iface = 0, vt = 0, slot = 0;
        if (mcla::IsGuestPtr(obj)) {
            iface = mcla::ReadGuestBE32(obj + 64);
            if (mcla::IsGuestPtr(iface)) {
                vt = mcla::ReadGuestBE32(iface);
                if (mcla::IsGuestPtr(vt)) slot = mcla::ReadGuestBE32(vt + 68);
            }
        }
        SDL_Log("[MCLA_AudioTrace] ec40 call #%u obj=0x%08X iface=0x%08X vt=0x%08X slot68=0x%08X",
                n, obj, iface, vt, slot);
        const uint32_t r13 = static_cast<uint32_t>(ctx.r13.u32);
        uint32_t cur_thread = 0;
        if (mcla::IsGuestPtr(r13)) cur_thread = mcla::ReadGuestBE32(r13 + 256);
        SDL_Log("[MCLA_AudioTrace] ec40 r13=0x%08X cur_thread(r13+256)=0x%08X",
                r13, cur_thread);
    }
    // Workaround: the SDK audio-worker thread has no KTHREAD in its PCR
    // (r13+0x100 == 0). ec40 copies that field into audio_engine+0x12C, and the
    // guest mixer thread (0x823EC8C8) treats 0 there as "stop" and exits
    // immediately, so nothing ever mixes. Put a non-zero placeholder in the PCR
    // for the duration of the callback, and leave audio_engine+0x12C non-zero
    // after it returns (ec40 itself clears it at the end of the callback).
    const uint32_t pcr = static_cast<uint32_t>(ctx.r13.u32);
    const uint32_t obj_entry = static_cast<uint32_t>(ctx.r3.u32);
    uint32_t saved_cur_thread = 0;
    bool patched_pcr = false;
    if (mcla::IsGuestPtr(pcr)) {
        saved_cur_thread = mcla::ReadGuestBE32(pcr + 256);
        if (saved_cur_thread == 0) {
            mcla::WriteGuestBE32(pcr + 256, 1u);
            patched_pcr = true;
        }
    }
    if (mcla::IsGuestPtr(obj_entry)) mcla::WriteGuestBE32(obj_entry + 300, 1u);
    __imp__rex_sub_823ECA40(ctx, base);
    if (mcla::IsGuestPtr(obj_entry)) mcla::WriteGuestBE32(obj_entry + 300, 1u);
    if (patched_pcr) mcla::WriteGuestBE32(pcr + 256, saved_cur_thread);
    if (log) SDL_Log("[MCLA_AudioTrace] ec40 indirect=0x%08X",
                     static_cast<uint32_t>(ctx.last_indirect_target));
}

// The render-driver client callback entered by ec40 via slot 68 (0x823F58C8 ->
// 0x823F6B78). It calls vtable slot 72 (render) and then slot 84 (with a status
// pointer); logging the object, the resolved slots and the return value shows
// whether the mixer ran and what it reported.
extern "C" void __imp__rex_sub_823F6B78(PPCContext& ctx, uint8_t* base);
extern "C" void rex_sub_823F6B78(PPCContext& ctx, uint8_t* base) {
    static uint32_t n = 0;
    const uint32_t cn = ++n; const bool log = MclaAudioTraceOn() && (cn <= 4 || (cn % 1000) == 0);
    uint32_t obj = 0, vt = 0, s72 = 0, s84 = 0, cb = 0, cbarg = 0;
    if (log) {
        obj = static_cast<uint32_t>(ctx.r3.u32);
        if (mcla::IsGuestPtr(obj)) {
            vt = mcla::ReadGuestBE32(obj);
            cb = mcla::ReadGuestBE32(obj + 44);
            cbarg = mcla::ReadGuestBE32(obj + 48);
            if (mcla::IsGuestPtr(vt)) {
                s72 = mcla::ReadGuestBE32(vt + 72);
                s84 = mcla::ReadGuestBE32(vt + 84);
            }
        }
    }
    __imp__rex_sub_823F6B78(ctx, base);
    if (log) {
        SDL_Log("[MCLA_AudioTrace] 6B78 #%u obj=0x%08X vt=0x%08X s72=0x%08X s84=0x%08X cb=0x%08X arg=0x%08X ret=0x%08X",
                n, obj, vt, s72, s84, cb, cbarg, static_cast<uint32_t>(ctx.r3.u32));
    }
}

extern "C" void MclaTraceIndirect(uint32_t target) {
    static uint32_t n = 0;
    static std::unordered_set<uint32_t> seen;
    const uint32_t call_no = ++n;
    const char* name = "";
    switch (target) {
        case 0x823EC8C8: name = "mixer_thread"; break;
        case 0x823ECA40: name = "audio_callback"; break;
        case 0x823F56D0: name = "render_client_callback"; break;
        case 0x823EDCD8: name = "create_context"; break;
        case 0x823EDF00: name = "ctx_setup"; break;
        case 0x823EE050: name = "xma_kick"; break;
        case 0x823FB5B8: name = "voice_enable"; break;
        case 0x823F6EF8: /* vdisp is far too hot; its own wrapper logs it */ break;
        default: break;
    }
    // The render thread makes hundreds of millions of indirect calls per run;
    // log only the targets we actually care about plus a few unknowns for
    // discovery, otherwise logcat wraps before the XMA events are readable.
    const bool first_few = seen.emplace(target).second && seen.size() <= 12;
    if (MclaAudioTraceOn() && (name[0] || first_few)) {
        SDL_Log("[MCLA_AudioTrace] indirect #%u target=0x%08X %s", call_no, target, name);
    }
}

// Log which vtable slot the audio dispatcher selects. The guest calls this
// hundreds of times per session; previous indirect tracing showed the mixer
// and kick paths are never reached, so observe the actual dispatch here.
extern "C" void __imp__Func_823F6EF8(PPCContext& ctx, uint8_t* base);
extern "C" void Func_823F6EF8(PPCContext& ctx, uint8_t* base) {
    static uint32_t n = 0;
    ++n; if (MclaAudioTraceOn() && (n <= 8 || (n % 10000) == 0)) {
        const uint32_t obj = static_cast<uint32_t>(ctx.r3.u64);
        const uint32_t idx = ctx.r4.u32 & 0xFF;
        const uint32_t count = mcla::IsGuestPtr(obj) ? mcla::ReadGuestU8(obj + 60) : 0;
        uint32_t vtable = 0, iface = 0, iface_vtable = 0, target = 0;
        if (idx < count) {
            // This mirrors Func_823F6EF8 exactly: obj+36 is the COM vtable,
            // slot idx holds an interface pointer, and slot 2 of that
            // interface's vtable (+0x10) is the actual function called via bctr.
            vtable = mcla::ReadGuestBE32(obj + 36);
            if (mcla::IsGuestPtr(vtable)) {
                iface = mcla::ReadGuestBE32(vtable + idx * 8);
                if (mcla::IsGuestPtr(iface)) {
                    iface_vtable = mcla::ReadGuestBE32(iface + 0);
                    if (mcla::IsGuestPtr(iface_vtable)) {
                        target = mcla::ReadGuestBE32(iface_vtable + 16);
                    }
                }
            }
        }
        SDL_Log("[MCLA_AudioTrace] vdisp #%u obj=0x%08X idx=%u count=%u vt=0x%08X iface=0x%08X ifvt=0x%08X target=0x%08X",
                n, obj, idx, count, vtable, iface, iface_vtable, target);
    }
    __imp__Func_823F6EF8(ctx, base);
}

// The guest mixer thread starts at 0x823EC8C8. Log its entry to confirm it
// exists and is scheduled (LARecomp only has to raise its priority).
extern "C" void __imp__rex_sub_823EC8C8(PPCContext& ctx, uint8_t* base);
extern "C" void rex_sub_823EC8C8(PPCContext& ctx, uint8_t* base) {
    static uint32_t n = 0;
    const uint32_t cn = ++n; const bool log = MclaAudioTraceOn() && (cn <= 3);
    if (log) {
        // 0x828CD9BC holds the audio-engine object pointer (see the mixer
        // prologue: lwz r11,-9796(r31) with r31=0x828D0000).
        uint32_t obj = 0, f300 = 0, f304 = 0;
        if (mcla::IsGuestPtr(0x828CD9BC)) obj = mcla::ReadGuestBE32(0x828CD9BC);
        if (mcla::IsGuestPtr(obj)) {
            f300 = mcla::ReadGuestBE32(obj + 300);
            f304 = mcla::ReadGuestBE32(obj + 304);
        }
        const int rc = setpriority(PRIO_PROCESS, 0, -5);
        const uint32_t evA = 0x828CD9AC, evB = 0x828CD99C;
        const uint32_t evA_type = mcla::ReadGuestU8(evA);
        const uint32_t evA_sig = mcla::ReadGuestBE32(evA + 4);
        const uint32_t evB_type = mcla::ReadGuestU8(evB);
        const uint32_t evB_sig = mcla::ReadGuestBE32(evB + 4);
        SDL_Log("[MCLA_AudioTrace] mixer thread entered #%u obj=0x%08X f300=0x%08X f304=0x%08X evA(t=%u sig=%u) evB(t=%u sig=%u) rc=%d",
                n, obj, f300, f304, evA_type, evA_sig, evB_type, evB_sig, rc);
        // The audio-engine "running" field is 0 at thread start; the loop exits
        // on its first check unless it is non-zero.
        if (mcla::IsGuestPtr(obj)) mcla::WriteGuestBE32(obj + 300, 1u);
    }
    __imp__rex_sub_823EC8C8(ctx, base);
    if (MclaAudioTraceOn()) SDL_Log("[MCLA_AudioTrace] mixer thread EXITED #%u ret=0x%08X",
            n, static_cast<uint32_t>(ctx.r3.u32));
}

// The mixer body: walks the voice list at [obj+124] (stride 44, count at
// [obj+128]). Logging the count shows whether the mixer sees any voices.
extern "C" void __imp__rex_sub_823EC160(PPCContext& ctx, uint8_t* base);
extern "C" void rex_sub_823EC160(PPCContext& ctx, uint8_t* base) {
    static uint32_t n = 0;
    const uint32_t cn = ++n; const bool log = MclaAudioTraceOn() && (cn <= 4 || (cn % 1000) == 0);
    if (log) {
        const uint32_t obj = static_cast<uint32_t>(ctx.r3.u32);
        uint32_t voices = 0, list = 0;
        if (mcla::IsGuestPtr(obj)) {
            voices = mcla::ReadGuestU8(obj + 128);
            list = mcla::ReadGuestBE32(obj + 124);
        }
        SDL_Log("[MCLA_AudioTrace] EC160 #%u obj=0x%08X voices=%u list=0x%08X",
                n, obj, voices, list);
    }
    __imp__rex_sub_823EC160(ctx, base);
}

// The XMA context helper called by voice_enable (0x823FB5B8 -> 0x823EDF00).
// If voice_enable is reached but no kick follows, this shows whether the helper
// found a usable context or bailed out before the APU write.
extern "C" void __imp__rex_sub_823EDF00(PPCContext& ctx, uint8_t* base);
extern "C" void rex_sub_823EDF00(PPCContext& ctx, uint8_t* base) {
    static uint32_t n = 0;
    const uint32_t cn = ++n; const bool log = MclaAudioTraceOn() && (cn <= 8 || (cn % 100) == 0);
    const uint32_t obj = static_cast<uint32_t>(ctx.r3.u32);
    if (log) {
        const uint32_t flags = mcla::IsGuestPtr(obj) ? mcla::ReadGuestBE32(obj + 4) : 0;
        const uint32_t arr = mcla::IsGuestPtr(obj) ? mcla::ReadGuestBE32(obj + 8) : 0;
        const uint32_t idx0 = mcla::IsGuestPtr(arr) ? mcla::ReadGuestBE16(arr + 80) : 0;
        SDL_Log("[MCLA_VoiceTrace] ctx_setup #%u obj=0x%08X flags=0x%08X arr=0x%08X idx0=%u",
                n, obj, flags, arr, idx0);
    }
    __imp__rex_sub_823EDF00(ctx, base);
    if (log) SDL_Log("[MCLA_VoiceTrace] ctx_setup #%u ret=0x%08X", n,
                     static_cast<uint32_t>(ctx.r3.u32));
}

// XAudio voice activation thunks. These are stored as callbacks in the guest
// audio engine; if none of them fire, the engine never starts a voice even
// though it allocates and clears XMA contexts.
#define MCLA_VOICE_WRAPPER(fn, label)                                                 \
    extern "C" void __imp__##fn(PPCContext& ctx, uint8_t* base);                     \
    extern "C" void fn(PPCContext& ctx, uint8_t* base) {                             \
        static uint32_t n = 0;                                                       \
        const uint32_t obj = static_cast<uint32_t>(ctx.r3.u32);                      \
        const uint32_t cn = ++n; const bool log = MclaAudioTraceOn() && (cn <= 5 || (cn % 500) == 0);                               \
        if (log) SDL_Log("[MCLA_VoiceTrace] %s #%u r3=0x%08X", label, n,              \
                         static_cast<uint32_t>(ctx.r3.u32));                         \
        __imp__##fn(ctx, base);                                                      \
    }

MCLA_VOICE_WRAPPER(rex_sub_823FB4B8, "activate_a")
MCLA_VOICE_WRAPPER(rex_sub_823FC4D8, "alloc_voice")
MCLA_VOICE_WRAPPER(rex_sub_823FC9F8, "activate_b")
MCLA_VOICE_WRAPPER(sub_823FB820, "thunk_20")
MCLA_VOICE_WRAPPER(sub_823FB840, "thunk_40")

#undef MCLA_VOICE_WRAPPER

// Log-only wrappers around the game's XMA voice path (generated functions are
// weak, so these strong definitions are what the guest calls).
extern "C" void __imp__rex_sub_823EDCD8(PPCContext& ctx, uint8_t* base);
extern "C" void rex_sub_823EDCD8(PPCContext& ctx, uint8_t* base) {
    static uint32_t n = 0;
    const uint32_t cn = ++n; const bool log = MclaAudioTraceOn() && (cn <= 3 || cn % 50 == 0);
    const uint32_t obj = static_cast<uint32_t>(ctx.r3.u32);
    ArmVoiceFlagWatch(obj + 4, "create_context");
    const uint32_t flags_before = mcla::IsGuestPtr(obj) ? mcla::ReadGuestBE32(obj + 4) : 0;
    if (log)
        SDL_Log("[MCLA_VoiceTrace] create_context #%u arg=0x%08X flags=0x%08X", n, obj,
                flags_before);
    __imp__rex_sub_823EDCD8(ctx, base);
    const uint32_t flags_after = mcla::IsGuestPtr(obj) ? mcla::ReadGuestBE32(obj + 4) : 0;
    if (log) SDL_Log("[MCLA_VoiceTrace] create_context #%u flags_after=0x%08X", n, flags_after);
}
extern "C" void __imp__rex_sub_823EE050(PPCContext& ctx, uint8_t* base);
extern "C" void rex_sub_823EE050(PPCContext& ctx, uint8_t* base) {
    static uint32_t n = 0;
    ++n; if (MclaAudioTraceOn() && (n <= 3 || n % 50 == 0))
        SDL_Log("[MCLA_VoiceTrace] xma_kick #%u arg=0x%08llX", n,
                static_cast<unsigned long long>(ctx.r3.u64));
    __imp__rex_sub_823EE050(ctx, base);
}
extern "C" void __imp__rex_sub_823FB5B8(PPCContext& ctx, uint8_t* base);
extern "C" void rex_sub_823FB5B8(PPCContext& ctx, uint8_t* base) {
    static uint32_t n = 0;
    ++n; if (MclaAudioTraceOn() && (n <= 3 || n % 50 == 0))
        SDL_Log("[MCLA_VoiceTrace] voice_enable #%u obj=0x%08llX", n,
                static_cast<unsigned long long>(ctx.r3.u64));
    __imp__rex_sub_823FB5B8(ctx, base);
}

// Forward declarations for internal helper functions
uint8_t* GuestBase() {
    auto* runtime = rex::Runtime::instance();
    if (!runtime) return nullptr;
    return runtime->virtual_membase();
}

} // namespace mcla

bool Hook_BrowserCreateGameVeto(rex::ppc::Register& r27) {
    (void)r27;
    LogStubOnce("Hook_BrowserCreateGameVeto");
    return false;
}

bool Hook_CarbonPartPop(rex::ppc::Register& r1, rex::ppc::Register& r27, rex::ppc::Register& r31) {
    // r1 = stack pointer, r27 = slot, r31 = vehicle pointer
    // Carbon parts pop - restores forced technique group
    uint32_t sp = r1.u32;
    int slot = static_cast<int32_t>(r27.u64);
    uint32_t veh = r31.u32;
    
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[CarbonPartPop] Carbon parts pop hook installed");
    });
    
    // Simplified: return false to let vanilla run
    (void)sp;
    (void)slot;
    (void)veh;
    return false;
}

bool Hook_CarbonPartPush(rex::ppc::Register& r1, rex::ppc::Register& r27, rex::ppc::Register& r31) {
    // r1 = stack pointer, r27 = slot, r31 = vehicle pointer
    // Carbon parts push - sets forced technique group
    uint32_t sp = r1.u32;
    int slot = static_cast<int32_t>(r27.u64);
    uint32_t veh = r31.u32;
    
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[CarbonPartPush] Carbon parts push hook installed");
    });
    
    (void)sp;
    (void)slot;
    (void)veh;
    return false;
}

bool Hook_CarbonToggle(rex::ppc::Register& r11) {
    // r11 = CustomData + 0x40 pointer
    // Carbon parts toggle - cycles through preset masks
    uint32_t refl = r11.u32;
    
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[CarbonToggle] Carbon parts toggle hook installed");
    });
    
    // Simplified: return false to let vanilla toggle
    (void)refl;
    return false;
}

bool Hook_ControlCaptureKey(rex::ppc::Register& r11, rex::ppc::Register& r28) {
    // 0x82727044: r28 = out type pointer (0 = keyboard key), r11 = out value.
    // Returning true jumps to the function's own `stw r11,0(r24); li r3,1` tail.
    const uint32_t out_type = r28.u32;
    if (!GuestHeapPtr(out_type)) return false;
    auto& k = GetGuestKeyLatch();
    std::lock_guard<std::mutex> lk(k.mutex);
    for (int sc = 1; sc < 256; ++sc) {
        if (!k.just[sc]) continue;
        k.just[sc] = 0;
        mcla::WriteGuestBE32(out_type, 0);  // type 0 = keyboard key
        r11.u64 = static_cast<uint64_t>(sc);
        static std::once_flag announced;
        std::call_once(announced, [] {
            SDL_Log("[ControlCaptureKey] keyboard capture enabled");
        });
        return true;
    }
    return false;
}

bool Hook_ControlLabel(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5) {
    // 0x82679678: r3 = type (0 = keyboard key), r4 = value, r5 = out isIcon.
    // A keyboard label needs a guest string allocated from the title's heap;
    // leave it to vanilla until we have a safe guest allocator on Android.
    (void)r3;
    (void)r4;
    (void)r5;
    LogStubOnce("Hook_ControlLabel");
    return false;
}

bool Hook_ControllerMenuKey(rex::ppc::Register& r3, rex::ppc::Register& r4) {
    // 0x8264D0E4: r3 = screen, r4 = key. This hook exists to take over keys 55
    // and 63 for LARecomp's extra "PLAYSTATION BUTTONS" row; that row is not
    // appended on Android (Hook_ListViewPopulate is a stub), so pass through.
    (void)r3;
    (void)r4;
    LogStubOnce("Hook_ControllerMenuKey");
    return false;
}

bool Hook_EnablePMSave(rex::ppc::Register& r3, rex::ppc::Register& r4) {
    // r3 = pause menu save pointer, r4 = output
    // Adds "Save (Dev Only)" menu item to pause menu
    uint32_t pm_save = r3.u32;
    
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[EnablePMSave] Save menu hook installed");
    });
    
    // Simplified: just signal success
    r4.u64 = 1;
    return true;
}

bool Hook_EnablePMTeste(rex::ppc::Register& r3, rex::ppc::Register& r4) {
    // Same call-site shape as Hook_EnablePMSave (a pause-menu item registration).
    // Setting the output flag and skipping the guest block re-enables the entry.
    (void)r3;
    r4.u64 = 1;
    return true;
}

bool Hook_FlashCommandLog(rex::ppc::Register& r5) {
    (void)r5;
    LogStubOnce("Hook_FlashCommandLog");
    return false;
}

bool Hook_LanAccept(rex::ppc::Register& r30, rex::ppc::Register& r28) {
    (void)r30;
    (void)r28;
    LogStubOnce("Hook_LanAccept");
    return false;
}

bool Hook_ListViewPopulate(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_ListViewPopulate");
    return false;
}

bool Hook_MenuCameraPick(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_MenuCameraPick");
    return false;
}

bool Hook_MenuKeyDispatch(rex::ppc::Register& r31, rex::ppc::Register& r28, rex::ppc::Register& r27) {
    (void)r28;
    (void)r27;
    const uint64_t obj = r31.u64;
    static std::unordered_set<uint64_t> seen;
    static int n = 0;
    if (mcla::IsGuestPtr(obj) && seen.emplace(obj).second && n++ < 200) {
        const uint32_t vt = mcla::ReadGuestBE32(static_cast<uint32_t>(obj));
        const uint16_t key = mcla::ReadGuestBE16(static_cast<uint32_t>(obj) + 72);
        SDL_Log("[MCLA_MenuKey] obj=%08X vt=%08X key=%04X", static_cast<unsigned>(obj), vt, key);
    }
    LogStubOnce("Hook_MenuKeyDispatch");
    return false;
}

bool Hook_PMLodTrafficClick(rex::ppc::Register& r3, rex::ppc::Register& r31) {
    (void)r3;
    (void)r31;
    LogStubOnce("Hook_PMLodTrafficClick");
    return false;
}

bool Hook_PopulateRedirect(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_PopulateRedirect");
    return false;
}

namespace {
// Port of LARecomp's pump_wake.cpp "pump_wake_on_demand" (POSIX/Android):
// the game's frame-pacing thread ends every round with Sleep(ms) (7 ms). That
// Sleep is replaced by a wait on a condition variable that the main thread's
// ring wait signals when it is waiting for a free slot, so the round comes at
// once instead of at the fixed 7 ms rhythm. Off when the process has too few
// CPUs, with an audio-mixer watchdog (40 ms gap while a round came early within
// 2 s -> back to the game's own Sleep for 60 s, off for the session on a
// second trip).
std::mutex g_pump_mutex;
std::condition_variable g_pump_cv;
bool g_pump_wake_flag = false;
std::atomic<bool> g_pump_waiting{false};
std::atomic<int64_t> g_pump_last_early_ns{0};
std::atomic<int64_t> g_pump_mixer_ns{0};
std::atomic<int64_t> g_pump_paused_until_ns{0};
std::atomic<uint32_t> g_pump_trips{0};

int64_t PumpNowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}
bool PumpEnoughProcessors() {
    static const bool ok = [] {
        unsigned n = std::thread::hardware_concurrency();
        if (n != 0 && n < 4) {
            SDL_Log("[PumpWake] off: %u logical processors, 4 needed", n);
        }
        return n == 0 || n >= 4;
    }();
    return ok;
}
bool PumpAllowed(int64_t now) {
    return PumpEnoughProcessors() && g_pump_trips.load(std::memory_order_relaxed) < 2 &&
           now >= g_pump_paused_until_ns.load(std::memory_order_relaxed);
}
void PumpWake() {
    { std::lock_guard<std::mutex> lk(g_pump_mutex); g_pump_wake_flag = true; }
    g_pump_cv.notify_all();
}
void PumpWakeIfWaiting(uint32_t r31) {
    if (!g_pump_waiting.load(std::memory_order_acquire)) return;
    // Same ring selector as LARecomp: rlwinm r8,r11,30,2,28 on ctx+199.
    const uint32_t v = mcla::IsGuestPtr(r31 + 199) ? mcla::ReadGuestU8(r31 + 199) : 0;
    if (((v >> 2) & 0x38) != 0) return;
    PumpWake();
}
}  // namespace

bool Hook_PumpWake(rex::ppc::Register& r3) {
    const uint32_t ms = r3.u32;
    const int64_t now = PumpNowNs();
    if (ms == 0 || !PumpAllowed(now)) return false;
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[PumpWake] on: the frame-pacing thread comes round when the main thread waits for it");
    });
    {
        std::lock_guard<std::mutex> lk(g_pump_mutex);
        g_pump_wake_flag = false;
    }
    g_pump_waiting.store(true, std::memory_order_seq_cst);
    bool early;
    {
        std::unique_lock<std::mutex> lk(g_pump_mutex);
        early = g_pump_cv.wait_for(lk, std::chrono::milliseconds(ms),
                                   [] { return g_pump_wake_flag; });
    }
    g_pump_waiting.store(false, std::memory_order_seq_cst);
    if (early) {
        if (g_pump_last_early_ns.exchange(PumpNowNs(), std::memory_order_relaxed) == 0) {
            SDL_Log("[PumpWake] first round that came early");
        }
    }
    return true;
}

bool Hook_PumpWakeRingWait(rex::ppc::Register& r31, rex::ppc::Register& r30, rex::ppc::Register& r29, rex::ppc::Register& r26, rex::ppc::Register& r3) {
    (void)r30; (void)r29; (void)r26; (void)r3;
    PumpWakeIfWaiting(r31.u32);
    return false;  // keep the game's own ring polling
}

bool Hook_RexGlueCancel(rex::ppc::Register& r31) {
    (void)r31;
    LogStubOnce("Hook_RexGlueCancel");
    return false;
}

bool Hook_RmrDownloadFile(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5, rex::ppc::Register& r6, rex::ppc::Register& r7, rex::ppc::Register& r8, rex::ppc::Register& r9) {
    (void)r3;
    (void)r4;
    (void)r5;
    (void)r6;
    (void)r7;
    (void)r8;
    (void)r9;
    LogStubOnce("Hook_RmrDownloadFile");
    return false;
}

bool Hook_RmrGetTableSize(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5, rex::ppc::Register& r6, rex::ppc::Register& r7, rex::ppc::Register& r8) {
    (void)r3;
    (void)r4;
    (void)r5;
    (void)r6;
    (void)r7;
    (void)r8;
    LogStubOnce("Hook_RmrGetTableSize");
    return false;
}

bool Hook_RmrOverwriteFile(rex::ppc::Register& r1, rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5, rex::ppc::Register& r6, rex::ppc::Register& r7, rex::ppc::Register& r8, rex::ppc::Register& r9, rex::ppc::Register& r10) {
    (void)r1;
    (void)r3;
    (void)r4;
    (void)r5;
    (void)r6;
    (void)r7;
    (void)r8;
    (void)r9;
    (void)r10;
    LogStubOnce("Hook_RmrOverwriteFile");
    return false;
}

bool Hook_RmrOverwriteUserData(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5, rex::ppc::Register& r6, rex::ppc::Register& r7, rex::ppc::Register& r8, rex::ppc::Register& r9) {
    (void)r3;
    (void)r4;
    (void)r5;
    (void)r6;
    (void)r7;
    (void)r8;
    (void)r9;
    LogStubOnce("Hook_RmrOverwriteUserData");
    return false;
}

bool Hook_RmrRateRecord(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5, rex::ppc::Register& r6, rex::ppc::Register& r7, rex::ppc::Register& r8) {
    (void)r3;
    (void)r4;
    (void)r5;
    (void)r6;
    (void)r7;
    (void)r8;
    LogStubOnce("Hook_RmrRateRecord");
    return false;
}

bool Hook_RmrReadByGamer(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5, rex::ppc::Register& r6, rex::ppc::Register& r7, rex::ppc::Register& r8, rex::ppc::Register& r9) {
    (void)r3;
    (void)r4;
    (void)r5;
    (void)r6;
    (void)r7;
    (void)r8;
    (void)r9;
    LogStubOnce("Hook_RmrReadByGamer");
    return false;
}

bool Hook_RmrReadByRank(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5, rex::ppc::Register& r6, rex::ppc::Register& r7, rex::ppc::Register& r8, rex::ppc::Register& r9, rex::ppc::Register& r10) {
    (void)r3;
    (void)r4;
    (void)r5;
    (void)r6;
    (void)r7;
    (void)r8;
    (void)r9;
    (void)r10;
    LogStubOnce("Hook_RmrReadByRank");
    return false;
}

bool Hook_RmrReadRandom(rex::ppc::Register& r1, rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5, rex::ppc::Register& r6, rex::ppc::Register& r7, rex::ppc::Register& r8, rex::ppc::Register& r9, rex::ppc::Register& r10) {
    (void)r1;
    (void)r3;
    (void)r4;
    (void)r5;
    (void)r6;
    (void)r7;
    (void)r8;
    (void)r9;
    (void)r10;
    LogStubOnce("Hook_RmrReadRandom");
    return false;
}

bool Hook_RmrUploadFile(rex::ppc::Register& r1, rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5, rex::ppc::Register& r6, rex::ppc::Register& r7, rex::ppc::Register& r8, rex::ppc::Register& r9, rex::ppc::Register& r10) {
    (void)r1;
    (void)r3;
    (void)r4;
    (void)r5;
    (void)r6;
    (void)r7;
    (void)r8;
    (void)r9;
    (void)r10;
    LogStubOnce("Hook_RmrUploadFile");
    return false;
}

bool Hook_StringTableLanguage(rex::ppc::Register& r3, rex::ppc::Register& r4) {
    // 0x82218A38: string table constructor — r3 = table, r4 = language id.
    // Map the launcher's Language setting onto the Xbox 360 XC_LANGUAGE codes
    // the table expects (1 English, 2 Japanese, 3 German, 4 French, 5 Spanish,
    // 8 Traditional Chinese, 10 Simplified Chinese).
    static const uint32_t kXcLanguage[] = {1, 5, 4, 3, 2, 10};  // matches mcla::Language
    const uint32_t observed = static_cast<uint32_t>(r4.u32);
    const int lang = static_cast<int>(mcla::GetConfig().language);
    static bool logged = false;
    if (!logged) {
        logged = true;
        SDL_Log("[MCLA_Hooks] StringTableLanguage: r3=0x%08X r4=%u (launcher language=%d)",
                static_cast<uint32_t>(r3.u32), observed, lang);
    }
    // Only touch r4 when it already looks like an XC_LANGUAGE value (1..16);
    // otherwise the second argument means something else at this call site.
    if (lang >= 0 && lang < 6 && observed >= 1 && observed <= 16) {
        r4.u64 = kXcLanguage[lang];
    }
    return false;
}

bool MCLA_CarShaderBindDone_823794C8(rex::ppc::Register& r31) {
    (void)r31;
    LogStubOnce("MCLA_CarShaderBindDone_823794C8");
    return false;
}

bool MCLA_CarShaderBindDone_82379548(rex::ppc::Register& r31) {
    (void)r31;
    LogStubOnce("MCLA_CarShaderBindDone_82379548");
    return false;
}

bool MCLA_CustomMusic_StartSong(rex::ppc::Register& r31) {
    (void)r31;
    LogStubOnce("MCLA_CustomMusic_StartSong");
    return false;
}

bool MCLA_MapCursorMagnetGuard() {
    LogStubOnce("MCLA_MapCursorMagnetGuard");
    return false;
}

bool MCLA_MapCursorSweepNullGuard(rex::ppc::Register& r31, rex::ppc::Register& r30, rex::ppc::Register& r26) {
    (void)r31;
    (void)r30;
    (void)r26;
    LogStubOnce("MCLA_MapCursorSweepNullGuard");
    return false;
}

bool MCLA_MenuListNullTableGuard(rex::ppc::Register& r30) {
    (void)r30;
    LogStubOnce("MCLA_MenuListNullTableGuard");
    return false;
}

bool MCLA_PauseListVtableGuard(rex::ppc::Register& r31) {
    (void)r31;
    LogStubOnce("MCLA_PauseListVtableGuard");
    return false;
}

bool MCLA_ShaderGroupLookup_82193AF8(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("MCLA_ShaderGroupLookup_82193AF8");
    return false;
}

bool MCLA_TrafficBoundRelease_8259AA40(rex::ppc::Register& r30) {
    (void)r30;
    LogStubOnce("MCLA_TrafficBoundRelease_8259AA40");
    return false;
}

bool MCLA_UI_SkipMissingLights(rex::ppc::Register& r3) {
    // r3 = light entity pointer. Keep vanilla behavior (do not skip) for now;
    // returning true would discard missing-light entities during UI draw.
    uint32_t entity = r3.u32;
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[UiScene] SkipMissingLights hook installed");
    });
    (void)entity;
    return false;
}

bool MCLAUseRealDelta() {
    // Feed the simulation the measured frame time instead of the engine's fixed
    // 30 Hz timestep (BadassBaboon's real_frame_delta=1). The measured unscaled
    // delta is already computed at [r3+0x58] and the scaled one at [r3+0x08];
    // this jump to 0x821BDC34 makes the game use them. The guest clock is a
    // verified-real-time 50 MHz source, so this is what keeps the world advancing
    // at full speed instead of a fixed 33 ms step.
    return true;
}

bool Patch_60FPS_Byte(rex::ppc::Register& r11) {
    (void)r11;
    LogStubOnce("Patch_60FPS_Byte");
    return false;
}

// Aspecto del encuadre: se definen junto a Patch_ScreenSize, al final del
// fichero; los sitios del 16:9 del juego los usan mucho antes.
static double ScreenAspectInForce();
static bool WantsWideScreen();

bool Patch_AspectRatio_82214BB8(rex::ppc::Register& f10) {
    if (!WantsWideScreen()) return false;
    f10.f64 = ScreenAspectInForce();
    return true;
}

// Viewport ortográfico del espejo retrovisor: su ancho es la altura (f30) por
// el aspecto (f0), así que con el encuadre ancho el espejo crece con él.
bool Patch_AspectRatio_82233EB4(rex::ppc::Register& f0, rex::ppc::Register& f30) {
    (void)f30;
    if (!WantsWideScreen()) return false;
    f0.f64 = ScreenAspectInForce();
    return true;
}

bool Patch_AspectRatio_8223E5E0(rex::ppc::Register& f13) {
    if (!WantsWideScreen()) return false;
    f13.f64 = ScreenAspectInForce();
    return true;
}

bool Patch_AspectRatio_822C0918(rex::ppc::Register& f0) {
    (void)f0;
    LogStubOnce("Patch_AspectRatio_822C0918");
    return false;
}

// sub_822E5E10, el constructor de cámaras: f12 es el aspecto antes de su mezcla
// y f30 el ángulo vertical en grados. El ancho crece solo (Hor+): f30 no se toca.
bool Patch_AspectRatio_822E5E68(rex::ppc::Register& f12, rex::ppc::Register& f30) {
    (void)f30;
    if (!WantsWideScreen()) return false;
    static std::atomic<uint32_t> logged{0};
    if (logged.fetch_add(1) == 0) {
        SDL_Log("[MCLA_Aspect] encuadre %.4f:1 (16:9 = %.4f)", ScreenAspectInForce(), 16.0 / 9.0);
    }
    f12.f64 = ScreenAspectInForce();
    return true;
}

bool Patch_BypassContentCheck(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5) {
    // 0x823882B8: entitlement bit test. r3 = object (word 0 = mask of owned
    // bits), r4 = requested bit, r5 = byte flag picking the comparison form.
    // The guest block returns `(owned & requested) == requested` in r3;
    // answering "present" here makes the caller take the licensed path.
    static bool logged = false;
    if (!logged) {
        logged = true;
        const uint32_t owned = mcla::IsGuestPtr(r3.u32) ? mcla::ReadGuestBE32(r3.u32) : 0;
        SDL_Log("[MCLA_Hooks] Patch_BypassContentCheck: owned=0x%08X r4=0x%08X r5=0x%08X",
                owned, static_cast<uint32_t>(r4.u32), static_cast<uint32_t>(r5.u32));
    }
    r3.u64 = 1;
    return true;
}

bool Patch_DebugCamGate() {
    LogStubOnce("Patch_DebugCamGate");
    return false;
}

bool Patch_DisableImposterShadows(rex::ppc::Register& r11) {
    if (!mcla::GetConfig().imposter_shadows) {
        r11.u64 = 0;  // li r11, 0: sin sombras de impostor (LARecomp, misma rama)
        return true;
    }
    return false;
}

bool Patch_DisableMotionBlur(rex::ppc::Register& r3) {
    if (!mcla::GetConfig().motion_blur) {
        r3.u64 = 0;  // li r3, 0: el juego no arma el post-proceso de motion blur
        return true;
    }
    return false;
}

bool Patch_DisableMSAA(rex::ppc::Register& r11) {
    // El juego elige aquí cuántas muestras pide para sus superficies: 4 por la
    // rama de r11 <= 576 y 1 por la de r11 != 0 (lo escribe en device+384). Con
    // 4 muestras, 720p no cabe en la EDRAM y el tiling predicado parte la
    // pantalla en dos pasadas (tile 1280x512 sobre 1280x720): la escena se paga
    // dos veces y con el doble de muestras. Medido en el título, mismo sitio:
    // 4 muestras -> 550 ms por tick (reloj del mundo al 29 %); 1 muestra ->
    // 215 ms y 2,6x más tick, con el tiling en una sola pasada. Lo decide el
    // interruptor de MSAA de Gráficos.
    if (!mcla::GetConfig().msaa_enabled) {
        r11.u64 = 1;
        return true;
    }
    return false;
}

bool Patch_DisableRubberBanding() {
    LogStubOnce("Patch_DisableRubberBanding");
    return false;
}

bool Patch_EdramLimit(rex::ppc::Register& r3, rex::ppc::Register& r30, rex::ppc::Register& r11) {
    // El chequeo del guest es `base + size <= 2048` (tiles de EDRAM). Si salta
    // alguna vez, el juego pide más EDRAM del que el port declara.
    static std::atomic<uint32_t> n{0}, over{0};
    const uint32_t base = r3.u32, size = r30.u32, end = r11.u32;
    ++n;
    if (end > 2048u) {
        const uint32_t o = ++over;
        if (o <= 12 || (o % 200) == 0) {
            SDL_Log("[MCLA_Edram] #%u base=%u size=%u end=%u (>2048)", o, base, size, end);
        }
    }
    return false;
}

bool Patch_FenceSpinThrottle() {
    // The guest's D3D fence poll (sub_82412F98) runs a tight loop of 32 `mr r31,r31`
    // NOPs meant to pause in-order PPC pipelines. On the host those compile to an
    // unconstrained busy-wait that burns ~40% of the render thread. Yield instead of
    // spinning: returning true jumps to 0x82412FD8, bypassing the 32 NOPs. This frees
    // CPU so the game thread isn't starved (the slow-motion culprit).
    // Yielding alone is not enough on Android: sched_yield() returns immediately when
    // no other task is runnable on the core, so the fetch stays hot at ~100% CPU.
    // Yield a handful of times to keep fence latency low, then sleep briefly.
    static thread_local uint32_t spins = 0;
    if (++spins <= 32) {
        std::this_thread::yield();
    } else {
        spins = 0;
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    return true;
}

bool Patch_ImpostorShadowGuard(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Patch_ImpostorShadowGuard");
    return false;
}

bool Patch_MapVisibleAspect_82620700(rex::ppc::Register& f27) {
    (void)f27;
    LogStubOnce("Patch_MapVisibleAspect_82620700");
    return false;
}

bool Patch_PhysicsCollision() {
    LogStubOnce("Patch_PhysicsCollision");
    return false;
}

bool Patch_PlatformPush(rex::ppc::Register& r5) {
    (void)r5;
    LogStubOnce("Patch_PlatformPush");
    return false;
}

bool Patch_PropOwnerPoseGuard(rex::ppc::Register& r31, rex::ppc::Register& r4) {
    (void)r31;
    (void)r4;
    LogStubOnce("Patch_PropOwnerPoseGuard");
    return false;
}

bool Patch_PropOwnerSyncGuard(rex::ppc::Register& r31, rex::ppc::Register& r4) {
    (void)r31;
    (void)r4;
    LogStubOnce("Patch_PropOwnerSyncGuard");
    return false;
}

bool Patch_RearViewFrameSkip() {
    LogStubOnce("Patch_RearViewFrameSkip");
    return false;
}

bool Patch_SpeedUnits(rex::ppc::Register& r11) {
    (void)r11;
    LogStubOnce("Patch_SpeedUnits");
    return false;
}

bool Patch_WheelFitBypass() {
    LogStubOnce("Patch_WheelFitBypass");
    return false;
}

bool SkipIntro() {
    LogStubOnce("SkipIntro");
    return false;
}

void Hook_BrowserJoinSession(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_BrowserJoinSession");
}

void Hook_BrowserLanResult(rex::ppc::Register& r1, rex::ppc::Register& r27) {
    (void)r1;
    (void)r27;
    LogStubOnce("Hook_BrowserLanResult");
}

void Hook_BrowserLiveResult(rex::ppc::Register& r30, rex::ppc::Register& r3) {
    (void)r30;
    (void)r3;
    LogStubOnce("Hook_BrowserLiveResult");
}

void Hook_CacheVinylPaint(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5, rex::ppc::Register& r6) {
    (void)r3;
    (void)r4;
    (void)r5;
    (void)r6;
    LogStubOnce("Hook_CacheVinylPaint");
}

void Hook_CameraMatrixPublish(rex::ppc::Register& r30) {
    (void)r30;
    LogStubOnce("Hook_CameraMatrixPublish");
}

void Hook_CameraPostUpdate(rex::ppc::Register& r20) {
    (void)r20;
    LogStubOnce("Hook_CameraPostUpdate");
}

void Hook_CameraPrePublish(rex::ppc::Register& r20) {
    (void)r20;
    LogStubOnce("Hook_CameraPrePublish");
}

void Hook_CameraStateUpdate(rex::ppc::Register& r31) {
    (void)r31;
    LogStubOnce("Hook_CameraStateUpdate");
}

void Hook_CameraSystem(rex::ppc::Register& r20, rex::ppc::Register& r24) {
    (void)r20;
    (void)r24;
    LogStubOnce("Hook_CameraSystem");
}

void Hook_CaptureDistrict(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_CaptureDistrict");
}

void Hook_CapturePMContinue(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_CapturePMContinue");
}

void Hook_CarbonGarageProbe(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_CarbonGarageProbe");
}

void Hook_CarbonGarageSelect(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5, rex::ppc::Register& r6) {
    (void)r3;
    (void)r4;
    (void)r5;
    (void)r6;
    LogStubOnce("Hook_CarbonGarageSelect");
}

void Hook_CarbonUiTick(rex::ppc::Register& r3) {
    // r3 = Carbon UI context pointer
    uint32_t ctx_ptr = r3.u32;
    
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[Carbon] UiTick hook installed");
    });
    
    (void)ctx_ptr;
}

void Hook_ChallengeClockGate(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_ChallengeClockGate");
}

void Hook_ChallengeHostPublishGate(rex::ppc::Register& r3, rex::ppc::Register& r4) {
    (void)r3;
    (void)r4;
    LogStubOnce("Hook_ChallengeHostPublishGate");
}

void Hook_ChallengeIsGroupHost(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_ChallengeIsGroupHost");
}

void Hook_ChallengeProp3Gate(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_ChallengeProp3Gate");
}

void Hook_ChallengeProposeRoute(rex::ppc::Register& r3, rex::ppc::Register& r29) {
    (void)r3;
    (void)r29;
    LogStubOnce("Hook_ChallengeProposeRoute");
}

void Hook_ChallengeResolveChallenger(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_ChallengeResolveChallenger");
}

void Hook_ChallengeTimeGate(rex::ppc::Register& r3, rex::ppc::Register& r4) {
    (void)r3;
    (void)r4;
    LogStubOnce("Hook_ChallengeTimeGate");
}

void Hook_ClockAmOwner(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_ClockAmOwner");
}

void Hook_ClockOwnerRecord(rex::ppc::Register& r31) {
    (void)r31;
    LogStubOnce("Hook_ClockOwnerRecord");
}

void Hook_ClockResolveOwner(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_ClockResolveOwner");
}

void Hook_ClockSessionReady(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_ClockSessionReady");
}

void Hook_ClockStarting(rex::ppc::Register& r5, rex::ppc::Register& r7) {
    (void)r5;
    (void)r7;
    LogStubOnce("Hook_ClockStarting");
}

void Hook_ControlMapRebuilt(rex::ppc::Register& r30) {
    // 0x822A4EB4: sub_822A4DE8 finished rebuilding the player's mapper;
    // r30 = controller struct {+4 player, +8 mapper, +12 outputs}.
    if (!GuestHeapPtr(r30.u32)) return;
    if (mcla::ReadGuestBE32(r30.u32 + 4) != 0) return;  // player 0 only
    if (!g_game_entered.exchange(true, std::memory_order_relaxed)) {
        SDL_Log("[GuestInput] player 0 control map built; keyboard menu keys now go through ioMapper");
    }
}

void Hook_DisplayGammaType(rex::ppc::Register& r1) {
    (void)r1;
    LogStubOnce("Hook_DisplayGammaType");
}

void Hook_DumpJoinBlob(rex::ppc::Register& r4) {
    (void)r4;
    LogStubOnce("Hook_DumpJoinBlob");
}

void Hook_InviteReceiveProbe(rex::ppc::Register& r4, rex::ppc::Register& r5) {
    (void)r4;
    (void)r5;
    LogStubOnce("Hook_InviteReceiveProbe");
}

void Hook_InviteSendProbe(rex::ppc::Register& r3, rex::ppc::Register& r4) {
    (void)r3;
    (void)r4;
    LogStubOnce("Hook_InviteSendProbe");
}

void Hook_KeyboardFeed() {
    // 0x82614CFC: every path out of sub_82614C70 converges here, just before
    // byte_82905738 is published to byte_82905538 (read by ioMapper type 0/14).
    // XamInputGetKeystrokeEx is unavailable on Android, so feed the host key
    // latch directly into the guest's pending-key table.
    uint8_t* base = mcla::GetMembase();
    if (!base) return;
    PublishGuestKeys(base);
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[GuestInput] keyboard feed enabled @0x%08X", kGuestKeysPending);
    });
}

void Hook_LanFillElement(rex::ppc::Register& r27, rex::ppc::Register& r28, rex::ppc::Register& r30) {
    (void)r27;
    (void)r28;
    (void)r30;
    LogStubOnce("Hook_LanFillElement");
}

void Hook_LeaderboardWrite(rex::ppc::Register& r25, rex::ppc::Register& r5, rex::ppc::Register& r6) {
    (void)r25;
    (void)r5;
    (void)r6;
    LogStubOnce("Hook_LeaderboardWrite");
}

void Hook_LzxDecompressPre(rex::ppc::Register& r1) {
    // r1 = pointer to LZX decompress context
    uint32_t ctx = r1.u32;
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[LzxDecompress] Pre hook installed");
    });
    // Could add decompression logging or custom decompression here
}

void Hook_LzxDecompressPost(rex::ppc::Register& r1, rex::ppc::Register& r3) {
    // r1 = context, r3 = result
    uint32_t ctx = r1.u32;
    uint32_t result = r3.u32;
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[LzxDecompress] Post hook installed");
    });
    // Could verify decompression result here
}

void Hook_MapInputTick(rex::ppc::Register& r31, rex::ppc::Register& f1) {
    // 0x8262A6AC: r31 = map screen, f1 = frame delta. The guest reads the
    // cursor stick from pad 0 (+18/+19) itself via MclaInputDriver, so no
    // guest memory write is needed here yet.
    (void)r31;
    (void)f1;
    LogStubOnce("Hook_MapInputTick");
}

void Hook_MenuCameraFinal(rex::ppc::Register& r1, rex::ppc::Register& r24) {
    (void)r1;
    (void)r24;
    LogStubOnce("Hook_MenuCameraFinal");
}

void Hook_NetBigSessionDefault(rex::ppc::Register& r11) {
    (void)r11;
    LogStubOnce("Hook_NetBigSessionDefault");
}

void Hook_NetBigSessionFlag(rex::ppc::Register& r11) {
    (void)r11;
    LogStubOnce("Hook_NetBigSessionFlag");
}

void Hook_NetLinkWhileDown(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_NetLinkWhileDown");
}

void Hook_NetLinkWhileUp(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_NetLinkWhileUp");
}

void Hook_PadBitsFinalize(rex::ppc::Register& r31) {
    // 0x82615048: r31 = 0x82905388 + 64 * padIndex; +8 holds the final button
    // mask. Title and sign-in screens read these raw bits instead of a UI
    // mapper, so OR in the host gamepad state (and menu keys before the game
    // is entered) to make taps visible even when the guest poll is slow.
    const uint32_t pad = r31.u32;
    if (pad != kGuestPadBase) return;  // player 0 only
    if (!mcla::GetConfig().use_gamepad) return;
    uint32_t host_bits = HostPadBits(mcla::GetGamepadManager().GetState());
    if (!g_game_entered.load(std::memory_order_relaxed)) {
        host_bits |= HostMenuKeyBits();
    }
    if (!host_bits) return;
    const uint32_t addr = pad + kGuestPadBits;
    const uint32_t bits = mcla::ReadGuestBE32(addr) | host_bits;
    mcla::WriteGuestBE32(addr, bits);
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[GuestInput] pad bits finalize enabled @0x%08X", kGuestPadBase);
    });
}

void Hook_PhotoModeCapture(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_PhotoModeCapture");
}

void Hook_PlatformVarInit(rex::ppc::Register& r27) {
    (void)r27;
    LogStubOnce("Hook_PlatformVarInit");
}

void Hook_PromptDropped() {
    LogStubOnce("Hook_PromptDropped");
}

void Hook_PromptEntryGate(rex::ppc::Register& r11) {
    (void)r11;
    LogStubOnce("Hook_PromptEntryGate");
}

void Hook_PromptFlowGate(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_PromptFlowGate");
}

void Hook_PromptRaised() {
    LogStubOnce("Hook_PromptRaised");
}

void Hook_PromptStateIdle(rex::ppc::Register& r11) {
    (void)r11;
    LogStubOnce("Hook_PromptStateIdle");
}

void Hook_PromptTableGate(rex::ppc::Register& r3, rex::ppc::Register& r25) {
    (void)r3;
    (void)r25;
    LogStubOnce("Hook_PromptTableGate");
}

void Hook_PromptTimeGate(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_PromptTimeGate");
}

void Hook_PropOwnerCreated(rex::ppc::Register& r3, rex::ppc::Register& r31) {
    (void)r3;
    (void)r31;
    LogStubOnce("Hook_PropOwnerCreated");
}

void Hook_PropOwnerFreed(rex::ppc::Register& r31, rex::ppc::Register& r1) {
    (void)r31;
    (void)r1;
    LogStubOnce("Hook_PropOwnerFreed");
}

void Hook_PumpWakeMixerDone() {
    // Audio mixer watchdog (port of LARecomp pump_wake.cpp): the mixer reports a
    // finished frame here. A gap of 40 ms or more since the previous one is the
    // audio running dry; with the wake on and a round that came early within 2 s
    // it trips the on-demand wake (60 s pause, off for the session on a 2nd trip).
    const int64_t now = PumpNowNs();
    const int64_t last = g_pump_mixer_ns.exchange(now, std::memory_order_relaxed);
    if (last == 0) {
        SDL_Log("[PumpWake] the audio watchdog sees the mixer");
        return;
    }
    if (now - last < 40'000'000) return;
    const int64_t gap_ms = (now - last) / 1'000'000;
    const int64_t early = g_pump_last_early_ns.load(std::memory_order_relaxed);
    if (early != 0 && now - early < 2'000'000'000 && PumpAllowed(now)) {
        const uint32_t trips = g_pump_trips.fetch_add(1, std::memory_order_relaxed) + 1;
        if (trips == 1) g_pump_paused_until_ns.store(now + 60'000'000'000LL, std::memory_order_relaxed);
        SDL_Log("[PumpWake] mixer idle %lld ms while the thread was coming round early: %s",
                (long long)gap_ms,
                trips == 1 ? "back to the game's own Sleep for 60 s, off for the session if it happens again"
                           : "off for the rest of the session");
        return;
    }
    static std::atomic<int> logged{0};
    if (logged.fetch_add(1, std::memory_order_relaxed) < 50) {
        SDL_Log("[PumpWake] mixer idle %lld ms", (long long)gap_ms);
    }
}

void Hook_PumpWakeSlotFreed() {
    // On Android, we don't have the Win32 event system
    // The frame pacing is handled by Hook_PumpWake sleep
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[PumpWake] SlotFreed hook called (no-op on Android)");
    });
}

void Hook_RmrEnter(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_RmrEnter");
}

void Hook_RmrPump(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_RmrPump");
}

void Hook_RoadReflCarsEnter(rex::ppc::Register& r30, rex::ppc::Register& r28, rex::ppc::Register& r13) {
    (void)r30;
    (void)r28;
    (void)r13;
    LogStubOnce("Hook_RoadReflCarsEnter");
}

void Hook_RoadReflCarsGate(rex::ppc::Register& r10) {
    (void)r10;
    LogStubOnce("Hook_RoadReflCarsGate");
}

void Hook_RoadReflCarsPlane(rex::ppc::Register& f0) {
    (void)f0;
    LogStubOnce("Hook_RoadReflCarsPlane");
}

void Hook_ScriptButtonRead(rex::ppc::Register& r3, rex::ppc::Register& r30, rex::ppc::Register& r7, rex::ppc::Register& r11) {
    // 0x822C8030: r3 = press (hook may set), r30 = button bit index,
    // r7 = pad's new button mask, r11 = pad record.
    AnswerScriptButton(r3, r11.u32, r30.u32, r7.u32);
}

void Hook_ScriptButtonRefused() {
    ScriptRefused();
}

void Hook_ScriptHighbeamsAnswer(rex::ppc::Register& r3) {
    ActionAnswered(r3);
}

void Hook_ScriptHighbeamsAsk(rex::ppc::Register& r3, rex::ppc::Register& r4) {
    t_script_controls = r3.u32;
    t_script_action = r4.u32;
}

void Hook_ScriptHighbeamsRefused() {
    ScriptRefused();
}

void Hook_ScriptPadRead(rex::ppc::Register& r8, rex::ppc::Register& r5, rex::ppc::Register& r3, rex::ppc::Register& r6) {
    // 0x822C8B34: r8 = press (hook may set), r5 = button bit index,
    // r3 = pad's new button mask, r6 = pad (script's number).
    AnswerScriptButton(r8, r6.u32, r5.u32, r3.u32);
}

void Hook_ScriptUiPressedAnswer(rex::ppc::Register& r3) {
    ActionAnswered(r3);
}

void Hook_ScriptUiPressedAsk(rex::ppc::Register& r3, rex::ppc::Register& r4) {
    t_script_controls = r3.u32;
    t_script_action = r4.u32;
}

void Hook_SessionCreateObject(rex::ppc::Register& r11) {
    (void)r11;
    LogStubOnce("Hook_SessionCreateObject");
}

void Hook_SquashInjectMatrix(rex::ppc::Register& r4, rex::ppc::Register& r6) {
    (void)r4;
    (void)r6;
    LogStubOnce("Hook_SquashInjectMatrix");
}

void Hook_SquashSelectVehicle(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_SquashSelectVehicle");
}

void Hook_SquashWorldMatrix(rex::ppc::Register& r4) {
    (void)r4;
    LogStubOnce("Hook_SquashWorldMatrix");
}

void Hook_SwfContextEnter(rex::ppc::Register& r3) {
    // r3 = SWF movie context pointer
    uint32_t ctx = r3.u32;
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[SWF] Context enter hook installed");
    });
    // Track current SWF context for UI hooks
}

void Hook_TimeOfDay(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_TimeOfDay");
}

void Hook_TireOffsetWheels(rex::ppc::Register& r31) {
    (void)r31;
    LogStubOnce("Hook_TireOffsetWheels");
}

void Hook_TournamentPump(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Hook_TournamentPump");
}

void Hook_TriggerLineSweep(rex::ppc::Register& r1, rex::ppc::Register& r31, rex::ppc::Register& r27) {
    (void)r1;
    (void)r31;
    (void)r27;
    LogStubOnce("Hook_TriggerLineSweep");
}

void Hook_TriggersHud(rex::ppc::Register& r30) {
    (void)r30;
    LogStubOnce("Hook_TriggersHud");
}

void Hook_UiCamCtrl(rex::ppc::Register& r31, rex::ppc::Register& f0) {
    (void)r31;
    (void)f0;
    LogStubOnce("Hook_UiCamCtrl");
}

void Hook_UiCamDone() {
    LogStubOnce("Hook_UiCamDone");
}

void Hook_UiColor_Edit(rex::ppc::Register& r11) {
    // r11 = ARGB color value for edit/selection UI elements
    uint32_t color = r11.u32;

    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[UiColor] Edit remapping hook installed");
    });

    (void)color;
}

void Hook_UiColor_Fill(rex::ppc::Register& r11) {
    // r11 = ARGB color value
    // UI color remapping hook - simplified for Android
    uint32_t color = r11.u32;
    
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[UiColor] Fill remapping hook installed");
    });
    
    // Full implementation would remap colors based on theme
    // For now, just pass through
    (void)color;
}

void Hook_UiColor_TextInit(rex::ppc::Register& r11) {
    // r11 = ARGB color value
    uint32_t color = r11.u32;
    
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[UiColor] TextInit remapping hook installed");
    });
    
    (void)color;
}

void Hook_UiColor_TextRun(rex::ppc::Register& r11) {
    // r11 = ARGB color value
    uint32_t color = r11.u32;
    
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[UiColor] TextRun remapping hook installed");
    });
    
    (void)color;
}

void Hook_UiColor_Line(rex::ppc::Register& r11) {
    // r11 = ARGB color value for line rendering
    uint32_t color = r11.u32;
    
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[UiColor] Line remapping hook installed");
    });
    
    (void)color;
}

void Hook_UiCountdownDt(rex::ppc::Register& r3, rex::ppc::Register& f1) {
    (void)r3;
    (void)f1;
    LogStubOnce("Hook_UiCountdownDt");
}

void Hook_UiSceneEnter(rex::ppc::Register& r3) {
    // r3 = scene node pointer entering the UI draw traversal
    uint32_t node = r3.u32;
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[UiScene] Enter hook installed");
    });
    (void)node;
}

void Hook_UiSceneFloat(rex::ppc::Register& r1, rex::ppc::Register& r30, rex::ppc::Register& r31) {
    // UI scene float parameter hook (r1/r30/r31 carry scene state)
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[UiScene] Float hook installed");
    });
    (void)r1;
    (void)r30;
    (void)r31;
}

void Hook_UiSceneLeave() {
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[UiScene] Leave hook installed");
    });
}

void Hook_UiSceneVec(rex::ppc::Register& r1, rex::ppc::Register& r30, rex::ppc::Register& r31) {
    // UI scene vector parameter hook (r1/r30/r31 carry scene state)
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[UiScene] Vec hook installed");
    });
    (void)r1;
    (void)r30;
    (void)r31;
}

void Hook_UiSmoothDraw(rex::ppc::Register& r30, rex::ppc::Register& r31) {
    // r30 = node instance, r31 = parent state block
    // UI frame interpolation hook - simplified for Android
    uint32_t inst = r30.u32;
    uint32_t parent_s = r31.u32;
    
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[UiSmooth] Draw interpolation hook installed");
    });
    
    // Full implementation would read guest memory and interpolate transforms
    // For now, just log that it's being called
    (void)inst;
    (void)parent_s;
}

void Hook_VibrationSet(rex::ppc::Register& r3, rex::ppc::Register& r5) {
    (void)r3;
    (void)r5;
    LogStubOnce("Hook_VibrationSet");
}

void Hook_WheelHudGear(rex::ppc::Register& r4, rex::ppc::Register& r5) {
    (void)r4;
    (void)r5;
    LogStubOnce("Hook_WheelHudGear");
}

void Hook_WheelSlip(rex::ppc::Register& r31) {
    (void)r31;
    LogStubOnce("Hook_WheelSlip");
}

// Must stay C++-linkage: the code generator emits a C++ declaration
// (extern void MCLA_LogVoiceFlagStore(PPCRegister&, PPCRegister&);) and
// calls it from larecomp_recomp.101.cpp. An extern "C" here would emit a
// plain symbol and fail to link with that mangled reference.
void MCLA_LogVoiceFlagStore(rex::ppc::Register& r9, rex::ppc::Register& r10) {
    static uint32_t n = 0;
    auto* thread = rex::runtime::ThreadState::Get();
    const uint32_t lr = thread ? static_cast<uint32_t>(thread->context()->lr) : 0;
    ++n; if (MclaAudioTraceOn() && (n <= 40 || (n % 200) == 0)) {
        SDL_Log("[MCLA_StoreHook] #%u addr=0x%08X val=0x%08X lr=0x%08X", n,
                static_cast<uint32_t>(r9.u32 + 4), static_cast<uint32_t>(r10.u32), lr);
    }
}

void MCLAAmbientDensityTuning(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("MCLAAmbientDensityTuning");
}

// Diagnostic: dump the bank manager/message and the bank slot so the actual
// bank name/path behind BankError/BankOpened is visible. Both the slot and the
// error stack buffer (r4 / r1+96 around 0x704E....) are guest addresses below
// 0x82000000, so read them through membase rather than IsGuestPtr.
static void LogGuestString(uint32_t addr, const char* tag, uint32_t maxlen = 96) {
    if (addr == 0) return;
    auto base = mcla::GetMembase();
    if (!base) return;
    const uint8_t* p = base + addr;
    char buf[97];
    uint32_t i = 0;
    for (; i < maxlen; i++) {
        uint8_t c = p[i];
        if (c == 0) break;
        buf[i] = (c >= 0x20 && c < 0x7F) ? static_cast<char>(c) : '.';
    }
    buf[i] = 0;
    SDL_Log("[MCLA_AudioTrace] %s str@0x%08X len=%u \"%s\"", tag, addr, i, buf);
}

static uint16_t BankIdFromSlot(uint64_t slot) {
    uint32_t a = static_cast<uint32_t>(slot);
    return mcla::IsGuestPtr(a) ? mcla::ReadGuestBE16(a + 0x42) : 0;
}

static uint32_t BankHandleFromSlot(uint64_t slot) {
    uint32_t a = static_cast<uint32_t>(slot);
    return mcla::IsGuestPtr(a) ? mcla::ReadGuestBE32(a + 0x30) : 0;
}

static void LogPtrDump(uint64_t addr, const char* tag, uint32_t len = 0x100) {
    if (addr == 0) return;
    SDL_Log("[MCLA_AudioTrace] %s base=0x%08llX len=0x%X", tag,
            static_cast<unsigned long long>(addr), len);
    const uint8_t* host = reinterpret_cast<const uint8_t*>(addr);
    for (uint32_t off = 0; off < len; off += 16) {
        char hex[80]; char asc[24];
        size_t n = std::min<uint32_t>(16, len - off);
        for (size_t i = 0; i < n; i++) {
            uint8_t b = mcla::IsGuestPtr(static_cast<uint32_t>(addr + off))
                            ? mcla::ReadGuestU8(static_cast<uint32_t>(addr + off + i))
                            : host[off + i];
            snprintf(hex + i * 3, 4, "%02X ", b);
            asc[i] = (b >= 0x20 && b < 0x7F) ? static_cast<char>(b) : '.';
        }
        asc[n] = 0;
        SDL_Log("[MCLA_AudioTrace] %04X  %-47s |%s|", off, hex, asc);
    }
}

static void LogAudioRegs(const char* tag) {
    auto* thread = rex::runtime::ThreadState::Get();
    auto* ctx = thread ? thread->context() : nullptr;
    if (!ctx) return;
    SDL_Log("[MCLA_AudioTrace] %s r3=0x%08llX r4=0x%08llX r5=0x%08llX r6=0x%08llX r7=0x%08llX r8=0x%08llX",
            tag,
            static_cast<unsigned long long>(ctx->r3.u64),
            static_cast<unsigned long long>(ctx->r4.u64),
            static_cast<unsigned long long>(ctx->r5.u64),
            static_cast<unsigned long long>(ctx->r6.u64),
            static_cast<unsigned long long>(ctx->r7.u64),
            static_cast<unsigned long long>(ctx->r8.u64));
}

// Result of the KeWaitForMultipleObjects in the guest audio callback
// (rex_sub_823ECA40, 0x823ECAE4). r29 = (ret == 1); when r29 != 0 the render
// callback at slot 68 is skipped, so this shows whether the mixer is being
// told to stop instead of rendering.
void MCLA_Audio_WaitResult(rex::ppc::Register& r3, rex::ppc::Register& r29) {
    static uint32_t n = 0;
    ++n; if (MclaAudioTraceOn() && (n <= 12 || n % 200 == 0)) {
        SDL_Log("[MCLA_AudioTrace] ec40 wait ret=0x%08X r29=%u",
                static_cast<uint32_t>(r3.u32),
                static_cast<uint32_t>(r29.u32));
    }
}

// Result of the mixer thread's KeWaitForSingleObject (rex_sub_823EC8C8,
// 0x823EC908 on event A). Logs the wait result and the loop rate.
void MCLA_Audio_MixerWait(rex::ppc::Register& r3, rex::ppc::Register& r29) {
    static uint32_t n = 0;
    static auto last = std::chrono::steady_clock::now();
    ++n;
    static uint32_t first_ret = static_cast<uint32_t>(r3.u32);
    if (n == 1) first_ret = static_cast<uint32_t>(r3.u32);
    if (MclaAudioTraceOn() && (n <= 4 || n % 500 == 0)) {
        const auto now = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(now - last).count();
        last = now;
        SDL_Log("[MCLA_AudioTrace] mixer wait #%u ret=0x%08X ev=0x%08X rate=%.1f/s",
                n, static_cast<uint32_t>(r3.u32), static_cast<uint32_t>(r29.u32),
                n <= 4 ? 0.0 : 500.0 * 1000.0 / ms);
    }
    (void)first_ret;
}

void MCLA_Audio_BankError(rex::ppc::Register& r4, rex::ppc::Register& r31) {
    static uint32_t n = 0;
    ++n; if (MclaAudioTraceOn() && (n <= 8 || n % 50 == 0)) {
        LogAudioRegs("BankError");
        SDL_Log("[MCLA_AudioTrace] BankError id=%u slot_handle=0x%08X",
                BankIdFromSlot(r31.u64), BankHandleFromSlot(r31.u64));
        LogGuestString(static_cast<uint32_t>(r4.u32), "BankError r4(before)");
        LogPtrDump(r31.u64, "BankError slot");
    }
}

// Called at 0x821461F8, after the 0x82130000 formatter has written the
// "Sfx/<BANK>" path into the guest stack buffer at r1+96.
void MCLA_Audio_BankErrorPost(rex::ppc::Register& r1, rex::ppc::Register& r31) {
    static uint32_t n = 0;
    ++n; if (MclaAudioTraceOn() && (n <= 8 || n % 50 == 0)) {
        SDL_Log("[MCLA_AudioTrace] BankErrorPost id=%u slot_handle=0x%08X buf=0x%08X",
                BankIdFromSlot(r31.u64), BankHandleFromSlot(r31.u64),
                static_cast<uint32_t>(r1.u32 + 96));
        LogGuestString(static_cast<uint32_t>(r1.u32 + 96), "BankError path");
    }
}

void MCLA_Audio_BankOpened(rex::ppc::Register& r3, rex::ppc::Register& r31) {
    static uint32_t n = 0;
    ++n; if (MclaAudioTraceOn() && (n <= 8 || n % 50 == 0)) {
        LogAudioRegs("BankOpened");
        SDL_Log("[MCLA_AudioTrace] BankOpened id=%u handle=0x%08llX",
                BankIdFromSlot(r31.u64), static_cast<unsigned long long>(r3.u64));
        LogPtrDump(r31.u64, "BankOpened slot");
    }
}

void MCLABikeGyroPositionFilter(rex::ppc::Register& f13) {
    (void)f13;
    LogStubOnce("MCLABikeGyroPositionFilter");
}

void MCLABikeGyroVelocityFilter(rex::ppc::Register& f0) {
    (void)f0;
    LogStubOnce("MCLABikeGyroVelocityFilter");
}

void MCLACameraBoomFilters(rex::ppc::Register& f13, rex::ppc::Register& f9, rex::ppc::Register& f1) {
    (void)f13;
    (void)f9;
    (void)f1;
    LogStubOnce("MCLACameraBoomFilters");
}

void MCLACameraLookAtSmoothing(rex::ppc::Register& f0) {
    (void)f0;
    LogStubOnce("MCLACameraLookAtSmoothing");
}

void MCLACameraPosSmoothing(rex::ppc::Register& f13) {
    (void)f13;
    LogStubOnce("MCLACameraPosSmoothing");
}

void MCLACameraShakeFilter(rex::ppc::Register& f31, rex::ppc::Register& f30, rex::ppc::Register& f29, rex::ppc::Register& f0, rex::ppc::Register& r1) {
    (void)f31;
    (void)f30;
    (void)f29;
    (void)f0;
    (void)r1;
    LogStubOnce("MCLACameraShakeFilter");
}

void MCLACameraTransitionComplete(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("MCLACameraTransitionComplete");
}

void MCLACameraTransitionSmoothing(rex::ppc::Register& r27, rex::ppc::Register& r26, rex::ppc::Register& r4, rex::ppc::Register& r1) {
    (void)r27;
    (void)r26;
    (void)r4;
    (void)r1;
    LogStubOnce("MCLACameraTransitionSmoothing");
}

void MCLA_CamEventClip(rex::ppc::Register& r30, rex::ppc::Register& r28, rex::ppc::Register& r27) {
    (void)r30;
    (void)r28;
    (void)r27;
    LogStubOnce("MCLA_CamEventClip");
}

void MCLA_CamEventEnter(rex::ppc::Register& r3, rex::ppc::Register& r4) {
    (void)r3;
    (void)r4;
    LogStubOnce("MCLA_CamEventEnter");
}

void MCLA_CamEventNoPack() {
    LogStubOnce("MCLA_CamEventNoPack");
}

void MCLA_CamEventPool(rex::ppc::Register& r29) {
    (void)r29;
    LogStubOnce("MCLA_CamEventPool");
}

void MCLA_CamEventQueued(rex::ppc::Register& r3, rex::ppc::Register& r4) {
    (void)r3;
    (void)r4;
    LogStubOnce("MCLA_CamEventQueued");
}

void MCLAChassisDepthSmoothing(rex::ppc::Register& f0) {
    (void)f0;
    LogStubOnce("MCLAChassisDepthSmoothing");
}

void MCLAChassisGroundPushbackDamper(rex::ppc::Register& f0, rex::ppc::Register& f3) {
    (void)f0;
    (void)f3;
    LogStubOnce("MCLAChassisGroundPushbackDamper");
}

void MCLAChassisPushbackAccel(rex::ppc::Register& f1) {
    (void)f1;
    LogStubOnce("MCLAChassisPushbackAccel");
}

void MCLA_CineActorBound(rex::ppc::Register& r11) {
    (void)r11;
    LogStubOnce("MCLA_CineActorBound");
}

void MCLA_CineActorClip(rex::ppc::Register& r20) {
    (void)r20;
    LogStubOnce("MCLA_CineActorClip");
}

void MCLA_CineActorEntity(rex::ppc::Register& r31) {
    (void)r31;
    LogStubOnce("MCLA_CineActorEntity");
}

void MCLA_CineActorName(rex::ppc::Register& r4) {
    (void)r4;
    LogStubOnce("MCLA_CineActorName");
}

void MCLA_CineActorStart(rex::ppc::Register& r4) {
    (void)r4;
    LogStubOnce("MCLA_CineActorStart");
}

void MCLA_CineCamInstall(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5) {
    (void)r3;
    (void)r4;
    (void)r5;
    LogStubOnce("MCLA_CineCamInstall");
}

void MCLA_CineCamUpdate(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("MCLA_CineCamUpdate");
}

void MCLA_CineCharActor(rex::ppc::Register& r18) {
    (void)r18;
    LogStubOnce("MCLA_CineCharActor");
}

void MCLA_CineCharAnim(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5, rex::ppc::Register& r6) {
    (void)r3;
    (void)r4;
    (void)r5;
    (void)r6;
    LogStubOnce("MCLA_CineCharAnim");
}

void MCLA_CineCharLoaded(rex::ppc::Register& r8) {
    (void)r8;
    LogStubOnce("MCLA_CineCharLoaded");
}

void MCLA_CineCharLoad(rex::ppc::Register& r4, rex::ppc::Register& r5) {
    (void)r4;
    (void)r5;
    LogStubOnce("MCLA_CineCharLoad");
}

void MCLA_CineCharQueued(rex::ppc::Register& r4) {
    (void)r4;
    LogStubOnce("MCLA_CineCharQueued");
}

void MCLA_CineEventFired(rex::ppc::Register& r4) {
    (void)r4;
    LogStubOnce("MCLA_CineEventFired");
}

void MCLA_CineEventTime(rex::ppc::Register& f1, rex::ppc::Register& r31) {
    (void)f1;
    (void)r31;
    LogStubOnce("MCLA_CineEventTime");
}

void MCLA_CineEventWalk(rex::ppc::Register& r31) {
    (void)r31;
    LogStubOnce("MCLA_CineEventWalk");
}

void MCLA_CustomMusic_Announce(rex::ppc::Register& r4) {
    (void)r4;
    LogStubOnce("MCLA_CustomMusic_Announce");
}

void MCLA_CustomMusic_CueGain(rex::ppc::Register& r4, rex::ppc::Register& r6) {
    (void)r4;
    (void)r6;
    LogStubOnce("MCLA_CustomMusic_CueGain");
}

void MCLA_CustomMusic_Install(rex::ppc::Register& r31) {
    (void)r31;
    LogStubOnce("MCLA_CustomMusic_Install");
}

void MCLA_CustomMusic_Pause(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("MCLA_CustomMusic_Pause");
}

void MCLA_CustomMusic_SelectSong(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("MCLA_CustomMusic_SelectSong");
}

void MCLA_CustomMusic_Stop(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("MCLA_CustomMusic_Stop");
}

void MCLA_DriverAnimDict(rex::ppc::Register& r28, rex::ppc::Register& r29) {
    (void)r28;
    (void)r29;
    LogStubOnce("MCLA_DriverAnimDict");
}

void MCLA_DriverAnimName(rex::ppc::Register& r1) {
    (void)r1;
    LogStubOnce("MCLA_DriverAnimName");
}

void MCLA_DriverAnimPack(rex::ppc::Register& r1) {
    (void)r1;
    LogStubOnce("MCLA_DriverAnimPack");
}

void MCLA_FileOpenResult(rex::ppc::Register& r1, rex::ppc::Register& r3) {
    (void)r1;
    (void)r3;
    LogStubOnce("MCLA_FileOpenResult");
}

void MCLAFixedStepPath(rex::ppc::Register& r3, rex::ppc::Register& f11) {
    // The other fixed-timestep path (0x821BDB90, taken when [r3+0x3A]/[r3+0x3C] is
    // set). f11 feeds `stfs f11,0x58(r3)` and `fmuls f0,f11,f13`->`stfs f0,8(r3)`;
    // replacing it with [r3+0x58] (the measured unscaled delta stored at 0x821BDAF8)
    // publishes the real frame time down this path too.
    uint8_t* base = mcla::GetMembase();
    if (!base) return;
    f11.f64 = static_cast<double>(
        mcla::ReadGuestBEFloat(static_cast<uint32_t>(r3.u64) + 0x58));
}

// Guest ticks per millisecond (the guest timebase is 50 MHz).
static double GuestTicksPerMs() {
    static const double per_ms = [] {
        uint64_t hz = rex::chrono::Clock::guest_tick_frequency();
        if (hz == 0) hz = 50000000;
        return static_cast<double>(hz) * 0.001;
    }();
    return per_ms;
}

// The step cap for one frame's delta (the hitch clamp). 125 ms was the reference's
// ceiling; a stall longer than this is played in slow motion instead of jumping
// the world forward. When the recompiler cannot sustain a short frame the world
// runs permanently slow, so the ceiling is tunable (config.json, 50..500 ms).
static double StepCapMs() {
    const double cap = static_cast<double>(mcla::GetConfig().frame_step_cap_ms);
    return cap > 0.0 ? cap : 125.0;
}

// Host-side frame limiter: holds the game thread to the fps limit (60 by default)
// by sleeping to the deadline. Mirrors the reference's EnforceFrameLimit in the
// non-spin (yield) mode so it doesn't burn a core. Called from MCLAFrameDelta on the
// game thread (first caller of sub_821BDA90 binds the owner).
static void EnforceFrameLimit() {
    constexpr int32_t kLimitFps = 60;
    static const std::thread::id owner = std::this_thread::get_id();
    if (std::this_thread::get_id() != owner) return;
    static uint64_t next_us = 0;
    const double period_us = 1000000.0 / static_cast<double>(kLimitFps);
    auto now_us = [] {
        return static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count());
    };
    uint64_t now = now_us();
    if (next_us == 0) {
        next_us = now + static_cast<uint64_t>(period_us);
        return;
    }
    if (now < next_us) {
        const uint64_t remaining = next_us - now;
        // Sleep most of it, then yield the tail. nanosleep wakes within ~0.1 ms,
        // so sleep to 0.3 ms short and finish on yield (no CPU burn).
        constexpr uint64_t kSlackUs = 300;
        if (remaining > kSlackUs + 500) {
            std::this_thread::sleep_for(std::chrono::microseconds(remaining - kSlackUs));
        }
        while (now_us() < next_us) std::this_thread::yield();
    }
    const uint64_t after = now_us();
    next_us += static_cast<uint64_t>(period_us);
    if (next_us < after) next_us = after + static_cast<uint64_t>(period_us);
}

// ── Resolución interna del guest ───────────────────────────────────────────
// sub_8217AC30 fija el tamaño de pantalla del dispositivo desde el modo de
// vídeo del dashboard (1280x720) y lo deja en 0x827D4274/0x827D4278, de donde lo
// leen el tiling, los viewports y las superficies. Aquí se sustituye por la
// resolución interna de la configuración: el juego dibuja a ese tamaño y el
// presenter escala al panel. Es la palanca directa contra el coste por pase de
// render medido (1.243 pases por frame cargando y guardando 720p cada uno).
// ── Aspecto del encuadre ───────────────────────────────────────────────────
// El juego trae el 16:9 metido a fuego en cuatro sitios (el constructor de
// cámaras de sub_822E5E10 y tres viewports/ratios) más el ángulo vertical de
// las cinemáticas. Con screen_aspect se les da el aspecto pedido: el encuadre se
// abre a los lados (Hor+) sin tocar el ángulo vertical, y el tamaño de pantalla
// del guest sale del mismo número, así que el render target ya nace más ancho.
// Un aspecto MÁS ALTO que 16:9 (Vert+) no está soportado: sólo ensancha.
static double ScreenAspectInForce() {
    const float a = mcla::GetConfig().screen_aspect;
    return (a > 1.0f && a < 4.0f) ? static_cast<double>(a) : (16.0 / 9.0);
}
static bool WantsWideScreen() {
    return ScreenAspectInForce() > (16.0 / 9.0) + 1e-4;
}

void Patch_ScreenSize(rex::ppc::Register& w, rex::ppc::Register& h) {
    const mcla::Config& cfg = mcla::GetConfig();
    // El juego se topa él solo en 1280x720 al fijar el tamaño de pantalla y no
    // admite más: forzando 1600x720 el guest se cae con un acceso a 0x14 dentro
    // de sub_82305230. Así que el tope se respeta aquí, pase lo que pase en la
    // configuración (el deslizador llega a 1920 y no debe poder reventarlo).
    uint32_t rw = static_cast<uint32_t>(std::clamp(cfg.resolution_width, 320, 1280));
    uint32_t rh = static_cast<uint32_t>(std::clamp(cfg.resolution_height, 180, 720));
    if (WantsWideScreen()) {
        // El juego no sale de su propio tope de 1280 de ancho (lo comprueba él
        // mismo al fijar el tamaño de pantalla), así que con un encuadre más
        // ancho que 16:9 se baja la ALTURA para caber: 1280 / 2,2222 = 576.
        // Medido: ensanchar el objetivo por encima de 1280 revienta al guest
        // (lectura de 0x14 en sub_82305230). Con 1280x576 el panel se llena sin
        // recortar nada y el FOV vertical sigue siendo el del juego.
        rw = std::min<uint32_t>(rw, 1280u);
        rh = static_cast<uint32_t>(std::lround(static_cast<double>(rw) / ScreenAspectInForce()));
        if (rh > 720u) {
            rh = 720u;
        }
    }
    rw = (rw + 7u) & ~7u;  // múltiplo de 8: el tiling y las superficies lo agradecen
    rh = (rh + 7u) & ~7u;
    static uint32_t logged_w = 0, logged_h = 0;
    if (rw != logged_w || rh != logged_h) {
        logged_w = rw;
        logged_h = rh;
        SDL_Log("[MCLA_Screen] resolución interna %ux%u (el juego pedía %ux%u)", rw, rh, w.u32,
                h.u32);
    }
    w.u64 = rw;
    h.u64 = rh;
}

// ── Distancia de dibujo ───────────────────────────────────────────────────
// El juego lee la escala del LOD de la ciudad de 0x827E0DE0 (300 unidades del
// juego con la escala nativa) y de ahí cuelgan el tráfico y la ciudad lejana.
// Se reescribe cuando cambia y cada segundo, por si el juego la repone.
static void ApplyDrawDistance() {
    const float scale = mcla::GetConfig().draw_distance;
    static float written = -1.0f;
    static uint32_t frames = 0;
    if (scale == written && (++frames % 60) != 0) {
        return;
    }
    constexpr uint32_t kCityLod = 0x827E0DE0;
    if (!mcla::IsGuestPtr(kCityLod)) {
        return;
    }
    if (written < 0.0f) {
        SDL_Log("[MCLA_Lod] LOD de ciudad del juego = %.1f (escala %.2f)",
                static_cast<double>(mcla::ReadGuestBEFloat(kCityLod)), static_cast<double>(scale));
    }
    written = scale;
    frames = 0;
    mcla::WriteGuestBEFloat(kCityLod, 300.0f * scale);
}

void MCLAFrameDelta(rex::ppc::Register& r8) {
    // The hitch clamp runs unconditionally: it is the last line of defence against an
    // unbounded delta reaching the physics and audio clocks after a streaming stall.
    const uint64_t cap = static_cast<uint64_t>(StepCapMs() * GuestTicksPerMs());
    if (r8.u64 > cap) {
        SDL_Log("[MCLA_Timing] frame step capped: %.1f ms -> %.1f ms",
                static_cast<double>(r8.u64) / GuestTicksPerMs(), StepCapMs());
        r8.u64 = cap;
    }
    // 60 FPS pacing on the game thread (with real_frame_delta the simulation is fed
    // the real measured time; the limiter keeps the update/present cadence at 60).
    EnforceFrameLimit();
    ApplyDrawDistance();
}

void MCLAFrameStart() {
    // Diagnostic: measure guest-clock rate vs host wall clock once per second.
    // Called at the top of sub_821BDA90 (main frame ticker). If the guest tick
    // count advances ~50 MHz relative to real time, the guest clock is healthy
    // and slow-motion is CPU-bound (spin contention), NOT clock drift.
    static uint64_t last_host = 0;
    static uint64_t last_guest = 0;
    static bool announced = false;
    uint64_t now_host = rex::chrono::Clock::QueryHostUptimeMillis();
    uint64_t now_guest = rex::chrono::Clock::QueryGuestTickCount();
    if (!last_host) {
        last_host = now_host;
        last_guest = now_guest;
    } else if (now_host - last_host >= 1000) {
        double host_dt_ms = double(now_host - last_host);
        double guest_dt = double(now_guest - last_guest);
        double guest_freq = (guest_dt / host_dt_ms) * 1000.0;
        SDL_Log("[MCLA_Timing] guest tick rate = %.1f MHz (target 50.0); host %.1f ms",
                guest_freq / 1e6, host_dt_ms);
        last_host = now_host;
        last_guest = now_guest;
        (void)announced;
    }
}

void MCLA_GameCamActive(rex::ppc::Register& r11) {
    (void)r11;
    LogStubOnce("MCLA_GameCamActive");
}

void MCLA_GameCamInGame(rex::ppc::Register& r19) {
    (void)r19;
    LogStubOnce("MCLA_GameCamInGame");
}

void MCLA_GuestInterruptProbe(rex::ppc::Register& r3, rex::ppc::Register& r31) {
    // Diagnostic hook polled every guest frame to inspect interrupt state.
    // No action needed on Android; log only once to avoid per-frame spam.
    static std::once_flag announced;
    std::call_once(announced, [] {
        SDL_Log("[Guest] InterruptProbe hook installed");
    });
    (void)r3;
    (void)r31;
}

void MCLA_InflateStep(rex::ppc::Register& r3, rex::ppc::Register& r4) {
    (void)r3;
    (void)r4;
    LogStubOnce("MCLA_InflateStep");
}

void MCLA_RageFatal(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5, rex::ppc::Register& r6) {
    (void)r3;
    (void)r4;
    (void)r5;
    (void)r6;
    LogStubOnce("MCLA_RageFatal");
}

void MCLA_ResourceFixupError(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5) {
    (void)r3;
    (void)r4;
    (void)r5;
    LogStubOnce("MCLA_ResourceFixupError");
}

void MCLA_ResourceSegments(rex::ppc::Register& r31) {
    (void)r31;
    LogStubOnce("MCLA_ResourceSegments");
}

void MCLA_SkipIntroRenderPassMask(rex::ppc::Register& r4) {
    (void)r4;
    LogStubOnce("MCLA_SkipIntroRenderPassMask");
}

void MCLA_StreamBufferProbe(rex::ppc::Register& r3) {
    // Pure observer midasm hook at sub_821BE250 entry (rage stream read).
    // Reference (LARecomp diagnostics.cpp) gates all work on the fxc_probe
    // cvar, off by default: no register writes, no return-value influence.
    // Keep it silent — per-call SDL_Log spammed logcat with hundreds of
    // lines/s on the streaming thread.
    (void)r3;
}

void MCLA_StreamOpenResult(rex::ppc::Register& r1, rex::ppc::Register& r3) {
    (void)r1;
    (void)r3;
    LogStubOnce("MCLA_StreamOpenResult");
}

void MCLATimeScaleOverride(rex::ppc::Register& f13) {
    (void)f13;
    LogStubOnce("MCLATimeScaleOverride");
}

void MCLATireSlipSmoothing(rex::ppc::Register& f0) {
    (void)f0;
    LogStubOnce("MCLATireSlipSmoothing");
}

void MCLA_TrafficChassisBound_8232D048(rex::ppc::Register& r9, rex::ppc::Register& r11) {
    (void)r9;
    (void)r11;
    LogStubOnce("MCLA_TrafficChassisBound_8232D048");
}

void MCLA_TrafficChassisBound_8232D900(rex::ppc::Register& r3, rex::ppc::Register& r11) {
    (void)r3;
    (void)r11;
    LogStubOnce("MCLA_TrafficChassisBound_8232D900");
}

void MCLA_TrafficChassisBound_8232E274(rex::ppc::Register& r3, rex::ppc::Register& r31) {
    (void)r3;
    (void)r31;
    LogStubOnce("MCLA_TrafficChassisBound_8232E274");
}

void MCLA_TuneFieldProbe(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r5, rex::ppc::Register& r6) {
    (void)r3;
    (void)r4;
    (void)r5;
    (void)r6;
    LogStubOnce("MCLA_TuneFieldProbe");
}

void Patch_AmbientCascadeClient(rex::ppc::Register& r11, rex::ppc::Register& r30, rex::ppc::Register& r31) {
    (void)r11;
    (void)r30;
    (void)r31;
    LogStubOnce("Patch_AmbientCascadeClient");
}

void Patch_AmbientCascadeDraw(rex::ppc::Register& r3, rex::ppc::Register& r4, rex::ppc::Register& r13) {
    (void)r3;
    (void)r4;
    (void)r13;
    LogStubOnce("Patch_AmbientCascadeDraw");
}

void Patch_ArchiveList(rex::ppc::Register& r1) {
    // Same technique as LARecomp's AppendModArchiveTo: append in place to the
    // bounded guest stack buffer, with a NUL terminator.
    extern std::string g_mods_archive_path;
    char list[520] = {0};
    const uint32_t addr = static_cast<uint32_t>(r1.u64) + 0xD0;
    if (!mcla::GetMembase()) return;
    for (size_t i = 0; i < sizeof(list) - 1; ++i) {
        const char c = static_cast<char>(mcla::ReadGuestU8(addr + i));
        if (!c) break;
        list[i] = c;
    }
    std::string result(list);
    auto append = [&](const std::string& entry) {
        if (result.find(entry.substr(1)) != std::string::npos) return;
        size_t len = result.size();
        if (len + entry.size() + 1 > 512) return;
        for (size_t i = 0; i <= entry.size(); ++i) {
            mcla::WriteGuestU8(addr + len + i, static_cast<uint8_t>(entry[i]));
        }
        result += entry;
    };
    auto dir = std::filesystem::path(g_mods_archive_path).parent_path();

    // The base XEX already carries its full archive list (audlo/cache on this
    // install). Only append the mods archive when it is actually present; a
    // missing mods file made the guest open it, fail with
    // STATUS_OBJECT_NAME_NOT_FOUND, and fall into the dirty-disc UI.
    if (!g_mods_archive_path.empty() && std::filesystem::exists(g_mods_archive_path)) {
        append(";game:/xarchive_mods.rpf");
    }

    // The dump also carries xarchive_audio.rpf / xarchive_music.rpf, but the
    // XEX's built-in list only names audlo/cache. Bank loads fail with handle
    // -1 (e.g. "$/audio/X360/sfx/AMBIENCE_STREAM\AMB_SANTA_MONICA_CITY")
    // while those archives are not mounted, so mount them when present.
    for (const char* arch : {"xarchive_audio.rpf", "xarchive_music.rpf"}) {
        if (std::filesystem::exists(dir / arch)) append(std::string(";game:/") + arch);
    }
    SDL_Log("[MCLA_AudioTrace] archive_list=\"%s\"", result.c_str());
}

void Patch_BypassVehicleDLC(rex::ppc::Register& r30) {
    (void)r30;
    LogStubOnce("Patch_BypassVehicleDLC");
}

// Cinemáticas del motor: el ángulo vertical se saca dividiendo el horizontal
// por el aspecto del viewport. Con el encuadre ancho esa división acercaría la
// imagen; se le da el 16:9 del juego para que el encuadre vertical sea el suyo y
// el ancho muestre más a los lados.
void Patch_CutsceneFovAspect_822C04E8(rex::ppc::Register& f1) {
    if (!WantsWideScreen()) return;
    f1.f64 = 16.0 / 9.0;
}

void Patch_DebugCam(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Patch_DebugCam");
}

void Patch_DeltaTime(rex::ppc::Register& r24) {
    (void)r24;
    LogStubOnce("Patch_DeltaTime");
}

// ── Máscara de fases del render: apagar las sombras ─────────────────────────
// Reproduce lo que hace el interruptor "noshadows" del propio juego sobre la
// máscara de fases del renderer (dword_8287E064 + 448). El juego vuelve a leer
// esa máscara cada frame, así que reafirmarla desde aquí es idempotente y se
// cura sola si algo la reactiva.
//
// 0x61E0 es lo que limpia el noshadows del juego (cascadas del sol: 0x20 0x40
// 0x80 0x100 0x2000 0x4000). Pero con el reloj a medianoche ninguna de esas
// aparece, y la sombra que de verdad se dibuja sale de la fase 0x400
// (sub_823112C0 la manda a shadowNight/shadowFastBlend), que el noshadows no
// toca. Por eso se limpia 0x65E0 = ambas, día y noche.
static void MclaApplyShadowPhaseMask() {
    static bool applied = false;
    static uint32_t stock_bits = 0;
    constexpr uint32_t kRendererPtr = 0x8287E064u;
    constexpr uint32_t kPhaseEnableMask = 448u;
    constexpr uint32_t kShadowPhaseBits = 0x65E0u;
    // Dos fuentes: la casilla del menú (config) y la cvar, que sirve para probar
    // desde cvar_overrides sin recompilar. Cualquiera de las dos apaga.
    const bool want = !mcla::GetConfig().shadows || REXCVAR_GET(mcla_no_shadows);
    if (!want && !applied) return;
    const uint32_t renderer = mcla::ReadGuestBE32(kRendererPtr);
    if (!renderer) return;
    const uint32_t current = mcla::ReadGuestBE32(renderer + kPhaseEnableMask);
    if (!want) {
        const uint32_t restored = (current & ~kShadowPhaseBits) | stock_bits;
        if (restored != current) {
            mcla::WriteGuestBE32(renderer + kPhaseEnableMask, restored);
        }
        applied = false;
        return;
    }
    if (!applied) {
        stock_bits = current & kShadowPhaseBits;
        applied = true;
        SDL_Log("[MCLA_Phase] sombras apagadas: renderer+448 0x%08X -> 0x%08X",
                current, current & ~kShadowPhaseBits);
    }
    const uint32_t next = current & ~kShadowPhaseBits;
    if (next != current) {
        mcla::WriteGuestBE32(renderer + kPhaseEnableMask, next);
    }
}

// ── Compuertas de aparición ambiental ───────────────────────────────────────
// El juego tiene tres habilitadores (los escriben AmbientMgr_SetTrafficEnable y
// compañía) que sus pasos de aparición leen al entrar: sub_826F3038 para
// peatones, sub_826F23A0 para aparcados y el paso de tráfico para los coches.
// A cero no aparece nada nuevo; los coches que ya están en la calle siguen
// conduciendo hasta salir de la zona — el cierre no manda el mensaje de
// desaparición a propósito, para no ver teletransportes.
// Portado de world_tuning.cpp (UpdateSpawnGate) de LAReComp.
static constexpr uint32_t kTrafficSpawnEnable = 0x8282A7C8u;
static constexpr uint32_t kPedSpawnEnable = 0x8282A7C9u;
static constexpr uint32_t kParkedSpawnEnable = 0x8282A7CAu;

struct MclaSpawnGate {
    uint32_t addr;
    bool forcing = false;
    uint8_t saved = 1;
};
static MclaSpawnGate g_traffic_gate{kTrafficSpawnEnable};
static MclaSpawnGate g_ped_gate{kPedSpawnEnable};
static MclaSpawnGate g_parked_gate{kParkedSpawnEnable};

static void MclaUpdateSpawnGate(uint8_t* base, MclaSpawnGate& gate, bool close, const char* label) {
    const uint8_t value = base[gate.addr];
    if (close) {
        if (!gate.forcing) {
            gate.saved = value;
            gate.forcing = true;
            SDL_Log("[MCLA_Ambient] aparición de %s cerrada", label);
        }
        if (value != 0) {
            base[gate.addr] = 0;
        }
    } else if (gate.forcing) {
        base[gate.addr] = gate.saved;
        gate.forcing = false;
        SDL_Log("[MCLA_Ambient] aparición de %s restaurada", label);
    }
}

static void MclaApplyAmbientSpawnGates() {
    const bool close = !mcla::GetConfig().ambient_traffic || REXCVAR_GET(mcla_no_ambient_spawn);
    static bool any_forced = false;
    if (!close && !any_forced) return;
    uint8_t* base = mcla::GetMembase();
    if (!base) return;
    MclaUpdateSpawnGate(base, g_traffic_gate, close, "tráfico");
    MclaUpdateSpawnGate(base, g_ped_gate, close, "peatones");
    MclaUpdateSpawnGate(base, g_parked_gate, close, "coches aparcados");
    any_forced = close;
}

// Densidad ambiental: multiplica las densidades de las 31 zonas del gestor
// (peatones, coches aparcados y el factor del tráfico a baja y alta velocidad).
// Se aplica sobre el valor que tenía el juego, capturado la primera vez, para no
// componer multiplicaciones frame a frame; a 100 % no se toca nada.
// Es la parte de densidad del parche de mundo de LAReComp (world_tuning.cpp).
static constexpr uint32_t kAmbientManagerPtr = 0x8286D8E4u;
static constexpr uint32_t kAmbientZoneBase = 225904u;
static constexpr uint32_t kAmbientZoneStride = 5936u;
static constexpr uint32_t kAmbientZoneCount = 31u;
// Campo + su desplazamiento dentro de la zona.
static constexpr uint32_t kDensityFields[4] = {92u, 152u, 132u, 136u};  // peatón, aparcado, baja, alta
static float g_density_stock[kAmbientZoneCount][4];
static float g_density_written[kAmbientZoneCount][4];
static bool g_density_captured[kAmbientZoneCount] = {};
static uint32_t g_density_last_pct = 100;

static void MclaApplyAmbientDensity() {
    // La cvar manda si se ha apartado del 100 (pruebas desde cvar_overrides); si
    // no, el ajuste del menú.
    const uint32_t from_cvar = REXCVAR_GET(mcla_ambient_density_pct);
    const uint32_t pct = from_cvar != 100
                             ? from_cvar
                             : uint32_t(std::clamp(mcla::GetConfig().ambient_density_pct, 25, 300));
    static float applied_scale = 1.0f;
    const float target_scale = (pct == 100) ? 1.0f : float(pct) / 100.0f;
    if (target_scale == 1.0f && applied_scale == 1.0f) return;
    uint8_t* base = mcla::GetMembase();
    if (!base) return;
    const uint32_t manager = mcla::ReadGuestBE32(kAmbientManagerPtr);
    if (!manager) return;
    if (pct != g_density_last_pct) {
        g_density_last_pct = pct;
        SDL_Log("[MCLA_Ambient] densidad ambiental al %u %%", pct);
    }
    for (uint32_t i = 0; i < kAmbientZoneCount; ++i) {
        const uint32_t z = manager + kAmbientZoneBase + i * kAmbientZoneStride;
        for (uint32_t f = 0; f < 4; ++f) {
            const uint32_t addr = z + kDensityFields[f];
            const float current = mcla::ReadGuestBEFloat(addr);
            if (!g_density_captured[i]) {
                g_density_stock[i][f] = current;
            } else if (current != g_density_written[i][f]) {
                // Si el valor no es el que escribimos nosotros, lo escribió el
                // juego (o recargó el tune): ese es el nuevo original. Comparar
                // contra lo escrito y no contra "más grande que el original" es
                // lo que evita componer la multiplicación: antes, cada frame
                // tomaba mi propio valor como nuevo original y la densidad se iba
                // a infinito — con ella el contador de peatones del juego, su
                // alloca y la pila del hilo, de ahí el segfault.
                g_density_stock[i][f] = current;
            }
            const float wanted = g_density_stock[i][f] * target_scale;
            if (current != wanted) {
                mcla::WriteGuestBEFloat(addr, wanted);
            }
            g_density_written[i][f] = wanted;
        }
        g_density_captured[i] = true;
    }
    applied_scale = target_scale;
}

// Sonda de diagnóstico: lee lo que el juego tiene de verdad en las zonas
// ambientales (las mismas que toca el parche de densidad de LAReComp). Sirve
// para saber si no hay tráfico porque nuestras compuertas lo cierran, o porque
// el propio juego nunca lo generó.
static void MclaProbeAmbientZones() {
    static uint32_t tick = 0;
    if ((tick++ % 120) != 0) return;
    constexpr uint32_t kAmbientManagerPtr = 0x8286D8E4u;
    constexpr uint32_t kAmbientZoneBase = 225904u;
    constexpr uint32_t kAmbientZoneStride = 5936u;
    uint8_t* base = mcla::GetMembase();
    if (!base) return;
    const uint32_t manager = mcla::ReadGuestBE32(kAmbientManagerPtr);
    SDL_Log("[MCLA_AmbientProbe] manager=0x%08X permite(tráfico/peatones/aparcados)=%u/%u/%u",
            manager, base[0x8282A7C8u], base[0x8282A7C9u], base[0x8282A7CAu]);
    if (!manager) return;
    // Resumen de muchas zonas en una línea: sirve para ver hasta dónde llega la
    // tabla de verdad y dónde los valores dejan de ser plausibles.
    char line[512];
    int n = 0;
    for (uint32_t i = 0; i < 12; ++i) {
        const uint32_t z = manager + kAmbientZoneBase + i * kAmbientZoneStride;
        n += snprintf(line + n, sizeof(line) - size_t(n), "%s%u:%.1f/%g", i ? " " : "", i,
                      double(mcla::ReadGuestBEFloat(z + 8)), double(mcla::ReadGuestBEFloat(z + 92)));
        if (n >= int(sizeof(line)) - 32) break;
    }
    SDL_Log("[MCLA_AmbientProbe] zonas spawn/peaton: %s", line);
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t z = manager + kAmbientZoneBase + i * kAmbientZoneStride;
        SDL_Log("[MCLA_AmbientProbe] zona %u: spawn=%g unspawn=%g cull=%g peaton=%g "
                "aparcado=%g dens_baja=%g dens_alta=%g",
                i, double(mcla::ReadGuestBEFloat(z + 8)), double(mcla::ReadGuestBEFloat(z + 16)),
                double(mcla::ReadGuestBEFloat(z + 20)), double(mcla::ReadGuestBEFloat(z + 92)),
                double(mcla::ReadGuestBEFloat(z + 152)), double(mcla::ReadGuestBEFloat(z + 132)),
                double(mcla::ReadGuestBEFloat(z + 136)));
    }
}

// Tick por frame del juego (es donde LARecomp cuelga sus funciones de frame).
// Opciones de desarrollo del juego. El retail registra ~540 nodos (stubs
// muertos en 0x827A76E0..0x827B8598) cuyo campo +4 es un puntero a la cadena
// ASCII del valor. El recorte comercial les quitó el parser, así que todos los
// consumidores ven el campo vacío. Escribiendo ahí el puntero a "1" vuelven a
// la vida. Portado de LAReComp (dev_options.cpp + debug_options_table.inc):
//   notrees        -> salta el parseo de la vegetación (sub_82310478)
//   noimpostors    -> no crea los cuatro render targets de impostores (sub_8230B778)
//   fastVehShadows -> sombra barata de los coches (se lee en cada draw de sombra)
//   noraceshadows  -> sin sombras de los sistemas de carrera
//   nofsblur       -> sin el objeto de desenfoque a pantalla completa
// Varias se leen una sola vez (arranque o carga del mundo), así que se
// reafirman cada frame: es lo que permite que tomen efecto sin reiniciar.
struct DebugOption {
    const char* name;
    uint32_t value_addr;
};
#include "debug_options_table.inc"

static constexpr uint32_t kDbgScratchStart = 0x827A76E0u;
static uint32_t g_dbg_scratch_cursor = kDbgScratchStart;

// La cadena "1" se parkea una sola vez en los bytes muertos de las stubs.
static uint32_t MclaDebugOptionValueOn() {
    static uint32_t addr = 0;
    if (!addr) {
        uint8_t* base = mcla::GetMembase();
        if (!base) return 0;
        addr = g_dbg_scratch_cursor;
        base[addr] = '1';
        base[addr + 1] = 0;
        g_dbg_scratch_cursor += 8;
    }
    return addr;
}

static const DebugOption* MclaFindDebugOption(const char* name) {
    for (const auto& opt : kDebugOptions) {
        if (strcmp(opt.name, name) == 0) return &opt;
    }
    return nullptr;
}

static void MclaApplyDebugOptions() {
    static const struct {
        const char* cvar;
        const char* option;
    } kPerf[] = {
        {"mcla_no_trees", "notrees"},
        {"mcla_no_impostors", "noimpostors"},
        {"mcla_fast_vehicle_shadows", "fastVehShadows"},
        {"mcla_no_race_shadows", "noraceshadows"},
        {"mcla_no_fs_blur", "nofsblur"},
        {"mcla_no_ao", "noao"},
        {"mcla_no_particles", "noparticles"},
        {"mcla_no_props", "noprops"},
        {"mcla_no_ambient_layer", "noambientlayer"},
    };
    static uint32_t last_written[9] = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu,
                                       0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu};
    for (size_t i = 0; i < 9; ++i) {
        const bool on = [&] {
            switch (i) {
                case 0: return REXCVAR_GET(mcla_no_trees);
                case 1: return REXCVAR_GET(mcla_no_impostors) || mcla::GetConfig().no_impostors;
                case 2: return REXCVAR_GET(mcla_fast_vehicle_shadows);
                case 3: return REXCVAR_GET(mcla_no_race_shadows);
                case 4: return REXCVAR_GET(mcla_no_fs_blur);
                case 5: return REXCVAR_GET(mcla_no_ao);
                case 6: return REXCVAR_GET(mcla_no_particles);
                case 7: return REXCVAR_GET(mcla_no_props);
                default: return REXCVAR_GET(mcla_no_ambient_layer);
            }
        }();
        const uint32_t value = on ? MclaDebugOptionValueOn() : 0u;
        if (value == last_written[i]) continue;
        const DebugOption* opt = MclaFindDebugOption(kPerf[i].option);
        if (!opt) continue;
        mcla::WriteGuestBE32(opt->value_addr, value);
        last_written[i] = value;
        SDL_Log("[MCLA_DebugOpt] %s = %u @ 0x%08X", kPerf[i].option, value ? 1 : 0, opt->value_addr);
    }
}

// Se aplican también en el arranque (antes de que el juego lea las opciones de
// carga): en el tick de frame ya es tarde para notrees/noimpostors.
extern "C" void MclaApplyDebugOptionsBoot() { MclaApplyDebugOptions(); }

void Patch_DeltaTimePre() {
    MclaApplyShadowPhaseMask();
    MclaApplyAmbientSpawnGates();
    MclaApplyAmbientDensity();
    MclaApplyDebugOptions();
    if (REXCVAR_GET(mcla_ambient_probe)) MclaProbeAmbientZones();
}

void Patch_DevOptionRegistered(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Patch_DevOptionRegistered");
}

// DoF: el composite (sub_8260EBB8) recibe en r3 el objeto DoF
// (dword_829054A0). Poniendo a cero su vector de círculo de confusión
// (dofObj+0xF0) el desenfoque por píxel se colapsa a nítido con la escena
// intacta. Sólo +0xF0 es seguro: los otros sumandos del composite
// (+0x158/+0x128/+0x138/+0x1B0) blanquean o desaturan el frame. Mismo criterio
// que LARecomp, que lo apaga por defecto.
void Patch_DofComposite(rex::ppc::Register& r3) {
    if (mcla::GetConfig().dof_enabled) {
        return;
    }
    const uint32_t obj = static_cast<uint32_t>(r3.u32);
    if (!obj) {
        return;
    }
    uint8_t* base = mcla::GetMembase();
    if (!base) {
        return;
    }
    static std::atomic<uint32_t> logged{0};
    if (logged.fetch_add(1) == 0) {
        SDL_Log("[MCLA_Dof] DoF apagado (CoC a cero en 0x%08X+0xF0)", obj);
    }
    for (int i = 0; i < 16; ++i) {
        base[obj + 0xF0 + i] = 0;
    }
}

// FOV: el juego escala aquí el campo de visión del jugador (f1 = el valor, r24
// = la cámara). Versión simple del ajuste de LARecomp: multiplica el FOV. La
// suya distingue primera y tercera persona y el órbita de la cámara; aquí basta
// con que el deslizador haga algo medible.
void Patch_FOVScale(rex::ppc::Register& f1, rex::ppc::Register& r24) {
    (void)r24;
    const double scale = mcla::GetConfig().fov_scale;
    if (scale == 1.0 || !std::isfinite(f1.f64) || f1.f64 <= 0.0) {
        return;
    }
    static std::atomic<uint32_t> logged{0};
    if (logged.fetch_add(1) == 0) {
        SDL_Log("[MCLA_Fov] escala de FOV %.2f aplicada (valor %.3f)", scale, f1.f64);
    }
    f1.f64 *= scale;
}

void Patch_MapVisibleHalfFov_82620708(rex::ppc::Register& f31) {
    (void)f31;
    LogStubOnce("Patch_MapVisibleHalfFov_82620708");
}

void Patch_RearViewCarPhase(rex::ppc::Register& r3, rex::ppc::Register& r4) {
    (void)r3;
    (void)r4;
    LogStubOnce("Patch_RearViewCarPhase");
}

void Patch_RearViewCullBits(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Patch_RearViewCullBits");
}

void Patch_RearViewDiag() {
    LogStubOnce("Patch_RearViewDiag");
}

void Patch_RearViewDrawAlpha(rex::ppc::Register& f13) {
    (void)f13;
    LogStubOnce("Patch_RearViewDrawAlpha");
}

void Patch_RearViewUpdateActive(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Patch_RearViewUpdateActive");
}

void Patch_RearViewUpdateVisible(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Patch_RearViewUpdateVisible");
}

void Patch_RideHeightFit(rex::ppc::Register& f30) {
    (void)f30;
    LogStubOnce("Patch_RideHeightFit");
}

// LOD del tráfico: el juego multiplica aquí las distancias de LOD del coche por
// f0 (sub_827902F0), así que f0 por la escala es la escala en vigor. Igual que
// Patch_ScaleTrafficLOD de LAReComp, pero con nuestra propia escala en vez de su
// clase de GPU.
void Patch_ScaleTrafficLOD(rex::ppc::Register& f0) {
    // La cvar manda si se ha apartado del 100 (pruebas desde cvar_overrides); si
    // no, la escala del menú.
    const uint32_t from_cvar = REXCVAR_GET(mcla_traffic_lod_pct);
    const uint32_t percent =
        from_cvar != 100 ? from_cvar : uint32_t(std::clamp(mcla::GetConfig().traffic_lod_pct, 50, 100));
    if (percent == 100) return;
    f0.f64 = f0.f64 * (double(percent) / 100.0);
}

// Diagnóstico del coste de GPU en la capa guest. Los tres sitios que deciden el
// trabajo del render (MSAA del juego, tiling predicado y límite de EDRAM) están
// en el árbol como stubs; aquí solo se observan, sin tocar el comportamiento.
void Patch_SingleTile(rex::ppc::Register& r7, rex::ppc::Register& r8, rex::ppc::Register& r17, rex::ppc::Register& r25, rex::ppc::Register& r28) {
    static std::atomic<uint32_t> n{0};
    const uint32_t call = ++n;
    if (call <= 8 || (call % 300) == 0) {
        const uint32_t tw = r7.u32, th = r8.u32, sw = r28.u32, sh = r25.u32;
        const uint32_t cols = tw ? (sw + tw - 1) / tw : 0;
        const uint32_t rows = th ? (sh + th - 1) / th : 0;
        SDL_Log("[MCLA_Tiling] #%u tid=%d tile=%ux%u screen=%ux%u tiles=%u offscreen=0x%08X",
                call, TicTid(), tw, th, sw, sh, cols * rows, r17.u32);
    }
}

void Patch_SpeedLimitUnits(rex::ppc::Register& r8) {
    (void)r8;
    LogStubOnce("Patch_SpeedLimitUnits");
}

void Patch_TrafficCascadeGate(rex::ppc::Register& r11, rex::ppc::Register& r13, rex::ppc::Register& r28, rex::ppc::Register& r30) {
    (void)r11;
    (void)r13;
    (void)r28;
    (void)r30;
    LogStubOnce("Patch_TrafficCascadeGate");
}

void Patch_UiMarkerX_82289808(rex::ppc::Register& f7) {
    (void)f7;
    LogStubOnce("Patch_UiMarkerX_82289808");
}

void Patch_UiMarkerY_82289810(rex::ppc::Register& f8) {
    (void)f8;
    LogStubOnce("Patch_UiMarkerY_82289810");
}

void Patch_UiPiece_Begin(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("Patch_UiPiece_Begin");
}

void Patch_UiPiece_End(rex::ppc::Register& r30) {
    (void)r30;
    LogStubOnce("Patch_UiPiece_End");
}

void Patch_UiWorldIcons_Begin() {
    LogStubOnce("Patch_UiWorldIcons_Begin");
}

void Patch_UiWorldIcons_End() {
    LogStubOnce("Patch_UiWorldIcons_End");
}

void RpcHook_StateActivate(rex::ppc::Register& r31) {
    (void)r31;
    LogStubOnce("RpcHook_StateActivate");
}

void ShowroomNames_826A9EA8(rex::ppc::Register& r15) {
    (void)r15;
    LogStubOnce("ShowroomNames_826A9EA8");
}

void ShowroomRows_8269381C(rex::ppc::Register& r1) {
    (void)r1;
    LogStubOnce("ShowroomRows_8269381C");
}

void VehicleRecords_8238ACB8(rex::ppc::Register& r6) {
    (void)r6;
    LogStubOnce("VehicleRecords_8238ACB8");
}

void VehicleRecords_8238B40C(rex::ppc::Register& r28) {
    (void)r28;
    LogStubOnce("VehicleRecords_8238B40C");
}

void VehicleRecords_8238C2C0(rex::ppc::Register& r31) {
    (void)r31;
    LogStubOnce("VehicleRecords_8238C2C0");
}

void VehicleRecords_8238C5D4(rex::ppc::Register& r21) {
    (void)r21;
    LogStubOnce("VehicleRecords_8238C5D4");
}

void VehicleRecords_8238C5D8(rex::ppc::Register& r23) {
    (void)r23;
    LogStubOnce("VehicleRecords_8238C5D8");
}

void VehicleRecords_8238C5FC(rex::ppc::Register& r25) {
    (void)r25;
    LogStubOnce("VehicleRecords_8238C5FC");
}

void VehicleRecords_8238C7B4(rex::ppc::Register& r24) {
    (void)r24;
    LogStubOnce("VehicleRecords_8238C7B4");
}

void VehicleRecords_8269A2FC(rex::ppc::Register& r23) {
    (void)r23;
    LogStubOnce("VehicleRecords_8269A2FC");
}

void VehicleRecords_8269B724(rex::ppc::Register& r29) {
    (void)r29;
    LogStubOnce("VehicleRecords_8269B724");
}

void VehicleRecords_8269B810(rex::ppc::Register& r26) {
    (void)r26;
    LogStubOnce("VehicleRecords_8269B810");
}

void VehicleRecords_8269BE7C(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("VehicleRecords_8269BE7C");
}

void VehicleRecords_8269DC84(rex::ppc::Register& r27) {
    (void)r27;
    LogStubOnce("VehicleRecords_8269DC84");
}

void VehicleRecords_8269E438(rex::ppc::Register& r29) {
    (void)r29;
    LogStubOnce("VehicleRecords_8269E438");
}

void VehicleRecords_826A7328(rex::ppc::Register& r22) {
    (void)r22;
    LogStubOnce("VehicleRecords_826A7328");
}

void VehicleRecords_826A96A8(rex::ppc::Register& r27) {
    (void)r27;
    LogStubOnce("VehicleRecords_826A96A8");
}

void VehicleRecords_826A9964(rex::ppc::Register& r7) {
    (void)r7;
    LogStubOnce("VehicleRecords_826A9964");
}

void VehicleRecords_826A9A30(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("VehicleRecords_826A9A30");
}

void VehicleRecords_826A9B0C(rex::ppc::Register& r7) {
    (void)r7;
    LogStubOnce("VehicleRecords_826A9B0C");
}

void VehicleRecords_826A9B84(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("VehicleRecords_826A9B84");
}

void VehicleRecords_826AA490(rex::ppc::Register& r28) {
    (void)r28;
    LogStubOnce("VehicleRecords_826AA490");
}

void VehicleRecords_826AEE00(rex::ppc::Register& r3) {
    (void)r3;
    LogStubOnce("VehicleRecords_826AEE00");
}

void VehicleRecords_826AEF3C(rex::ppc::Register& r29) {
    (void)r29;
    LogStubOnce("VehicleRecords_826AEF3C");
}

void VehicleRecords_826AF6F8(rex::ppc::Register& r5) {
    (void)r5;
    LogStubOnce("VehicleRecords_826AF6F8");
}

void VehicleRecords_826B01B0(rex::ppc::Register& r8) {
    (void)r8;
    LogStubOnce("VehicleRecords_826B01B0");
}

void VehicleRecords_8279ABF0(rex::ppc::Register& r8) {
    (void)r8;
    LogStubOnce("VehicleRecords_8279ABF0");
}