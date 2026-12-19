// Route Arrows: the parts of the plugin's menu and settings that need neither Windows nor the game: the kinds of route,
// each with its own values; the rows' values and choices; which changes a new kind of route brings; the menu and its
// tabs; RouteArrows.ini; the menu key; the rule for a controller's buttons in the open menu; what the menu names for
// the input used last; the rule for the notice to players who also run Kerosene; and the small timers of the menu's
// keys, the guard and the saving. So they can be tested natively. Plain C++17.
#pragma once
#include "probe_core.h"
#include "solo_texts.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace solo {

// ---- the kinds of route ---------------------------------------------------------------------------------------------
// The kinds of route the arrows follow, each with its own values: the route to the waypoint, a mission's and a race's.
// The menu's arrow tabs, RouteArrows.ini's sections and the arrows all count them in this order.
enum RouteKind { kRouteWaypoint, kRouteMission, kRouteRace, kRouteKinds };
// A kind's names: its tab's, which is also its section's in RouteArrows.ini; that section's header line; and the State
// text's for its route ("Mission route: 48 arrows").
struct KindNames { const char* tab; const char* header; const char* route; };
inline const KindNames kKindNames[kRouteKinds] = {
    {"Waypoint", "[Waypoint]", "Waypoint"}, {"Missions", "[Missions]", "Mission"}, {"Races", "[Races]", "Race"}};
inline bool kindValid(int kind) { return kind >= 0 && kind < kRouteKinds; }

// ---- the rows' values ---------------------------------------------------------------------------------------------------
// The Lane Changes row's choices, in its order: what the arrows do when the car changes lanes. Nudge Me Over bends the
// line of arrows towards the car over the stretch nearest it, so that the first few lead from it onto the route
// (probe::nudgeStep, probe::nudgeLine); with each of the first two the arrows slide as a domino when their line moves
// (probe::kSlideDomino), with Calm after a wait and slower (probe::kSlideCalm).
enum LaneChoice { kLaneNudge, kLaneRoute, kLaneCalm, kLaneChoices };
inline const char* const kLaneLabels[kLaneChoices] = {"Nudge Me Over", "Follow The Route", "Calm"};
// The Pulse row's choices, in its order (probe::Wave).
enum PulseChoice { kPulseOff, kPulseMatch, kPulseConstant, kPulseChoices };
inline const char* const kPulseLabels[kPulseChoices] = {"Off", "Matches Your Speed", "Constant"};

// One kind's values: the rows', kept between sessions in RouteArrows.ini. Each row's setter stores its value (the
// start hands it the ini's) and marks what the tick has to do about it; nothing else writes them but resetState, at
// the start. A default here is the row's own, the waypoint's route's where the kinds' differ (rowDefault).
struct Settings {
    bool arrows = true;                       // Show Arrows
    int colour = 0;                           // Colour: an index into probe::kIconPresets, Route first
    float size = probe::kChevronSizeDefault;  // Size
    int tilt = 0;                             // Tilt: degrees the arrows lean back, tip up
    int pulse = kPulseMatch;                  // Pulse: a PulseChoice
    int reach = probe::kArrowReachDefault;    // Distance: metres along the route
    int spacing = 5;                          // Spacing: metres along the route
    int lane = kLaneNudge;                    // Lane Changes: a LaneChoice
    bool hints = true;                        // Nearby Route Hints
    bool vehicleOnly = true;                  // Only In A Vehicle
    bool fadeStopped = true;                  // Fade When Stopped
};
// The rows' steps: what one press changes.
constexpr float kSizeStep = 0.5f;
constexpr int kReachStep = 10, kSpacingStep = 1, kTiltStep = 5;

// ---- the rows -----------------------------------------------------------------------------------------------------------
// The rows, the same in each arrow tab, in its order; their labels are RouteArrows.ini's keys. A row's value is kept
// as its position, a whole number from 0: a switch's 0 is Off, a list's is its first choice, a number's is its least
// value. Stepping, clamping and wrapping are then exact, a value can never lie between two steps, and the menu, the
// ini and the setters all speak of the same thing. Every range, step, choice and default in the table comes from the
// arrows' own constants (probe_core.h), the steps above and Settings, never typed again.
enum RowId { kRowArrows, kRowColour, kRowSize, kRowTilt, kRowPulse, kRowDistance, kRowSpacing, kRowLane, kRowHints,
             kRowVehicleOnly, kRowFadeStopped, kRowCount };
enum RowKind { kSwitch, kList, kNumber };
enum Section { kSecTop, kSecLook, kSecWhere, kSecWhen };
struct Row {
    const char* label;   // the menu's label and the ini's key
    RowKind kind;
    Section section;
    int count;           // its positions: 2, a list's choices, a number's values
    int def;             // the default's position, every kind's but where rowDefault says otherwise
    double lo, step;     // a number's value at position 0, and from one position to the next
    int decimals;        // a number's decimals as shown and written
    const char* unit;    // what the menu shows after a number: "", " m", the degree sign
    const char* note;    // the ini's comment for it
};

// A switch's two positions, as the menu shows them and the ini holds them.
inline const char* const kSwitchLabels[2] = {"Off", "On"};
constexpr int kTiltLeast = 0;  // the Tilt row's least, flat on the road
// The position of a number's value on its steps, the nearest one, a half going up; and how many positions a number has
// from its least value to its most.
constexpr int positionOf(double value, double lo, double step) { return int((value - lo) / step + 0.5); }
constexpr int positionsIn(double lo, double most, double step) { return positionOf(most, lo, step) + 1; }

// Switches and lists count their positions from 0 in steps of 1, so that rowNumber gives their position.
inline const Row kRows[kRowCount] = {
    {"Show Arrows", kSwitch, kSecTop, 2, Settings{}.arrows, 0, 1, 0, "",
     "Lays arrows on the road along this kind of route. On or Off."},
    {"Colour", kList, kSecLook, probe::kIconPresetCount, Settings{}.colour, 0, 1, 0, "",
     "The arrows' colour: Route, White, Yellow, Orange, Red, Pink, Purple, Blue, Green or Race pink."},
    {"Size", kNumber, kSecLook, positionsIn(probe::kChevronSizeLeast, probe::kChevronSizeMost, kSizeStep),
     positionOf(Settings{}.size, probe::kChevronSizeLeast, kSizeStep), probe::kChevronSizeLeast, kSizeStep, 1, "",
     "How big each arrow is: 1.0 to 5.0 in steps of 0.5."},
    {"Tilt", kNumber, kSecLook, positionsIn(kTiltLeast, probe::kChevronTiltMost, kTiltStep),
     positionOf(Settings{}.tilt, kTiltLeast, kTiltStep), kTiltLeast, kTiltStep, 0, "\xC2\xB0",
     "How far the arrows lean back towards you, in degrees: 0 to 80 in steps of 5."},
    {"Pulse", kList, kSecLook, kPulseChoices, Settings{}.pulse, 0, 1, 0, "",
     "The wave the arrows pulse in: Off, Matches Your Speed or Constant."},
    {"Distance", kNumber, kSecWhere, positionsIn(probe::kArrowReachLeast, probe::kArrowReachMost, kReachStep),
     positionOf(Settings{}.reach, probe::kArrowReachLeast, kReachStep), probe::kArrowReachLeast, kReachStep, 0, " m",
     "How far ahead the arrows reach, in metres: 50 to 600 in steps of 10."},
    {"Spacing", kNumber, kSecWhere, positionsIn(probe::kArrowSpacingLeast, probe::kArrowSpacingMost, kSpacingStep),
     positionOf(Settings{}.spacing, probe::kArrowSpacingLeast, kSpacingStep), probe::kArrowSpacingLeast, kSpacingStep,
     0, " m", "The gap between two arrows, in metres: 3 to 10."},
    {"Lane Changes", kList, kSecWhere, kLaneChoices, Settings{}.lane, 0, 1, 0, "",
     "What the arrows do when you change lanes: Nudge Me Over, Follow The Route or Calm."},
    {"Nearby Route Hints", kSwitch, kSecWhere, 2, Settings{}.hints, 0, 1, 0, "",
     "Dimmer arrows where a later part of the route passes nearby. On or Off."},
    {"Only In A Vehicle", kSwitch, kSecWhen, 2, Settings{}.vehicleOnly, 0, 1, 0, "",
     "Shows the arrows only while you are in a vehicle. On or Off."},
    {"Fade When Stopped", kSwitch, kSecWhen, 2, Settings{}.fadeStopped, 0, 1, 0, "",
     "Fades the arrows out when you have stood still for 10 seconds. On or Off."},
};

// The longest number the ini takes, in characters, its sign and point included; and how near a step, in steps, a value
// read from text counts as on it (a decimal such as 1.1 is seldom a binary fraction exactly).
constexpr size_t kNumberChars = 12;
constexpr double kStepSlack = 1e-9;

// Text compared without regard to case, ASCII only: the length of a, and b up to its end.
inline char lowerAscii(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }
inline bool sameText(const char* a, size_t n, const char* b) {
    for (size_t i = 0; i < n; ++i)
        if (!b[i] || lowerAscii(a[i]) != lowerAscii(b[i])) return false;
    return !b[n];
}

// ---- the language -------------------------------------------------------------------------------------------------------
// The Language row and RouteArrows.ini's Language setting: auto (Windows' display language), or one of the languages of
// GTA VI's interface (kTexts, solo_texts.h), in any case. The choices count Auto first, then Lang's order.
constexpr int kLangAuto = 0, kLangChoices = kLangCount + 1;

// The language a code names, any case ("fr", "es-MX", "zh-TW"); false for none, *lang then English.
inline bool langFromCodeN(const char* s, size_t n, int* lang) {
    *lang = kLangEn;
    for (int i = 0; i < kLangCount; ++i)
        if (sameText(s, n, kLangCodes[i])) {
            *lang = i;
            return true;
        }
    return false;
}

// The language a Windows language id (a LANGID: the primary language, and the sublanguage in its high bits) names: the
// interface languages of GTA VI; Spanish is Spain's for its traditional and modern sort orders and Mexico's for the rest
// of Spanish America, Chinese is Traditional for Taiwan, Hong Kong and Macau and Simplified for the rest, Portuguese is
// Brazil's, and any other language is English.
inline int langFromLangId(unsigned langId) {
    switch (langId & 0x3FFu) {
    case 0x09: return kLangEn;   // LANG_ENGLISH
    case 0x0C: return kLangFr;   // LANG_FRENCH
    case 0x10: return kLangIt;   // LANG_ITALIAN
    case 0x07: return kLangDe;   // LANG_GERMAN
    case 0x0A: {                 // LANG_SPANISH: sublanguage 1 traditional, 3 modern (both Spain), others Spanish America
        const unsigned sub = (langId >> 10) & 0x3Fu;
        return sub == 0x01u || sub == 0x03u ? kLangEs : kLangEsMx;
    }
    case 0x16: return kLangPtBr;  // LANG_PORTUGUESE
    case 0x19: return kLangRu;    // LANG_RUSSIAN
    case 0x15: return kLangPl;    // LANG_POLISH
    case 0x11: return kLangJa;    // LANG_JAPANESE
    case 0x12: return kLangKo;    // LANG_KOREAN
    case 0x04: {                  // LANG_CHINESE: sublanguage 1 Traditional, 3 Hong Kong, 5 Macau; 2 Simplified, 4 Singapore
        const unsigned sub = (langId >> 10) & 0x3Fu;
        return sub == 0x01u || sub == 0x03u || sub == 0x05u ? kLangZhTw : kLangZhCn;
    }
    default: return kLangEn;
    }
}

// The language in effect: the choice's own; for Auto the system's, given; English for a choice out of range.
inline int langInEffect(int choice, int systemLang) {
    const int system = systemLang >= 0 && systemLang < kLangCount ? systemLang : kLangEn;
    if (choice == kLangAuto) return system;
    if (choice > 0 && choice <= kLangCount) return choice - 1;
    return kLangEn;
}

// The Language row's setting as RouteArrows.ini holds it: auto, or a language's code, any case; false for anything else,
// *choice then auto. A code of a language the menu has not (a region's variant such as es-AR) is none.
inline bool parseLanguageN(const char* s, size_t n, int* choice) {
    *choice = kLangAuto;
    if (sameText(s, n, "auto")) return true;
    int lang = kLangEn;
    if (!langFromCodeN(s, n, &lang)) return false;
    *choice = lang + 1;
    return true;
}
inline bool parseLanguage(const char* text, int* choice) {
    if (text) return parseLanguageN(text, std::strlen(text), choice);
    *choice = kLangAuto;
    return false;
}

// A language choice as RouteArrows.ini writes it: auto, or the language's code.
inline void languageCode(int choice, char* out, size_t cap) {
    if (!cap) return;
    if (choice <= kLangAuto || choice > kLangCount) snprintf(out, cap, "auto");
    else snprintf(out, cap, "%s", kLangCodes[choice - 1]);
}

// The Language row's value as the menu shows it: the language's own name, and for Auto the word Auto and, in brackets,
// the language Windows' display language chose.
inline void languageShown(int choice, int systemLang, int uiLang, char* out, size_t cap) {
    if (!cap) return;
    if (choice >= 1 && choice <= kLangCount) {
        snprintf(out, cap, "%s", kLangNames[choice - 1]);
    } else {
        const int found = langInEffect(kLangAuto, systemLang);
        snprintf(out, cap, "%s (%s)", tx(uiLang, kTxAuto), kLangNames[found]);
    }
}

inline bool rowValid(int row) { return row >= 0 && row < kRowCount; }
// A position brought into its row's range.
inline int rowPosition(int row, int pos) { return std::min(std::max(pos, 0), kRows[row].count - 1); }

// A list's choice (and a switch's Off or On); "" for a number or a position out of range.
inline const char* optionLabel(int row, int pos) {
    if (!rowValid(row) || pos < 0 || pos >= kRows[row].count) return "";
    switch (row) {
    case kRowColour: return probe::kIconPresets[pos].label;
    case kRowPulse: return kPulseLabels[pos];
    case kRowLane: return kLaneLabels[pos];
    default: return kRows[row].kind == kSwitch ? kSwitchLabels[pos] : "";
    }
}

// A number's value (a switch's or a list's: its position).
inline double rowNumber(int row, int pos) { return rowValid(row) ? kRows[row].lo + kRows[row].step * pos : 0.0; }

// As the ini holds it: "On", "Race pink", "200", "2.0". A position out of range is brought into it.
inline void valueText(int row, int pos, char* out, size_t cap) {
    if (!cap) return;
    if (!rowValid(row)) {
        out[0] = 0;
        return;
    }
    pos = rowPosition(row, pos);
    if (kRows[row].kind == kNumber) snprintf(out, cap, "%.*f", kRows[row].decimals, rowNumber(row, pos));
    else snprintf(out, cap, "%s", optionLabel(row, pos));
}

// As the menu shows it: valueText and the unit.
inline void shownText(int row, int pos, char* out, size_t cap) {
    valueText(row, pos, out, cap);
    if (!cap || !rowValid(row)) return;
    const size_t n = std::strlen(out);
    snprintf(out + n, cap - n, "%s", kRows[row].unit);
}

// A number as the ini may hold it: an optional sign, digits, and optionally a point and digits; nothing else, and at
// most kNumberChars characters. So no exponent, no unit, no "nan" or "inf", and no value too long to read exactly.
inline bool parseNumber(const char* s, size_t n, double* value) {
    if (n == 0 || n > kNumberChars) return false;
    size_t i = 0;
    const bool negative = s[0] == '-';
    if (s[0] == '+' || s[0] == '-') ++i;
    uint64_t digits = 0;
    double scale = 1;
    auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    const size_t whole = i;
    while (i < n && isDigit(s[i])) digits = digits * 10 + uint64_t(s[i++] - '0');
    if (i == whole) return false;
    if (i < n && s[i] == '.') {
        const size_t fraction = ++i;
        while (i < n && isDigit(s[i])) {
            digits = digits * 10 + uint64_t(s[i++] - '0');
            scale *= 10;
        }
        if (i == fraction) return false;
    }
    if (i != n) return false;
    *value = (negative ? -1.0 : 1.0) * (double(digits) / scale);
    return true;
}

// The words a switch takes besides Off and On, any case.
struct SwitchWord { const char* word; int pos; };
inline const SwitchWord kSwitchWords[] = {{"0", 0}, {"false", 0}, {"no", 0}, {"1", 1}, {"true", 1}, {"yes", 1}};

// parseValue with the text's length given: the ini's values are pieces of a line, and may hold a zero byte.
inline bool parseValueN(int row, const char* s, size_t n, int* pos, bool* exact) {
    if (!rowValid(row) || !pos) return false;
    const Row& r = kRows[row];
    bool onStep = true;
    if (r.kind == kNumber) {
        double value = 0;
        if (!parseNumber(s, n, &value)) return false;
        const double steps = (value - r.lo) / r.step, nearest = std::floor(steps + 0.5 + kStepSlack);
        const double within = std::min(std::max(nearest, 0.0), double(r.count - 1));
        *pos = int(within);
        onStep = within == nearest && std::fabs(steps - nearest) <= kStepSlack;
    } else {
        int found = -1;
        for (int p = 0; p < r.count && found < 0; ++p)
            if (sameText(s, n, optionLabel(row, p))) found = p;
        if (r.kind == kSwitch)
            for (const SwitchWord& w : kSwitchWords)
                if (found < 0 && sameText(s, n, w.word)) found = w.pos;
        if (found < 0) return false;
        *pos = found;
    }
    if (exact) *exact = onStep;
    return true;
}

// The position a text names for a row: false, no value of this row; exact false, a number brought into range or onto a
// step (to the nearest, a half going up). A switch takes Off, On and the words of kSwitchWords, a list its choices'
// labels, both in any case; a number is as parseNumber reads it.
inline bool parseValue(int row, const char* text, int* pos, bool* exact) {
    return text && parseValueN(row, text, std::strlen(text), pos, exact);
}

// The Colour row's default for each kind: Route on the waypoint's route; on a mission's and a race's, Race pink, the
// colour the minimap gives those routes.
inline const int kColourDefaults[kRouteKinds] = {Settings{}.colour, probe::kIconPresetGame, probe::kIconPresetGame};

// A row's default position for a kind of route: the row's own, but the Colour row's by kind (kColourDefaults); 0 for a
// row or a kind that is none.
inline int rowDefault(int kind, int row) {
    if (!kindValid(kind) || !rowValid(row)) return 0;
    return row == kRowColour ? kColourDefaults[kind] : kRows[row].def;
}

// Every kind's rows at their defaults.
inline void defaultPositions(int pos[kRouteKinds][kRowCount]) {
    for (int k = 0; k < kRouteKinds; ++k)
        for (int r = 0; r < kRowCount; ++r) pos[k][r] = rowDefault(k, r);
}

// ---- the values in effect -------------------------------------------------------------------------------------------
// The arrows use the values of the kind of route they follow. When that kind changes, the new kind's values take over,
// and each row that differs has the effect the player's own change of it would have: another size or spacing lays the
// arrows again, another tilt poses them anew, another colour sets the chevron kind; the other rows are read from the
// next tick on. Marks: what such a change has to mark for the tick.
struct Marks { bool layAgain = false, poseAgain = false, colour = false; };
inline Marks marksBetween(const Settings& was, const Settings& now) {
    Marks m;
    m.layAgain = was.size != now.size || was.spacing != now.spacing;
    m.poseAgain = was.tilt != now.tilt;
    m.colour = was.colour != now.colour;
    return m;
}

// Whether any kind's Show Arrows is on: the arrows as a whole run while one is, and end when none is.
inline bool anyArrowsOn(const Settings sets[kRouteKinds]) {
    for (int k = 0; k < kRouteKinds; ++k)
        if (sets[k].arrows) return true;
    return false;
}

// ---- the menu -----------------------------------------------------------------------------------------------------------
// Four tabs: one for each kind of route, in RouteKind's order, then About. The tab before and the tab after go round
// the four and leave the selected row alone: the three arrow tabs share it, so that each kind's same row shows. In an
// arrow tab Up and Down move the selection round the rows. Left and Right flip a switch, go round a list's choices and
// step a number, which stops at its ends (a number that jumped from its most to its least would be a surprise). Enter
// flips a switch, takes a list's next choice and leaves a number alone. Each changes that tab's kind's position only.
// About has one line that can be selected, the Menu Key line, which always is: it holds no position, Enter on it makes
// the menu ask for the new key (asking), and Up, Down, Left and Right do nothing there. While the menu asks no step
// does anything: the next key pressed is the answer (askedKey). A tab or a selected row out of range counts as the
// first.
enum Nav { kNavUp, kNavDown, kNavLeft, kNavRight, kNavEnter, kNavTabBefore, kNavTabAfter };
constexpr int kTabAbout = kRouteKinds, kTabs = kRouteKinds + 1;
inline const char* const kAboutName = "About";
// About's two lines, top to bottom: Language, which Left and Right (or Enter) step round kLangChoices; then Menu Key,
// which Enter makes the menu ask for.
enum AboutRow { kAboutLanguage, kAboutMenuKey, kAboutRows };
// The menu: open or not, the tab shown (it opens on the one it showed last), the arrow tabs' selected row, the
// Language row's choice (kLangAuto first), About's selected line, each kind's positions, and whether it asks for its
// new key.
struct Menu {
    bool open = false;
    int tab = kRouteWaypoint;
    int cursor = 0;
    int language = kLangAuto;
    int aboutCursor = kAboutLanguage;
    int pos[kRouteKinds][kRowCount];
    bool asking = false;
};
// What a step changed: one kind's row, the Language (language true), or nothing (row -1).
struct MenuChange { int kind = -1, row = -1; bool language = false; };

// A tab's name, as the tab line shows it; "" for a tab that is none.
inline const char* tabName(int tab) {
    if (kindValid(tab)) return kKindNames[tab].tab;
    return tab == kTabAbout ? kAboutName : "";
}

// One key's step in the open menu, and what it changed.
inline MenuChange menuStep(Menu& m, Nav key) {
    if (m.asking) return {};
    if (m.tab < 0 || m.tab >= kTabs) m.tab = 0;
    if (key == kNavTabBefore || key == kNavTabAfter) {
        m.tab = (m.tab + (key == kNavTabBefore ? kTabs - 1 : 1)) % kTabs;
        return {};
    }
    if (m.tab == kTabAbout) {
        if (m.aboutCursor < 0 || m.aboutCursor >= kAboutRows) m.aboutCursor = kAboutLanguage;
        if (key == kNavUp || key == kNavDown) {
            m.aboutCursor = (m.aboutCursor + (key == kNavUp ? kAboutRows - 1 : 1)) % kAboutRows;
            return {};
        }
        if (m.aboutCursor == kAboutMenuKey) {
            m.asking = key == kNavEnter;
            return {};
        }
        const int was = m.language > kLangAuto && m.language <= kLangCount ? m.language : kLangAuto;
        int now = was;
        if (key == kNavLeft) now = (was + kLangChoices - 1) % kLangChoices;
        else if (key == kNavRight || key == kNavEnter) now = (was + 1) % kLangChoices;
        if (now == was) return {};
        m.language = now;
        MenuChange change;
        change.language = true;
        return change;
    }
    if (m.cursor < 0 || m.cursor >= kRowCount) m.cursor = 0;
    if (key == kNavUp || key == kNavDown) {
        m.cursor = (m.cursor + (key == kNavUp ? kRowCount - 1 : 1)) % kRowCount;
        return {};
    }
    const int kind = m.tab, row = m.cursor;
    const Row& r = kRows[row];
    int& pos = m.pos[kind][row];
    const int was = rowPosition(row, pos);
    int now = was;
    if (r.kind == kSwitch) now = was ? 0 : 1;
    else if (r.kind == kList) now = (was + (key == kNavLeft ? r.count - 1 : 1)) % r.count;
    else if (key == kNavLeft) now = std::max(was - 1, 0);
    else if (key == kNavRight) now = std::min(was + 1, r.count - 1);
    if (now == pos) return {};
    pos = now;
    return {kind, row};
}

// ---- keys ---------------------------------------------------------------------------------------------------------------
// Windows' virtual-key codes the menu uses: its own keys (Q and E go to the tab before and after), and F11.
constexpr int kKeyBack = 0x08, kKeyEnter = 0x0D, kKeyEsc = 0x1B, kKeyLeft = 0x25, kKeyUp = 0x26, kKeyRight = 0x27,
              kKeyDown = 0x28, kKeyE = 0x45, kKeyQ = 0x51, kKeyF11 = 0x7A;
// The menu key unless the ini names another: free under every loader (F7 is darner's, larp's and its forks' own).
constexpr int kMenuKeyDefault = kKeyF11;
constexpr int kKeyCodes = 256;  // codes run from 0 to 0xFF

// The keys the ini takes by name, any case. Any other key it takes by its code, as 0x and one or two hex digits.
struct KeyNamed { const char* name; int vk; };
inline const KeyNamed kKeyNames[] = {
    {"F1", 0x70},     {"F2", 0x71},      {"F3", 0x72},   {"F4", 0x73},  {"F5", 0x74},       {"F6", 0x75},
    {"F7", 0x76},     {"F8", 0x77},      {"F9", 0x78},   {"F10", 0x79}, {"F11", kKeyF11},   {"F12", 0x7B},
    {"Insert", 0x2D}, {"Delete", 0x2E},  {"Home", 0x24}, {"End", 0x23}, {"PageUp", 0x21},   {"PageDown", 0x22},
    {"Pause", 0x13},  {"ScrollLock", 0x91},
};

// The keys that can never open the menu, as ranges of codes: the menu's own keys, the mouse's buttons, Shift, Ctrl and
// Alt (each side's too), the Windows keys, a pad's buttons (only the keyboard opens the menu), and 0 and 0xFF, which
// name no key.
struct KeyRange { int from, to; };
inline const KeyRange kKeysNeverUsed[] = {
    {0x00, 0x00}, {0xFF, 0xFF},                                                     // no key
    {kKeyBack, kKeyBack}, {kKeyEnter, kKeyEnter}, {kKeyEsc, kKeyEsc}, {kKeyLeft, kKeyDown},  // the menu's own,
    {kKeyQ, kKeyQ}, {kKeyE, kKeyE},                                                 // ...its tabs' too
    {0x01, 0x06},                                                                   // the mouse's buttons
    {0x10, 0x12}, {0xA0, 0xA5},                                                     // Shift, Ctrl, Alt; each side's
    {0x5B, 0x5C},                                                                   // the Windows keys
    {0xC3, 0xDA},                                                                   // a pad's buttons
};

// Whether a key can open the menu: a code, and none of kKeysNeverUsed.
inline bool keyUsable(int vk) {
    if (vk < 0 || vk >= kKeyCodes) return false;
    for (const KeyRange& r : kKeysNeverUsed)
        if (vk >= r.from && vk <= r.to) return false;
    return true;
}

inline int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = lowerAscii(c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

// parseKey with the text's length given, for the ini's values.
inline bool parseKeyN(const char* s, size_t n, int* vk) {
    *vk = kMenuKeyDefault;
    int code = -1;
    for (const KeyNamed& k : kKeyNames)
        if (sameText(s, n, k.name)) code = k.vk;
    if (code < 0 && (n == 3 || n == 4) && s[0] == '0' && lowerAscii(s[1]) == 'x') {
        const int hi = hexDigit(s[2]), lo = n == 4 ? hexDigit(s[3]) : 0;
        if (hi >= 0 && lo >= 0) code = n == 4 ? hi * 16 + lo : hi;
    }
    if (!keyUsable(code)) return false;
    *vk = code;
    return true;
}

// The ini's Menu Key: a name of kKeyNames or a code, any case. False: it names no key that can be used, the empty text
// and auto (which an earlier build took) among them; *vk is then kMenuKeyDefault.
inline bool parseKey(const char* text, int* vk) {
    if (!vk) return false;
    *vk = kMenuKeyDefault;
    return text && parseKeyN(text, std::strlen(text), vk);
}

// "F11", or "0x4B" for a key with no name; "none" for no key (0, or no code at all).
inline void keyName(int vk, char* out, size_t cap) {
    if (!cap) return;
    for (const KeyNamed& k : kKeyNames)
        if (k.vk == vk) {
            snprintf(out, cap, "%s", k.name);
            return;
        }
    if (vk > 0 && vk < kKeyCodes) snprintf(out, cap, "0x%02X", unsigned(vk));
    else snprintf(out, cap, "none");
}

// A key as the menu shows it: a letter's or a digit's key by its character, any other as keyName writes it.
inline void keyShown(int vk, char* out, size_t cap) {
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) snprintf(out, cap, "%c", char(vk));
    else keyName(vk, out, cap);
}

// Shift, Ctrl and Alt (each side's too) and the Windows keys.
inline const KeyRange kModifierKeys[] = {{0x10, 0x12}, {0xA0, 0xA5}, {0x5B, 0x5C}};

// While the menu asks for its new key: the key pressed since the last frame that can be the menu key, the lowest code
// when there are several, or 0. Never one of ViceHook's own two, whose presses do not reach a plugin, and none while
// a modifier is held (down): Alt+Tab pressed to leave the game must not make Tab the menu key.
inline int askedKey(const bool hit[kKeyCodes], const bool down[kKeyCodes], int hookConsole, int hookReload) {
    for (const KeyRange& r : kModifierKeys)
        for (int vk = r.from; vk <= r.to; ++vk)
            if (down[vk]) return 0;
    for (int vk = 0; vk < kKeyCodes; ++vk)
        if (hit[vk] && keyUsable(vk) && vk != hookConsole && vk != hookReload) return vk;
    return 0;
}

// The menu key in effect: the key the ini names, unless it is one of ViceHook's own two (its console's and its plugin
// reload's, whose presses never reach a plugin; refused is then set); then F11, unless that too is one of them: 0, no
// menu key. There is no second fallback: which key it is should not be a question only the log answers.
inline int menuKeyFor(int want, int hookConsole, int hookReload, bool* refused) {
    auto hooks = [&](int vk) { return vk == hookConsole || vk == hookReload; };
    const bool named = keyUsable(want);
    if (refused) *refused = named && hooks(want);
    if (named && !hooks(want)) return want;
    return hooks(kMenuKeyDefault) ? 0 : kMenuKeyDefault;
}

// ---- the pad ------------------------------------------------------------------------------------------------------------
// A controller in the open menu: the D-pad moves and changes, the left and the right bumper go to the tab before and
// after, A does what Enter does, B closes; only the keyboard opens the menu. Its eight buttons are bits in PadButton's
// order, the directions in Nav's, whichever source they come from: ViceHook's key handler, which passes a pad's
// buttons as key codes (VK_GAMEPAD_*), or getPadState, which gives them in XINPUT_GAMEPAD's layout. On a PlayStation
// pad A is Cross, B is Circle and the bumpers are L1 and R1 (ViceHook's layout).
enum PadButton { kPadUp, kPadDown, kPadLeft, kPadRight, kPadA, kPadB, kPadLB, kPadRB, kPadButtons };
struct PadCode { int key; unsigned bit; };     // as the key handler names the button, and its bit in getPadState's
inline constexpr PadCode kPadCodes[kPadButtons] = {{0xCB, 0x0001}, {0xCC, 0x0002}, {0xCD, 0x0004}, {0xCE, 0x0008},
                                                   {0xC3, 0x1000}, {0xC4, 0x2000}, {0xC8, 0x0100}, {0xC7, 0x0200}};
constexpr unsigned kPadAll = (1u << kPadButtons) - 1;
constexpr int kKeyPadB = 0xC4;                 // B as a key, for the linger after it closed the menu
static_assert(int(kPadUp) == int(kNavUp) && int(kPadDown) == int(kNavDown) && int(kPadLeft) == int(kNavLeft) &&
                  int(kPadRight) == int(kNavRight),
              "a D-pad direction's bit is its Nav");
static_assert(kKeyPadB == kPadCodes[kPadB].key, "B as a key is B's code");

// The buttons held, from the key handler's flags (bit b: button b of PadButton is held).
inline unsigned padFromKeys(const bool keyDown[kKeyCodes]) {
    unsigned held = 0;
    for (int b = 0; b < kPadButtons; ++b)
        if (keyDown[kPadCodes[b].key]) held |= 1u << b;
    return held;
}

// The same, from getPadState's buttons; every other bit of its word is ignored.
inline unsigned padFromButtons(unsigned buttons) {
    unsigned held = 0;
    for (int b = 0; b < kPadButtons; ++b)
        if (buttons & kPadCodes[b].bit) held |= 1u << b;
    return held;
}

// The buttons held at the last frame the pad counted in. A new watch holds every button as down, so that a button
// counts as pressed only once it has been seen up: one held as the menu opens, one held when the game comes back into
// view and B held from the menu's last close do nothing (as Kerosene's pad swallow does).
struct PadWatch { unsigned was = kPadAll; };

// The buttons that went down in this frame. seen: a press of the pad counts now (the game is in view where the pad is
// asked); a frame it does not count in gives none and leaves every button down until it is seen up.
inline unsigned padPresses(PadWatch& w, bool seen, unsigned held) {
    if (!seen) {
        w.was = kPadAll;   // whatever is down when the pad counts again was not pressed for the menu
        return 0;
    }
    held &= kPadAll;
    const unsigned pressed = held & ~w.was;
    w.was = held;
    return pressed;
}

// ---- what the menu names --------------------------------------------------------------------------------------------
// ---- the menu's words, in a language -----------------------------------------------------------------------------------
// The same labels and values as tabName, kRows' labels, optionLabel and shownText, in the language the menu is in
// (solo_texts.h); the ones above stay English, as RouteArrows.ini, its notes and the log use them.
inline const char* tabText(int lang, int tab) {
    if (kindValid(tab)) return tx(lang, kTxTabWaypoint + tab);
    return tab == kTabAbout ? tx(lang, kTxTabAbout) : "";
}
inline const char* rowText(int lang, int row) {
    static_assert(kRowFadeStopped - kRowArrows == kTxRowFadeStopped - kTxRowArrows, "the rows and their texts in order");
    return rowValid(row) ? tx(lang, kTxRowArrows + row) : "";
}
inline const char* sectionText(int lang, int section) {
    switch (section) {
    case kSecLook: return tx(lang, kTxSecLook);
    case kSecWhere: return tx(lang, kTxSecWhere);
    case kSecWhen: return tx(lang, kTxSecWhen);
    default: return nullptr;
    }
}
// A list's choice or a switch's position, in the language; "" for a number or a position out of range.
inline const char* optionText(int lang, int row, int pos) {
    if (!rowValid(row) || pos < 0 || pos >= kRows[row].count) return "";
    switch (row) {
    case kRowColour: return tx(lang, kTxColourRoute + pos);
    case kRowPulse: return tx(lang, pos == kPulseOff ? kTxOff : pos == kPulseMatch ? kTxPulseMatch : kTxPulseConstant);
    case kRowLane: return tx(lang, kTxLaneNudge + pos);
    default: return kRows[row].kind == kSwitch ? tx(lang, pos ? kTxOn : kTxOff) : "";
    }
}
// A row's value as the menu shows it in the language: the number as valueText writes it, or optionText; and the unit.
inline void shownTextLang(int lang, int row, int pos, char* out, size_t cap) {
    if (!cap) return;
    if (!rowValid(row)) {
        out[0] = 0;
        return;
    }
    pos = rowPosition(row, pos);
    if (kRows[row].kind == kNumber) snprintf(out, cap, "%.*f", kRows[row].decimals, rowNumber(row, pos));
    else snprintf(out, cap, "%s", optionText(lang, row, pos));
    const size_t n = std::strlen(out);
    snprintf(out + n, cap - n, "%s", kRows[row].unit);
}

// The input used last in the open menu, whose keys or buttons the menu names: the keyboard until a press of the pad's
// reaches the open menu, and again after a key's; then the pad, a PlayStation pad's names when getPadKind says it is
// one, an Xbox pad's for any other pad and where ViceHook cannot say.
enum Input { kInputKeyboard, kInputXbox, kInputPlayStation, kInputs };
constexpr int kPadKindPlayStation = 2;  // getPadKind's answer for a PlayStation pad (VH_PAD_PLAYSTATION)
// padLast: the open menu's last press was the pad's. padKind: getPadKind's answer, or 0 where ViceHook has none.
inline Input inputUsed(bool padLast, int padKind) {
    if (!padLast) return kInputKeyboard;
    return padKind == kPadKindPlayStation ? kInputPlayStation : kInputXbox;
}

// What the menu names for each input: the buttons at the tab line's ends, for the tab before and the tab after, and the
// bottom line on an arrow tab, on About and while the menu asks for its new key. Three spaces part a line's parts; %s,
// in the keyboard's first two lines only, is the menu key as keyShown gives it.
struct InputTexts { const char* before; const char* after; const char* arrows; const char* about; const char* asking; };
inline const InputTexts kInputTexts[kInputs] = {
    {"Q", "E", "Arrows: move, change   %s/Esc: close", "Enter: set a new key   %s/Esc: close",
     "Press the new key   Esc: cancel"},
    {"LB", "RB", "D-pad: move, change   B: close", "A: set a new key   B: close",
     "Press the new key on the keyboard   B: cancel"},
    {"L1", "R1", "D-pad: move, change   Circle: close", "Cross: set a new key   Circle: close",
     "Press the new key on the keyboard   Circle: cancel"},
};
// The two tab buttons' names and the bottom line (a format for the menu key's name) for the input used last, on About
// or an arrow tab, the menu asking or not. An input that is none is taken for the keyboard.
struct MenuNames { const char* before; const char* after; const char* bottom; };
// The bottom line in the language (English unless one is given), from solo_texts.h: the keyboard's three, then the
// Xbox pad's and the PlayStation pad's, each arrows, about and asking in that order (kTextId's).
inline MenuNames menuNames(Input input, bool about, bool asking, int lang = kLangEn) {
    const int i = input >= 0 && input < kInputs ? input : kInputKeyboard;
    const InputTexts& t = kInputTexts[i];
    const int first = kTxKeyArrows + i * 3;
    return {t.before, t.after, tx(lang, first + (asking ? 2 : about ? 1 : 0))};
}

// ---- the notice ---------------------------------------------------------------------------------------------------------
// Kerosene's Noclip is on F11 under every loader unless its player moved it, so with both installed one press of F11
// would open the menu and switch Noclip. What a start does about it: nothing; a line in the log; or that line and a
// corner message, once ever (RouteArrows.ini remembers it).
enum class Notice { None, Log, Show };

// keroseneBeside: a file Kerosene.asi lies beside RouteArrows.asi. menuKey: the key in effect (0: none). shownBefore:
// the ini says the message was shown. canRemember: false only when RouteArrows.ini is there and could not be read; the
// message would then have to write over a file nobody could read just to remember itself, so it stays in the log.
inline Notice noclipNotice(bool keroseneBeside, int menuKey, bool shownBefore, bool canRemember) {
    if (!keroseneBeside || menuKey != kKeyF11) return Notice::None;
    return shownBefore || !canRemember ? Notice::Log : Notice::Show;
}

// ---- the ini ------------------------------------------------------------------------------------------------------------
// RouteArrows.ini: plain ASCII text, one "key = value" a line, the keys the rows' labels, Menu Key, the notice's and
// Language; Menu Key, Language and the notice at the top, then a section for each kind of route, under its header, with
// that kind's rows. The menu may draw in another language, but the file and the log stay English.
// Notes on what was wrong in it go to the log: at most kNotesMost, and then one line that says more were wrong; a line
// of the file is quoted in a note up to kQuoteMost characters.
constexpr const char* kMenuKeyLabel = "Menu Key";
constexpr const char* kLanguageLabel = "Language";
constexpr const char* kNoticeLabel = "Kerosene Notice Shown";
constexpr int kNotesMost = 12;
constexpr size_t kQuoteMost = 40;
struct Ini { int pos[kRouteKinds][kRowCount]; int menuKey = kMenuKeyDefault; int language = kLangAuto;
             bool noticeShown = false; int found = 0; std::vector<std::string> notes; };
// The settings a key names, as settingNamed numbers them: the rows by their RowId, then Menu Key, the notice and Language.
constexpr int kSettingMenuKey = kRowCount, kSettingNotice = kRowCount + 1, kSettingLanguage = kRowCount + 2;
// The settings the file holds: each kind's rows, Menu Key, the notice and Language.
constexpr int kIniSettings = kRouteKinds * kRowCount + 3;

// The fixed text at the file's top, and above Menu Key: line by line, "" a blank one.
inline const char* const kIniHead[] = {
    "; Route Arrows settings.",
    "; The menu in the game changes them and then writes this file anew: text you add here is not kept.",
    "; To change them here, close the game first, or press ViceHook's plugin reload key (Insert) after you save.",
    "; A setting that is missing or makes no sense takes its default.",
    "",
    "; The key that opens and closes the menu: F1 to F12, Insert, Delete, Home, End, PageUp, PageDown, Pause, ScrollLock,",
    "; or another key's code such as 0x4B (K). Only the keyboard opens the menu; a controller works inside it.",
};
// The fixed text above Language's line, under Menu Key's, in the same way.
inline const char* const kIniLang[] = {
    "",
    "; The menu's language: auto (Windows' display language), or a code:",
    "; en, fr, it, de, es, es-MX, pt-BR, ru, pl, ja, ko, zh-CN, zh-TW.",
};
// The fixed text above the notice's line, under Language's line, in the same way. It is not a row: the menu has no place
// for it.
inline const char* const kIniNotice[] = {
    "",
    "; Only for players who also use Kerosene, whose Noclip key is F11 too. Route Arrows says so once, in a corner message,",
    "; and then writes Yes here. Write No to see that message again.",
};
// The notice's setting as the file holds it: not shown, shown.
inline const char* const kNoticeWords[2] = {"No", "Yes"};
// The fixed text under the notice's line, above the kinds' sections, in the same way.
inline const char* const kIniKinds[] = {
    "",
    "; Each kind of route has its own arrows: the route to your waypoint, a mission's route and a race's.",
    "; The three sections below hold the same settings, one set for each.",
    "",
};
// Under each section's header but the first's, in place of the rows' notes: this, the first's header and a full stop.
inline const char* const kIniSameAs = "; The same settings as under ";

inline bool blank(char c) { return c == ' ' || c == '\t'; }
// [b, e) of s without the spaces and tabs around it.
inline void trimSpan(const char* s, size_t& b, size_t& e) {
    while (b < e && blank(s[b])) ++b;
    while (e > b && blank(s[e - 1])) --e;
}

// A piece of the file as a note quotes it: what is not printable ASCII as '?', cut at kQuoteMost characters with "...".
inline void quoteText(const char* s, size_t n, char* out, size_t cap) {
    size_t at = 0;
    for (size_t i = 0; i < n && i < kQuoteMost && at + 1 < cap; ++i)
        out[at++] = s[i] >= ' ' && s[i] <= '~' ? s[i] : '?';
    out[at] = 0;
    if (n > kQuoteMost) snprintf(out + at, cap - at, "...");
}

inline void addNote(Ini& ini, const char* text) {
    if (int(ini.notes.size()) < kNotesMost) ini.notes.emplace_back(text);
    else if (int(ini.notes.size()) == kNotesMost) ini.notes.emplace_back("more lines were wrong: not listed");
}

// The setting a key names: a row's RowId, kSettingMenuKey or kSettingNotice; or -1.
inline int settingNamed(const char* s, size_t n) {
    if (sameText(s, n, kMenuKeyLabel)) return kSettingMenuKey;
    if (sameText(s, n, kNoticeLabel)) return kSettingNotice;
    if (sameText(s, n, kLanguageLabel)) return kSettingLanguage;
    for (int r = 0; r < kRowCount; ++r)
        if (sameText(s, n, kRows[r].label)) return r;
    return -1;
}

// The kind whose section a line names, the line without the spaces and tabs around it: '[', the kind's section name
// (its tab's) in any case with spaces and tabs around it allowed, and ']'; or -1.
inline int sectionNamed(const char* s, size_t n) {
    if (n < 2 || s[0] != '[' || s[n - 1] != ']') return -1;
    size_t b = 1, e = n - 1;
    trimSpan(s, b, e);
    for (int k = 0; k < kRouteKinds; ++k)
        if (sameText(s + b, e - b, kKindNames[k].tab)) return k;
    return -1;
}

// The notice's setting: Yes or No, or another word a switch takes for its two positions (kSwitchWords), in any case.
// False: none of them, and *shown is then false.
inline bool parseNoticeN(const char* s, size_t n, bool* shown) {
    *shown = false;
    for (const SwitchWord& w : kSwitchWords)
        if (sameText(s, n, w.word)) {
            *shown = w.pos == 1;
            return true;
        }
    return false;
}

// The file's text, any bytes. A UTF-8 byte order mark at its start is skipped; lines end at LF, and a CR before it is
// dropped; spaces and tabs around a line, a key and a value are dropped. Empty lines and those starting with ';' or '#'
// are skipped. Keys and sections' names are matched without regard to case. A line that starts with '[' is a kind's
// section header when sectionNamed says so: the rows' lines after it are that kind's. Any other such line gets a note,
// and the lines after it, up to the next line that starts with '[', are skipped with none. Menu Key and the notice are
// read wherever they stand outside such a skipped part; a row's line before the first header gets a note and changes
// nothing. Each line stands for itself: when a setting comes twice (in a section that comes twice too) the later line
// decides, a wrong value gives its setting's default, and a wrong line never changes another setting. found: the
// settings whose deciding line was read with no note, up to kIniSettings.
inline Ini parseIni(const char* text, size_t n) {
    static_assert(kRouteKinds == 3, "the note on a row's line before any header names the three sections");
    Ini ini;
    defaultPositions(ini.pos);
    // By setting: its deciding line was read rightly.
    bool rowRight[kRouteKinds][kRowCount] = {};
    bool keyRight = false, noticeRight = false, languageRight = false;
    int kind = -1;          // the section the lines are in: a kind, or -1 before the first header
    bool skipped = false;   // the lines are in a section that is none of the kinds'
    static const char kBom[] = "\xEF\xBB\xBF";
    size_t i = n >= 3 && std::memcmp(text, kBom, 3) == 0 ? 3 : 0;
    char quoted[kQuoteMost + 4], shown[32], note[192];
    for (int line = 1; i < n; ++line) {
        size_t b = i, e = i;
        while (e < n && text[e] != '\n') ++e;
        i = e + 1;
        if (e > b && text[e - 1] == '\r') --e;
        trimSpan(text, b, e);
        if (b == e || text[b] == ';' || text[b] == '#') continue;
        if (text[b] == '[') {
            const int named = sectionNamed(text + b, e - b);
            skipped = named < 0;
            if (!skipped) {
                kind = named;
                continue;
            }
            quoteText(text + b, e - b, quoted, sizeof quoted);
            snprintf(note, sizeof note, "line %d: \"%s\" is not a section", line, quoted);
            addNote(ini, note);
            continue;
        }
        if (skipped) continue;
        const void* eq = std::memchr(text + b, '=', e - b);
        if (!eq) {
            quoteText(text + b, e - b, quoted, sizeof quoted);
            snprintf(note, sizeof note, "line %d: no '=' in \"%s\"", line, quoted);
            addNote(ini, note);
            continue;
        }
        size_t kb = b, ke = size_t(static_cast<const char*>(eq) - text), vb = ke + 1, ve = e;
        trimSpan(text, kb, ke);
        trimSpan(text, vb, ve);
        const int which = settingNamed(text + kb, ke - kb);
        if (which < 0) {
            quoteText(text + kb, ke - kb, quoted, sizeof quoted);
            snprintf(note, sizeof note, "line %d: \"%s\" is not a setting", line, quoted);
            addNote(ini, note);
            continue;
        }
        quoteText(text + vb, ve - vb, quoted, sizeof quoted);
        if (which == kSettingMenuKey) {
            keyRight = parseKeyN(text + vb, ve - vb, &ini.menuKey);
            if (!keyRight) {
                keyName(kMenuKeyDefault, shown, sizeof shown);
                snprintf(note, sizeof note, "line %d: %s = \"%s\" names no key that can be used: %s is used", line,
                         kMenuKeyLabel, quoted, shown);
                addNote(ini, note);
            }
            continue;
        }
        if (which == kSettingNotice) {
            noticeRight = parseNoticeN(text + vb, ve - vb, &ini.noticeShown);
            if (!noticeRight) {
                snprintf(note, sizeof note, "line %d: %s = \"%s\" is neither %s nor %s: %s is used", line, kNoticeLabel,
                         quoted, kNoticeWords[1], kNoticeWords[0], kNoticeWords[0]);
                addNote(ini, note);
            }
            continue;
        }
        if (which == kSettingLanguage) {
            languageRight = parseLanguageN(text + vb, ve - vb, &ini.language);
            if (!languageRight) {
                snprintf(note, sizeof note, "line %d: %s = \"%s\" is not auto or a language code: auto is used", line,
                         kLanguageLabel, quoted);
                addNote(ini, note);
            }
            continue;
        }
        if (kind < 0) {
            quoteText(text + kb, ke - kb, quoted, sizeof quoted);
            snprintf(note, sizeof note, "line %d: \"%s\" belongs under %s, %s or %s", line, quoted,
                     kKindNames[kRouteWaypoint].header, kKindNames[kRouteMission].header,
                     kKindNames[kRouteRace].header);
            addNote(ini, note);
            continue;
        }
        const int def = rowDefault(kind, which);
        int pos = def;
        bool exact = false;
        const bool read = parseValueN(which, text + vb, ve - vb, &pos, &exact);
        ini.pos[kind][which] = read ? pos : def;
        rowRight[kind][which] = read && exact;
        if (rowRight[kind][which]) continue;
        valueText(which, ini.pos[kind][which], shown, sizeof shown);
        if (read)
            snprintf(note, sizeof note, "line %d: %s = \"%s\" is not one of its values: %s is used", line,
                     kRows[which].label, quoted, shown);
        else
            snprintf(note, sizeof note, "line %d: %s = \"%s\" makes no sense: %s is used", line, kRows[which].label,
                     quoted, shown);
        addNote(ini, note);
    }
    ini.found = int(keyRight) + int(noticeRight) + int(languageRight);
    for (const auto& rights : rowRight) ini.found += int(std::count(std::begin(rights), std::end(rights), true));
    return ini;
}

// The whole file: kIniHead, Menu Key (the key's name; F11's for a code keyUsable refuses), kIniLang and Language's line
// (auto or a code), kIniNotice and the notice's line, kIniKinds; then each kind's section, a blank line between two:
// its header and its rows' lines, the first kind's each under its note with a blank line before the first row of each
// of the menu's sections but the top's, the others' under kIniSameAs alone. ASCII, lines ending CR LF.
inline std::string formatIni(const int pos[kRouteKinds][kRowCount], int menuKey, bool noticeShown,
                             int language = kLangAuto) {
    static const char kEnd[] = "\r\n";
    std::string s;
    char value[32];
    for (const char* line : kIniHead) s.append(line).append(kEnd);
    keyName(keyUsable(menuKey) ? menuKey : kMenuKeyDefault, value, sizeof value);
    s.append(kMenuKeyLabel).append(" = ").append(value).append(kEnd);
    for (const char* line : kIniLang) s.append(line).append(kEnd);
    languageCode(language, value, sizeof value);
    s.append(kLanguageLabel).append(" = ").append(value).append(kEnd);
    for (const char* line : kIniNotice) s.append(line).append(kEnd);
    s.append(kNoticeLabel).append(" = ").append(kNoticeWords[noticeShown ? 1 : 0]).append(kEnd);
    for (const char* line : kIniKinds) s.append(line).append(kEnd);
    for (int k = 0; k < kRouteKinds; ++k) {
        const bool first = k == 0;
        if (!first) s.append(kEnd);
        s.append(kKindNames[k].header).append(kEnd);
        if (!first) s.append(kIniSameAs).append(kKindNames[kRouteWaypoint].header).append(".").append(kEnd);
        for (int r = 0; r < kRowCount; ++r) {
            if (first && r > 0 && kRows[r].section != kRows[r - 1].section) s.append(kEnd);
            if (first) s.append("; ").append(kRows[r].note).append(kEnd);
            valueText(r, pos[k][r], value, sizeof value);
            s.append(kRows[r].label).append(" = ").append(value).append(kEnd);
        }
    }
    return s;
}

// ---- timers and small rules ---------------------------------------------------------------------------------------------
// Up, Down, Left and Right repeat while held: the first repeat this long after the press, then this often.
constexpr double kRepeatAfter = 0.40, kRepeatEvery = 0.07;
struct Hold { double next = -1; };     // when the held key steps next; below 0: not pressed since it was last up
// Whether a key steps in this frame. hit: it was pressed since the last frame; down: it is held now. A press steps at
// once; a key held with no press since it was last up never steps (one held as the menu opened); a held key steps when
// its time has come, and next kRepeatEvery from now, so that a long frame gives one step and not a burst.
inline bool holdStep(Hold& h, bool hit, bool down, double now) {
    if (hit) {
        h.next = down ? now + kRepeatAfter : -1;
        return true;
    }
    if (!down) {
        h.next = -1;
        return false;
    }
    if (h.next < 0 || now < h.next) return false;
    h.next = now + kRepeatEvery;
    return true;
}

// After the menu closes, the keyboard and the pad's menu buttons are kept from the game while the key or button that
// closed it is held (Esc is the game's pause menu, B its "back"), for kLingerMost at most after the close, and for
// kLingerAfter after it was let go. The cap ends a block that a missed key-up would keep for good.
constexpr double kLingerAfter = 0.25, kLingerMost = 2.0;
struct Linger { int key = 0; double since = 0, until = 0; };  // key: a key's code, or kKeyPadB for the pad's B
inline void lingerStart(Linger& l, int key, double now) { l = Linger{key, now, now + kLingerAfter}; }
// The keyboard and the pad's menu buttons are still kept from the game. Then, or when the clock runs back, the linger
// forgets its key.
inline bool lingerStep(Linger& l, bool keyDown, double now) {
    if (!l.key) return false;
    if (now >= l.since) {
        if (keyDown && now - l.since < kLingerMost) l.until = now + kLingerAfter;
        if (now < l.until) return true;
    }
    l = Linger{};
    return false;
}

// The plugin's guard (solo.inc) stops it at the kFaultLimit-th fault within kFaultWindow seconds: Kerosene's defaults.
constexpr int kFaultLimit = 3;  constexpr double kFaultWindow = 30.0;
struct Faults { double at[kFaultLimit] = {}; int n = 0; };
// Counts a fault, keeping the last kFaultLimit times: whether this one is the kFaultLimit-th within kFaultWindow.
inline bool faultStep(Faults& f, double now) {
    if (f.n < 0 || f.n > kFaultLimit) f = Faults{};
    if (f.n == kFaultLimit) {
        std::copy(f.at + 1, f.at + kFaultLimit, f.at);
        --f.n;
    }
    f.at[f.n++] = now;
    return f.n == kFaultLimit && now - f.at[0] <= kFaultWindow;
}

// A change in the menu is saved when the menu closes, or this long after the last change with it still open, so that
// holding Right on Distance writes the file once.
constexpr double kSaveAfter = 1.0;
inline bool saveDue(bool unsaved, bool menuOpen, double sinceChange) {
    return unsaved && (!menuOpen || sinceChange >= kSaveAfter);
}

// Text broken into lines of at most maxChars columns (below kWrapChars, the line's buffer, in bytes) at its spaces,
// never inside a word that fits a line; a word longer than a line (or CJK text, which is written without spaces) is cut
// between characters, never inside a UTF-8 character. A CJK character is two columns wide, as the game's fonts draw it;
// text without one is measured in characters, as before. Text that does not fit maxLines ends in "..." within maxChars,
// its dots counted in columns. No line starts or ends with a space. Returns the lines written; allocates nothing.
constexpr size_t kWrapChars = 96;      // a line's buffer; maxChars is below it, and a line is at most 1.5 bytes a column
constexpr const char* kEllipsis = "...";

// A UTF-8 character's bytes at s (4 at most, as many as are there) and its code point.
inline int utf8Bytes(const char* s) {
    const unsigned char c = static_cast<unsigned char>(*s);
    if (c < 0x80) return 1;
    if ((c >> 5) == 0x6 && s[1]) return 2;
    if ((c >> 4) == 0xE && s[1] && s[2]) return 3;
    if ((c >> 3) == 0x1E && s[1] && s[2] && s[3]) return 4;
    return 1;
}
inline unsigned utf8CodePoint(const char* s) {
    const unsigned char c = static_cast<unsigned char>(*s);
    const int n = utf8Bytes(s);
    unsigned cp = n == 1 ? c : n == 2 ? c & 0x1Fu : n == 3 ? c & 0x0Fu : c & 0x07u;
    for (int i = 1; i < n; ++i) cp = (cp << 6) | (static_cast<unsigned char>(s[i]) & 0x3Fu);
    return cp;
}
// Two columns wide: the CJK ranges Chinese, Japanese and Korean text is in, and their full-width forms.
inline bool utf8Wide(unsigned cp) {
    return (cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0x303E) || (cp >= 0x3041 && cp <= 0x33FF) ||
           (cp >= 0x3400 && cp <= 0x4DBF) || (cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0xA000 && cp <= 0xA4CF) ||
           (cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFE30 && cp <= 0xFE4F) ||
           (cp >= 0xFF00 && cp <= 0xFF60) || (cp >= 0xFFE0 && cp <= 0xFFE6) ||
           (cp >= 0x20000 && cp <= 0x3FFFD);
}
inline int utf8Cols(const char* s) { return utf8Wide(utf8CodePoint(s)) ? 2 : 1; }
inline size_t textCols(const char* s, size_t bytes) {
    size_t cols = 0;
    for (size_t i = 0; i < bytes;) {
        const int n = utf8Bytes(s + i);
        cols += size_t(utf8Cols(s + i));
        i += size_t(n);
    }
    return cols;
}

inline int wrapText(const char* s, size_t maxChars, int maxLines, char out[][kWrapChars]) {
    maxChars = std::min(maxChars, (kWrapChars - 1) * 2 / 3);
    if (!s || !maxChars || maxLines <= 0) return 0;
    while (*s == ' ') ++s;
    size_t rest = std::strlen(s);
    while (rest && s[rest - 1] == ' ') --rest;
    const size_t dots = std::strlen(kEllipsis);
    int lines = 0;
    while (rest && lines < maxLines) {
        char* line = out[lines++];
        if (textCols(s, rest) <= maxChars) {  // the rest fits this line
            std::memcpy(line, s, rest);
            line[rest] = 0;
            break;
        }
        const bool last = lines == maxLines;
        const size_t room = last ? maxChars - std::min(dots, maxChars) : maxChars;
        // The most characters that fit in room columns, the last space before them (not the first), and whether the
        // character after them is a space: break there, or before the space, or cut the word.
        size_t limit = 0, cols = 0, lastSpace = 0;
        while (limit < rest) {
            const int n = utf8Bytes(s + limit);
            const int w = utf8Cols(s + limit);
            if (cols + size_t(w) > room) break;
            if (s[limit] == ' ' && limit > 0) lastSpace = limit;
            cols += size_t(w);
            limit += size_t(n);
        }
        size_t cut = limit < rest && s[limit] == ' ' ? limit : lastSpace ? lastSpace : limit;
        if (cut == 0) cut = size_t(utf8Bytes(s));  // a character wider than the room: place it anyway, never loop
        size_t len = cut;
        while (len && s[len - 1] == ' ') --len;
        std::memcpy(line, s, len);
        line[len] = 0;
        if (last) {
            const size_t used = textCols(line, len);
            const size_t over = std::min(dots, maxChars > used ? maxChars - used : 0);
            if (over && len + over < kWrapChars) {
                std::memcpy(line + len, kEllipsis, over);
                line[len + over] = 0;
            }
        }
        s += cut;
        rest -= cut;
        while (rest && *s == ' ') {
            ++s;
            --rest;
        }
    }
    return lines;
}

}  // namespace solo
