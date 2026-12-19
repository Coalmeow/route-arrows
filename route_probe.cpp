// Route Arrows (RouteArrows.asi): a ViceHook plugin that keeps the game's own race chevrons lying on the road along the
// GPS route ahead as you drive, with dimmer ones where a later part of the route passes nearby, and logs what they do.
// For one game build only (GTA VI Xbox Series 1794606036). Its own script (solo.inc) ticks it every frame and draws its
// menu, whose tabs hold each kind of route's settings, kept in RouteArrows.ini. All game work happens in the tick, but
// for hiding arrows that are still out when the plugin is freed (DllMain) and taking them away when the guard stops it
// after faults: the rows' setters only store a value or mark what the tick has to do.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "nativecaller.h"  // ViceHook SDK: vh::invoke, nativeExists, getGameBase, getGameVersion
#include "probe_core.h"
#include "solo_core.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <utility>
#include <vector>

#if defined(__clang__)
#define PRINTF_LIKE(f, a) __attribute__((format(printf, f, a)))
#else
#define PRINTF_LIKE(f, a)
#endif

namespace {

// ---- this game build ------------------------------------------------------------------------------------------------
constexpr uint32_t kBuild = 1794606036u;
constexpr char kVersion[] = "0.9.1";  // the menu's and the log banner's
constexpr uintptr_t kGpsPtrRva = 0x7BC7E88, kGpsManagerRva = 0x7457D40;
// Slot array pointer in the GPS manager; point count and points (x, y, z, w floats) in a slot; the byte that says how
// the game plans the slot's route: kGpsThroughPoints, through a list of points, is a race's (its checkpoints).
constexpr uintptr_t kGpsSlots = 0x30, kGpsCount = 0x10, kGpsPoints = 0xA0, kGpsKind = 0x2F990;
constexpr int32_t kGpsMaxCount = 2559;
constexpr uint8_t kGpsThroughPoints = 3;
// The slots lie one after another, kGpsSlotSize apart, and the game finds slot k by its place alone: the dword a slot
// begins with is not its number (0x43000001 in slot 1). Slot 0 holds the route to the player's waypoint, slot 1 the
// route to a mission's objective (the game's blip route); in a race slot 1 holds its whole course and slot 2 the way to
// its next checkpoint (probe::routeSlot). The manager holds how many slots there are in the word after the array's
// pointer: 4, read from the running game on 2026-12-15.
constexpr uintptr_t kGpsSlotCount = 0x38, kGpsSlotSize = 0x2FB90;
constexpr int kGpsSlotsMost = 8;  // a count beyond this is not believed

// One table, so the ids the guard checks with nativeExists are exactly the ids called.
enum Nat { N_PLAYER_PED, N_IN_VEHICLE, N_VEHICLE_USING, N_COORDS, N_FRAME_TIME, N_GROUND, N_COUNT };
struct NativeId { uint64_t id; const char* name; };
const NativeId kNatives[N_COUNT] = {
    {0x6471F11FF69D8A77ull, "PLAYER_PED_ID"},
    {0xE2DA35F466854298ull, "IS_PED_IN_ANY_VEHICLE"},
    {0xE5D157829F6B52FEull, "GET_VEHICLE_PED_IS_USING"},
    {0x6C660BB25792A0F9ull, "GET_ENTITY_COORDS"},
    {0xEB31C3C7A18DFDD6ull, "GET_FRAME_TIME"},
    {0x9CE61954D5D63565ull, "GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD"},
};
uint64_t nid(Nat n) { return kNatives[n].id; }

// The two that give a car's size, for carNose. They stay out of the guard's table: without them the arrows still run,
// and take the car's front as kNoseDefault.
enum SizeNat { S_ENTITY_MODEL, S_MODEL_BOX, S_COUNT };
const NativeId kSizeNatives[S_COUNT] = {
    {0x6DEF2C9A2589560Cull, "GET_ENTITY_MODEL"},
    {0x2FAB58182347222Aull, "GET_MODEL_DIMENSIONS"},
};

// ---- state ------------------------------------------------------------------------------------------------------------
HMODULE g_module = nullptr;
FILE* g_log = nullptr;
double g_qpcToSec = 0;
uintptr_t g_base = 0;
double g_prevTick = 0, g_tickInterval = 0;  // when the last tick began, and the interval since the one before it

int g_guard = 0;  // 0 not run yet, 1 passed, -1 failed
char g_blockReason[48];
// The game holds our chevron kind in its table of kinds: seen once per run of the plugin, after the guards. Until then
// nothing of the route arrows starts. At a cold start of the game the plugin may tick before the game has loaded its
// icon kinds, and arrows started then would keep the race's pink for the whole run.
bool g_iconsSeen = false;
double g_guardAt = 0;  // when the guards passed

// The Lane Changes and Pulse rows' choices, the kinds of route and one kind's values (Settings) are in solo_core.h,
// where the menu's rows and tabs are built from them too.
using solo::LaneChoice, solo::kLaneNudge, solo::kLaneRoute, solo::kLaneCalm, solo::kLaneChoices, solo::kLaneLabels;
using solo::PulseChoice, solo::kPulseOff, solo::kPulseMatch, solo::kPulseConstant, solo::kPulseChoices;
using solo::kPulseLabels;
using solo::kRouteWaypoint, solo::kRouteMission, solo::kRouteRace, solo::kRouteKinds;
using solo::Settings;
// Each kind of route's values, by RouteKind, written only through the rows' setters.
Settings g_sets[kRouteKinds];
// The kind of the route the arrows follow (readArrowRoute): its values are the ones in effect, which everything the
// arrows do reads. It is the waypoint's at each start of the arrows and changes only at a tick that follows a route,
// so a moment without one keeps the values. The minimap shows the waypoint's route in Route's colour, and a mission's
// and a race's in Race pink's: the Colour row's defaults.
int g_routeKind = kRouteWaypoint;
const Settings& inEffect() { return g_sets[g_routeKind]; }
// How far ahead the arrows reach now: the Distance row's, or as far as the game's chevrons go at the Spacing row's.
int reachNow() { return probe::arrowReach(inEffect().reach, inEffect().spacing); }
bool g_colourDirty = false;             // the colour in effect changed while the arrows are on: for the tick
bool g_layAgain = false;                // the spacing or size in effect changed while the arrows are on: for the tick
bool g_poseAgain = false;               // the tilt in effect changed while the arrows are on: for the tick
bool g_opacityDirty = false;            // the opacity in effect changed while the arrows are on: for the tick
bool g_rowsTouched = false;             // a row's setter ran: the tick starts the watch for standing still anew
const char* g_arrowsRefused = nullptr;  // why they could not start: tried again when a Show Arrows row is switched

// Route arrows: the game's own chevrons (icons.inc) laid along the GPS route ahead and taken away as the car passes
// them, and dimmer ones, the hints, on a later part of the route that passes near the car. What to do is
// probe::stepArrows' and probe::stepNear's decision; the tick reads the game and carries it out.
bool g_arrowsOn = false;
probe::ArrowRun g_run;             // the arrows on the route and those fading out; prop: an index into g_chevrons
probe::RouteLine g_line;           // the route as this tick read it; its buffers are kept
probe::RouteLine g_lineKept;       // the route as read with what probe::keepBehind kept of the one before
probe::RouteLine g_lineKeptWas;    // ...and the last tick's, which the tick's is made from
probe::RouteLine g_lineEased;      // g_lineKept with its lane steps eased (probe::easeSteps)
probe::RouteLine g_lineAhead;      // the line the arrows lie on: g_lineEased smoothed (probe::lineAhead)
probe::RouteLine g_nudgeLine;      // ...or, with Nudge Me Over and a nudge, that bent towards the car (probe::nudgeLine)
probe::NudgeWatch g_nudge;         // Nudge Me Over's watch (probe::nudgeStep)
bool g_nudged = false;             // there was a nudge in the last tick
bool g_nudgeSaid = false;          // a nudge was logged as begun, and has not ended
double g_nudgeSince = 0;           // ...when,
double g_nudgeMost = 0;            // ...and the most it has been aside since, metres
constexpr double kNudgeSay = 0.5;  // metres: a nudge is logged once it is this far aside
int g_aimsLeft = 0;                // slides that may still be aimed in this tick (probe::kAimMax), the arrows' and the hints'
std::vector<probe::V3> g_smoothWork;  // probe::smoothLine's work, for the line ahead and the hints' stretch in turn
constexpr double kStepSay = 2.0;   // seconds: a lane step is logged no sooner than this after the last one
constexpr double kStepAnother = 5.0;  // metres: the nearest lane step lying this much further ahead is another one
double g_stepAhead = -1;           // how far ahead the nearest lane step lay when last looked at; negative: none
double g_stepSaid = -kStepSay;     // when a lane step was last logged
const probe::RouteLine kNoLine{};  // no line and no stretch: what both runs are stepped with while the arrows are not wanted
probe::ArrowRun g_near;            // the hints on their stretch and those fading out; prop: an index into g_chevrons
probe::RouteLine g_nearLine;       // the stretch of the route for the hints, as the last look found it; its buffers are kept
probe::RouteLine g_nearWas;        // at a look, the stretch the look before found, which the new one is held against
probe::RouteLine g_nearSmooth;     // g_nearLine smoothed as a part of the whole route: what the hints lie on
std::vector<probe::V3> g_wholeRoute;  // the whole route as the last look read it; reserved for kGpsMaxCount at a start
probe::RouteLine g_wholeLine;      // ...as a line, for smoothing the stretch
double g_nearLookAt = 0;           // when the next look along the whole route is due
double g_nearAhead = 0;            // how far further along the route than the car the stretch's nearest point lay then
int g_nearOut = 0;                 // hints on the road after the last tick, those fading out included
double g_nearSeenAt = 0, g_nearGoneAt = 0;  // when hints were last said to have appeared, and to have gone
constexpr double kNearSayEvery = 5.0;       // seconds: each of those two lines is logged at most this often
double g_groundAgainAt = 0;        // when the next turn of probing again under chevrons laid with no ground found is due
double g_slotsLookAt = 0;          // when logRouteSlots looks next,
int g_slotsSaid = -1;              // ...and the slots its last line said hold a route, a bit each; -1: none said since the start
probe::SlotChoice g_slotChoice;    // which of the game's routes the arrows follow (probe::routeSlot):
uint64_t g_routeAt = 0;            // ...the slot the last tick that read the route followed, 0 when it found none to follow,
int g_slotSaid = 0;                // ...and the one the log last said they follow (0 at a start, which says nothing)
int g_groundAgainAfter = -1;       // the record the last turn probed last: the next turn starts after it
// For the state row: no route in the last tick that read one (a route that then appears is a new one); a place went
// unfilled.
bool g_arrowsWaiting = false, g_arrowsShort = false;
probe::V3 g_routeEnd{};            // the route's last point as the last tick that read the route found it,
bool g_routeEndKnown = false;      // ...unless there was no route then, or that point made no sense
probe::Idle g_idle;                // the watch for standing still, over what the arrows follow
const char* const kOnFoot = "on foot";  // why the arrows are not wanted, as the log and the State row say it
const char* const kStopped = "stopped";
const char* g_notWanted = nullptr;  // why the arrows are not wanted after the last tick (kOnFoot, kStopped), or null
int g_arrowsOff = 0;  // arrows further than kSlideFrom from their place after the last tick: the route moving is logged once
int g_reachSaid = 0;  // the reach the log last gave: a change of it is logged once
int g_pulseSaid = 0;  // the Pulse row's choice as the log last gave it: a change of it is logged once
probe::Wave g_wave;                // the wave's clock since they were switched on
int g_arrowSerial = 0;             // arrows laid since then: serial % kPulseWave is an arrow's place in the wave
// The preset the chevron kind holds for this run of the arrows (colours, no kick): an index into probe::kIconPresets, or
// -1 while it holds the game's own (the race's pink, with the kick).
int g_kindHolds = -1;
// What slot k's route is, the slot's kind byte `kind`: the waypoint's (slot 0), a race's (planned through points), a
// mission's (slot 1, the game's blip route), else one counted as the waypoint's.
int routeKindOf(int k, uint8_t kind) {
    return k == 0 ? kRouteWaypoint : kind == kGpsThroughPoints ? kRouteRace : k == 1 ? kRouteMission : kRouteWaypoint;
}
// The car's front, how far ahead of its origin it is, for the entity the arrows follow (g_noseOf): asked of the game
// once each time that entity changes. g_noseIn brackets the two calls; g_noseBroken: one died, and the game is not
// asked again in this run of the plugin.
float g_nose = probe::kNoseDefault;
Entity g_noseOf{};
bool g_noseIn = false, g_noseBroken = false;
// The log's evidence, each once per start: the first chevron laid, its colours as the game holds them a little later
// (when, which slot and where), the first strength below 1 sent, the first time the game had no chevron to spare,
// where the game draws a chevron of the first slide a little later: the farthest arrow moved in the first tick that
// moves any (that tick's time, its record in g_chevrons, -1 once it is taken away, its slot and where it was before
// that move), the first chevron set down on ground found after it was laid, the first slide of an arrow from further
// than kSlideFrom, aimed onto ground found, that arrived (its record, -1 while none is followed, and its height and the
// ground found when it was first aimed), the first arrow laid beside the route, the first chevron laid on a ground
// borrowed from one arrow or more, the first tick the route passes over or under the car, and the first arrow whose
// place on the route lies on another level.
struct ArrowEvidence {
    bool laid, coloursRead, strengthRead, noRoom, moved, moveRead, setDown, arrived, beside, borrowed;
    bool stacked, otherLevel;
    double coloursAt, movedAt;
    int slot, moveRecord, moveSlot, aimRecord;
    float at[3], moveFrom[3], aimFrom;
    probe::Ground aimGround;
};
ArrowEvidence g_evidence{};
// The arrows' own work, per summary line and since they started. points, noGround, noSlope, beside, the borrowed
// heights', stacked and steps are kept per summary line only.
struct ArrowCount {
    double since, worst, sum;  // seconds
    int ticks, placed, hidden, points;  // points: the most route points read in one tick
    int slides, gaveUp;                 // times the route moved under the arrows (the line logged); arrows given up
    int noGround;                       // arrows placed where the ground probe found no road
    int beside;                         // arrows laid beside the route, in line with the last one, which waited off its
                                        // place
    int noSlope;                        // ground probes that found the road, but no normal of it to believe
    int setDown;                        // chevrons, arrows' and hints', laid so and set down on the road found later,
    int borrowedDown;                   // ...those of them that lay on a borrowed ground,
    double borrowedOff, borrowedOffMost;  // ...and the sum and the most of how far its height was from the road's
    int aimed;                          // slides aimed, arrows' and hints': the ground probed where each ends
    int nudges;                         // nudges logged as begun (Nudge Me Over)
    int hintsPlaced, hintsHidden;
    int stacked;                        // ticks the route passed over or under the car
    int steps;                          // the most lane steps eased in the line ahead in one tick
};
ArrowCount g_arrowWindow{}, g_arrowTotal{};

// ---- log, clock -----------------------------------------------------------------------------------------------------
void isoUtc(const SYSTEMTIME& t, char* out, size_t cap) {
    snprintf(out, cap, "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ", unsigned(t.wYear), unsigned(t.wMonth), unsigned(t.wDay),
             unsigned(t.wHour), unsigned(t.wMinute), unsigned(t.wSecond), unsigned(t.wMilliseconds));
}

PRINTF_LIKE(1, 2) void plog(const char* fmt, ...) {
    if (!g_log) return;
    char text[1024], stamp[32];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    SYSTEMTIME t;
    GetSystemTime(&t);
    isoUtc(t, stamp, sizeof stamp);
    fprintf(g_log, "%s %s\n", stamp, text);
    fflush(g_log);
}

FILE* openLogIn(const wchar_t* dir) {
    wchar_t path[1024];
    if (swprintf(path, 1024, L"%lsRouteArrows.log", dir) < 0) return nullptr;
    return _wfopen(path, L"a");
}

// The folder of RouteArrows.asi, with its closing backslash, into dir (cap characters): false when it cannot be found.
// Under ViceHook's plugin reload the plugin runs from a copy, but GetModuleFileNameW still gives its path in the mods
// folder.
bool asiFolder(wchar_t* dir, DWORD cap) {
    const DWORD n = GetModuleFileNameW(g_module, dir, cap);
    if (n == 0 || n >= cap) return false;
    wchar_t* slash = wcsrchr(dir, L'\\');
    if (!slash) return false;
    slash[1] = 0;
    return true;
}

double nowSec() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return double(t.QuadPart) * g_qpcToSec;
}

// ---- game memory: every read goes through readMem; the only writes: the chevron kind and our chevrons ----------------
// The chevron kind is the route arrows': its colour names and kicks, written by icons.inc's writeGameDword. A chevron
// of ours is moved by writing its slot's transform, and hidden at an unload by writing its strength, in icons.inc's
// iconWrite. A read is a plain copy, so nothing leaves the process (under Wine, ReadProcessMemory is a round trip to
// the wineserver). Before it the system is asked about the pages (pageQuery) only where no region found readable is
// kept: each region is asked for once and kept across ticks (probe::Regions, up to probe::kRegionsKept of them), so a
// tick in the steady state asks nothing. On Windows the question is a system call that takes the address space's lock.
// A read across two readable regions asks for both and passes. The regions kept are dropped, all of them, after any
// fault the guard (solo.inc) catches, at the stop after faults, at the unload and at a fresh start. A game thread may
// free a page after its region was kept: a read of it then faults, and the guard catches the fault and counts it, as it
// would one between a question and the copy.
probe::Regions g_regions;
struct PageAsks { int n; double sum, worst; };   // page queries: how many, their seconds in all, the slowest
PageAsks g_asksWindow{}, g_asksTotal{};          // per summary line; since the plugin started
// Once per start the log says what the queries took so far: kAsksSayAfter seconds after a tick's reads first asked.
constexpr double kAsksSayAfter = 5.0;
double g_asksFrom = -1;                          // when a tick's reads first asked; negative: not yet
bool g_asksSaid = false;                         // the log said it

// Every page query of the plugin, timed and counted: VirtualQuery, true when it filled *mbi.
bool pageQuery(uintptr_t at, MEMORY_BASIC_INFORMATION* mbi) {
    const double t0 = nowSec();
    const bool filled = VirtualQuery(reinterpret_cast<LPCVOID>(at), mbi, sizeof *mbi) == sizeof *mbi;
    const double took = nowSec() - t0;
    for (PageAsks* a : {&g_asksWindow, &g_asksTotal}) {
        ++a->n;
        a->sum += took;
        a->worst = std::max(a->worst, took);
    }
    return filled;
}

// The region holding `at` can be read (committed, no guard page, one of the readable protections): its bounds into
// [*lo, *hi). readMem's question, for probe::regionCover.
bool readablePage(uintptr_t at, uintptr_t* lo, uintptr_t* hi) {
    MEMORY_BASIC_INFORMATION mbi = {};
    if (!pageQuery(at, &mbi)) return false;
    const DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                           PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & PAGE_GUARD) || !(mbi.Protect & readable)) return false;
    *lo = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
    *hi = *lo + mbi.RegionSize;
    return true;
}

bool readMem(uintptr_t addr, void* out, size_t n) {
    if (!addr || addr + n < addr) return false;
    if (!probe::regionHolds(g_regions, addr, n) && !probe::regionCover(g_regions, addr, n, readablePage)) return false;
    std::memcpy(out, reinterpret_cast<const void*>(addr), n);
    return true;
}
template <class T> bool readVal(uintptr_t addr, T* out) { return readMem(addr, out, sizeof(T)); }

// ---- natives ----------------------------------------------------------------------------------------------------------
float frameTime() { return vh::invoke<float>(nid(N_FRAME_TIME)); }
Entity playerPed() { return vh::invoke<Entity>(nid(N_PLAYER_PED)); }
Vector3 coords(const Entity& e) { return vh::invoke<Vector3>(nid(N_COORDS), e, BOOL(FALSE)); }

Entity mover(const Entity& ped) {
    if (vh::invoke<BOOL>(nid(N_IN_VEHICLE), ped, BOOL(FALSE), BOOL(FALSE), BOOL(FALSE))) {
        const Entity v = vh::invoke<Entity>(nid(N_VEHICLE_USING), ped, BOOL(FALSE));
        if (v.valid()) return v;
    }
    return ped;
}

// As Kerosene's groundZ, but from the given height: the native finds the ground below the point it is handed, and the
// ground's normal there (n: as the game gave it, read as three floats side by side). The normal's buffer has room for
// a vector written with each float in eight bytes, should the game write it so.
bool groundAt(float x, float y, float fromZ, float* z, probe::V3* n) {
    alignas(16) float found[4] = {};
    alignas(16) float normal[8] = {};
    if (!vh::invoke<BOOL>(nid(N_GROUND), Vector3{x, y, fromZ, 0.f}, reinterpret_cast<Any>(found), reinterpret_cast<Any>(normal)))
        return false;
    *z = found[0];
    *n = {normal[0], normal[1], normal[2]};
    return std::isfinite(*z);
}

// ---- guards -------------------------------------------------------------------------------------------------------------
// The game build is ViceHook's.
void runGuards() {
    const uint32_t gameBuild = getGameVersion();
    g_base = reinterpret_cast<uintptr_t>(getGameBase());
    const char* why = nullptr;
    if (gameBuild != kBuild) why = "wrong game build";
    else if (!g_base) why = "game base not found";

    char missing[640] = "";
    for (size_t i = 0, at = 0; i < N_COUNT; ++i) {
        if (nativeExists(kNatives[i].id) || at >= sizeof missing) continue;
        const int w = snprintf(missing + at, sizeof missing - at, "%s%s", at ? ", " : "", kNatives[i].name);
        at += w > 0 ? size_t(w) : 0;
    }
    if (!why && missing[0]) why = "native missing";

    g_guard = why ? -1 : 1;
    snprintf(g_blockReason, sizeof g_blockReason, "%s", why ? why : "");
    char banner[128];
    snprintf(banner, sizeof banner, "Route Arrows %s: guards %s%s", kVersion, why ? "failed: " : "passed", why ? why : "");
    plog("%s", banner);
    logLine(banner);

    plog("game build %u from ViceHook (need %u); game base 0x%llX", gameBuild, kBuild, (unsigned long long)g_base);
    if (missing[0]) plog("natives: %s", missing);
    else plog("natives: all %d present", int(N_COUNT));
}

// ---- the GPS route ------------------------------------------------------------------------------------------------------
bool saneGps(const float* q) { return std::fabs(q[0]) < 1e5f && std::fabs(q[1]) < 1e5f && std::fabs(q[2]) < 1e4f; }  // false for NaN too

// The game's route slots: where the first lies and how many there are. False, and not logged (the route arrows look
// every tick, and there may be no route system yet), when the manager check fails or either can't be read or makes no
// sense.
bool gpsSlots(uint64_t* first, int* slots) {
    uint64_t manager = 0;
    uint16_t n = 0;
    if (!readVal(g_base + kGpsPtrRva, &manager) || manager != g_base + kGpsManagerRva) return false;
    if (!readVal(manager + kGpsSlots, first) || !*first || !readVal(manager + kGpsSlotCount, &n) || n < 1 || n > kGpsSlotsMost) return false;
    *slots = n;
    return true;
}

// A slot's route as the choice of route needs it: the slot, its point count (0 when it holds no route: fewer than two
// points, a count that makes no sense, or a first point that makes none or can't be read), its first point and how the
// game plans it. Count and first point come in one read.
struct SlotLook {
    uint64_t at = 0;
    int32_t count = 0;
    probe::V3 first{};
    uint8_t kind = 0;
};
SlotLook lookSlot(uint64_t first, int k) {
    SlotLook l;
    l.at = first + uint64_t(k) * kGpsSlotSize;
    uint8_t head[kGpsPoints + 16 - kGpsCount];
    int32_t count = 0;
    float p[4];
    if (!readMem(l.at + kGpsCount, head, sizeof head)) return l;
    std::memcpy(&count, head, sizeof count);
    std::memcpy(p, head + (kGpsPoints - kGpsCount), sizeof p);
    if (count < 2 || count > kGpsMaxCount || !saneGps(p) || !readVal(l.at + kGpsKind, &l.kind)) return l;
    l.count = count;
    l.first = {p[0], p[1], p[2]};
    return l;
}

#include "icons.inc"  // the game's own icons: the chevrons the route arrows are made of

// ---- route arrows -------------------------------------------------------------------------------------------------------
constexpr double kSlotsLookEvery = 1.0;   // seconds between two looks at which of the game's route slots hold a route
constexpr double kColourLookAfter = 0.5;  // seconds after the first chevron of a start is laid, its colours are read
constexpr double kSlideLookAfter = 0.75;  // seconds after a start's first slide, where the game draws a chevron of it is read
// The ground under an arrow is probed from kArrowProbeAbove over the route's height and taken only within
// kArrowGroundWithin of it: a hit further off is a bridge deck or a tunnel roof, not the road.
constexpr float kArrowProbeAbove = 2.f, kArrowGroundWithin = 3.f;
// The route's last point this much further (flat, metres) from where it lay at the tick before: a new destination.
constexpr float kRouteNewEnd = 10.f;
// The hints' stretch is smoothed over this much of the route at most: kNearPoints with the longest piece seen between
// each two. With the line ahead's (probe::kAheadPoints), the most points a smoothed line has and its work takes, which
// the buffers hold from a start on, so that the tick allocates nothing for them.
constexpr double kNearSmoothMost = (probe::kNearPoints - 1) * double(probe::kRoutePieceMost);
constexpr size_t kNearSmoothPoints = probe::smoothPoints(kNearSmoothMost);
constexpr size_t kSmoothWorkMost = std::max(probe::kAheadPoints, kNearSmoothPoints) + 2 * probe::kSmoothHalf;
static_assert(probe::kAheadPoints == 678 && kNearSmoothPoints == 1766 && kSmoothWorkMost == 1782,
              "the smoothed lines' most points");

// One arrow's or hint's chevron: the game's slot (-1: the record is free), the place it was given or last moved to, the
// ground it lies on, its height less the route's there (found or borrowed when it was laid, found when it was set down,
// and carried along by a slide), the ground found where its slide was last aimed, likewise, and whether that aim found
// the road, whether the probe found no road under it (groundAgain probes again under it), whether the ground it lies on
// is not one a probe found but the lift or one borrowed from its neighbours (probe::groundBorrowed; groundAgain borrows
// again for it), its place in the wave (probe::pulseCount's i) and how many of its pulse times have passed (counted
// with the Pulse row off too, when nothing is sent). One record for every slot the game can spare: during a cross-fade
// the old arrows and the new are out together, and the game's table, not this array, is the limit.
struct Chevron {
    int slot;
    float at[3];
    probe::Ground lies, aimed;
    bool aimKnown, noGround, borrowed;
    int phase, pulses;
};
Chevron g_chevrons[kIconSlots - kIconSpare];
static_assert(probe::kArrowMost + probe::kNearMost <= int(std::size(g_chevrons)), "a record for every arrow and every hint");
// A ground as a record keeps it, its height less the route's there, and that ground at a place on the route.
probe::Ground lessRoute(probe::Ground g, float routeZ) { return {g.z - routeZ, g.along, g.across}; }
probe::Ground overRoute(probe::Ground kept, float routeZ) { return {routeZ + kept.z, kept.along, kept.across}; }

// The arrows of one run as probe::groundBorrowed takes them, built by groundList: each one's place, direction and the
// ground its chevron lies on, found unless it is borrowed. An entry for every chevron record, so that a run fits.
probe::GroundAt g_groundList[std::size(g_chevrons)];
size_t groundList(const probe::ArrowRun& run) {
    size_t n = 0;
    for (const probe::PlacedArrow& a : run.arrows) {
        if (n == std::size(g_groundList)) break;
        const Chevron& c = g_chevrons[a.prop];
        g_groundList[n++] = {a.pos, a.dir, c.lies, !c.borrowed};
    }
    return n;
}

// The request for one of our chevrons lying as pose says. place makes the chevron from it, and move writes its
// transform, which is laid out the same, into the chevron's slot.
IconDesc chevronDesc(const probe::ChevronPose& pose) {
    IconDesc d{};
    d.kind = kIconChevronB;
    const probe::V3* axes[3] = {&pose.x, &pose.y, &pose.z};
    float* rows[3] = {d.x, d.y, d.z};
    for (int a = 0; a < 3; ++a) {
        rows[a][0] = axes[a]->x;
        rows[a][1] = axes[a]->y;
        rows[a][2] = axes[a]->z;
    }
    d.at[0] = d.at[3] = pose.at.x;  // the game's own requests repeat x in the fourth place
    d.at[1] = pose.at.y;
    d.at[2] = pose.at.z;
    return d;
}

// How far the front of the entity the arrows follow is ahead of its origin: its model box's maxY, asked of the game once
// each time that entity changes; kNoseDefault when the box is outside the range it is believed in, or the game cannot
// be asked. It runs in the tick and logs one line per answer. GET_MODEL_DIMENSIONS writes two vectors, read as three
// floats side by side. Each buffer sits on a 16-byte boundary and, as groundAt's normal does, has room for a vector
// written with each float in eight bytes, should the game write it so. A call that died leaves g_noseIn set, for the
// next tick to find.
float carNose(const Entity& car) {
    if (g_noseIn) {
        g_noseIn = false;
        g_noseBroken = true;
        g_nose = probe::kNoseDefault;
        plog("route arrows: asking the game for the car's size failed; its front is taken as %.2f m ahead of its origin from now on",
             g_nose);
    }
    if (car == g_noseOf) return g_nose;
    g_noseOf = car;
    g_nose = probe::kNoseDefault;
    if (g_noseBroken || !nativeExists(kSizeNatives[S_ENTITY_MODEL].id) || !nativeExists(kSizeNatives[S_MODEL_BOX].id)) {
        plog("route arrows: the car's front is %.2f m ahead of its origin (the game was not asked)", g_nose);
        return g_nose;
    }
    alignas(16) float lo[8] = {}, hi[8] = {};
    g_noseIn = true;
    const uint64_t key = vh::invoke<uint64_t>(kSizeNatives[S_ENTITY_MODEL].id, car);
    vh::invoke<void>(kSizeNatives[S_MODEL_BOX].id, key, reinterpret_cast<Any>(lo), reinterpret_cast<Any>(hi));
    g_noseIn = false;
    const float front = hi[1];
    if (front >= probe::kNoseLeast && front <= probe::kNoseMost) {
        g_nose = front;
        plog("route arrows: the car's front is %.2f m ahead of its origin", g_nose);
    } else {
        plog("route arrows: the car's front is %.2f m ahead of its origin (the game's box gives %.2f, which is not believed)", g_nose, front);
    }
    return g_nose;
}

// The first chevron of a start, a little after it was laid: its two colours as the game now holds them, beside the base
// colour of the preset the kind holds (or the race's own), all from 0 to 1, to show whether the colour names took.
void logFirstColours() {
    g_evidence.coloursRead = true;
    const int slot = g_evidence.slot;
    uintptr_t parts = 0;
    float colour[3] = {}, second[3] = {};
    if (!iconOurs(slot, g_evidence.at)) return plog("route arrows: the first chevron's colours: slot %d no longer holds it", slot);
    if (!readVal(iconSlotAt(slot) + kIconParts, &parts) || !parts || !readMem(parts + kIconPartColour, colour, sizeof colour) ||
        !readMem(parts + kIconPartSecondColour, second, sizeof second))
        return plog("route arrows: the first chevron's colours: slot %d, its part could not be read", slot);
    const probe::IconPreset& held = probe::kIconPresets[g_kindHolds >= 0 ? g_kindHolds : probe::kIconPresetGame];
    uint32_t base = 0;
    const bool known = colourOf(held.names[probe::kPlaceBase], &base);
    plog("route arrows: the first chevron (slot %d) %.1f s after it was laid: colour %.3f %.3f %.3f, second colour %.3f %.3f %.3f; the base colour of %s %.3f %.3f %.3f%s",
         slot, kColourLookAfter, colour[0], colour[1], colour[2], second[0], second[1], second[2], held.label, (base & 0xFF) / 255.f,
         ((base >> 8) & 0xFF) / 255.f, ((base >> 16) & 0xFF) / 255.f, known ? "" : " (not found in the colour table)");
}

// The chevron of a start's first slide (the farthest moved in its first tick, which the car does not pass that soon), a
// little after that move: where it was before it, where it is now, and where the game draws it (the place its update
// gave the chevron's part), to show whether a move takes: the kind's own offset puts the last within a metre of the
// second when it does.
void logFirstSlide() {
    g_evidence.moveRead = true;
    const int slot = g_evidence.moveSlot;
    const Chevron* c = g_evidence.moveRecord >= 0 ? &g_chevrons[g_evidence.moveRecord] : nullptr;
    if (!c || !iconOurs(slot, c->at)) return plog("route arrows: the first slide: slot %d no longer holds it", slot);
    uintptr_t parts = 0;
    float drawn[3] = {};
    if (!readVal(iconSlotAt(slot) + kIconParts, &parts) || !parts || !readMem(parts + kIconPartWorld, drawn, sizeof drawn))
        return plog("route arrows: the first slide: slot %d, its part could not be read", slot);
    const float* from = g_evidence.moveFrom;
    plog("route arrows: the first slide: slot %d was at %.2f %.2f %.2f, is at %.2f %.2f %.2f; the game draws it at %.2f %.2f %.2f",
         slot, from[0], from[1], from[2], c->at[0], c->at[1], c->at[2], drawn[0], drawn[1], drawn[2]);
}

// The ground under an arrow at p pointing along dir: probed under its middle from kArrowProbeAbove over the route and
// found only within kArrowGroundWithin of it, with its slopes from the normal the game gives there (probe::groundFrom).
// False when none was found: the ground is then probe::groundLifted. normal, when asked for: the game's, as it came.
// For laying a chevron, for aiming its slide (ChevronProps::aim), and for setting one down on the road found later
// (groundAgain).
bool probeGround(probe::V3 p, probe::V3 dir, probe::Ground* g, probe::V3* normal = nullptr) {
    float z = 0;
    probe::V3 n{};
    const bool found = groundAt(p.x, p.y, p.z + kArrowProbeAbove, &z, &n) && std::fabs(z - p.z) <= kArrowGroundWithin;
    *g = found ? probe::groundFrom(z, n, dir) : probe::groundLifted(p.z);
    if (found && !probe::roadNormal(n)) ++g_arrowWindow.noSlope;
    if (normal) *normal = n;
    return found;
}

// The ground probes one tick makes at most: kArrowPlaceMax arrows and kNearPlaceMax hints laid, kAimMax slides aimed
// and kGroundAgainMax probed again in the turn for those laid with no ground found, one each. Each probe is a call into
// the game (groundAt).
constexpr int kProbesPerTickMost = 12;
static_assert(probe::kArrowPlaceMax + probe::kNearPlaceMax + probe::kAimMax + probe::kGroundAgainMax <= kProbesPerTickMost,
              "the ground probes one tick makes");

// Our chevron in record c to lie at p pointing along dir, on that ground. The record takes the new place only when the
// slot was written, so that the place the record holds is always the one in the slot; false when it was not (the slot
// is no longer ours, or the slots did not pass checkIconSlots).
bool moveChevron(Chevron& c, probe::V3 p, probe::V3 dir, probe::Ground ground) {
    if (!iconOurs(c.slot, c.at)) return false;
    const probe::ChevronPose pose = probe::chevronPose(p, dir, ground, inEffect().size, float(inEffect().tilt));
    alignas(16) const IconDesc d = chevronDesc(pose);
    if (!iconMove(c.slot, d)) return false;
    std::copy(d.at, d.at + 3, c.at);
    if (c.slot == g_evidence.slot) std::copy(d.at, d.at + 3, g_evidence.at);  // its colours are read where it now is
    return true;
}

// The strength a chevron showing `step` has with the opacity in effect: the fade step's share times the Opacity row's
// share. The game multiplies what shows of the chevron by it every frame, so the opacity scales every fade and hint
// alike, and the hints stay dimmer than the arrows.
float chevronStrength(int step, int opacity) { return probe::fadeShare(step) * solo::opacityShare(opacity); }

// What probe::stepArrows and probe::stepNear decide, done with the game's icons; a handle is an index into g_chevrons.
// The game may have cleared an icon (a new session) and given its slot to one of its own, so each is checked before it
// is touched.
struct ChevronProps {
    double now;  // the tick's clock, for the evidence
    bool hints;  // for the hints' run: their chevrons take no place in the wave, give no slide evidence and count apart

    void hide(int i) {
        Chevron& c = g_chevrons[i];
        if (iconOurs(c.slot, c.at)) iconRemove(c.slot);
        c.slot = -1;
        if (g_evidence.moveRecord == i) g_evidence.moveRecord = -1;
        if (g_evidence.aimRecord == i) g_evidence.aimRecord = -1;
        for (ArrowCount* n : {&g_arrowWindow, &g_arrowTotal}) ++(hints ? n->hintsHidden : n->hidden);
    }

    // The chevron is about to slide to q: the ground there (probeGround), less q's height, which its slide carries it
    // onto (move). The probe found no road: the slide carries the ground it has, and the turn of
    // kGroundAgain sets it down once the road is there, as for one laid where none was found. Whether that ground is
    // borrowed stays as it was, so that one which slides a lane aside on a ground a probe found still counts as found.
    // kAimMax a tick at most, the arrows' and the hints' together (g_aimsLeft): beyond that, false, and the slide waits
    // for the next tick.
    bool aim(int i, const probe::LinePoint& q) {
        if (g_aimsLeft <= 0) return false;
        --g_aimsLeft;
        Chevron& c = g_chevrons[i];
        probe::Ground ground;
        c.aimKnown = probeGround(q.pos, q.dir, &ground);
        if (c.aimKnown) {
            c.aimed = lessRoute(ground, q.pos.z);
        } else {
            c.noGround = true;
        }
        for (ArrowCount* n : {&g_arrowWindow, &g_arrowTotal}) ++n->aimed;
        // The evidence follows an arrow's first slide from further than kSlideFrom (one the route moved, not one held
        // closely, which follows its place by centimetres) aimed onto ground found until it arrives (move), or goes.
        if (hints || g_evidence.arrived || (g_evidence.aimRecord >= 0 && g_evidence.aimRecord != i)) return true;
        if (!c.aimKnown) {
            g_evidence.aimRecord = -1;
            return true;
        }
        if (g_evidence.aimRecord != i) {
            if (probe::flatDist({c.at[0], c.at[1], c.at[2]}, q.pos) <= probe::kSlideFrom) return true;
            g_evidence.aimFrom = c.at[2];
        }
        g_evidence.aimRecord = i;
        g_evidence.aimGround = ground;
        return true;
    }

    // To its new place and direction on the route, share of the way that was left closed in this step (1 in the step
    // that arrives): its ground goes from what it lay on towards what its aim found by the same share, so that it
    // arrives lying on the road there (a ground found, not borrowed), as the place it moves to carries the route's
    // height; with no ground found there, it carries what it has. The record takes the new ground, as it takes the new
    // place, only when the slot was written; false when it was not (moveChevron), and the arrow is given up. The arrows
    // are moved nearest first, so in the first tick that moves any, each move replaces the evidence of the one before:
    // it ends with the farthest.
    bool move(int i, const probe::LinePoint& p, double share) {
        Chevron& c = g_chevrons[i];
        const probe::Ground lies = c.aimKnown ? probe::groundToward(c.lies, c.aimed, share) : c.lies;
        const float from[3] = {c.at[0], c.at[1], c.at[2]};
        if (!moveChevron(c, p.pos, p.dir, overRoute(lies, p.pos.z))) return false;
        c.lies = lies;
        if (c.aimKnown && share == 1.0) {  // arrived, lying on the road
            c.noGround = c.borrowed = false;
            if (!g_evidence.arrived && g_evidence.aimRecord == i) {
                g_evidence.arrived = true;
                const probe::Ground& g = g_evidence.aimGround;
                plog("route arrows: the first slide arrived: slot %d from height %.2f to %.2f, on the ground aimed at (%.2f, rising %.3f ahead and %.3f to the right)",
                     c.slot, g_evidence.aimFrom, c.at[2], g.z, g.along, g.across);
            }
        }
        if (hints || (g_evidence.moved && now != g_evidence.movedAt)) return true;
        g_evidence.moved = true;
        g_evidence.movedAt = now;
        g_evidence.moveRecord = i;
        g_evidence.moveSlot = c.slot;
        std::copy(from, from + 3, g_evidence.moveFrom);
        return true;
    }

    void fade(int i, int step) {
        const Chevron& c = g_chevrons[i];
        if (!iconOurs(c.slot, c.at)) return;
        const float share = chevronStrength(step, inEffect().opacity);
        iconFade(c.slot, share);
        if (g_evidence.strengthRead || !(share < 1.f)) return;
        g_evidence.strengthRead = true;
        float held = std::nanf("");
        readVal(iconSlotAt(c.slot) + kIconStrength, &held);
        plog("route arrows: the first fade: strength %.3f sent to slot %d, which now holds %.3f", share, c.slot, held);
    }

    // The first place of a start that goes unfilled is logged; the state row says it while it lasts.
    static bool unfilled(const char* why, unsigned inUse) {
        if (!g_evidence.noRoom)
            plog("route arrows: a place went unfilled: %s (the game has %u icons in use and keeps %u)", why, inUse, kIconSpare);
        g_evidence.noRoom = true;
        return false;
    }

    // A free record and a slot the game can spare. A hint, besides, only while fewer than kArrowMost of the records are
    // in use and fewer than kArrowMost of the game's icons (ours among them, and a race's): what lies beyond is kept for
    // the arrows, so that a real re-route has the old line and the new out together as it did before there were hints.
    // A hint refused for that is not a place that went unfilled. Then the ground under it (probeGround), or where the
    // probe found no road one borrowed from the arrows of the run it joins (probe::groundBorrowed), and a chevron lying
    // there (probe::chevronPose), made as the game makes a row's: created, shown, sized. An arrow's first pulse is its
    // place's next one in the wave, not one at once; a hint has none.
    bool place(const probe::LinePoint& at, int* out) {
        Chevron* c = std::find_if(std::begin(g_chevrons), std::end(g_chevrons), [](const Chevron& r) { return r.slot < 0; });
        unsigned inUse = 0;
        const bool room = iconRoom(&inUse);
        if (hints && (inUse >= unsigned(probe::kArrowMost) ||
                      std::count_if(std::begin(g_chevrons), std::end(g_chevrons), [](const Chevron& r) { return r.slot >= 0; }) >= probe::kArrowMost))
            return false;
        if (c == std::end(g_chevrons)) return unfilled("every chevron record is in use", inUse);
        if (!room) return unfilled("the game has no chevron to spare", inUse);
        probe::Ground ground;
        probe::V3 normal{};
        const bool found = probeGround(at.pos, at.dir, &ground, &normal);
        const size_t listed = found ? 0 : groundList(hints ? g_near : g_run);
        const probe::Ground lies =
            found ? lessRoute(ground, at.pos.z) : probe::groundBorrowed(at.pos, at.dir, g_groundList, listed);
        if (!found) ground = overRoute(lies, at.pos.z);
        const Settings& set = inEffect();
        const probe::ChevronPose pose = probe::chevronPose(at.pos, at.dir, ground, set.size, float(set.tilt));
        alignas(16) const IconDesc d = chevronDesc(pose);
        const int slot = iconCreate(d);
        if (slot < 0 || slot >= kIconSlots) return unfilled("the game made none", inUse);
        iconState(slot, kIconShown);
        iconNumber(slot, set.size);
        if (set.opacity != solo::kOpacityMost) iconFade(slot, solo::opacityShare(set.opacity));  // created at strength 1
        const int phase = hints ? 0 : g_arrowSerial++ % probe::kPulseWave;
        *c = Chevron{slot, {pose.at.x, pose.at.y, pose.at.z}, lies, {}, false, !found, !found, phase,
                     hints ? 0 : probe::pulseCount(g_wave.clock, phase)};
        *out = int(c - std::begin(g_chevrons));
        for (ArrowCount* n : {&g_arrowWindow, &g_arrowTotal}) ++(hints ? n->hintsPlaced : n->placed);
        if (c->noGround && !hints) ++g_arrowWindow.noGround;
        auto lends = [](const probe::GroundAt& e) { return e.found; };
        if (!g_evidence.borrowed && std::any_of(g_groundList, g_groundList + listed, lends)) {
            g_evidence.borrowed = true;
            plog("route arrows: the first borrowed ground: slot %d lies %.2f over the route's height, "
                 "rising %.3f ahead and %.3f to the right",
                 slot, lies.z, lies.along, lies.across);
        }
        if (g_evidence.laid) return true;
        g_evidence.laid = true;
        g_evidence.coloursAt = now + kColourLookAfter;
        g_evidence.slot = slot;
        std::copy(std::begin(c->at), std::end(c->at), g_evidence.at);
        plog("route arrows: the first chevron: slot %d at %.2f %.2f %.2f; ground %.2f, rising %.3f ahead and %.3f to the right (%s; the game's normal %.3f %.3f %.3f); pointing %.3f %.3f %.3f",
             slot, pose.at.x, pose.at.y, pose.at.z, ground.z, ground.along, ground.across, found ? "found" : "not found", normal.x,
             normal.y, normal.z, pose.x.x, pose.x.y, pose.x.z);
        return true;
    }
};

// Their end, by every way off (every kind's Show Arrows off, the guard's stop after faults, and arrowsTick after a
// fault in the game's icons): the chevron kind's colour names and kicks go back, each chevron that is still ours goes
// at once, the arrows' and the hints', those fading out too (after a fault the calls do nothing, and the chevrons stay
// out until the game restarts or a plugin reload's next run takes them away), and the last line says what they did
// since they started. The kind goes first: it is memory only, and a removal that faults ends the tick with the arrows
// already off, so nothing later would come back for it. A plugin reload does not come here: arrowsUnloaded hides the
// chevrons, and the next run's first tick takes them away.
void endArrows(const char* why) {
    noteIconFault();
    if (!g_arrowsOn) return;
    g_arrowsOn = false;
    setChevronKind(nullptr);
    ChevronProps props{nowSec(), false}, hintProps{nowSec(), true};
    const int out = probe::recycleArrows(g_run, props) + probe::recycleArrows(g_near, hintProps);
    const ArrowCount& t = g_arrowTotal;
    plog("route arrows: off (%s) after %.0f s: %d placed, %d hidden, %d slide(s), %d aimed, %d given up, %d set down, "
         "nudged %d time(s); hints %d placed, %d hidden; tick worst %.3f ms, mean %.4f ms; %d page query(ies), %.3f ms "
         "in all; %d chevron(s) %s",
         why, nowSec() - t.since, t.placed, t.hidden, t.slides, t.aimed, t.gaveUp, t.setDown, t.nudges, t.hintsPlaced, t.hintsHidden,
         t.worst * 1000.0, t.ticks ? t.sum / t.ticks * 1000.0 : 0.0, g_asksTotal.n, g_asksTotal.sum * 1000.0, out,
         g_iconBroken ? "left out until the game restarts" : "taken away");
}

// The plugin is being freed: ViceHook's plugin reload (Insert) frees every plugin with no notice but DllMain, so this is
// all that happens to arrows that are out. It runs in DllMain, under the loader lock, perhaps on a thread that is not
// the tick's, while the game's own threads go on: no call into the game, no native, nothing that waits on the game.
// Each chevron of ours is hidden where it lies (strength 0, written as iconMove writes, so not after a fault) and the
// chevron kind goes back (memory only); the slots stay taken until the next run's first tick takes them away
// (iconSweep), or with no next run until the game restarts. Nothing is reset or freed: the game may be mid-frame, and
// the next run starts from nothing anyway.
void arrowsUnloaded() {
    probe::regionsDrop(g_regions);  // the regions kept may be gone by now
    noteIconFault();          // the last tick may have died inside a call: then nothing is written into the slots
    int out = 0, hidden = 0;
    for (const Chevron& c : g_chevrons) {
        if (!iconOurs(c.slot, c.at)) continue;
        ++out;
        if (iconHide(c.slot)) ++hidden;
    }
    const bool back = setChevronKind(nullptr);
    plog("route arrows: unloaded with %d chevron(s) out: %d hidden, the chevron kind %s", out, hidden, back ? "put back" : "not put back");
}

// Nudge Me Over's watch started anew: it knows nothing of the car yet, and there is no nudge. It logs nothing: a nudge
// that was logged as begun and is cut off this way ends without a line, and the next one logs its beginning again.
void newNudgeWatch() {
    g_nudge = probe::NudgeWatch{};
    g_nudged = g_nudgeSaid = false;
}

// The start's line for one kind of route: what its arrows will be, in the rows' words, or that its Show Arrows is off.
// The colour is the kind's own while the chevron kind could be set at the start, else the race's pink with its kick.
void logKindAtStart(int kind) {
    const Settings& s = g_sets[kind];
    const char* const route = solo::kKindNames[kind].route;
    if (!s.arrows) return plog("route arrows: on: on a %s route, none (its Show Arrows is off)", route);
    plog("route arrows: on: on a %s route, the game's chevrons (kind %08X, size %.1f, opacity %d%%, tilt %d, pulse: %s) "
         "every %d m along the GPS route smoothed over %.0f m either way, from %.0f to %d m ahead, each fading out over "
         "the %.0f m before the car's front reaches it, in %s with %s kick; lane changes: %s; hints %s; %s, %s",
         route, unsigned(kIconChevronB), s.size, s.opacity, s.tilt, kPulseLabels[s.pulse], s.spacing,
         probe::kSmoothHalf * probe::kSmoothStep, probe::kArrowFirst, probe::arrowReach(s.reach, s.spacing),
         probe::kArrowFade, g_kindHolds >= 0 ? probe::kIconPresets[s.colour].label : "the race's pink",
         g_kindHolds >= 0 ? "no" : "the", kLaneLabels[s.lane], s.hints ? "on" : "off",
         s.vehicleOnly ? "only in a vehicle" : "on foot too",
         s.fadeStopped ? "faded when stopped" : "not faded when stopped");
}

// Route arrows on; the tick lays them. Nothing calls into the game's icon code before its signatures have been checked:
// here, or, for the run's first call, in iconSweep. Returns why it refused, or null.
const char* startArrows() {
    noteIconFault();
    if (g_iconBroken) return "a call into the game's icons failed earlier: not tried again until the game restarts";
    if (!iconSigsOk()) return "the game's icon code is not the one this was written for";
    // Without the colour they still start, in the race's pink, with the kick; without the slots, they still start, and
    // fade out and are laid again for a slide.
    g_routeKind = kRouteWaypoint;
    g_kindHolds = setChevronKind(&probe::kIconPresets[inEffect().colour]) ? inEffect().colour : -1;
    g_iconSlotsWritable = checkIconSlots();
    for (Chevron& c : g_chevrons) c.slot = -1;
    g_run.arrows.reserve(probe::kArrowMost);
    g_run.leaving.reserve(std::size(g_chevrons));
    g_near.arrows.reserve(probe::kNearMost);
    g_near.leaving.reserve(std::size(g_chevrons));
    // The lines' buffers: the route as read, with what keepBehind keeps (as many points again at most), that with its
    // lane steps eased (kEasedMore points more at most), the line ahead and the nudge line made from it, the hints'
    // stretch as found and smoothed, the whole route, and the smoothing's work.
    const std::pair<probe::RouteLine*, size_t> lines[] = {{&g_line, probe::kArrowReadMax},
                                                          {&g_lineKept, 2 * probe::kArrowReadMax},
                                                          {&g_lineKeptWas, 2 * probe::kArrowReadMax},
                                                          {&g_lineEased, 2 * probe::kArrowReadMax + probe::kEasedMore},
                                                          {&g_lineAhead, probe::kAheadPoints},
                                                          {&g_nudgeLine, probe::kAheadPoints},
                                                          {&g_nearLine, probe::kNearPoints},
                                                          {&g_nearWas, probe::kNearPoints},
                                                          {&g_nearSmooth, kNearSmoothPoints},
                                                          {&g_wholeLine, kGpsMaxCount}};
    for (const auto& l : lines) {
        l.first->pts.reserve(l.second);
        l.first->at.reserve(l.second);
        probe::lineClear(*l.first);  // nothing of an earlier start is kept behind a new one
    }
    g_smoothWork.reserve(kSmoothWorkMost);
    g_wholeRoute.reserve(kGpsMaxCount);
    g_arrowsOn = true;
    g_colourDirty = g_layAgain = g_poseAgain = g_opacityDirty = g_rowsTouched = g_arrowsWaiting = g_arrowsShort =
        g_routeEndKnown = false;
    g_slotsLookAt = 0;
    g_slotsSaid = -1;
    g_slotChoice = probe::SlotChoice{};
    g_routeAt = 0;
    g_slotSaid = 0;
    g_idle = probe::Idle{};  // the start, as a new route, starts the watch for standing still anew
    newNudgeWatch();
    g_notWanted = nullptr;
    g_arrowsOff = g_nearOut = 0;
    g_reachSaid = inEffect().reach;
    g_pulseSaid = inEffect().pulse;
    g_wave = probe::Wave{};
    g_arrowWindow = g_arrowTotal = ArrowCount{};
    g_arrowWindow.since = g_arrowTotal.since = nowSec();
    g_asksWindow = PageAsks{};
    g_nearLookAt = g_groundAgainAt = 0;
    g_groundAgainAfter = -1;
    g_nearSeenAt = g_nearGoneAt = -kNearSayEvery;
    g_stepAhead = -1;
    g_stepSaid = -kStepSay;
    g_arrowSerial = 0;
    g_evidence = ArrowEvidence{};
    g_evidence.aimRecord = -1;
    for (int k = 0; k < kRouteKinds; ++k) logKindAtStart(k);
    return nullptr;
}

// Which of the game's route slots hold a route (lookSlot), looked at every kSlotsLookEvery and said in the log when it
// changes, and once after a start, whether the arrows may follow it or not. For each, how the game plans it, its points,
// and how far from here it starts and ends. Slot k is the one at its place in the array, as the game finds it. While the
// slots cannot be found, nothing is said.
void logRouteSlots(double now, probe::V3 here) {
    if (now < g_slotsLookAt) return;
    g_slotsLookAt = now + kSlotsLookEvery;
    uint64_t first = 0;
    int slots = 0;
    if (!gpsSlots(&first, &slots)) return;
    int held = 0;
    char text[kGpsSlotsMost * 80] = "";
    size_t used = 0;
    for (int k = 0; k < slots; ++k) {
        const SlotLook l = lookSlot(first, k);
        float end[4] = {};
        if (!l.count) continue;
        held |= 1 << k;
        const bool endRead = readMem(l.at + kGpsPoints + sizeof end * size_t(l.count - 1), end, sizeof end) && saneGps(end);
        const int n = endRead ? snprintf(text + used, sizeof text - used, " slot %d (kind %d, %d points, starting %.0f m and ending %.0f m from here)",
                                         k, int(l.kind), int(l.count), probe::flatDist(l.first, here), probe::flatDist({end[0], end[1], end[2]}, here))
                              : snprintf(text + used, sizeof text - used, " slot %d (kind %d, %d points, starting %.0f m from here)", k,
                                         int(l.kind), int(l.count), probe::flatDist(l.first, here));
        if (n > 0) used = std::min(used + size_t(n), sizeof text - 1);
    }
    if (held == g_slotsSaid) return;
    g_slotsSaid = held;
    plog("route arrows: route slots: the game has %d; with a route now:%s", int(slots), held ? text : " none");
}

// Whether the arrows may follow the route slot k holds: its kind's Show Arrows is on, and, but for the waypoint's
// (slot 0), it starts within probe::kSlotNear of the car, as a route the game plans from the car does (a race's whole
// course starts at its start line).
bool followable(const SlotLook& l, int k, probe::V3 car) {
    return g_sets[routeKindOf(k, l.kind)].arrows && (k == 0 || probe::flatDist(l.first, car) <= probe::kSlotNear);
}

// The arrows follow a route of another kind from this tick on: its values take over, and each one that differs from
// those in effect until now does what the player's own change of its row would do (solo::marksBetween): another size or
// spacing lays the arrows again, another tilt poses them anew, another colour sets the chevron kind, another opacity
// sets every chevron's strength anew; the rest is read as the tick goes. The watch for standing still is not started
// anew for it. One line in the log.
void followKind(int kind) {
    const solo::Marks marks = solo::marksBetween(inEffect(), g_sets[kind]);
    g_routeKind = kind;
    g_layAgain = g_layAgain || marks.layAgain;
    g_poseAgain = g_poseAgain || marks.poseAgain;
    g_colourDirty = g_colourDirty || marks.colour;
    g_opacityDirty = g_opacityDirty || marks.opacity;
    plog("route arrows: now on a %s route, with its values: laid again %s, posed anew %s, colour changed %s, "
         "opacity changed %s",
         solo::kKindNames[kind].route, marks.layAgain ? "yes" : "no", marks.poseAgain ? "yes" : "no",
         marks.colour ? "yes" : "no", marks.opacity ? "yes" : "no");
}

// The route the arrows follow (probe::routeSlot chooses among the slots at the time `now`, the car at `car`; the slot
// into g_routeAt, 0 when none holds one to follow) into g_line as far as the arrows need it, kArrowReadBeyond further
// than the reach (probe::lineAdd says when), at most kArrowReadMax points, and nothing from a point that makes no sense
// on; and the route's last point, into g_routeEnd. The line stays empty, and no end is known, when there is no route to
// follow or it can't be read. False when the count changed while reading: the tick then does nothing, and the end known
// before is kept. newEnd: the last point lies more than kRouteNewEnd from where it lay at the last read, as it does when
// the arrows go over from one slot's route to another's. The log says when the slot followed changes, at a tick where it
// holds a route to follow, so that a moment without one says nothing; so does a change of the kind of route followed,
// whose values then take over (followKind).
bool readArrowRoute(bool* newEnd, double now, probe::V3 car) {
    probe::lineClear(g_line);
    *newEnd = false;
    g_routeAt = 0;
    uint64_t first = 0;
    int slots = 0;
    SlotLook looks[probe::kRouteSlots];
    unsigned usable = 0;
    if (gpsSlots(&first, &slots))
        for (int k = 0; k < std::min(slots, probe::kRouteSlots); ++k) {
            looks[k] = lookSlot(first, k);
            if (looks[k].count && followable(looks[k], k, car)) usable |= 1u << k;
        }
    const int k = probe::routeSlot(g_slotChoice, usable, now);
    const SlotLook& l = looks[k];
    const int32_t count = usable >> k & 1u ? l.count : 0;
    const uint64_t slot = l.at;
    int32_t after = -1;
    if (count < 2) {
        g_routeEndKnown = false;
        return true;
    }
    const int kind = routeKindOf(k, l.kind);
    if (kind != g_routeKind) followKind(kind);
    if (k != g_slotSaid) {
        g_slotSaid = k;
        plog("route arrows: following the game's route slot %d (%s; kind %d, %d points, starting %.0f m from the car)", k,
             k == 0                        ? "the waypoint's"
             : l.kind != kGpsThroughPoints ? (k == 1 ? "the game's blip route, as a mission's" : "another")
             : k == 1                      ? "a race's whole course"
                                           : "a race's, to its next checkpoint",
             int(l.kind), int(count), probe::flatDist(l.first, car));
    }
    const double readTo = reachNow() + double(probe::kArrowReadBeyond);
    float raw[16][4];
    int read = 0, used = 0;
    for (bool more = true; more && read < count && read < probe::kArrowReadMax;) {
        const int n = std::min({int(std::size(raw)), count - read, probe::kArrowReadMax - read});
        if (!readMem(slot + kGpsPoints + sizeof raw[0] * size_t(read), raw, sizeof raw[0] * size_t(n))) break;
        read += n;
        for (int k = 0; k < n && more; ++k) {
            if (!saneGps(raw[k])) {
                more = false;
            } else {
                ++used;
                more = probe::lineAdd(g_line, {raw[k][0], raw[k][1], raw[k][2]}, readTo);
            }
        }
    }
    float end[4] = {};
    const bool endRead = readMem(slot + kGpsPoints + sizeof end * size_t(count - 1), end, sizeof end) && saneGps(end);
    if (!readVal(slot + kGpsCount, &after) || after != count) return false;
    const probe::V3 last{end[0], end[1], end[2]};
    *newEnd = endRead && g_routeEndKnown && probe::flatDist(last, g_routeEnd) > kRouteNewEnd;
    g_routeEndKnown = endRead;
    g_routeEnd = last;
    g_routeAt = slot;
    g_line.whole = used == count;
    g_arrowWindow.points = std::max(g_arrowWindow.points, read);
    return true;
}

// The route in the slot the tick's readArrowRoute followed (g_routeAt) into g_wholeRoute, every point of it up to the
// first that makes no sense, read in pieces as readArrowRoute reads them: reads only. Empty when there is no route or it
// can't be read. False when the count changed while reading: the stretch the last look found is then kept.
bool readWholeRoute() {
    g_wholeRoute.clear();
    const uint64_t slot = g_routeAt;
    int32_t count = -1, after = -1;
    if (!slot || !readVal(slot + kGpsCount, &count) || count < 2 || count > kGpsMaxCount) return true;
    float raw[16][4];
    for (int read = 0; read < count;) {
        const int n = std::min(int(std::size(raw)), count - read);
        if (!readMem(slot + kGpsPoints + sizeof raw[0] * size_t(read), raw, sizeof raw[0] * size_t(n))) break;
        read += n;
        const int sane = int(std::find_if(raw, raw + n, [](const float* q) { return !saneGps(q); }) - raw);
        for (int k = 0; k < sane; ++k) g_wholeRoute.push_back({raw[k][0], raw[k][1], raw[k][2]});
        if (sane < n) break;
    }
    return readVal(slot + kGpsCount, &after) && after == count;
}

// The ground probed again under arrow a, whose chevron is in record c (probeGround), and the chevron laid onto it at the
// arrow's place and direction as the list holds them; only when that wrote does the record take the new ground
// (moveChevron). laid: it did; else the probe found no road, or the write was not made. was: the chevron's height
// before; ground: what the probe found.
struct Seat {
    bool laid;
    float was;
    probe::Ground ground;
};
Seat seat(Chevron& c, const probe::PlacedArrow& a) {
    Seat s{false, c.at[2], {}};
    if (!probeGround(a.pos, a.dir, &s.ground) || !moveChevron(c, a.pos, a.dir, s.ground)) return s;
    c.lies = lessRoute(s.ground, a.pos.z);
    c.noGround = c.borrowed = false;
    s.laid = true;
    return s;
}

// The first of a start, as s found it under the chevron in record c.
void logSeat(const Chevron& c, const Seat& s) {
    plog("route arrows: the first set down: slot %d from height %.2f to %.2f (ground %.2f, rising %.3f ahead and %.3f to the right)",
         c.slot, s.was, c.at[2], s.ground.z, s.ground.along, s.ground.across);
}

// Chevrons laid where the probe found no road (far out, the game often has no road surface yet), which lie on a ground
// borrowed from their neighbours (or kNoGroundLift over the route, with none to borrow from), and those whose slide was
// aimed where none was found, set down on the road (seat), arrows' and hints', in the arrows' list and then the hints'.
// Every kGroundAgain, a turn: the lists are gone through from the one after the record the last turn probed last (from
// the front when that is on neither list) round to it again, and the first kGroundAgainMax of those are probed again,
// so that chevrons where the road is never found do not keep the others waiting; one that slides is left for later, and
// so is one further than kGroundAgainWithin from the car, where the game seldom has the road yet: with arrows out to
// the largest reach the turn would else be long in coming round to those the car is coming up to. Where the road is
// found now the chevron is set down on it; else it is tried again when its turn comes round. Then, in the same turn,
// every chevron of either run on a borrowed ground that does not slide borrows anew from the arrows of its run as they
// are now, so that within a turn its neighbours follow an arrow set down, and is laid on that where it differs from
// what it lies on by more than probe::kBorrowAgain; the record takes it only when that wrote. Nothing is written
// without writable slots (checkIconSlots).
void groundAgain(double now, probe::V3 car) {
    if (!g_iconSlotsWritable || now < g_groundAgainAt) return;
    g_groundAgainAt = now + probe::kGroundAgain;
    const size_t arrows = g_run.arrows.size(), all = arrows + g_near.arrows.size();
    auto nth = [&](size_t k) -> const probe::PlacedArrow& { return k < arrows ? g_run.arrows[k] : g_near.arrows[k - arrows]; };
    size_t from = 0;
    for (size_t k = 0; k < all; ++k)
        if (nth(k).prop == g_groundAgainAfter) {
            from = k + 1;
            break;
        }
    int tried = 0;
    for (size_t i = 0; i < all && tried < probe::kGroundAgainMax; ++i) {
        const probe::PlacedArrow& a = nth((from + i) % all);
        Chevron& c = g_chevrons[a.prop];
        if (a.sliding || !c.noGround || probe::flatDist(a.pos, car) > probe::kGroundAgainWithin) continue;
        ++tried;
        g_groundAgainAfter = a.prop;
        const bool borrowed = c.borrowed;
        const float height = c.lies.z;  // less the route's
        const Seat s = seat(c, a);
        if (!s.laid) continue;
        for (ArrowCount* n : {&g_arrowWindow, &g_arrowTotal}) ++n->setDown;
        if (borrowed) {
            ArrowCount& w = g_arrowWindow;
            const double off = std::fabs(double(height) - c.lies.z);
            ++w.borrowedDown;
            w.borrowedOff += off;
            w.borrowedOffMost = std::max(w.borrowedOffMost, off);
        }
        if (g_evidence.setDown) continue;
        g_evidence.setDown = true;
        logSeat(c, s);
    }
    for (const probe::ArrowRun* run : {&g_run, &g_near}) {
        const size_t n = groundList(*run);
        for (const probe::PlacedArrow& a : run->arrows) {
            Chevron& c = g_chevrons[a.prop];
            if (!c.borrowed || a.sliding) continue;
            const probe::Ground lent = probe::groundBorrowed(a.pos, a.dir, g_groundList, n);
            if (!probe::groundDiffers(lent, c.lies, probe::kBorrowAgain)) continue;
            if (moveChevron(c, a.pos, a.dir, overRoute(lent, a.pos.z))) c.lies = lent;
        }
    }
}

// Nudge Me Over's news: a nudge once it is kNudgeSay or more aside, counted, and its end, with why it ended: the game's
// route jumping, else the least of the shares probe::nudgeStep multiplies (the first of them on a tie): the route's
// turning ahead's, the car's direction's, what its distance from the route leaves as the nudge falls away towards
// kNudgeGone (another road), and how far aside that distance lets the line lie, as a share of kNudgeMost (the car came
// back). Each falls continuously, and the nudge is none once it is under kNudgeLeast, so the one that ended it is seldom
// exactly 0. Never a line per tick.
void logNudge(const probe::Nudge& n, double now) {
    const double aside = std::fabs(n.off), side = std::fabs(g_nudge.side);
    if (!g_nudgeSaid) {
        if (aside < kNudgeSay) return;
        g_nudgeSaid = true;
        g_nudgeSince = now;
        g_nudgeMost = aside;
        for (ArrowCount* c : {&g_arrowWindow, &g_arrowTotal}) ++c->nudges;
        return plog("route arrows: nudge: the car is %.1f m to the %s of the route: the arrows up to %.0f m ahead lead from it onto the route",
                    side, g_nudge.side > 0 ? "left" : "right", n.back);
    }
    g_nudgeMost = std::max(g_nudgeMost, aside);
    if (n.off != 0) return;
    g_nudgeSaid = false;
    const double over = now - g_nudgeSince;
    if (n.jumped != 0)
        return plog("route arrows: nudge: over after %.1f s, at most %.1f m aside (the game's route moved %.1f m)", over, g_nudgeMost,
                    std::fabs(n.jumped));
    const double shares[] = {g_nudge.bend, g_nudge.along, probe::nudgeGone(side), probe::nudgeAside(side) / probe::kNudgeMost};
    const char* const why[] = {"a turn ahead", "the car does not drive along the route", "the car is on another road",
                               "the car came back"};
    plog("route arrows: nudge: over after %.1f s, at most %.1f m aside (%s)", over, g_nudgeMost,
         why[std::min_element(std::begin(shares), std::end(shares)) - std::begin(shares)]);
}

// Every chevron out takes the opacity in effect, where it lies: its strength becomes the fade step it last showed times
// the Opacity row's share. The arrows and the hints, those on the route and those fading out alike.
void applyOpacity() {
    const int percent = inEffect().opacity;
    const float opacity = solo::opacityShare(percent);
    int changed = 0;
    for (const probe::ArrowRun* run : {&g_run, &g_near})
        for (const std::vector<probe::PlacedArrow>* list : {&run->arrows, &run->leaving})
            for (const probe::PlacedArrow& a : *list) {
                const Chevron& c = g_chevrons[a.prop];
                if (!iconOurs(c.slot, c.at)) continue;
                iconFade(c.slot, probe::fadeShare(a.step) * opacity);
                ++changed;
            }
    plog("route arrows: now at %d%% opacity: %d chevron(s) restyled", percent, changed);
}

// While the game is paused, only the wave's clock is held: its last step's time moves on by each paused tick's interval, as the
// chevrons' own clocks stop with the game, and a clock that ran on through a pause would have every chevron pulse in
// the first tick after it. The nudge watch's clock is held the same way, so that the car's speed and its nudge go on
// after the pause as they were (a watch started anew would have no nudge in the first tick after it, and the arrows
// of the stretch would slide halfway to the route in that tick and back after it). The watch for standing still is
// dropped, so the first step after the pause starts a new one. The car and the route it follows first, which can bring
// another kind's values (followKind); then a new spacing or size, the player's or that kind's: the arrows and hints out
// fade and new ones are laid at it; then a new tilt: every chevron on the route is posed anew where it lies. Then
// whether the arrows are wanted, the line ahead (the route smoothed) and the car's front; with Nudge Me Over the nudge
// watch on the line ahead, and while there is a nudge the nudge line, its stretch held closely; then
// probe::stepArrows on that line with the slide rule of the Lane Changes row, which takes an arrow away as the car's
// front reaches its near end (half the chevron's length before its middle), slides those the route moved a little, and
// gives up those it moved further; with Nudge Me Over, when the game's route jumped or the nudge ended, a domino from
// the car if none runs (probe::startDomino); then the hints (probe::stepNear), on the stretch the last look along the
// whole route found, smoothed, held against the line ahead; then the wave, the turn of probing again under chevrons
// laid with no ground found, and the evidence when its time comes. While the arrows are not wanted, every arrow and
// hint out is given up at once, to fade out over kIdleFade, and both runs are stepped with no line and no stretch:
// nothing is laid until they are wanted again. kAimMax slides may be aimed in a tick, the arrows' and the hints'
// together.
void arrowsStep(double now) {
    g_aimsLeft = probe::kAimMax;
    if (!(frameTime() > 0.f)) {
        if (g_wave.when >= 0) g_wave.when += g_tickInterval;
        if (g_nudge.when >= 0) g_nudge.when += g_tickInterval;
        g_idle = probe::Idle{};
        return;
    }
    ChevronProps props{now, false}, hintProps{now, true};
    const Entity ped = playerPed();
    bool newEnd = false;
    if (!ped.valid()) return;
    const Entity car = mover(ped);
    const Vector3 at = coords(car);
    const probe::V3 here{at.x, at.y, at.z};
    if (!readArrowRoute(&newEnd, now, here)) return;
    if (g_layAgain) {
        g_layAgain = false;
        const int n = int(g_run.arrows.size()), h = int(g_near.arrows.size());
        probe::giveUpAll(g_run, now);
        probe::giveUpAll(g_near, now);
        g_arrowWindow.gaveUp += n;
        g_arrowTotal.gaveUp += n;
        plog("route arrows: now %d m apart, size %.1f: %d arrow(s) and %d hint(s) fade out, laid again",
             inEffect().spacing, inEffect().size, n, h);
    }
    if (g_poseAgain) {  // every chevron on the route takes the new tilt where it lies, on the ground it has
        g_poseAgain = false;
        int posed = 0;
        for (const probe::ArrowRun* run : {&g_run, &g_near})
            for (const probe::PlacedArrow& a : run->arrows) {
                Chevron& c = g_chevrons[a.prop];
                posed += moveChevron(c, a.pos, a.dir, overRoute(c.lies, a.pos.z));
            }
        plog("route arrows: now tilted %d degrees: %d chevron(s) posed anew", inEffect().tilt, posed);
    }
    const Settings& set = inEffect();  // read after the route: a route of another kind brings its values in this tick
    logRouteSlots(now, here);
    probe::waveStep(g_wave, set.pulse == kPulseMatch, here, now, set.spacing);
    if (set.pulse != g_pulseSaid) {
        g_pulseSaid = set.pulse;
        plog("route arrows: pulse: %s", kPulseLabels[g_pulseSaid]);
    }
    // A new route (one appears where there was none, or its destination moves) or a row that changed starts the watch
    // anew, as a pause does, so that the arrows show for kIdleAfter even while the car stands.
    const char* const anew = newEnd || (g_arrowsWaiting && g_line.pts.size() >= 2) ? "a new route"
                             : g_rowsTouched                                     ? "a setting changed"
                                                                                 : nullptr;
    g_rowsTouched = false;
    if (anew) g_idle = probe::Idle{};
    const bool stopped = probe::idleStep(g_idle, here, now);
    const char* const notWanted = set.vehicleOnly && car == ped ? kOnFoot
                                  : set.fadeStopped && stopped  ? kStopped
                                                                : nullptr;
    if (notWanted) {
        const int n = int(g_run.arrows.size()), h = int(g_near.arrows.size());
        probe::giveUpAll(g_run, now, probe::kIdleFade);
        probe::giveUpAll(g_near, now, probe::kIdleFade);
        g_arrowWindow.gaveUp += n;
        g_arrowTotal.gaveUp += n;
        if (notWanted != g_notWanted) plog("route arrows: not wanted (%s): %d arrow(s) and %d hint(s) fade out", notWanted, n, h);
    } else if (g_notWanted) {
        plog("route arrows: wanted again (%s)", anew ? anew : g_notWanted == kOnFoot ? "in a vehicle" : "moving");
    }
    g_notWanted = notWanted;
    // The reach in effect, logged when it changes, and at a start when the spacing cuts the Distance row's short.
    const int reachM = reachNow();
    const float spacing = float(set.spacing), reach = float(reachM);
    if (reachM != g_reachSaid) {
        g_reachSaid = reachM;
        if (g_reachSaid < set.reach)
            plog("route arrows: the arrows reach %d m ahead: %d arrows %d m apart go no further (Distance: %d m)",
                 g_reachSaid, probe::kArrowMost - 3, set.spacing, set.reach);
        else plog("route arrows: the arrows reach %d m ahead", g_reachSaid);
    }
    // The line ahead: the route as read, with the part the game trimmed off it behind the car, its lane steps eased,
    // smoothed. The arrows lie on it, or with Nudge Me Over and a nudge, on it bent towards the car over the stretch
    // nearest it. The nearest lane step ahead is logged when it is another than the one before (none was ahead, or it
    // lies kStepAnother further ahead than that one did), no sooner than kStepSay after the last: until then it waits.
    std::swap(g_lineKept, g_lineKeptWas);
    const probe::Eased eased =
        probe::lineAhead(g_lineKeptWas, g_line, here, reach, g_lineKept, g_lineEased, g_lineAhead, g_smoothWork);
    const probe::RouteLine& line = notWanted ? kNoLine : g_lineAhead;
    const bool stepAhead = !notWanted && eased.side != 0;
    const bool another = stepAhead && (g_stepAhead < 0 || eased.ahead > g_stepAhead + kStepAnother);
    const bool say = another && now - g_stepSaid >= kStepSay;
    if (say) {
        g_stepSaid = now;
        const char* way = eased.side > 0 ? "left" : "right";
        if (eased.over > 0)
            plog("route arrows: lane step: the game's route moves %.1f m to the %s within %.0f m of road, %.0f m "
                 "ahead: eased over %.0f m",
                 std::fabs(eased.side), way, eased.run, eased.ahead, eased.over);
        else
            plog("route arrows: lane step: the game's route moves %.1f m to the %s within %.0f m of road, %.0f m "
                 "ahead: left as it is (the road turns too near it)",
                 std::fabs(eased.side), way, eased.run, eased.ahead);
    }
    if (say || !another) g_stepAhead = stepAhead ? eased.ahead : -1.0;
    if (!notWanted) g_arrowWindow.steps = std::max(g_arrowWindow.steps, eased.eased);
    const probe::RouteLine* arrowLine = &line;
    probe::Nudge nudge{};
    double tight = 0;  // the stretch whose arrows are held closely: the nudge's
    const bool nudgedBefore = g_nudged;
    if (set.lane != kLaneNudge || notWanted || g_line.pts.size() < 2 || g_lineAhead.pts.size() < 2) {
        newNudgeWatch();
    } else {
        nudge = probe::nudgeStep(g_nudge, g_lineAhead, here, now);
        logNudge(nudge, now);
        if (nudge.off != 0) {
            probe::nudgeLine(g_lineAhead, probe::project(g_lineAhead, here).along, nudge, g_nudgeLine);
            arrowLine = &g_nudgeLine;
            tight = nudge.back;
        }
    }
    g_nudged = nudge.off != 0;
    const probe::SlideRule& rule = set.lane == kLaneCalm ? probe::kSlideCalm : probe::kSlideDomino;
    const double nose = probe::goneAt(carNose(car), set.size);
    const probe::ArrowTick r = probe::stepArrows(g_run, *arrowLine, rule, tight, here, spacing, reach, nose, now, props);
    if (r.beside > 0) {
        g_arrowWindow.beside += r.beside;
        if (!g_evidence.beside) {
            g_evidence.beside = true;
            plog("route arrows: the first arrow laid beside the route: %.1f m to the %s of it, in line with the last "
                 "arrow, which waits to move over",
                 std::fabs(r.besideLeft), r.besideLeft > 0 ? "left" : "right");
        }
    }
    if (r.stacked) {
        ++g_arrowWindow.stacked;
        if (!g_evidence.stacked) {
            g_evidence.stacked = true;
            plog("route arrows: the route passes over or under the car here: its place on the route is taken on its "
                 "own level");
        }
    }
    if (r.otherLevel && !g_evidence.otherLevel) {
        g_evidence.otherLevel = true;
        plog("route arrows: the first arrow whose place on the route lies on another level (%.1f m %s it): given up "
             "with those after it, not moved there",
             std::fabs(r.levelBy), r.levelBy > 0 ? "above" : "below");
    }
    // The game's route jumped: the arrows of the stretch lie a little off the route when it jumps to the car, and with
    // none further off than kSlideFrom beyond them no domino has started that would take them along. The same when the
    // nudge has ended: the arrows of its stretch that had not followed its last steps (each under kSlideNear) lie up to
    // kSlideFrom off the route, no longer held closely.
    if (nudge.jumped != 0 || (nudgedBefore && nudge.off == 0)) probe::startDomino(g_run);
    // The route moved under the arrows: the game's route jumped sideways at the car (Nudge Me Over sees it), or arrows
    // came to lie off their place while there was no nudge, in this tick or the last (the stretch's arrows lag behind a
    // nudge that changes fast, and lie off the route as one ends).
    if (nudge.jumped != 0 || (r.off > 0 && g_arrowsOff == 0 && nudge.off == 0 && !nudgedBefore)) {
        ++g_arrowWindow.slides;
        ++g_arrowTotal.slides;
        const double me = probe::project(*arrowLine, here).along;
        const double reaches = g_run.arrows.empty() ? 0.0 : probe::project(*arrowLine, g_run.arrows.back().pos).along - me;
        plog("route arrows: the route moved: %d of %d arrow(s) are up to %.1f m off it, those from %.0f to %.0f m ahead; the arrows reach %.0f m",
             r.off, int(g_run.arrows.size()), r.offMost, r.off > 0 ? r.offFrom : 0.0, r.off > 0 ? r.offTo : 0.0, reaches);
    }
    g_arrowsOff = r.off;
    if (r.gaveUp > 0) {
        g_arrowWindow.gaveUp += r.gaveUp;
        g_arrowTotal.gaveUp += r.gaveUp;
        if (r.noRoute) plog("route arrows: no route: %d arrow(s) fade out", r.gaveUp);
        else plog("route arrows: the route changed: %d arrow(s) fade out, laid again on the new route", r.gaveUp);
    }
    g_arrowsWaiting = g_line.pts.size() < 2;
    g_arrowsShort = r.starved;
    // The hints. A look along the whole route every kNearScan finds the stretch beyond where the arrows end (from
    // probe::nearFrom on, with the car's place along the route as read) that passes nearest the car (held against the
    // one the look before found, which keeps its buffers), with the row on and a line ahead; else there is none, and
    // after kRouteSettle the hints out are given up. The hints lie on that stretch smoothed as a part of the whole route,
    // so that its ends are smoothed as the route there is. At each look every hint's slot is checked too, as the wave
    // checks the arrows'.
    int lost = 0;
    const double me = probe::project(g_line, here).along, aheadTo = probe::project(g_lineAhead, here).along + reach;
    if (now >= g_nearLookAt) {
        g_nearLookAt = now + probe::kNearScan;
        for (const std::vector<probe::PlacedArrow>* list : {&g_near.arrows, &g_near.leaving})
            for (const probe::PlacedArrow& a : *list) lost += !iconOurs(g_chevrons[a.prop].slot, g_chevrons[a.prop].at);
        double along = 0, start = 0;
        if (!set.hints || g_line.pts.size() < 2) {
            probe::lineClear(g_nearLine);
            probe::lineClear(g_nearSmooth);
        } else if (readWholeRoute()) {
            std::swap(g_nearLine, g_nearWas);
            probe::lineClear(g_nearSmooth);
            if (probe::nearStretch(g_wholeRoute, here, probe::nearFrom(me, reach), g_nearLine, &along, &g_nearWas, &start)) {
                g_nearAhead = along - me;
                probe::lineClear(g_wholeLine);
                for (const probe::V3& p : g_wholeRoute) probe::lineAdd(g_wholeLine, p);
                probe::smoothLine(g_wholeLine, g_nearSmooth, g_smoothWork, start,
                                  start + std::min(probe::lineLength(g_nearLine), kNearSmoothMost));
            }
        }
    }
    probe::stepNear(g_near, notWanted ? kNoLine : g_nearSmooth, line, aheadTo, here, spacing * probe::kNearSpacing, now, hintProps);
    const int nearOut = int(g_near.arrows.size() + g_near.leaving.size());
    if (nearOut > 0 && g_nearOut == 0 && now - g_nearSeenAt >= kNearSayEvery) {
        g_nearSeenAt = now;
        plog("route arrows: nearby route: a later part of the route passes %.0f m from the car, %.0f m further along it",
             probe::project(g_nearLine, here).off, g_nearAhead);
    }
    if (nearOut == 0 && g_nearOut > 0 && now - g_nearGoneAt >= kNearSayEvery) {
        g_nearGoneAt = now;
        plog("route arrows: nearby route: none now");
    }
    g_nearOut = nearOut;
    // The wave: a pulse is a state change and the size again, as the game does it (the change clears the size). It runs
    // over the arrows on the route; one fading out is not pulsed, but it is checked at its pulse's time as they are.
    // Hints never pulse. A chevron whose slot is no longer ours shows that the game cleared its icons (a new session):
    // every arrow and hint goes, and the next ticks lay them again. With the Pulse row off, the pulses' times still come
    // and are checked, but nothing is sent: switched on again, each arrow pulses at its next time, with none owed.
    auto due = [&](const probe::PlacedArrow& a) {  // its pulse's time has come, and its slot is still ours
        Chevron& c = g_chevrons[a.prop];
        const int pulses = probe::pulseCount(g_wave.clock, c.phase);
        if (pulses <= c.pulses) return false;
        c.pulses = pulses;
        if (iconOurs(c.slot, c.at)) return true;
        ++lost;
        return false;
    };
    for (const probe::PlacedArrow& a : g_run.arrows) {
        if (!due(a) || set.pulse == kPulseOff) continue;
        const int slot = g_chevrons[a.prop].slot;
        iconState(slot, kIconPulse);
        iconNumber(slot, set.size);
    }
    for (const probe::PlacedArrow& a : g_run.leaving) due(a);
    if (lost) {
        const int n = probe::recycleArrows(g_run, props) + probe::recycleArrows(g_near, hintProps);
        plog("route arrows: %d chevron(s) no longer in the game's icons: all %d recycled, laid again", lost, n);
    }
    groundAgain(now, here);
    if (g_evidence.laid && !g_evidence.coloursRead && now >= g_evidence.coloursAt) logFirstColours();
    if (g_evidence.moved && !g_evidence.moveRead && now >= g_evidence.movedAt + kSlideLookAfter) logFirstSlide();
}

// Every tick while the route arrows are on, timed; a summary line at most every 10 s, when anything was placed,
// hidden, slid, aimed, given up or set down, hints were placed or hidden, or a nudge was logged as begun. A call into
// the game's icons that failed switches them off, with a corner message, as they would otherwise vanish unexplained;
// the next tick's start is refused for it (startArrows). A new colour is set at once, paused or not (memory only): the
// game looks the names up each time it uses them, so the chevrons out change colour where they lie. Refused, the kind
// keeps the colour it had, and the State row says so.
void arrowsTick(double now) {
    noteIconFault();
    if (!g_arrowsOn) return;
    if (g_iconBroken) {
        endArrows("a call into the game's icons failed");
        showNotification("Route Arrows off: a call into the game's icons failed (see the log)");
        return;
    }
    if (g_colourDirty) {
        g_colourDirty = false;
        const int want = inEffect().colour;
        if (setChevronKind(&probe::kIconPresets[want])) g_kindHolds = want;
    }
    if (g_opacityDirty) {
        g_opacityDirty = false;
        applyOpacity();
    }
    const int asked = g_asksTotal.n;
    const double t0 = nowSec();
    arrowsStep(now);
    const double cost = nowSec() - t0;
    for (ArrowCount* c : {&g_arrowWindow, &g_arrowTotal}) {
        c->worst = std::max(c->worst, cost);
        c->sum += cost;
        ++c->ticks;
    }
    const int stepAsked = g_asksTotal.n - asked;
    if (g_asksFrom < 0 && stepAsked) g_asksFrom = now;
    if (!g_asksSaid && g_asksFrom >= 0 && now - g_asksFrom >= kAsksSayAfter) {
        g_asksSaid = true;
        const PageAsks& a = g_asksTotal;
        plog("route arrows: memory reads: %d page query(ies) so far took %.3f ms in all (the slowest %.3f ms); "
             "%d region(s) found readable are kept, and reads inside them ask nothing; this tick asked %d time(s)",
             a.n, a.sum * 1000.0, a.worst * 1000.0, probe::regionsHeld(g_regions), stepAsked);
    }
    ArrowCount& w = g_arrowWindow;
    const bool any = w.placed || w.hidden || w.slides || w.aimed || w.gaveUp || w.setDown || w.nudges || w.hintsPlaced || w.hintsHidden;
    if (now - w.since < 10.0 || !any) return;
    plog("route arrows: %d shown, %d hint(s)%s; in %.0f s %d placed, %d of them with no ground found, "
         "%d probe(s) with no slope given, %d set down, %d hidden, %d slide(s), %d aimed, %d given up, "
         "nudged %d time(s); hints %d placed, %d hidden; up to %d route points read a tick; "
         "tick worst %.3f ms, mean %.4f ms; %d borrowed height(s) off by %.2f m on average, %.2f at most; "
         "%d laid beside the route; the route over or under the car in %d tick(s); %d lane step(s) eased; "
         "%d page query(ies), %.3f ms in all",
         int(g_run.arrows.size()), int(g_near.arrows.size()), g_arrowsWaiting ? " (no route)" : "", now - w.since, w.placed, w.noGround,
         w.noSlope, w.setDown, w.hidden, w.slides, w.aimed, w.gaveUp, w.nudges, w.hintsPlaced, w.hintsHidden, w.points, w.worst * 1000.0,
         w.sum / w.ticks * 1000.0, w.borrowedDown, w.borrowedDown ? w.borrowedOff / w.borrowedDown : 0.0,
         w.borrowedOffMost, w.beside, w.stacked, w.steps, g_asksWindow.n, g_asksWindow.sum * 1000.0);
    w = ArrowCount{};
    w.since = now;
    g_asksWindow = PageAsks{};
}

// What the rows ask for, done. With every kind's Show Arrows off the arrows end; with one on they start once the guards
// have passed and the game holds our chevron kind, and a start that is refused logs one line, which the State row shows
// too, and is not tried again until a Show Arrows row is switched.
void followRows() {
    if (!solo::anyArrowsOn(g_sets)) return endArrows("switched off");
    if (g_arrowsOn || g_arrowsRefused || !g_iconsSeen) return;
    g_arrowsRefused = startArrows();
    if (g_arrowsRefused) plog("route arrows: not started: %s", g_arrowsRefused);
}

// As a fresh start of the plugin: every setting as its row starts, nothing out, every chevron record free, no region of
// the game's memory kept and no page query counted. Its one caller is the start (solo.inc), before the rows are handed
// the ini's values.
void resetState() {
    g_guard = 0;
    g_blockReason[0] = 0;
    g_iconsSeen = false;
    g_base = 0;
    g_prevTick = g_tickInterval = 0;
    for (int k = 0; k < kRouteKinds; ++k) {
        g_sets[k] = Settings{};
        g_sets[k].colour = solo::kColourDefaults[k];
    }
    g_colourDirty = g_layAgain = g_poseAgain = g_opacityDirty = g_rowsTouched = false;
    g_arrowsRefused = nullptr;
    g_arrowsOn = g_arrowsWaiting = g_arrowsShort = g_routeEndKnown = false;
    g_slotChoice = probe::SlotChoice{};
    g_routeAt = 0;
    g_slotSaid = 0;
    g_kindHolds = -1;
    g_routeKind = kRouteWaypoint;
    g_notWanted = nullptr;
    g_run = probe::ArrowRun{};
    g_near = probe::ArrowRun{};
    g_arrowsOff = 0;
    newNudgeWatch();
    g_aimsLeft = 0;
    for (probe::RouteLine* l :
         {&g_line, &g_lineKept, &g_lineKeptWas, &g_lineEased, &g_lineAhead, &g_nudgeLine, &g_nearLine, &g_nearWas,
          &g_nearSmooth, &g_wholeLine})
        probe::lineClear(*l);
    g_wholeRoute.clear();
    g_smoothWork.clear();
    for (Chevron& c : g_chevrons) c.slot = -1;  // g_iconBroken stays: a call into the game that failed is not tried again
    g_nose = probe::kNoseDefault;
    g_noseOf = Entity{};
    g_noseIn = g_noseBroken = false;  // the car's size may be asked for again in the next run
    probe::regionsDrop(g_regions);
    g_asksWindow = g_asksTotal = PageAsks{};
    g_asksFrom = -1;
    g_asksSaid = false;
}

// ---- the tick, the rows' setters, the State text ----------------------------------------------------------------------
void onTick() {
    const double t = nowSec();
    g_tickInterval = g_prevTick > 0 ? t - g_prevTick : 0.0;
    g_prevTick = t;
    try {
        if (g_guard == 0) {
            runGuards();
            g_guardAt = t;
        }
        // Once the game holds our chevron kind (at once after a plugin reload; a cold start may tick before that): an
        // earlier run that the guard stopped for faults may have left the kind set for the route arrows, and one that
        // a plugin reload ended left its chevrons, hidden, in the game's icons: the kind goes back first (memory
        // only), then those chevrons go, before anything of this run's exists.
        uintptr_t kind = 0;
        if (g_guard == 1 && !g_iconsSeen && !kindDefinition(kIconChevronB, &kind)) {
            g_iconsSeen = true;
            plog("route arrows: the game holds our chevron kind, %.1f s after the guards passed", t - g_guardAt);
            setChevronKind(nullptr);
            iconSweep();
        }
        followRows();
        arrowsTick(t);
    } catch (...) {  // nothing C++ may leave the tick
        plog("unexpected error in the tick");
    }
}

// The rows' setters only store a value and mark what the tick has to do: none of them calls the game. The menu calls
// them (solo.inc's applyRow) for one kind of route (kind: a RouteKind): at the start with the ini's values, before the
// first tick's guards, and then at each change. The value goes into that kind's values; only a change of the values in
// effect (g_routeKind's) marks anything for the tick, and another kind's take effect when the arrows follow a route of
// that kind (followKind). A value outside its row's range, which the menu never hands out, changes no setting. Every
// call, whichever kind it is for and the first with the ini's value included, starts the watch for standing still anew,
// so that the arrows show while the user changes how they look, even standing.
// The kind of the route followed switched off: that route is not waited for (probe::routeSlot's kSlotFallAfter, for a
// slot the game empties for a moment), so that another kind's route, where there is one, is followed at the next tick.
void onArrowsRow(int kind, bool on) {
    g_rowsTouched = true;
    g_sets[kind].arrows = on;
    g_arrowsRefused = nullptr;  // a kind switched off, or on again: a start that was refused is tried again
    if (!on && kind == g_routeKind) g_slotChoice = probe::SlotChoice{};
}
// A new colour while the arrows are on and follow a route of its kind: the tick sets the chevron kind to it.
void onColour(int kind, int picked) {
    int& colour = g_sets[kind].colour;
    g_rowsTouched = true;
    if (picked < 0 || picked >= probe::kIconPresetCount || picked == colour) return;
    colour = picked;
    if (kind == g_routeKind) g_colourDirty = g_arrowsOn;
}
// A new opacity while the arrows are on and follow a route of its kind: the tick sets every chevron's strength to it.
void onOpacity(int kind, int percent) {
    Settings& s = g_sets[kind];
    g_rowsTouched = true;
    if (percent < solo::kOpacityLeast || percent > solo::kOpacityMost || percent == s.opacity) return;
    s.opacity = percent;
    if (kind == g_routeKind) g_opacityDirty = g_arrowsOn;
}
// A new tilt while the arrows are on and follow a route of its kind: the tick poses every chevron on the route anew.
void onTilt(int kind, int degrees) {
    Settings& s = g_sets[kind];
    g_rowsTouched = true;
    if (degrees < 0 || degrees > probe::kChevronTiltMost || degrees == s.tilt) return;
    s.tilt = degrees;
    if (kind == g_routeKind) g_poseAgain = g_arrowsOn;
}
// A new size or spacing while the arrows are on and follow a route of its kind: the tick lays them again.
void onSize(int kind, float size) {
    Settings& s = g_sets[kind];
    g_rowsTouched = true;
    if (!(size >= probe::kChevronSizeLeast && size <= probe::kChevronSizeMost) || size == s.size) return;
    s.size = size;
    if (kind == g_routeKind) g_layAgain = g_arrowsOn;
}
void onSpacing(int kind, int metres) {
    Settings& s = g_sets[kind];
    g_rowsTouched = true;
    if (metres < probe::kArrowSpacingLeast || metres > probe::kArrowSpacingMost || metres == s.spacing) return;
    s.spacing = metres;
    if (kind == g_routeKind) g_layAgain = g_arrowsOn;
}
// A new distance takes effect as the car drives: no arrow is laid beyond a shorter one, and those out stay until passed.
void onDistance(int kind, int metres) {
    g_rowsTouched = true;
    if (metres >= probe::kArrowReachLeast && metres <= probe::kArrowReachMost) g_sets[kind].reach = metres;
}
// A new way to pulse takes effect at the next tick: the wave's clock runs on from where it is, at the new pace.
void onPulse(int kind, int picked) {
    g_rowsTouched = true;
    if (picked >= 0 && picked < kPulseChoices) g_sets[kind].pulse = picked;
}
// A new way to follow lane changes takes effect at the next tick: the arrows slide to where it puts them.
void onLane(int kind, int picked) {
    g_rowsTouched = true;
    if (picked >= 0 && picked < kLaneChoices) g_sets[kind].lane = picked;
}
// The switches the tick reads as it goes (Nearby Route Hints at the next look along the route, Only In A Vehicle, Fade
// When Stopped). setting: the row's, in its kind's values.
void onSetting(bool& setting, bool on) {
    g_rowsTouched = true;
    setting = on;
}

// The State text. The arrows' count names the kind of the route they follow first: "Mission route: 48 arrows".
void stateText(char* out, size_t cap) {
    const char* colour = g_kindHolds == inEffect().colour ? ""
                         : g_kindHolds < 0              ? " (in the race's pink: see the log)"
                                                        : " (colour not changed: see the log)";
    const int arrows = int(g_run.arrows.size()), hints = int(g_near.arrows.size());
    const char* const route = solo::kKindNames[g_routeKind].route;
    char shown[64];
    if (hints) snprintf(shown, sizeof shown, "%s route: %d arrows, %d hints", route, arrows, hints);
    else snprintf(shown, sizeof shown, "%s route: %d arrows", route, arrows);
    if (g_guard == 0) snprintf(out, cap, "Starting");
    else if (g_guard < 0) snprintf(out, cap, "Blocked: %s", g_blockReason);
    else if (!g_iconsSeen) snprintf(out, cap, "Waiting for the game");
    else if (!g_arrowsOn && g_arrowsRefused) snprintf(out, cap, "Not started: %s", g_arrowsRefused);
    else if (!g_arrowsOn) snprintf(out, cap, "Off");
    else if (g_notWanted) snprintf(out, cap, "Hidden: %s%s", g_notWanted, colour);
    else if (g_arrowsWaiting) snprintf(out, cap, "Waiting for a route%s", colour);
    else if (g_arrowsShort) snprintf(out, cap, "%s, the game has no chevron to spare%s", shown, colour);
    else snprintf(out, cap, "%s%s", shown, colour);
}

#include "solo.inc"

}  // namespace

// Attached: the script and the key handler are registered with ViceHook; nothing else happens before the script's
// first frame (solo.inc). Detached, by a plugin reload (Insert), the only way the plugin is freed while the game runs:
// both are unregistered, then a change in the menu not yet saved is written (file calls only), the route arrows hide
// what they can, and the log closes. Each of those three has its own flag, unset until the script's first frame has
// run, and the arrows are not touched before the game was seen to hold our chevron kind (after the guards, so its base
// is known): none was made. Nothing at all when the process is ending (reserved set): the game goes with all of it.
extern "C" BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        scriptRegister(module, soloMain);
        keyboardHandlerRegister(soloKey);
        return TRUE;
    }
    if (reason != DLL_PROCESS_DETACH || reserved) return TRUE;
    keyboardHandlerUnregister(soloKey);
    scriptUnregister(module);
    if (g_unsaved) saveNow(false);
    if (g_iconsSeen) arrowsUnloaded();
    if (g_log) fclose(g_log);
    g_log = nullptr;
    return TRUE;
}
