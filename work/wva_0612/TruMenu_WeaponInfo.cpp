// DRAFT WV-A (2026-12-07 night, not built, not in src/asi/TruMenu): module "Weapons", sub-module "Info" - the values
// of every weapon to look up (plan A22: "weapon values for all weapons in the menu"), read only. Menu path:
// Character -> Weapons -> Weapon values. Workspace findings docs\Befund-WV-0612.md (fields, table), docs\Befund-Waffen.md
// (WD1, section "Werte je Waffe"); reference tables work/wva_0612/weapon_values_all.py (Xbox originals + PC copies).
//
// What it shows, per weapon (one collapsible group each, 12 weapons incl. the golden shotgun and the DLC 2 pistols):
//   - the reference values from the data (land / under water), compiled in below (kWiRef): they show even when the
//     weapon is not loaded, marked "Tabelle" / "table";
//   - the live values when the object is loaded (object tracker 0xdb7400, data [object+0x5c], T = data + 0xe0 land /
//     + 0x1bc water, the query 0x6c1cf0's choice by W+0x131): a live value that differs from the table gets "!= Tabelle";
//   - the projectile set P of the normal and the adrenaline (concentrated) projectile: query 0x38 (0x6c1e01) returns
//     T+0x08 instead of T+0x06 while CM+0x1fc bit 27 (adrenaline mode, ENGINE "Adrenaline mode (Q108)") is set;
//     P = [projectile object+0x5c] + 0x1c (land) / + 0x88 (water) - only for the bullet layout (class 7 bullets:
//     pr_handgunbullet, pr_uzibullet, pr_shotgunbullet, pr_akriflebullet, their _concentrated twins, the DLC bullets).
//     Dart, spear, thor bolt, fireball and grenade have another data layout (finding 1.6): "Schaden: offen" plus a raw
//     row (words of [object+0x5c] into the log) until their damage field is found;
//   - a group "Held weapon (live)": the weapon in the selected slot (WM+0x138), clip W+0x12c / T+0x0b, reserve
//     P+0x51c + 2 x T+0x0a, under water (W+0x131), adrenaline (CM+0x1fc bit 27) and the fire-pause clock [P+0x780]
//     counting down (state 1512, 0x7603a0; WT1).
// Command: weapon.info [<name>|held] [raw] - every line of one weapon (or the held one) into the log, prefix
// "weapon.info <name>:"; raw adds the words of T, T2, P, P2. Nothing is written to the game.
//
// Relation to the core (TruMenu 0.23.0, GI1): the core has the group "Waffenwerte" on page Figur (WvRead, WvLines,
// WvBarRows, weapon.values). Variant A of the finding (recommended): this module takes that group over - the core keeps
// the give lists (kWvGear, WvIdOf, WvDrmTick, WvRowWhy, WvGiveLoadable) and loses kWvWeapons / WvRead .. WvRawAct /
// RunWeaponValues; weapon.values stays as an alias of weapon.info. Variant B: the core group stays, this module adds
// only the group "Weapon values (table)". The owner decides.
// Interfaces: weaponNote (weapon.give / weapon.take, GI1) drops the cache and, with [Weapons] InfoOnGive=1, logs
// weapon.info <name> right after a give. The golden shotgun (module "Golden", GS8-A draft) is a normal row here; its
// group adds one comparison row "vs. Schrotflinte" from the table. Neither module needs the other.
//
// Core additions this module needs (TruMenu_Module.h):
//   DWORD WeaponManager();                                   // [[0xfadb58]+0x500] (TruMenu.cpp section 0.4)
//   DWORD HandleInstance(DWORD handle);                      // slot handle -> instance (0x5b39d0 rule)
//   bool InstanceObjectName(DWORD inst, char *out, size_t size);
//   bool ReadFloats(DWORD address, float *out, int count);
//   DWORD LoadedObject(int objectId);                        // = WvObject today (tracker status 2), 0 = not loaded
//   int WvIdOf(const char *name);                            // cached ObjectId of the give lists (stays in the core)
//   // new in TmModule: the state column of the module's kQbInfo rows by (id, arg) - today an Item's value() has no arg
//   bool (*rowState)(const char *id, const char *arg, char *o, size_t n);
// kTmKnown gets {"Weapons", "weapon.info", "TruMenu_WeaponInfo.cpp"}; the rows go where TRUMENU_MODULE_ROWS("Weapons")
// stands on page Figur (today the place of WvBarRows).
#include "TruMenu_Module.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace trumenu {

DWORD WeaponManager();                                       // core (see above)
DWORD HandleInstance(DWORD handle);
bool InstanceObjectName(DWORD inst, char *out, size_t size);
bool ReadFloats(DWORD address, float *out, int count);
DWORD LoadedObject(int objectId);
int WvIdOf(const char *name);

namespace {

// ---- reference values (data, read-only; docs\Befund-WV-0612.md section 3) ----
// Index 0 = land (T / P), 1 = under water (T2 / P2). Projectiles by name (the ids differ per platform list).
// dmg / dmgMin = P+0x18 / P+0x1c of the projectile the set fires; conc = the same of the adrenaline projectile (T+0x08);
// -1 = no value in the bullet layout (another projectile class, finding 1.6); 0 = no projectile object.
struct WiRef {
    const char *name, *de, *en;
    const char *proj[2], *conc[2];
    signed char kind[2], pellets[2], ammoType, clip[2];
    short rec14;                              // T+0x14 (land; water always 0): argument of the projectile birth 0x5bd3e0
    float range[2], lock[2], t1[2], pause[2], t3[2], rnd[2];
    BYTE flags[2];
    float dmg[2], dmgMin[2], conc0, falloffMin;   // conc0 = adrenaline damage on land; falloffMin > 0 = falls off to it
    const char *source;                       // "X=PC" Xbox and PC copy equal, "X" Xbox only (PC not copied), "PC=X"
};
const WiRef kWiRef[] = {
    {"wp_handgun", "Pistolen", "Pistols", {"pr_handgunbullet", "pr_handgunbullet"},
     {"pr_handgunbullet_concentrated", "pr_handgunbullet_concentrated"}, {-1, -1}, {1, 1}, -1, {12, 12}, -10,
     {6500, 3000}, {4000, 2000}, {1, 1}, {3, 6.5f}, {3, 6.5f}, {0, 0}, {0xe0, 0xe0}, {30, 40}, {20, 20}, 50, 0, "X=PC"},
    {"wp_dlc_handgun", "DLC-Pistolen (DLC 2)", "DLC pistols (DLC 2)", {"pr_dlc_handgunbullet", "pr_handgunbullet"},
     {"pr_dlc_handgunbullet_concentrated", "pr_handgunbullet_concentrated"}, {-1, -1}, {1, 1}, -1, {12, 12}, -10,
     {6321, 3000}, {2528, 2000}, {2, 1}, {1, 6.5f}, {1, 6.5f}, {0, 0}, {0xe0, 0xe0}, {5, 40}, {3, 20}, 11, 5, "PC=X"},
    {"wp_shotgun", "Schrotflinte", "Shotgun", {"pr_shotgunbullet", "pr_shotgunbullet"},
     {"pr_shotgunbullet_concentrated", "pr_shotgunbullet_concentrated"}, {1, 1}, {7, 5}, 1, {6, 6}, 0, {3000, 1200},
     {2000, 600}, {1, 1}, {30, 20}, {6, 6}, {0, 0}, {0x08, 0x08}, {50, 50}, {40, 40}, 65, 0, "X=PC"},
    {"wp_dlc_gold_shotgun", "Goldene Schrotflinte", "Golden shotgun", {"pr_dlc_gold_shotgunbullet", ""},
     {"pr_dlc_gold_shotgunbullet", ""}, {5, 1}, {7, 5}, 1, {6, 6}, 0, {3000, 1200}, {1000, 600}, {1, 1}, {60, 20},
     {6, 6}, {0, 0}, {0x08, 0x08}, {65, 0}, {55, 0}, 65, 0, "PC=X"},
    {"wp_uzi", "Uzis", "Uzis", {"pr_uzibullet", "pr_uzibullet"}, {"pr_uzibullet_concentrated", "pr_uzibullet_concentrated"},
     {0, 0}, {1, 1}, 0, {40, 40}, -1, {4500, 1200}, {2000, 600}, {0.5f, 1}, {1, 1.5f}, {0.5f, 1.5f}, {0, 0},
     {0x60, 0x60}, {25, 25}, {10, 10}, 26, 0, "X"},
    {"wp_assault_rifle", "Sturmgewehr", "Assault rifle", {"pr_akriflebullet", "pr_akriflebullet"},
     {"pr_handgunbullet_concentrated", "pr_akriflebullet"}, {2, 2}, {1, 1}, 2, {30, 30}, -1, {8000, 4000},
     {5000, 2000}, {0.5f, 1}, {1, 1}, {0.5f, 1}, {0, 0}, {0x48, 0x48}, {27, 23}, {21, 18}, 50, 0, "X"},
    {"wp_akrifle", "AK-Gewehr", "AK rifle", {"pr_akriflebullet", "pr_akriflebullet"},
     {"pr_akriflebullet_concentrated", "pr_akriflebullet"}, {2, 2}, {1, 1}, 2, {30, 30}, -30, {8000, 4000},
     {5000, 2000}, {0.5f, 1}, {1, 1}, {0.5f, 1}, {0, 0}, {0x48, 0x48}, {27, 23}, {21, 18}, 30, 0, "X"},
    {"wp_tranq", "Bet\303\244ubungsgewehr", "Tranquilliser", {"pr_tranquilizerdart", "pr_tranquilizerdart"},
     {"pr_tranquilizerdart", "pr_tranquilizerdart"}, {3, 3}, {1, 1}, 3, {1, 1}, -15, {6000, 4000}, {4000, 2000}, {1, 1},
     {1, 1}, {15, 15}, {0, 0}, {0x08, 0x88}, {-1, -1}, {-1, -1}, -1, 0, "X"},
    {"wp_speargun", "Harpune", "Speargun", {"pr_spear", "pr_spear"}, {"pr_spear_concentrated", "pr_spear_concentrated"},
     {4, 4}, {1, 1}, 4, {1, 1}, -10, {5000, 6000}, {2500, 3000}, {1, 1}, {15, 15}, {15, 15}, {0, 0}, {0x08, 0x88},
     {-1, -1}, {-1, -1}, -1, 0, "X"},
    {"wp_thorhammer", "Thors Hammer", "Thor's hammer", {"pr_thorbolt", "pr_thorbolt"}, {"pr_thorbolt", "pr_thorbolt"},
     {-1, -1}, {1, 4}, 5, {-1, 1}, 0, {8000, 4000}, {1000, 2000}, {1, 1}, {20, 25}, {6, 10}, {0, 2}, {0xc8, 0xc8},
     {-1, -1}, {-1, -1}, -1, 0, "X"},
    {"wp_natla_fireball", "Natla-Feuerball", "Natla fireball", {"pr_natla_fireball", "pr_spear"},
     {"pr_natla_fireball", "pr_spear"}, {4, 4}, {1, 1}, 4, {-1, 10}, 0, {-1, -1}, {-1, -1}, {1, 1}, {1, 1}, {6, 6},
     {0, 0}, {0x88, 0x88}, {-1, -1}, {-1, -1}, -1, 0, "X"},
    {"wp_natla_fireball_adren", "Natla-Feuerball (Adrenalin)", "Natla fireball (adrenaline)",
     {"pr_natla_fireball_adren", "pr_spear"}, {"pr_natla_fireball_adren", "pr_spear"}, {4, 4}, {1, 1}, 4, {-1, 10}, 0,
     {-1, -1}, {-1, -1}, {1, 1}, {1, 1}, {6, 6}, {0, 0}, {0x88, 0x88}, {-1, -1}, {-1, -1}, -1, 0, "X"},
};
const int kWiN = static_cast<int>(_countof(kWiRef));
const WORD kWiClass = 39, kWiMagic = 0xb00b;
const float kWiUnitsPerMetre = 290.0f;       // ENGINE 4.3 (about)
const float kWiTicksPerSecond = 30.0f;       // [0xe7f188] = 1.0 per 30-fps frame
const float kWiReloadTicks = 100.0f;         // state 1505, kind 7 = [0x84309c] (WD1 5, presumed for every weapon)

// ---- live reading ----
struct WiLive {
    bool loaded, carried, water, adren;
    int slot;
    DWORD obj, data, t, inst, w;
    signed char kind, pellets, ammoType, clip;
    short proj, conc, rec14;
    float range, lock, t1, pause, t3, rnd, profile0[4];
    BYTE flags;
    float dmg, dmgMin, concDmg;
    BYTE falloff;
    bool pOk, concOk;
    WORD magazine, reserve;
    float pauseClock;
};
struct WiCache { WiLive v[_countof(kWiRef)]; DWORD at; };
WiCache g_wiCache = {};
volatile LONG g_wiInfoOnGive = 1;
volatile LONG g_wiDirty = 1;

bool WiS8(DWORD at, signed char *out) {
    BYTE b = 0;
    if (!ReadByte(at, &b)) return false;
    *out = static_cast<signed char>(b);
    return true;
}
DWORD WiExtra(DWORD inst) {                  // W = [[inst+0x2d0]]+0x2ec (query 0x6c1cf0)
    DWORD a = 0, b = 0, w = 0;
    if (!inst || !ReadDword(inst + 0x2d0, &a) || !a || !ReadDword(a, &b) || !b || !ReadDword(b + 0x2ec, &w)) return 0;
    return w;
}
DWORD WiCombat() {                           // CM = [[0xfadb58]+0x504] (adrenaline flags +0x1fc)
    DWORD p = PlayerState(), cmp = 0, cm = 0;
    if (!p || !ReadDword(p + 0x504, &cmp) || !cmp || !ReadDword(cmp, &cm)) return 0;
    return cm;
}
bool WiAdrenaline() {
    DWORD cm = WiCombat(), flags = 0;
    return cm && ReadDword(cm + 0x1fc, &flags) && (flags & 0x08000000);
}
// the right-hand instance of a weapon object in the 15 slots, its slot (-1 = not carried)
DWORD WiCarried(const char *name, int *slot) {
    *slot = -1;
    const DWORD wm = WeaponManager();
    for (int s = 0; wm && s < 15; ++s) {
        const DWORD inst = HandleInstance(wm + 0x4 + 0x10 * s);
        char nm[64];
        if (!inst || !InstanceObjectName(inst, nm, sizeof(nm)) || _stricmp(nm, name)) continue;
        *slot = s;
        return inst;
    }
    return 0;
}
// P of a projectile object (bullet layout only): damage max / min / fall-off; false = not loaded or another layout
bool WiShot(short id, bool water, float *dmg, float *dmgMin, BYTE *falloff) {
    DWORD pd = 0;
    float f[2] = {0.0f, 0.0f};
    if (id <= 0) return false;
    const DWORD pobj = LoadedObject(id);
    if (!pobj || !ReadDword(pobj + 0x5c, &pd) || !pd) return false;
    const DWORD p = pd + (water ? 0x88 : 0x1c);
    if (!ReadFloats(p + 0x18, f, 2) || !ReadByte(p + 0x20, falloff)) return false;
    if (!(f[0] >= 0.0f && f[0] < 100000.0f && f[1] >= 0.0f && f[1] <= f[0])) return false;   // text, not a bullet set
    *dmg = f[0];
    *dmgMin = f[1];
    return true;
}
bool WiReadTuning(WiLive *v) {
    const DWORD t = v->t;
    WORD proj = 0, conc = 0, rec = 0;
    float a[2] = {}, b[4] = {};
    BYTE clip = 0;
    const bool ok = WiS8(t + 4, &v->kind) && WiS8(t + 5, &v->pellets) && ReadWord(t + 6, &proj) && ReadWord(t + 8, &conc) &&
                    WiS8(t + 0xa, &v->ammoType) && ReadByte(t + 0xb, &clip) && ReadWord(t + 0x14, &rec) &&
                    ReadFloats(t + 0x18, a, 1) && ReadFloats(t + 0x20, a + 1, 1) && ReadFloats(t + 0x68, b, 4) &&
                    ReadFloats(t + 0x28, v->profile0, 4) && ReadByte(t + 0x88, &v->flags);
    if (!ok || v->pellets < 0 || v->pellets > 64) return false;
    v->proj = static_cast<short>(proj);
    v->conc = static_cast<short>(conc);
    v->rec14 = static_cast<short>(rec);
    v->clip = static_cast<signed char>(clip);
    v->range = a[0];
    v->lock = a[1];
    v->t1 = b[0];
    v->pause = b[1];
    v->t3 = b[2];
    v->rnd = b[3];
    return true;
}
void WiReadHeld(WiLive *v) {
    const DWORD p = PlayerState();
    v->w = WiExtra(v->inst);
    if (v->w) ReadWord(v->w + 0x12c, &v->magazine);
    if (p && v->ammoType >= 0 && v->ammoType <= 5 && !(v->flags & 0x80))
        ReadWord(p + 0x51c + 2 * static_cast<DWORD>(v->ammoType), &v->reserve);
    if (p) ReadFloats(p + 0x780, &v->pauseClock, 1);
}
bool WiRead(int k, WiLive *v) {
    memset(v, 0, sizeof(*v));
    const WiRef &r = kWiRef[k];
    const int id = WvIdOf(r.name);
    v->inst = WiCarried(r.name, &v->slot);
    v->carried = v->inst != 0;
    BYTE uw = 0;
    v->water = v->carried && (v->w = WiExtra(v->inst)) && ReadByte(v->w + 0x131, &uw) && uw;
    v->adren = WiAdrenaline();
    v->obj = id ? LoadedObject(id) : 0;
    WORD cls = 0, magic = 0;
    if (!v->obj || !ReadDword(v->obj + 0x5c, &v->data) || !v->data || !ReadWord(v->data + 2, &cls) ||
        !ReadWord(v->data + 4, &magic) || cls != kWiClass || magic != kWiMagic)
        return false;
    v->t = v->data + (v->water ? 0x1bc : 0xe0);
    if (!WiReadTuning(v)) return false;
    v->loaded = true;
    v->pOk = WiShot(v->proj, v->water, &v->dmg, &v->dmgMin, &v->falloff);
    BYTE cf = 0;
    float cmin = 0.0f;
    v->concOk = WiShot(v->conc, v->water, &v->concDmg, &cmin, &cf);
    if (v->carried) WiReadHeld(v);
    return true;
}
const WiCache &WiCached() {
    const DWORD now = GetTickCount();
    if (!InterlockedExchange(&g_wiDirty, 0) && g_wiCache.at && now - g_wiCache.at < 250) return g_wiCache;
    g_wiCache.at = now ? now : 1;
    for (int k = 0; k < kWiN; ++k) WiRead(k, &g_wiCache.v[k]);
    return g_wiCache;
}

// ---- formatting ----
void WiNum(char *o, size_t n, double x, int decimals, bool de) {
    Out(o, n, "%.*f", decimals, x);
    if (!de) return;
    for (char *c = o; *c; ++c)
        if (*c == '.') *c = ',';
}
void WiTicks(char *o, size_t n, float ticks, bool de) {
    char a[16], b[16];
    WiNum(a, sizeof(a), ticks, ticks == static_cast<float>(static_cast<int>(ticks)) ? 0 : 1, de);
    WiNum(b, sizeof(b), ticks / kWiTicksPerSecond, 2, de);
    Out(o, n, de ? "%s Takte = %s s" : "%s ticks = %s s", a, b);
}
void WiDistance(char *o, size_t n, float units, bool de) {
    if (units < 0.0f) { Out(o, n, "%s", de ? "keine (-1)" : "none (-1)"); return; }
    char m[16];
    WiNum(m, sizeof(m), units / kWiUnitsPerMetre, 1, de);
    Out(o, n, de ? "%.0f = etwa %s m" : "%.0f = about %s m", static_cast<double>(units), m);
}
void WiDamage(char *o, size_t n, float dmg, float dmgMin, bool falloff, const char *proj, bool de) {
    if (!proj || !proj[0]) { Out(o, n, "%s", de ? "kein Geschoss-Objekt" : "no projectile object"); return; }
    if (dmg < 0.0f) { Out(o, n, de ? "offen (%s: anderes Datenformat)" : "open (%s: other data layout)", proj); return; }
    if (falloff) Out(o, n, de ? "%.0f -> %.0f (Abfall)" : "%.0f -> %.0f (falloff)", static_cast<double>(dmg),
                     static_cast<double>(dmgMin));
    else Out(o, n, "%.0f", static_cast<double>(dmg));
}
const char *WiFlagText(BYTE f, bool de) {
    static char s[96];
    s[0] = 0;
    size_t used = 0;
    struct { BYTE bit; const char *de, *en; } const kBits[] = {
        {0x80, "unendlich", "infinite"}, {0x40, "Dauerfeuer?", "auto fire?"}, {0x20, "Akimbo", "akimbo"},
        {0x08, "Langwaffe?", "long gun?"}, {0x02, "0x02", "0x02"}};
    for (const auto &b : kBits) {
        if (!(f & b.bit)) continue;
        used += static_cast<size_t>(_snprintf_s(s + used, sizeof(s) - used, _TRUNCATE, "%s%s", used ? ", " : "",
                                                de ? b.de : b.en));
    }
    if (!used) Out(s, sizeof(s), "%s", de ? "keine" : "none");
    return s;
}

// fn(label, value) for every line of one weapon: the table (land / water) and, when loaded, the live set
template <typename F> void WiLines(int k, const WiLive &v, bool de, F fn) {
    const WiRef &r = kWiRef[k];
    const int i = v.loaded && v.water ? 1 : 0;   // the set the game uses now (table: land unless carried under water)
    char s[96], a[48], b[48];
    if (v.loaded) Out(s, sizeof(s), de ? "live%s, %s%s" : "live%s, %s%s", v.carried ? (de ? " (getragen)" : " (carried)") : "",
                      v.water ? (de ? "unter Wasser" : "under water") : (de ? "Land" : "land"),
                      v.adren ? (de ? ", Adrenalin" : ", adrenaline") : "");
    else Out(s, sizeof(s), de ? "Tabelle (%s), nicht geladen" : "table (%s), not loaded", r.source);
    fn(de ? "Quelle" : "Source", s);
    Out(s, sizeof(s), "%d / %d", r.pellets[0], r.pellets[1]);
    fn(de ? "Sch\303\274sse je Abzug (Land / Wasser)" : "Pellets per shot (land / water)", s);
    if (r.clip[i] < 0) Out(s, sizeof(s), "%s", de ? "keins (-1)" : "none (-1)");
    else if (v.carried) Out(s, sizeof(s), "%u / %d", v.magazine, r.clip[i]);
    else Out(s, sizeof(s), "%d", r.clip[i]);
    fn(de ? "Magazin" : "Clip", s);
    if (r.ammoType < 0 || (r.flags[i] & 0x80)) Out(s, sizeof(s), "%s", de ? "unendlich" : "infinite");
    else if (v.carried) Out(s, sizeof(s), de ? "%u Vorrat (Art %d)" : "%u reserve (type %d)", v.reserve, r.ammoType);
    else Out(s, sizeof(s), de ? "Art %d" : "type %d", r.ammoType);
    fn(de ? "Munition" : "Ammo", s);
    WiTicks(a, sizeof(a), r.pause[0], de);
    WiTicks(b, sizeof(b), r.pause[1], de);
    Out(s, sizeof(s), "%s / %s", a, b);
    if (v.loaded && v.pause != r.pause[i]) Out(s + strlen(s), sizeof(s) - strlen(s), de ? " (live %.1f != Tabelle)" : " (live %.1f != table)",
                                               static_cast<double>(v.pause));
    fn(de ? "Feuerpause T+0x6c (Land / Wasser)" : "Fire pause T+0x6c (land / water)", s);
    WiTicks(s, sizeof(s), r.t1[i] + r.pause[i] + r.t3[i], de);
    fn(de ? "Zeit je Schuss (vermutet)" : "Time per shot (presumed)", s);
    WiDamage(a, sizeof(a), r.dmg[0], r.dmgMin[0], false, r.proj[0], de);   // no normal projectile has P+0x20 set
    WiDamage(b, sizeof(b), r.dmg[1], r.dmgMin[1], false, r.proj[1], de);
    Out(s, sizeof(s), "%s / %s", a, b);
    if (v.pOk && v.dmg != r.dmg[i]) Out(s + strlen(s), sizeof(s) - strlen(s), de ? " (live %.0f != Tabelle)" : " (live %.0f != table)",
                                        static_cast<double>(v.dmg));
    fn(de ? "Schaden je Treffer (Land / Wasser)" : "Damage per hit (land / water)", s);
    WiDamage(s, sizeof(s), r.conc0, r.falloffMin, r.falloffMin > 0.0f, r.conc[0], de);
    fn(de ? "Schaden im Adrenalin (Land)" : "Damage in adrenaline (land)", s);
    if (r.dmg[0] >= 0.0f) Out(s, sizeof(s), "%.0f", static_cast<double>(r.dmg[0]) * r.pellets[0]);
    else Out(s, sizeof(s), "%s", "-");
    fn(de ? "Schaden je Abzug (Land)" : "Damage per trigger (land)", s);
    WiDistance(a, sizeof(a), r.range[0], de);
    WiDistance(b, sizeof(b), r.range[1], de);
    Out(s, sizeof(s), "%s / %s", a, b);
    fn(de ? "Schussweite T+0x18" : "Range T+0x18", s);
    WiDistance(a, sizeof(a), r.lock[0], de);
    WiDistance(b, sizeof(b), r.lock[1], de);
    Out(s, sizeof(s), "%s / %s", a, b);
    fn(de ? "Ziel-Reichweite T+0x20" : "Lock-on range T+0x20", s);
    Out(s, sizeof(s), "%s (0x%02x)", WiFlagText(r.flags[0], de), r.flags[0]);
    fn(de ? "Eigenschaften T+0x88" : "Flags T+0x88", s);
    Out(s, sizeof(s), "%s / %s", r.proj[0][0] ? r.proj[0] : "-", r.conc[0][0] ? r.conc[0] : "-");
    fn(de ? "Geschoss normal / Adrenalin" : "Projectile normal / adrenaline", s);
    WiNum(a, sizeof(a), kWiReloadTicks / kWiTicksPerSecond, 2, de);
    Out(s, sizeof(s), de ? "h\303\266chstens %s s, alle Waffen (vermutet)" : "at most %s s, every weapon (presumed)", a);
    fn(de ? "Nachladen" : "Reload", s);
    if (!_stricmp(r.name, "wp_dlc_gold_shotgun"))
        fn(de ? "vs. Schrotflinte" : "vs. shotgun", de ? "Schaden 65 statt 50 je Kugel, Pause 2,0 statt 1,0 s, Ziel 1000 statt 2000"
                                                        : "damage 65 instead of 50 per pellet, pause 2.0 instead of 1.0 s, lock 1000 instead of 2000");
}
void WiRawLog(const char *what, const char *name, DWORD at, DWORD bytes) {
    for (DWORD off = 0; off < bytes; off += 0x20) {
        char line[128] = "";
        size_t used = 0;
        for (DWORD k = off; k < off + 0x20 && k < bytes; k += 4) {
            DWORD w = 0;
            const bool ok = ReadDword(at + k, &w);
            used += static_cast<size_t>(_snprintf_s(line + used, sizeof(line) - used, _TRUNCATE, ok ? " %08lx" : " ????????", w));
        }
        Log(1, "weapon.info %s: %s+0x%02lx (0x%08lx):%s", name, what, off, at + off, line);
    }
}
void WiLog(int k, const WiLive &v, bool raw) {
    const WiRef &r = kWiRef[k];
    Log(1, "weapon.info %s: object 0x%08lx, data 0x%08lx, set T 0x%08lx (%s), slot %d, adrenaline %d", r.name, v.obj, v.data,
        v.t, v.water ? "water" : "land", v.slot, v.adren ? 1 : 0);
    WiLines(k, v, false, [&](const char *label, const char *value) { Log(1, "weapon.info %s: %s = %s", r.name, label, value); });
    if (!raw || !v.loaded) return;
    WiRawLog("T", r.name, v.data + 0xe0, 0xdc);
    WiRawLog("T2", r.name, v.data + 0x1bc, 0xdc);
    for (int s = 0; s < 2; ++s) {                // the projectile's own data words (also the non-bullet layouts)
        const DWORD pobj = LoadedObject(WvIdOf(r.proj[s]));
        DWORD pd = 0;
        if (pobj && ReadDword(pobj + 0x5c, &pd) && pd) WiRawLog(s ? "Pdata(water proj)" : "Pdata", r.name, pd, 0x100);
    }
}
int WiFind(const char *name) {
    for (int k = 0; k < kWiN; ++k)
        if (!_stricmp(kWiRef[k].name, name)) return k;
    return -1;
}
int WiHeld() {                                // the weapon in the selected slot WM+0x138, -1 = none / not listed
    const DWORD wm = WeaponManager();
    DWORD slot = 0;
    if (!wm || !ReadDword(wm + 0x138, &slot) || slot > 14) return -1;
    char nm[64];
    const DWORD inst = HandleInstance(wm + 0x4 + 0x10 * slot);
    return inst && InstanceObjectName(inst, nm, sizeof(nm)) ? WiFind(nm) : -1;
}

// ---- items ----
// weapon.info [<name>|held] [raw]
bool RunWeaponInfo(const char *arg, char *o, size_t n) {
    char name[64] = "", mode[8] = "";
    if (arg && *arg) sscanf_s(arg, "%63s %7s", name, static_cast<unsigned>(sizeof(name)), mode, static_cast<unsigned>(sizeof(mode)));
    if (!_stricmp(name, "raw")) { name[0] = 0; strncpy_s(mode, sizeof(mode), "raw", _TRUNCATE); }
    const bool raw = !_stricmp(mode, "raw");
    const int k = !name[0] || !_stricmp(name, "held") ? WiHeld() : WiFind(name);
    if (k < 0) { Out(o, n, "weapon.info: '%s' is none of the %d weapons (or nothing held)", name[0] ? name : "held", kWiN); return false; }
    WiLive v;
    WiRead(k, &v);
    WiLog(k, v, raw);
    Out(o, n, "weapon.info %s: %s, the lines in TruMenu.log%s", kWiRef[k].name, v.loaded ? "live" : "table only",
        raw ? " (raw words)" : "");
    return true;
}
void ValWeaponInfo(char *o, size_t n) {
    const int k = WiHeld();
    Out(o, n, "%s", k < 0 ? "-" : kWiRef[k].name);
}
bool WiInfoOnGive(const char *arg, char *o, size_t n) {
    InterlockedExchange(&g_wiInfoOnGive, BoolArg(arg, g_wiInfoOnGive != 0) ? 1 : 0);
    IniKeepInt("Weapons", "InfoOnGive", g_wiInfoOnGive);
    Out(o, n, "[Weapons] InfoOnGive=%ld", g_wiInfoOnGive);
    return true;
}
void ValInfoOnGive(char *o, size_t n) { Out(o, n, "%ld", g_wiInfoOnGive); }
void WiReadOptions(const char *ini) { InterlockedExchange(&g_wiInfoOnGive, OptInt(ini, "Weapons", "InfoOnGive") ? 1 : 0); }
void WiWeaponNote(const char *name, bool given) {   // game thread, after weapon.give / weapon.take
    InterlockedExchange(&g_wiDirty, 1);
    if (!given || !g_wiInfoOnGive || WiFind(name) < 0) return;
    char o[160];
    char arg[80];
    Out(arg, sizeof(arg), "%s", name);
    RunWeaponInfo(arg, o, sizeof(o));
}
// state column of a row "weapon.info <name>|<line>" (core addition rowState); label = the line's label
bool WiRowState(const char *id, const char *arg, char *o, size_t n) {
    if (_stricmp(id, "weapon.info") || !arg) return false;
    char name[64];
    const char *bar = strchr(arg, '|');
    if (!bar || bar - arg >= static_cast<ptrdiff_t>(sizeof(name))) return false;
    memcpy(name, arg, static_cast<size_t>(bar - arg));
    name[bar - arg] = 0;
    const int k = WiFind(name);
    if (k < 0) return false;
    const int line = atoi(bar + 1);
    int at = 0;
    bool hit = false;
    WiLines(k, WiCached().v[k], g_qbLang == 0, [&](const char *, const char *value) {
        if (at++ != line || hit) return;
        Out(o, n, "%s", value);
        hit = true;
    });
    return hit;
}
void WiState(char *o, size_t n) {
    int loaded = 0;
    for (int k = 0; k < kWiN; ++k) loaded += WiCached().v[k].loaded ? 1 : 0;
    Out(o, n, "Info: %d weapons in the table, %d loaded now, InfoOnGive=%ld", kWiN, loaded, g_wiInfoOnGive);
}

// ---- tables ----
const OptDef kWiOpts[] = {   TRUMENU_MODULE_TABLE(Weapons, OPTS)
    {"Weapons", "InfoOnGive", "1", "WV-A draft (weapon.infoongive): 1 = after weapon.give the values of the given weapon "
                                   "into the log (weapon.info <name>)"},
};
const Item kWiItems[] = {   TRUMENU_MODULE_TABLE(Weapons, ITEMS)
    {"weapon.info", "action", "WV-A [<name>|held] [raw]: every value of one weapon (table + live) into the log; raw = words "
                              "of T, T2 and the projectile data", true, ValWeaponInfo, RunWeaponInfo},
    {"weapon.infoongive", "bool", "[Weapons] InfoOnGive: log weapon.info after each weapon.give", false, ValInfoOnGive,
     WiInfoOnGive},
};
// one group per weapon (kQfSub, closed by default), its lines as kQbInfo rows "weapon.info <name>|<line index>";
// WI_LINES = the lines of WiLines (the golden shotgun has one more)
#define WI_ROW(de, en, name, line) {de, en, "weapon.info", name "|" #line, kQbInfo, -1, kQcNone, 0, kQbWhite, 0}
#define WI_LINES(de, en, name)                                                                                          \
    {de, en, "-", "wi_" name, kQbGroup, -1, kQcNone, 0, kQbWhite, kQfSub},                                              \
    WI_ROW("Quelle", "Source", name, 0), WI_ROW("Sch\303\274sse je Abzug", "Pellets per shot", name, 1),              \
    WI_ROW("Magazin", "Clip", name, 2), WI_ROW("Munition", "Ammo", name, 3),                                          \
    WI_ROW("Feuerpause", "Fire pause", name, 4), WI_ROW("Zeit je Schuss", "Time per shot", name, 5),                  \
    WI_ROW("Schaden je Treffer", "Damage per hit", name, 6), WI_ROW("Schaden Adrenalin", "Damage adrenaline", name, 7), \
    WI_ROW("Schaden je Abzug", "Damage per trigger", name, 8), WI_ROW("Schussweite", "Range", name, 9),               \
    WI_ROW("Ziel-Reichweite", "Lock-on range", name, 10), WI_ROW("Eigenschaften", "Flags", name, 11),                 \
    WI_ROW("Geschoss", "Projectile", name, 12), WI_ROW("Nachladen", "Reload", name, 13),                              \
    {"Werte ins Log", "Values into the log", "weapon.info", name " raw", kQbAction, -1, kQcNone, 0, kQbWhite, 0}
const QbRow kWiRows[] = {   TRUMENU_MODULE_TABLE(Weapons, ROWS)
    {"Waffenwerte (Tabelle + live, nur lesen)", "Weapon values (table + live, read only)", "-", "wi_all", kQbGroup, -1,
     kQcNone, 0, kQbWhite, 0},
    {"Gehaltene Waffe ins Log", "Held weapon into the log", "weapon.info", "held", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    WI_LINES("Pistolen", "Pistols", "wp_handgun"),
    WI_LINES("DLC-Pistolen (DLC 2)", "DLC pistols (DLC 2)", "wp_dlc_handgun"),
    WI_LINES("Schrotflinte", "Shotgun", "wp_shotgun"),
    WI_LINES("Goldene Schrotflinte", "Golden shotgun", "wp_dlc_gold_shotgun"),
    WI_ROW("vs. Schrotflinte", "vs. shotgun", "wp_dlc_gold_shotgun", 14),
    WI_LINES("Uzis", "Uzis", "wp_uzi"),
    WI_LINES("Sturmgewehr", "Assault rifle", "wp_assault_rifle"),
    WI_LINES("AK-Gewehr", "AK rifle", "wp_akrifle"),
    WI_LINES("Bet\303\244ubungsgewehr", "Tranquilliser", "wp_tranq"),
    WI_LINES("Harpune", "Speargun", "wp_speargun"),
    WI_LINES("Thors Hammer", "Thor's hammer", "wp_thorhammer"),
    WI_LINES("Natla-Feuerball", "Natla fireball", "wp_natla_fireball"),
    WI_LINES("Natla-Feuerball (Adrenalin)", "Natla fireball (adrenaline)", "wp_natla_fireball_adren"),
    {"Werte nach Waffe geben ins Log", "Values into the log after a give", "weapon.infoongive", "", kQbBool, -1, kQcNone,
     0, kQbWhite, 0},
    {"  Tabelle = Xbox-Daten (Pistolen / Schrotflinte = PC gepr\303\274ft); Zeit je Schuss und Nachladen vermutet",
     "  table = Xbox data (pistols / shotgun checked on the PC); time per shot and reload presumed", "-", "", kQbNote, -1,
     kQcNone, 0, kQbWhite, 0},
};
#undef WI_LINES
#undef WI_ROW
const QbHelp kWiHelp[] = {   TRUMENU_MODULE_TABLE(Weapons, HELP)
    {"weapon.info", "*", "Werte aus der Tabelle, live wenn die Waffe geladen ist (nur lesen)|Values from the table, live "
                         "when the weapon is loaded (read only)"},
    {"weapon.infoongive", "", "Nach dem Geben die Werte ins Log|After a give the values into the log"},
};
const TmSub kWiSubs[] = {
    {"Info", "Waffenwerte (nachschlagen, live)", "Weapon values (look up, live)"},
};
bool WiItemWhy(const char *, char *, size_t) { return false; }   // the table needs nothing; live rows say "nicht geladen"

}  // namespace

const TmModule kWeaponsModule = {
    "Weapons", "Waffen", "Weapons",
    kWiSubs, static_cast<int>(_countof(kWiSubs)),
    kWiOpts, static_cast<int>(_countof(kWiOpts)),
    kWiItems, static_cast<int>(_countof(kWiItems)),
    kWiRows, static_cast<int>(_countof(kWiRows)),
    kWiHelp, static_cast<int>(_countof(kWiHelp)),
    WiReadOptions, nullptr, nullptr, nullptr, WiWeaponNote, WiItemWhy, WiState,
    // core addition: rowState = WiRowState
};
TmRegistrar g_weaponsRegistrar(kWeaponsModule);

}  // namespace trumenu
