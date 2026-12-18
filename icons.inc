// The game's own icons: the race's chevrons, which the route arrows lay on the road. Not a header: route_probe.cpp
// includes this text inside its namespace, and it uses that file's plog, readMem, readVal and g_base.
//
// What the reads of the game's code and of the running game on 2026-12-14 found, and 0.5.0's Chevron Test confirmed. A
// race does not place chevron props: it asks a small icon system inside the game's image for them. The system has 128
// slots, six kinds of icon and its own lock, which every one of its functions takes, so the tick may call them. A row's
// chevron is created, put in the "shown" state and given its size (3); once a second it is put in the "pulse" state,
// 0.1 s after the one before it, and given its size again. Made by us with no rotation of its own, a chevron points
// along the request's x with its thin side along its y, so it lies flat when y is up; the call once taken for a colour
// turns the model instead and is not used. A slot's strength, set by one more function, multiplies two of each part's
// tracks every frame: it is the fade (seen on screen in 0.6.0). No call sets an icon's colour. Each kind's tracks hold
// colour names, and the game looks every name up in its colour table each time it uses it; the second single-chevron
// kind, which the game was not seen to use, has its own 12, shared with no other kind. Pointing those at the names of a
// colour preset (probe::kIconPresets; the minimap route's colours unless the Colour row says otherwise) colours our
// chevrons and leaves the race's own as they are. That kind differs from the race's in one more place, its kick: in the
// pulse and shown states its first track throws the chevron a quarter of a metre back along the way it points and lets
// it creep forward again over 0.4 s, which showed as a twitch at every pulse (2026-12-14); the race's kind has 0 there,
// and so does ours while the route arrows are on.
//
// No call moves an icon either, but the game's per-frame update builds every part's place in the world afresh from the
// slot's own transform (the model's axes and its place, which create copies from the request), so writing those 64
// bytes moves a chevron on the next frame. The log's "first slide" line shows whether a move took.
//
// A plugin reload (ViceHook's Insert) frees the plugin with no shutdown, at a time when no call into the game may be
// made: our chevrons are then hidden where they lie (strength 0, written into their slots) and the kind is put back,
// and the next run's first tick takes away every icon of our kind before it makes any (iconSweep).

// ---- where things are (RVAs of game build 1794606036) ------------------------------------------------------------------
constexpr uintptr_t kIconSlotsRva = 0x914B7E0;   // the slots, kIconSlot bytes each
constexpr uintptr_t kIconFreeRva = 0x914B3D0;    // dword: the first free slot, kIconSlots when there is none
constexpr uintptr_t kIconsInUseRva = 0x914B5D8;  // dword: the icons in use
constexpr int kIconSlots = 128;
constexpr uint32_t kIconSpare = 32;  // slots left for the game's own races and markers: we never take the last of these
// In a slot: the definition pointer (null = free), its transform (the model's x, y and z, then its place, a vec4 each:
// what create copies from the request's x .. at), that place on its own, its strength (1 at creation), its parts.
constexpr uintptr_t kIconSlot = 0x150, kIconTransform = 0xF0, kIconPlace = 0x120, kIconStrength = 0x134, kIconParts = 0x148;
// In a part: the current value of its colour and of its second colour, four floats from 0 to 1 each; and where the
// per-frame update put it in the world, three floats.
constexpr uintptr_t kIconPartColour = 0x10, kIconPartSecondColour = 0x70, kIconPartWorld = 0x1E0;
constexpr float kIconSamePlace = 0.01f;  // metres: a slot whose place is this close to the one we gave is ours

constexpr uintptr_t kIconCreateRva = 0x39F9760;  // int (const IconDesc*): the slot, or -1
constexpr uintptr_t kIconNumberRva = 0x39F9E60;  // void (int slot, float, int part)
constexpr uintptr_t kIconStateRva = 0x39F4780;   // void (int slot, const IconStates*): copies the list
constexpr uintptr_t kIconRemoveRva = 0x39F4620;  // void (int slot, bool later, u32 exit state or 0, bool free the slot)
constexpr uintptr_t kIconFadeRva = 0x39FA040;    // void (int slot, float strength): checks only that slot <= 127
struct Sig { uintptr_t rva; size_t len; uint8_t bytes[8]; };
// One instruction inside each, the one that loads the lock's address: it differs from function to function.
const Sig kIconSigs[5] = {
    {0x39F9786, 7, {0x48, 0x8D, 0x0D, 0x63, 0x70, 0x76, 0x05}},  // create
    {0x39F9E78, 7, {0x48, 0x8D, 0x0D, 0x71, 0x69, 0x76, 0x05}},  // set the number
    {0x39F4792, 7, {0x48, 0x8D, 0x0D, 0x57, 0xC0, 0x76, 0x05}},  // change state
    {0x39F4630, 7, {0x48, 0x8D, 0x0D, 0xB9, 0xC1, 0x76, 0x05}},  // remove
    {0x39FA04D, 7, {0x48, 0x8D, 0x0D, 0x9C, 0x67, 0x76, 0x05}},  // set the strength
};

constexpr uint32_t kIconChevron = 0xC7928B7E;   // one chevron: what the race's rows are made of; never written
constexpr uint32_t kIconChevronB = 0x6538C6CC;  // one chevron, the same data in its own memory, not seen in use: ours
constexpr uint32_t kIconShown = 0xB68B7FF0;     // the state a row's chevron is created in
constexpr uint32_t kIconPulse = 0x622421C8;     // the state the wave puts it in

struct IconDesc {  // what create reads
    uint32_t kind, pad[3];
    float x[4], y[4], z[4], at[4];
};
static_assert(sizeof(IconDesc) == 0x50 && offsetof(IconDesc, x) == 0x10 && offsetof(IconDesc, at) == 0x40, "icon request layout");
// The transform: x .. at, 64 bytes in a row in the request and in the slot, which ends in the place.
constexpr size_t kIconTransformSize = offsetof(IconDesc, at) + sizeof(IconDesc::at) - offsetof(IconDesc, x);
static_assert(kIconTransformSize == 64 && kIconTransform + offsetof(IconDesc, at) - offsetof(IconDesc, x) == kIconPlace,
              "icon transform layout");
struct IconStates {  // what change-state reads: a list of state names
    uint32_t room, count;
    const uint32_t* names;
    uint8_t flag;
};
static_assert(offsetof(IconStates, count) == 4 && offsetof(IconStates, names) == 8 && offsetof(IconStates, flag) == 0x10,
              "icon state list layout");

// The kinds' data. The table of kinds: name +0, definition +8, 16 bytes each, and its count (a word). In a definition:
// the part count +0xC and an array of part record pointers +0x10. In a part record: its states +0x48 (name +0, track set
// +8, 16 bytes each) and their count (a word) +0x50. A track set holds nine tracks of 16 bytes (key count +4, keys +8),
// of which 0 is the kick and 5 and 6 are colours. A key is 0x18 bytes: a colour track's has two colour names at +0x10
// and +0x14, the kick's its first value, a float, at +0x10.
constexpr uintptr_t kIconKindsRva = 0x914B398, kIconKindCountRva = 0x914B3A0;
constexpr uintptr_t kIconKindEntry = 0x10, kIconKindDef = 0x8;
constexpr uintptr_t kIconDefPartCount = 0xC, kIconDefParts = 0x10;
constexpr uintptr_t kIconPartStates = 0x48, kIconPartStateCount = 0x50, kIconStateEntry = 0x10, kIconStateTracks = 0x8;
constexpr uintptr_t kIconTrack = 0x10, kIconTrackCount = 0x4, kIconTrackKeys = 0x8;
constexpr uintptr_t kIconKickTrack = 0, kIconColourTracks[2] = {5, 6};
constexpr uintptr_t kIconKey = 0x18, kIconKeyNameA = 0x10, kIconKeyNameB = 0x14, kIconKeyValue = 0x10;
// What the walk accepts, well above what was read on 2026-12-14 (6 kinds; 1 part, 3 states and 2 keys a track at most).
constexpr uint16_t kIconKindsMost = 64, kIconStatesMost = 16;
constexpr uint32_t kIconKeysMost = 8;

// What the route arrows change in kind kIconChevronB besides its colour names (probe::kIconPresets, by place): the
// value from the game's to ours, and back.
struct IconSwap { uint32_t game, ours; };
// The kick: how far the chevron is thrown back along the way it points (the float 0.25, about a quarter of a metre on
// screen) -> 0, as in the race's kind. Two were read on 2026-12-14: one key in the pulse state and one in the shown
// state.
constexpr IconSwap kIconKick{0x3E800000, 0x00000000};
// 12 colour names were read on 2026-12-14: the base 7 times, the light 4, the flash once (probe::kIconNamePlaces).
constexpr size_t kIconNameSpots = 12, kIconKickSpots = 2, kIconKindSpots = kIconNameSpots + kIconKickSpots;
static_assert(std::size(probe::kIconNamePlaces) == kIconNameSpots, "a place for every colour name");

// The game's pointer to its colour manager, whose colour table the game looks every colour name up in each time it uses
// one. The route arrows only read it, to check that a preset's names are there and to log their colours.
constexpr uintptr_t kColourMgrRva = 0x74F8AF0;
// The colour table, through kColourMgrRva: its records +0x28, their count (a word) +0x30, the variant in use +0x50. A
// record is 0x14 bytes: its name, then its colour in each variant, packed as 0xAABBGGRR.
constexpr uintptr_t kColourRecords = 0x28, kColourCount = 0x30, kColourVariant = 0x50, kColourRecord = 0x14;
constexpr uint32_t kColourVariants = 4;
constexpr uint16_t kColourMost = 4096;  // a count above this makes no sense (2026-12-14: 1010)

bool g_iconIn = false;      // one of the game's icon functions is being called, for the next tick to blame after a fault
bool g_iconBroken = false;  // one faulted: none is called again while the game runs
bool g_iconSlotsWritable = false;  // the slots' pages, as checked at this start of the route arrows: iconWrite may write

uintptr_t iconSlotAt(int slot) { return g_base + kIconSlotsRva + uintptr_t(slot) * kIconSlot; }

// The slot still holds the icon we made: something in it, at the place we gave. A slot the game emptied behind our back
// (a new session) and gave to an icon of its own must not be touched.
bool iconOurs(int slot, const float at[3]) {
    uint64_t def = 0;
    float held[3] = {};
    if (slot < 0 || slot >= kIconSlots || !readVal(iconSlotAt(slot), &def) || !def) return false;
    if (!readMem(iconSlotAt(slot) + kIconPlace, held, sizeof held)) return false;
    for (int k = 0; k < 3; ++k)
        if (!(std::fabs(held[k] - at[k]) < kIconSamePlace)) return false;
    return true;
}

// The game can spare a slot: one is free, and taking it leaves the game kIconSpare. inUse: the icons in use, as read.
bool iconRoom(unsigned* inUse) {
    uint32_t freeHead = 0, used = 0;
    const bool read = readVal(g_base + kIconFreeRva, &freeHead) && readVal(g_base + kIconsInUseRva, &used);
    *inUse = used;
    return read && freeHead < uint32_t(kIconSlots) && used < uint32_t(kIconSlots) - kIconSpare;
}

bool iconSigsOk() {
    bool ok = true;
    uint8_t found[8];
    for (const Sig& s : kIconSigs)
        if (!readMem(g_base + s.rva, found, s.len) || std::memcmp(found, s.bytes, s.len)) {
            plog("route arrows: the game's code at +0x%llX is not the one this was written for", (unsigned long long)s.rva);
            ok = false;
        }
    return ok;
}

// A tick that died inside one of the game's icon functions left g_iconIn set. Nothing is asked of the game's icons after
// that, so the chevrons already made stay out, and their slots stay taken, until the game restarts or a plugin reload's
// next run takes them away. Every way into the route arrows' icon work calls this first.
void noteIconFault() {
    if (!g_iconIn) return;
    g_iconIn = false;
    g_iconBroken = true;
    plog("route arrows: a call into the game's icons failed; none is made again until the game restarts");
}

// ---- the five calls: the only calls into the game's icon code -----------------------------------------------------------
// None is made once one has failed, nor for a slot outside the table.
bool iconCallable(int slot) { return !g_iconBroken && slot >= 0 && slot < kIconSlots; }

int iconCreate(const IconDesc& d) {
    if (g_iconBroken) return -1;
    g_iconIn = true;
    const int slot = reinterpret_cast<int (*)(const IconDesc*)>(g_base + kIconCreateRva)(&d);
    g_iconIn = false;
    return slot;
}

void iconNumber(int slot, float n) {
    if (!iconCallable(slot)) return;
    g_iconIn = true;
    reinterpret_cast<void (*)(int, float, int)>(g_base + kIconNumberRva)(slot, n, 0);
    g_iconIn = false;
}

void iconState(int slot, uint32_t state) {
    if (!iconCallable(slot)) return;
    const IconStates list{1, 1, &state, 0};
    g_iconIn = true;
    reinterpret_cast<void (*)(int, const IconStates*)>(g_base + kIconStateRva)(slot, &list);
    g_iconIn = false;
}

// At once: not through a way-out state, and the slot goes back to the free list.
void iconRemove(int slot) {
    if (!iconCallable(slot)) return;
    g_iconIn = true;
    reinterpret_cast<void (*)(int, uint8_t, uint32_t, uint8_t)>(g_base + kIconRemoveRva)(slot, 0, 0, 1);
    g_iconIn = false;
}

// share: from 1 (fully shown) to 0.
void iconFade(int slot, float share) {
    if (!iconCallable(slot)) return;
    g_iconIn = true;
    reinterpret_cast<void (*)(int, float)>(g_base + kIconFadeRva)(slot, share);
    g_iconIn = false;
}

// ---- moving or hiding a chevron: writes into its slot, not calls --------------------------------------------------------
// Whether every slot lies in committed memory that takes a write, which iconWrite needs. Asked once per start of the
// route arrows, not once per move, which would cost the tick. The slots lie in the game image's data, whose pages show
// as copy-on-write until written (another page of it did under Wine, 2026-12-14) and may then split into regions of
// each kind, so the walk goes region by region and takes both. Logs why not.
bool checkIconSlots() {
    const uintptr_t lo = g_base + kIconSlotsRva, hi = lo + kIconSlots * kIconSlot;
    for (uintptr_t at = lo; at < hi;) {
        MEMORY_BASIC_INFORMATION mbi = {};
        if (VirtualQuery(reinterpret_cast<LPCVOID>(at), &mbi, sizeof mbi) != sizeof mbi) {
            plog("route arrows: the game's icon slots could not be queried at 0x%llX: the arrows fade out and are laid again where they would slide",
                 (unsigned long long)at);
            return false;
        }
        const uintptr_t start = reinterpret_cast<uintptr_t>(mbi.BaseAddress), end = start + mbi.RegionSize;
        if (mbi.State != MEM_COMMIT || (mbi.Protect != PAGE_READWRITE && mbi.Protect != PAGE_WRITECOPY) || at < start || at >= end) {
            plog("route arrows: the game's icon slots are not all writable (at 0x%llX: state 0x%lX, protect 0x%lX, region 0x%llX size 0x%llX): the arrows fade out and are laid again where they would slide",
                 (unsigned long long)at, mbi.State, mbi.Protect, (unsigned long long)start, (unsigned long long)mbi.RegionSize);
            return false;
        }
        at = end;
    }
    return true;
}

// n bytes from src at offset in the slot of one of our chevrons. A memory write, not a call into the game: no lock and
// no g_iconIn. The caller confirms with iconOurs just before that the slot holds our chevron. Nothing is written for a
// slot outside the table, after a fault, or when checkIconSlots did not pass at this start. Returns whether it wrote.
bool iconWrite(int slot, uintptr_t offset, const void* src, size_t n) {
    if (!g_iconSlotsWritable || !iconCallable(slot)) return false;
    std::memcpy(reinterpret_cast<void*>(iconSlotAt(slot) + offset), src, n);
    return true;
}

// Lays one of our chevrons elsewhere: d's transform (x .. at) into the slot, which the game's per-frame update draws it
// from on the next frame. Only floats are written, so a frame that reads the slot half-written shows the chevron a
// little out for that frame and cannot fault.
bool iconMove(int slot, const IconDesc& d) { return iconWrite(slot, kIconTransform, d.x, kIconTransformSize); }

// Hides one of our chevrons where it lies: its strength, which the game multiplies what shows of it by every frame,
// becomes 0, one aligned float. For the unload, which may not call the game's remove: the slot stays taken.
bool iconHide(int slot) {
    const float none = 0.f;
    return iconWrite(slot, kIconStrength, &none, sizeof none);
}

// ---- colours ------------------------------------------------------------------------------------------------------------
struct ColourTable { uintptr_t records; uint16_t count; uint32_t variant; };

// The game's colour table, unless its pointer, records, count or variant make no sense.
bool colourTable(ColourTable* t) {
    uintptr_t mgr = 0;
    return readVal(g_base + kColourMgrRva, &mgr) && mgr && readVal(mgr + kColourRecords, &t->records) && t->records &&
           readVal(mgr + kColourCount, &t->count) && t->count && t->count <= kColourMost &&
           readVal(mgr + kColourVariant, &t->variant) && t->variant < kColourVariants;
}

// The colour the table holds for a name in the variant in use; false when the name is not there.
bool colourOf(uint32_t name, uint32_t* packed) {
    ColourTable t{};
    if (!colourTable(&t)) return false;
    for (uint16_t i = 0; i < t.count; ++i) {
        uint32_t rec[1 + kColourVariants];
        if (!readMem(t.records + uintptr_t(i) * kColourRecord, rec, sizeof rec)) return false;
        if (rec[0] != name) continue;
        *packed = rec[1 + t.variant];
        return true;
    }
    return false;
}

// A kind's definition, as the table of kinds holds it for the kind's name: what every slot holding an icon of that kind
// points at first. Returns why it was not found, or null.
const char* kindDefinition(uint32_t kind, uintptr_t* def) {
    uintptr_t table = 0;
    uint16_t kinds = 0;
    *def = 0;
    if (!readVal(g_base + kIconKindsRva, &table) || !table || !readVal(g_base + kIconKindCountRva, &kinds) || kinds > kIconKindsMost)
        return "the table of kinds is not readable";
    for (uint16_t i = 0; i < kinds && !*def; ++i) {
        uint32_t name = 0;
        const uintptr_t entry = table + i * kIconKindEntry;
        if (!readVal(entry, &name)) return "the table of kinds is not readable";
        if (name == kind && (!readVal(entry + kIconKindDef, def) || !*def)) return "the kind has no definition";
    }
    return *def ? nullptr : "the kind is not in the table";
}

// The addresses in one kind that the route arrows change, in every state of its one part: both colour names of every
// key of the colour tracks (names), and the first value of every key of the kick track (kicks). Returns what is not as
// it was read on 2026-12-14, or null.
const char* kindSpots(uint32_t kind, std::vector<uintptr_t>* names, std::vector<uintptr_t>* kicks) {
    names->clear();
    kicks->clear();
    uintptr_t def = 0, parts = 0, part = 0, states = 0;
    uint16_t stateCount = 0;
    uint32_t partCount = 0;
    if (const char* why = kindDefinition(kind, &def)) return why;
    if (!readVal(def + kIconDefPartCount, &partCount) || partCount != 1) return "the kind has not one part";
    if (!readVal(def + kIconDefParts, &parts) || !parts || !readVal(parts, &part) || !part) return "its part is not readable";
    if (!readVal(part + kIconPartStates, &states) || !states || !readVal(part + kIconPartStateCount, &stateCount) ||
        stateCount > kIconStatesMost)
        return "its states are not readable";
    for (uint16_t s = 0; s < stateCount; ++s) {
        uintptr_t tracks = 0;
        if (!readVal(states + s * kIconStateEntry + kIconStateTracks, &tracks) || !tracks) return "a state's tracks are not readable";
        // Track t's keys and their count, unless the count is out of bounds or the keys are not there.
        auto keysOf = [tracks](uintptr_t t, uintptr_t* keys, uint32_t* count) {
            const uintptr_t track = tracks + t * kIconTrack;
            return readVal(track + kIconTrackCount, count) && *count <= kIconKeysMost &&
                   (!*count || (readVal(track + kIconTrackKeys, keys) && *keys));
        };
        uintptr_t keys = 0;
        uint32_t keyCount = 0;
        if (!keysOf(kIconKickTrack, &keys, &keyCount)) return "a kick track is not readable";
        for (uint32_t k = 0; k < keyCount; ++k) kicks->push_back(keys + k * kIconKey + kIconKeyValue);
        for (uintptr_t t : kIconColourTracks) {
            if (!keysOf(t, &keys, &keyCount)) return "a colour track is not readable";
            for (uint32_t k = 0; k < keyCount; ++k) {
                names->push_back(keys + k * kIconKey + kIconKeyNameA);
                names->push_back(keys + k * kIconKey + kIconKeyNameB);
            }
        }
    }
    return nullptr;
}

// One dword of the game's data, written only where a page query finds it committed and read-write with no guard page
// (readMem's kept region says only that it can be read), as one aligned store, which the game reads whole.
bool writeGameDword(uintptr_t addr, uint32_t value) {
    MEMORY_BASIC_INFORMATION mbi = {};
    if (!addr || (addr & 3) || VirtualQuery(reinterpret_cast<LPCVOID>(addr), &mbi, sizeof mbi) != sizeof mbi) return false;
    const uintptr_t lo = reinterpret_cast<uintptr_t>(mbi.BaseAddress), hi = lo + mbi.RegionSize;
    if (mbi.State != MEM_COMMIT || mbi.Protect != PAGE_READWRITE || addr < lo || addr + sizeof value > hi) return false;
    *reinterpret_cast<volatile uint32_t*>(addr) = value;
    return true;
}

// Our chevron kind as the route arrows want it (a preset): each of its 12 colour names pointed at the preset's name for
// its place and its 2 kicks at 0, as in the race's kind; or, with no preset, all 14 back as the game had them. Memory
// only, so it is safe at any time, any number of times, the icon calls latched off included. One verdict for the whole
// kind: nothing is changed unless every name is one the game or a preset has for its place (or what 0.6.0 and 0.6.1 put
// at the flash's place; whatever an earlier run left, after a fault or a change of preset, is among these), every kick
// is the game's or ours, none of them is the race's kind's too, and, for a preset, its three colours are all in the
// table. Returns whether all 14 now hold what was asked.
bool setChevronKind(const probe::IconPreset* preset) {
    char what[48];
    if (preset) snprintf(what, sizeof what, "set to %s", preset->label);
    else snprintf(what, sizeof what, "put back");
    const probe::IconPreset& to = preset ? *preset : probe::kIconPresets[probe::kIconPresetGame];
    std::vector<uintptr_t> spots, kicks, race, raceKicks;
    uint32_t held[kIconKindSpots] = {}, want[kIconKindSpots] = {};
    const char* why = kindSpots(kIconChevronB, &spots, &kicks);
    if (!why && spots.size() != kIconNameSpots) why = "it has not 12 colour names";
    if (!why && kicks.size() != kIconKickSpots) why = "it has not 2 kicks";
    spots.insert(spots.end(), kicks.begin(), kicks.end());  // the names, then the kicks
    for (size_t i = 0; !why && i < kIconKindSpots; ++i) {
        const bool read = readVal(spots[i], &held[i]);
        if (i >= kIconNameSpots) {
            if (!read || (held[i] != kIconKick.game && held[i] != kIconKick.ours)) why = "a kick is neither 0.25 nor 0";
            want[i] = preset ? kIconKick.ours : kIconKick.game;
        } else {
            const probe::IconPlace place = probe::kIconNamePlaces[i];
            if (!read || !probe::nameKnown(held[i], place)) why = "a colour name is neither the game's nor a preset's for its place";
            want[i] = to.names[place];
        }
    }
    if (why) {
        plog("route arrows: our chevron kind's colour names and kicks not %s: its data is not what this was written for: %s", what, why);
        return false;
    }
    if (const char* raceWhy = kindSpots(kIconChevron, &race, &raceKicks)) {
        plog("route arrows: our chevron kind's colour names and kicks not %s: the race's chevron kind: %s", what, raceWhy);
        return false;
    }
    race.insert(race.end(), raceKicks.begin(), raceKicks.end());
    for (uintptr_t a : spots)
        if (std::find(race.begin(), race.end(), a) != race.end()) {
            plog("route arrows: our chevron kind's colour names and kicks not %s: the race's chevrons use them too", what);
            return false;
        }
    if (preset) {
        ColourTable table{};
        uint32_t c[probe::kIconPlaces] = {};
        if (!colourTable(&table) || !colourOf(to.names[probe::kPlaceBase], &c[0]) || !colourOf(to.names[probe::kPlaceLight], &c[1]) ||
            !colourOf(to.names[probe::kPlaceFlash], &c[2])) {
            plog("route arrows: our chevron kind's colour names and kicks not %s: the game's colour table is unreadable or lacks one of its colours",
                 what);
            return false;
        }
        plog("route arrows: the colours of %s in variant %u: base %u/%u/%u, light %u/%u/%u, flash %u/%u/%u", to.label, table.variant,
             c[0] & 0xFF, (c[0] >> 8) & 0xFF, (c[0] >> 16) & 0xFF, c[1] & 0xFF, (c[1] >> 8) & 0xFF, (c[1] >> 16) & 0xFF,
             c[2] & 0xFF, (c[2] >> 8) & 0xFF, (c[2] >> 16) & 0xFF);
    }
    int changed = 0;
    for (size_t i = 0; i < kIconKindSpots; ++i) {
        if (held[i] == want[i]) continue;
        if (writeGameDword(spots[i], want[i])) {
            ++changed;
            continue;
        }
        for (size_t k = 0; k < i; ++k)
            if (held[k] != want[k]) writeGameDword(spots[k], held[k]);
        plog("route arrows: our chevron kind's colour names and kicks not %s: the game's data at 0x%llX would not take a write; the %d written were put back",
             what, (unsigned long long)spots[i], changed);
        return false;
    }
    plog("route arrows: our chevron kind's colour names and kicks %s: %d of %d changed", what, changed, int(kIconKindSpots));
    return true;
}

// ---- what an earlier run left -------------------------------------------------------------------------------------------
// Once per run of the plugin, before anything of ours exists, every icon of our kind goes, through the arrows' own
// remove. A run that a plugin reload ended left its chevrons in the game's icons, hidden; each reload would leave more,
// and leave less room for new ones. This is the one call on a slot that iconOurs does not confirm (it knows only this
// run's chevrons), and it is allowed because a slot's definition is its kind's, as the table of kinds holds it; because
// the game was not seen to use our kind (2026-12-14: every chevron of a race was of the race's kind), whose data the
// arrows already treat as theirs; and because remove reads the slot's definition first and does nothing when it is
// null, so a slot that went free meanwhile is harmless to it. It is the run's first call into the game's icon code, so
// it needs what a start of the arrows needs first: no call failed, and the signatures as read on 2026-12-14. Each
// remove is bracketed as every call is, so a fault in the pass latches the icon calls.
void iconSweep() {
    const char* const notLooked = "route arrows: chevrons left by an earlier run not looked for";
    noteIconFault();
    if (g_iconBroken) return plog("%s: a call into the game's icons failed earlier", notLooked);
    if (!iconSigsOk()) return plog("%s: the game's icon code is not the one this was written for", notLooked);
    uintptr_t ours = 0;
    if (const char* why = kindDefinition(kIconChevronB, &ours)) return plog("%s: our chevron kind: %s", notLooked, why);
    int taken = 0;
    for (int slot = 0; slot < kIconSlots; ++slot) {
        uintptr_t def = 0;
        if (!readVal(iconSlotAt(slot), &def) || def != ours) continue;
        iconRemove(slot);
        ++taken;
    }
    plog("route arrows: %d chevron(s) left by an earlier run taken away", taken);
}
