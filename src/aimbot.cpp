// Kerosene - Aimbot: turn the game's own gameplay camera onto the ped nearest your crosshair.
//
// Why it is built this way
// GTA VI has no "aim the player at this ped" native, and no SET_GAMEPLAY_CAM_ROT. The gameplay camera's heading and
// pitch are set through two natives that are not in the SDK yet, found in OpenRage's list for this exact build
// (GTA VI Xbox 1.0.2.1) and called here by id, guarded by game::nativeOk:
//
//   0xE18B647351886512  rva 0x03CCDB70  _CAM_SET_GAMEPLAY_HEADING_AND_PITCH            (heading, pitch, blend, noSnap)
//   0x9DE5429C2D9AB686  rva 0x03CCDBD0  _CAM_SET_GAMEPLAY_RELATIVE_HEADING_AND_PITCH   (heading, pitch, blend)
//
// So each frame the bot works out the direction from the camera to the target's aim point, turns it into the game's
// heading/pitch, and takes a fraction of the remaining angle: a glide onto the target instead of a snap, because the
// camera also carries the game's own aim (a snap reads as a teleport and fights the game's recoil).
//
// It acts only while an aim key is held (right mouse, the pad's right trigger, or either). CAM::IS_AIM_CAM_ACTIVE is
// NOT used as the gate: it is true whenever an aim camera exists, which is most of the time, and gating on it left the
// bot permanently on. The camera, not the gun: the game's own aim, spread and recoil still apply.
//
// Units are a guess until checked in game, and the camera is the authority, so `lab aim` prints what the camera reports
// before and after a set. That is the one-minute check that turns "probably radians" into known.
#include "kerosene.h"

namespace aimbot {
namespace {

// The two camera setters, by id (OpenRage's GTA VI Xbox 1.0.2.1 list; see the file header).
constexpr uint64_t kSetHeadingPitch = 0xE18B647351886512ull;          // (heading, pitch, blend, noSnap)
constexpr uint64_t kSetRelativeHeadingPitch = 0x9DE5429C2D9AB686ull;  // (heading, pitch, blend)

// The ped bones this build uses (GTA V's ids: the head is 0x796E).
constexpr int kBoneId[3] = {0x796E, 0x9995, 0xB1C5};  // head, neck, chest
const char* const kBoneName[3] = {"Head", "Neck", "Chest"};

struct Settings {
    bool on = false;
    // What has to be held for the bot to act. CAM::IS_AIM_CAM_ACTIVE is NOT this: it is true whenever an aim camera
    // exists, which is most of the time, so gating on it left the bot permanently on (it did, in game).
    int aimKey = 2;              // 0 right mouse, 1 pad right trigger, 2 both, 3 always (testing)
    float strength = 0.55f;      // 0.05 - 1: how much of the remaining angle is taken each frame
    float range = 90.0f;         // metres searched for a target
    float maxAngle = 22.0f;      // degrees off the crosshair a target may be
    int bone = 0;                // 0 head, 1 neck, 2 chest
    bool invertPitch = false;    // if the camera drives the wrong way vertically
    bool drawTarget = true;      // a marker on the ped the bot is on
};

// Pad buttons (XINPUT_GAMEPAD_*), for the trigger gate.
constexpr WORD kPadRightShoulder = 0x0200;

Settings S;
bool g_loaded = false;
bool g_loggedUnits = false;

double g_nextScan = 0;
Ped g_target;
double g_targetSeen = 0;

void loadPrefs() {
    if (g_loaded) return;
    g_loaded = true;
    util::Ini ini;
    ini.load(util::dataDir() + L"settings.ini");
    S.on = ini.geti("aim_on", S.on ? 1 : 0) != 0;
    S.aimKey = std::max(0, std::min(3, ini.geti("aim_key", S.aimKey)));
    S.invertPitch = ini.geti("aim_invert_pitch", S.invertPitch ? 1 : 0) != 0;
    S.strength = std::max(0.05f, std::min(1.f, ini.getf("aim_strength", S.strength)));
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
    ini.seti("aim_invert_pitch", S.invertPitch ? 1 : 0);
    ini.setf("aim_strength", S.strength);
    ini.setf("aim_range", S.range);
    ini.setf("aim_max_angle", S.maxAngle);
    ini.seti("aim_bone", S.bone);
    ini.seti("aim_draw_target", S.drawTarget ? 1 : 0);
    ini.save(util::dataDir() + L"settings.ini", "# Kerosene settings (the menu writes this file)\n");
}

bool same(const Entity& a, const Entity& b) { return a.a == b.a && a.b == b.b; }

// The point to aim at: the chosen bone, or the ped's middle when the game says the bone isn't there.
Vector3 aimPoint(const Ped& p) {
    const Vector3 at = PED::GET_PED_BONE_COORDS(p, kBoneId[std::max(0, std::min(2, S.bone))], game::vec(0.f, 0.f, 0.f));
    if (std::fabs(at.x) < 0.01f && std::fabs(at.y) < 0.01f && std::fabs(at.z) < 0.01f) {
        const Vector3 base = game::coords(p);
        return game::vec(base.x, base.y, base.z + 0.9f);
    }
    return at;
}

// Heading and pitch from `from` to `to`, in the game's convention (heading 0 = north), radians.
void anglesTo(const Vector3& from, const Vector3& to, float* heading, float* pitch) {
    const float dx = to.x - from.x, dy = to.y - from.y, dz = to.z - from.z;
    const float flat = std::sqrt(dx * dx + dy * dy);
    *heading = std::atan2(dx, dy);
    *pitch = flat > 0.001f ? std::atan2(dz, flat) : 0.f;
}

// The shortest way round from a to b, in radians (-pi..pi).
float angleDelta(float a, float b) {
    float d = std::fmod(b - a + 3.14159265f, 6.28318531f);
    if (d < 0.f) d += 6.28318531f;
    return d - 3.14159265f;
}

bool called(uint64_t id) { return id && game::nativeOk(id); }

// Is the aim key the player chose being held right now? Note the two different namespaces: a key is ui::keyDown,
// the pad is util::padState (core.h puts them there).
bool aimHeld() {
    if (S.aimKey == 3) return true;
    const bool mouse = ui::keyDown(VK_RBUTTON) != 0;
    bool trigger = false;
    util::Pad p{};
    if (util::padState(&p)) trigger = p.rightTrigger > 60 || (p.buttons & kPadRightShoulder) != 0;
    if (S.aimKey == 0) return mouse;
    if (S.aimKey == 1) return trigger;
    return mouse || trigger;
}

// Call a void native with three float cells and one flag cell.
void call4(uint64_t id, float a, float b, float c, uint64_t d) {
    if (!called(id)) return;
    nativeInit(id);
    uint32_t c0 = 0, c1 = 0, c2 = 0;
    memcpy(&c0, &a, 4);
    memcpy(&c1, &b, 4);
    memcpy(&c2, &c, 4);
    nativePush64(uint64_t(c0));
    nativePush64(uint64_t(c1));
    nativePush64(uint64_t(c2));
    nativePush64(d);
    nativeCall();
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

    // The gate that matters: the aim key has to be held.
    if (!aimHeld()) {
        g_target = Ped{};
        return;
    }

    const Vector3 cam = CAM::GET_FINAL_RENDERED_CAM_COORD();

    // Pick a target a few times a second: the nearby list is a native call, not a free read.
    if (now >= g_nextScan) {
        g_nextScan = now + 0.15;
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
            float h = 0.f, pi = 0.f;
            anglesTo(cam, at, &h, &pi);
            const float off = std::fabs(angleDelta(camYaw, h)) * 57.29578f;
            if (off > S.maxAngle) continue;
            const float score = off + d * 0.05f;  // nearest the crosshair first, then nearest to you
            if (score < bestScore) {
                bestScore = score;
                best = p;
            }
        }
        if (best.valid()) {
            g_target = best;
            g_targetSeen = now;
        } else if (now - g_targetSeen > 0.35) {
            g_target = Ped{};
        }
    }
    if (!g_target.valid() || !game::exists(g_target) || PED::IS_PED_DEAD_OR_DYING(g_target, FALSE) != FALSE) {
        g_target = Ped{};
        return;
    }

    // Where the camera is now, and where it would have to be.
    //
    // Yaw and pitch come from ONE rotation read, in the order this codebase already trusts: rotation order 2, yaw in
    // .z and pitch in .x (the same pair game.cpp's worldToScreen uses). GET_GAMEPLAY_CAM_RELATIVE_PITCH is not the
    // camera's pitch at all -- it is a relative offset -- so comparing it with an absolute target made the pitch axis
    // nonsense, which is why the bot went sideways and never onto the target.
    const Vector3 rot = CAM::GET_FINAL_RENDERED_CAM_ROT(2);
    const float k = game::rotIsDegrees() ? 0.01745329252f : 1.f;
    const float nowH = rot.z * k;
    const float nowP = rot.x * k;

    const Vector3 at = aimPoint(g_target);
    float wantH = 0.f, wantP = 0.f;
    anglesTo(cam, at, &wantH, &wantP);
    if (S.invertPitch) wantP = -wantP;

    // Take a fraction of the remaining angle: strength 1 is a snap, lower glides on.
    const float h = nowH + angleDelta(nowH, wantH) * S.strength;
    const float p = nowP + angleDelta(nowP, wantP) * S.strength;

    // blend 0: apply now; noSnap 0 so the game eases rather than jumping.
    call4(kSetHeadingPitch, h, p, 0.f, 0);

    if (!g_loggedUnits) {
        g_loggedUnits = true;
        const Vector3 rot = CAM::GET_GAMEPLAY_CAM_ROT(0);
        util::log("aimbot: set heading %.3f pitch %.3f; the camera now reads rot %.3f / %.3f (units are the guess `lab aim` checks)",
                  h, p, rot.x, rot.y);
    }
}

// lab aim: what the camera reports, before and after a set, so the units are known rather than assumed.
void lab() {
    const Vector3 cam = CAM::GET_FINAL_RENDERED_CAM_COORD();
    // The pair the bot actually uses, so this reports the same numbers the bot works from.
    const Vector3 rot2 = CAM::GET_FINAL_RENDERED_CAM_ROT(2);
    const float k = game::rotIsDegrees() ? 0.01745329252f : 1.f;
    const float nowH = rot2.z * k;
    const float nowP = rot2.x * k;
    util::log("aim: cam %.2f %.2f %.2f | order2 rot %.3f %.3f %.3f -> yaw %.3f pitch %.3f (degrees %s) | "
              "engine yaw %.3f | aim key held %s",
              cam.x, cam.y, cam.z, rot2.x, rot2.y, rot2.z, nowH, nowP, game::rotIsDegrees() ? "yes" : "no",
              engine::screen::cameraYaw(), aimHeld() ? "yes" : "no");
    if (!called(kSetHeadingPitch)) {
        util::log("aim: %016llX (set heading/pitch) is NOT in the game", (unsigned long long)kSetHeadingPitch);
        return;
    }
    // Nudge a quarter turn, so the change is unmistakable, from the value this call just read.
    const float to2 = nowH + 1.5707963f;
    call4(kSetHeadingPitch, to2, nowP, 0.f, 0);
    const float got = engine::screen::cameraYaw();
    const Vector3 after = CAM::GET_FINAL_RENDERED_CAM_ROT(2);
    util::log("aim: set heading %.3f | after: order2 rot %.3f %.3f %.3f (yaw now %.3f) -> %s", to2,
              after.x, after.y, after.z, got,
              std::fabs(angleDelta(got, to2)) < 0.25f ? "the camera took the heading: radians confirmed"
                                                      : "the camera did not take it");
}

void reset() {
    g_target = Ped{};
}

int buildMenu() {
    loadPrefs();
    const int id = ui::create("Aimbot", "aimbot");
    ui::get(id).rebuild = [](ui::Menu& m) {
        m.info("What it does", "Turns the game's own gameplay camera onto the ped nearest your crosshair while you aim. "
              "It moves the camera, not the gun, so the game's aim, spread and recoil still apply.",
              [] { return g_target.valid() ? std::string("on a target") : std::string("no target"); });
        m.toggle("Aimbot", &S.on, "On: the camera follows the nearest ped you are aiming near. Off: nothing is touched.",
                 [] { savePrefs(); });
        m.list("Aim Key", &S.aimKey, {"Right Mouse", "Right Trigger", "Either", "Always (test)"},
               "What has to be held for the bot to act. Always is for testing only: it then follows a target without "
               "you aiming.", [] { savePrefs(); });
        m.toggle("Invert Pitch", &S.invertPitch, "If the camera goes the wrong way up or down, turn this on.",
                 [] { savePrefs(); });
        m.real("Strength", &S.strength, 0.05f, 1.f, 0.05f, "%.2f",
               "How much of the remaining angle is taken each frame: 1 snaps onto the target, lower glides on.",
               [] { savePrefs(); });
        m.real("Range", &S.range, 5.f, 400.f, 5.f, "%.0f m", "How far away a target may be.", [] { savePrefs(); });
        m.real("Aim Angle", &S.maxAngle, 1.f, 90.f, 1.f, "%.0f deg",
               "How far off the crosshair a ped may be and still be picked.", [] { savePrefs(); });
        m.list("Aim At", &S.bone, {"Head", "Neck", "Chest"}, "Which part of the ped the camera goes to.",
               [] { savePrefs(); });
        m.toggle("Mark Target", &S.drawTarget, "A box on the ped the bot is on.", [] { savePrefs(); });
        m.info("Units", "The camera heading/pitch natives are called by id from OpenRage's list for this build; "
              "`lab aim` prints what the camera reports before and after a set, which confirms them.",
              [] { return std::string(g_loggedUnits ? "a set was made" : "not checked yet"); });
    };
    return id;
}

// A box on the ped the bot is on, drawn while the menu is closed too (like the ESP).
void draw() {
    if (!S.on || !S.drawTarget || !g_target.valid() || ui::hidden()) return;
    float sx = 0.f, sy = 0.f;
    const Vector3 at = aimPoint(g_target);
    if (!game::worldToScreen(at, &sx, &sy)) return;
    const float w = ui::PX(26), h = ui::PY(26);
    ui::rect(sx - w * 0.5f, sy - h * 0.5f, w, ui::PY(2), ui::accent());
    ui::rect(sx - w * 0.5f, sy + h * 0.5f - ui::PY(2), w, ui::PY(2), ui::accent());
    ui::rect(sx - w * 0.5f, sy - h * 0.5f, ui::PX(2), h, ui::accent());
    ui::rect(sx + w * 0.5f - ui::PX(2), sy - h * 0.5f, ui::PX(2), h, ui::accent());
}

}  // namespace aimbot
