// Kerosene - Aimbot: put the ped's own gun on a target, through the game's aim-target native.
//
// Why THIS and not the camera
// The first version turned the gameplay camera. That was wrong twice over: the camera setters are undocumented
// guesses, and turning the camera is not aiming anyway -- it fights the game's own aim and never moves the gun.
// The game has a native for the thing itself, in OpenRage's list for this exact build (GTA VI Xbox 1.0.2.1):
//
//   0x6A27F4C73C40C1A5  rva 0x04A8F8B0  (Ped ped, Vector3 point) -> void
//     "same ped component 0x20043: finite vector to +0xca0 (dirty bit 1), then clears the entity target slots
//      +0xcd0/+0xd30; story script calls it on PLAYER_PED_ID with a stored position"
//
// So it takes the world position the ped should aim at and the game's own weapon code points the gun there. That is a
// real aimbot: no camera, no guessed angles, no heading/pitch units, and the game's spread, recoil and range still
// apply because the gun is still the gun.
//
// It also reads back what the game picked, to prove it landed:
//   0x13EB5E998516C3BA  rva 0x045012C0  (int player, Entity* out) -> BOOL   the weapon's current target entity
//   0x71A21D7AE3FF7F6C  rva 0x04501260  (int player, int* out)  -> BOOL   the bone it is aiming at
//
// The gate is an aim key (right mouse, the pad's right trigger, or either), not CAM::IS_AIM_CAM_ACTIVE: that is true
// whenever an aim camera exists, which is why the first version was permanently on.
#include "kerosene.h"

namespace aimbot {
namespace {

constexpr uint64_t kSetAimTarget = 0x6A27F4C73C40C1A5ull;   // PED::_SET_GAME_AIM_TARGET_FOR_PED (Ped, Vector3)
constexpr uint64_t kGetAimTarget = 0x13EB5E998516C3BAull;   // PLAYER::_GET_PLAYER_IDEAL_AIM_TARGET (int, Entity*)
constexpr uint64_t kGetAimBone = 0x71A21D7AE3FF7F6Cull;     // PLAYER::_GET_PLAYER_IDEAL_AIM_TARGET_BONE (int, int*)

// Ped bone ids: the head, then the chest, for the fallback.
constexpr int kBoneId[3] = {0x796E, 0x9995, 0xB1C5};  // head, neck, chest
const char* const kBoneName[3] = {"Head", "Neck", "Chest"};
constexpr WORD kPadRightShoulder = 0x0200;

struct Settings {
    bool on = false;
    int aimKey = 2;          // 0 right mouse, 1 pad right trigger, 2 either, 3 always (testing)
    float range = 120.0f;    // metres searched for a target
    float maxAngle = 30.0f;  // degrees off the crosshair a target may be
    int bone = 0;            // 0 head, 1 neck, 2 chest
    bool drawTarget = true;  // a box on the ped being aimed at
};

Settings S;
bool g_loaded = false;
bool g_loggedSend = false;
Ped g_target;             // the ped being aimed at
double g_targetSeen = 0;

void loadPrefs() {
    if (g_loaded) return;
    g_loaded = true;
    util::Ini ini;
    ini.load(util::dataDir() + L"settings.ini");
    S.on = ini.geti("aim_on", S.on ? 1 : 0) != 0;
    S.aimKey = std::max(0, std::min(3, ini.geti("aim_key", S.aimKey)));
    S.range = std::max(5.f, std::min(400.f, ini.getf("aim_range", S.range)));
    S.maxAngle = std::max(1.f, std::min(90.f, ini.getf("aim_max_angle", S.maxAngle)));
    S.bone = std::max(0, std::min(2, ini.geti("aim_bone", S.bone)));
    S.drawTarget = ini.geti("aim_draw_target", S.drawTarget ? 1 : 0) != 0;
}

void savePrefs() {
    util::Ini ini;
    ini.load(util::dataDir() + L"settings.ini");
    ini.seti("aim_on", S.on ? 1 : 0);
    ini.seti("aim_key", S.aimKey);
    ini.setf("aim_range", S.range);
    ini.setf("aim_max_angle", S.maxAngle);
    ini.seti("aim_bone", S.bone);
    ini.seti("aim_draw_target", S.drawTarget ? 1 : 0);
    ini.save(util::dataDir() + L"settings.ini", "# Kerosene settings (the menu writes this file)\n");
}

bool same(const Entity& a, const Entity& b) { return a.a == b.a && a.b == b.b; }
bool called(uint64_t id) { return id && game::nativeOk(id); }

// The aim key the player chose: ui::keyDown for a key, util::padState for the pad (they live in different namespaces).
bool aimHeld() {
    if (S.aimKey == 3) return true;
    bool mouse = false;
    if (S.aimKey == 0 || S.aimKey == 2) mouse = ui::keyDown(VK_RBUTTON) != 0;
    bool trigger = false;
    if (S.aimKey == 1 || S.aimKey == 2) {
        util::Pad p{};
        if (util::padState(&p)) trigger = p.rightTrigger > 60 || (p.buttons & kPadRightShoulder) != 0;
    }
    return mouse || trigger;
}

// Where to point the gun: the chosen bone, or the ped's middle when the game says the bone isn't there.
Vector3 aimPoint(const Ped& p) {
    const Vector3 at = PED::GET_PED_BONE_COORDS(p, kBoneId[std::max(0, std::min(2, S.bone))], game::vec(0.f, 0.f, 0.f));
    if (std::fabs(at.x) < 0.01f && std::fabs(at.y) < 0.01f && std::fabs(at.z) < 0.01f) {
        const Vector3 base = game::coords(p);
        return game::vec(base.x, base.y, base.z + 0.9f);
    }
    return at;
}

float angleDelta(float a, float b) {
    float d = std::fmod(b - a + 3.14159265f, 6.28318531f);
    if (d < 0.f) d += 6.28318531f;
    return d - 3.14159265f;
}

// Tell the game where this ped's weapon should point. The ped is two cells, the vector two: vh::invoke packs both.
bool setAimTarget(const Ped& p, Vector3 at) {
    if (!called(kSetAimTarget)) return false;
    vh::invoke<void>(kSetAimTarget, p, at);
    return true;
}

// What the game says the player's weapon is aimed at right now (0x0:0:0 when nothing).
bool getAimTarget(Ped* out) {
    if (!called(kGetAimTarget)) return false;
    Entity targetOut{};
    const BOOL ok = vh::invoke<BOOL>(kGetAimTarget, game::player(), &targetOut);
    if (out) *out = targetOut;
    return ok != FALSE;
}

}  // namespace

int boneCount() { return 3; }
const char* boneName(int i) { return i >= 0 && i < 3 ? kBoneName[i] : "Head"; }
bool on() { loadPrefs(); return S.on; }

bool currentTarget(Ped* out) {
    if (!g_target.valid()) return false;
    if (out) *out = g_target;
    return true;
}

void tick(double now) {
    loadPrefs();
    if (!S.on) {
        g_target = Ped{};
        return;
    }
    const Ped me = game::me();
    if (!me.valid()) return;

    if (!aimHeld()) {
        g_target = Ped{};
        return;
    }

    // Re-pick the target every frame: this is all native calls we already need, so it stays cheap and it never aims
    // at a stale ped.
    const Vector3 cam = CAM::GET_FINAL_RENDERED_CAM_COORD();
    const float camYaw = engine::screen::cameraYaw();
    Ped best;
    float bestScore = 1e9f;
    for (const Ped& p : game::nearbyPeds(S.range, 64)) {
        if (!p.valid() || same(p, me)) continue;
        if (PED::IS_PED_DEAD_OR_DYING(p, FALSE) != FALSE) continue;
        if (ENTITY::GET_ENTITY_HEALTH(p) <= 0) continue;
        const Vector3 at = aimPoint(p);
        const float d = game::dist(cam, at);
        if (d < 0.6f) continue;
        const float dx = at.x - cam.x, dy = at.y - cam.y;
        const float h = std::atan2(dx, dy);
        const float off = std::fabs(angleDelta(camYaw, h)) * 57.29578f;
        if (off > S.maxAngle) continue;
        const float score = off + d * 0.05f;  // nearest the crosshair, then nearest to you
        if (score < bestScore) {
            bestScore = score;
            best = p;
        }
    }
    if (!best.valid()) {
        if (now - g_targetSeen > 0.25) g_target = Ped{};
        return;
    }
    g_target = best;
    g_targetSeen = now;

    // The whole aimbot: tell the game where YOUR gun should point. Its own weapon code does the rest.
    const Vector3 at = aimPoint(g_target);
    if (setAimTarget(me, at)) {
        if (!g_loggedSend) {
            g_loggedSend = true;
            util::log("aimbot: gun pointed at %.2f %.2f %.2f", at.x, at.y, at.z);
        }
    } else {
        static bool said = false;
        if (!said) {
            said = true;
            util::log("aimbot: %016llX (_SET_GAME_AIM_TARGET_FOR_PED) is NOT in this game",
                      (unsigned long long)kSetAimTarget);
        }
    }
}

// lab aim: does the game take the aim target, and what does it say it is aiming at afterwards?
void lab() {
    const Ped me = game::me();
    util::log("aim: set-aim-target %016llX %s | get-aim-target %016llX %s | get-bone %016llX %s",
              (unsigned long long)kSetAimTarget, called(kSetAimTarget) ? "in the game" : "NOT IN THE GAME",
              (unsigned long long)kGetAimTarget, called(kGetAimTarget) ? "in the game" : "NOT IN THE GAME",
              (unsigned long long)kGetAimBone, called(kGetAimBone) ? "in the game" : "NOT IN THE GAME");
    if (!me.valid()) {
        util::log("aim: no player ped yet");
        return;
    }
    util::log("aim: aim key held %s; near peds %zu", aimHeld() ? "yes" : "no", game::nearbyPeds(S.range, 64).size());
    if (!called(kSetAimTarget)) return;

    // Aim the gun at the nearest ped's head, then ask the game who it thinks it is aiming at.
    // (Not called `near`: <windows.h> defines that as a macro, and it rewrote the declaration.)
    const std::vector<Ped> around = game::nearbyPeds(S.range, 8);
    Ped pick;
    for (const Ped& p : around)
        if (!same(p, me) && PED::IS_PED_DEAD_OR_DYING(p, FALSE) == FALSE) { pick = p; break; }
    if (!pick.valid()) {
        util::log("aim: no ped nearby to aim at (within %d m)", int(S.range));
        return;
    }
    const Vector3 at = aimPoint(pick);
    if (!setAimTarget(me, at)) return;
    util::log("aim: set the gun on a ped at %.2f %.2f %.2f; now reading back", at.x, at.y, at.z);
    Ped back{};
    if (getAimTarget(&back))
        util::log("aim: the game reports a target (%016llX:%016llX), %s the ped we set",
                  (unsigned long long)back.a, (unsigned long long)back.b,
                  same(back, pick) ? "which is" : "which is NOT");
    else
        util::log("aim: the game reports no target (the native may need the ped to be aiming first)");
}

void reset() {
    g_target = Ped{};
}

int buildMenu() {
    loadPrefs();
    const int id = ui::create("Aimbot", "aimbot");
    ui::get(id).rebuild = [](ui::Menu& m) {
        m.info("What it does", "Points your gun at the ped nearest your crosshair, through the game's own aim-target "
              "native. The game's spread, recoil and range still apply: it aims the gun, it does not fire it.",
              [] { return g_target.valid() ? std::string("on a target") : std::string("no target"); });
        m.toggle("Aimbot", &S.on, "On: your gun follows the nearest ped you are aiming near. Off: nothing is touched.",
                 [] { savePrefs(); });
        m.list("Aim Key", &S.aimKey, {"Right Mouse", "Right Trigger", "Either", "Always (test)"},
               "What has to be held for the bot to act. Always is for testing only.", [] { savePrefs(); });
        m.real("Range", &S.range, 5.f, 400.f, 5.f, "%.0f m", "How far away a target may be.", [] { savePrefs(); });
        m.real("Aim Angle", &S.maxAngle, 1.f, 90.f, 1.f, "%.0f deg",
               "How far off the crosshair a ped may be and still be picked. Wider than a camera aimbot needs, because "
               "the gun turns rather than the view.", [] { savePrefs(); });
        m.list("Aim At", &S.bone, {"Head", "Neck", "Chest"}, "Which part of the ped the gun points at.",
               [] { savePrefs(); });
        m.toggle("Mark Target", &S.drawTarget, "A box on the ped being aimed at.", [] { savePrefs(); });
        m.info("How it works", "Uses PED::_SET_GAME_AIM_TARGET_FOR_PED (rva 0x04A8F8B0): the same call the game's own "
              "scripts use to point a ped's weapon at a position. `lab aim` reports whether the game took it and what "
              "it then says it is aiming at.",
              [] { return g_loggedSend ? std::string("sent a target") : std::string("nothing sent yet"); });
    };
    return id;
}

// A box on the ped being aimed at, drawn with the menu closed too (like the ESP).
void draw() {
    if (!S.on || !S.drawTarget || !g_target.valid() || ui::hidden()) return;
    float sx = 0.f, sy = 0.f;
    if (!game::worldToScreen(aimPoint(g_target), &sx, &sy)) return;
    const float w = ui::PX(26), h = ui::PY(26);
    ui::rect(sx - w * 0.5f, sy - h * 0.5f, w, ui::PY(2), ui::accent());
    ui::rect(sx - w * 0.5f, sy + h * 0.5f - ui::PY(2), w, ui::PY(2), ui::accent());
    ui::rect(sx - w * 0.5f, sy - h * 0.5f, ui::PX(2), h, ui::accent());
    ui::rect(sx + w * 0.5f - ui::PX(2), sy - h * 0.5f, ui::PX(2), h, ui::accent());
}

}  // namespace aimbot
