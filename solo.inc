// The plugin's own side on ViceHook: the script that ticks the arrows and draws the menu, the keyboard and the
// controller in that menu, RouteArrows.ini, and the guard. Not a header: route_probe.cpp includes this text inside its
// namespace, after stateText, and it uses that file's state, its log, the tick (onTick) and the rows' setters. Every
// decision here (the menu, the ini, the menu key, the controller's presses, the notice, the timers) is a solo::
// function of solo_core.h, tested natively; this file reads the keyboard's and the pad's state, calls, draws and does
// the file work.
//
// It rests on two facts. One thread: ViceHook runs each plugin's script as a fiber on the game's script thread and
// calls the key handler on that thread too, so this script and its key handler never run at the same time; they give
// way to each other only in scriptWait, which nothing here calls in the middle of a frame's work. The guard: ViceHook
// is not known to guard a plugin's script, so each piece of the work runs under a structured exception handler of its
// own, with Kerosene's limit (sehCall, soloFaultStop).
//
// Up to 0.8.0 Route Arrows ran inside Kerosene; nothing of Kerosene's is read, written or called here, and the one thing
// that names it is the notice.

// ---- the menu's layout ----------------------------------------------------------------------------------------------
// Fractions of the window (x across, y down), as ViceHook draws; no window size is asked for. One block, to be judged
// in the game. The panel's place and width are Kerosene's own menu's defaults, known to fit players' screens.
constexpr float kPanelLeft = 0.030f, kPanelTop = 0.070f, kPanelWidth = 0.250f;
constexpr float kPadX = 0.012f;                             // inside the panel, left and right
constexpr float kTitleH = 0.040f, kTitleText = 0.022f;      // the title bar, and its text's height
constexpr float kRowH = 0.028f, kRowText = 0.018f;          // a row, and its text's height
constexpr float kHeaderH = 0.022f, kSmallText = 0.0135f;    // a header line, and the headers' and the State's text
constexpr float kStateH = 0.020f;                           // a line of the State text,
constexpr int kStateLines = 2;                              // ...its lines, whose height is always kept, so that the
constexpr size_t kStateChars = 52;                          // panel never changes size, and their characters
constexpr float kFooterH = 0.024f, kFooterText = 0.0125f;   // the footer, and its text's height
constexpr float kGap = 0.004f;                              // below the tab line, and above the footer
constexpr float kSelectedBarW = 0.0025f, kRuleH = 0.0015f;  // the selected row's bar at its left edge; a header's rule
// The tab line under the title bar: a button at each end naming the key or button for the tab before and the tab
// after, and the four tabs between them, each as wide as its name needs out of the room the buttons leave (its
// columns, a CJK character counting two, plus a little padding), so that a longer name in another language still fits.
constexpr float kTabH = 0.034f, kTabText = 0.017f;          // the tab line, and a tab's name's height
constexpr float kTabButtonW = 0.020f, kTabButtonH = 0.024f; // a tab button,
constexpr float kTabButtonText = 0.0135f;                   // ...its name's height
constexpr float kTabEdge = 0.005f;                          // the panel's edge to a button, and a button to the tabs
constexpr float kTabBarH = 0.003f;                          // the bar along the shown tab's foot
constexpr float kTabPad = 4.f;                              // columns added to each tab's name's width
// Segoe UI, the overlay's font: drawText's y is the top of the text box, and a capital letter's middle lies this many
// text heights below it (Kerosene's th::CapCentre). Text is centred on its line by it.
constexpr float kCapCentre = 0.74f;
// Colours, 0xRRGGBBAA. Route's own colour is the title bar's, a switch's "On" and the selected row's bar.
constexpr uint32_t kPanelColour = 0x10141AE6u, kTextColour = 0xECEFF1FFu, kDimColour = 0x9AA3ABFFu;
constexpr uint32_t kRouteColour = 0x22E8CDFFu, kTitleTextColour = 0x0B1F1CFFu;
constexpr uint32_t kSelectedFill = 0x22E8CD33u, kRuleColour = 0xFFFFFF1Fu, kTabButtonFill = 0xFFFFFF24u;
constexpr int kAlignLeft = 0, kAlignCentre = 1, kAlignRight = 2;  // drawText's
// The About tab's lines under its header, label and value: the plugin's version, the ViceHook it runs on, and where its
// settings, its log and its home are. The first two values are filled in as the tab is drawn (drawAbout). The section
// headers, the State header, the Language and Menu Key rows, the About labels and the hook's format are in solo_texts.h,
// in the menu's language.
constexpr int kAboutLines = 5;
const char* const kHome = "github.com/SpysyWeeb/route-arrows";

// ---- state ----------------------------------------------------------------------------------------------------------
// The folder of RouteArrows.asi, with its closing backslash, where the ini and the log lie (unknown: neither is
// touched); and the game program's file name, for the log's first line, so that a report tells which loader it ran
// under.
constexpr DWORD kPathMost = 1024;  // characters of a path
constexpr int kProgramMost = 260;  // bytes of the program's file name, as UTF-8
wchar_t g_soloDir[kPathMost];
bool g_soloDirKnown = false;
char g_program[kProgramMost];
// The menu: open or not, the tab shown, the arrow tabs' selected row and each kind's positions; the ini's Menu Key as
// read, which the file is written with (so that a key ViceHook took is still in the file when ViceHook gives it back);
// and the menu key in effect (0: none).
solo::Menu g_menu;
int g_keyWanted = solo::kMenuKeyDefault;
int g_menuKey = 0;
// ViceHook's own two keys (hookKeys), asked at the start: the menu key is never one of them.
int g_hookConsole = 0, g_hookReload = 0;
// The keyboard, as soloKey reports it: each key held now, and pressed since a frame last looked. ViceHook passes a
// pad's buttons to the key handler as key codes too.
bool g_keyDown[solo::kKeyCodes], g_keyHit[solo::kKeyCodes];
// Up, Down, Left and Right, the menu's step for each, and their repeat while held: one Hold a direction, for the
// keyboard's arrow and the D-pad's alike.
constexpr int kNavKeys[] = {solo::kKeyUp, solo::kKeyDown, solo::kKeyLeft, solo::kKeyRight};
constexpr solo::Nav kNavSteps[] = {solo::kNavUp, solo::kNavDown, solo::kNavLeft, solo::kNavRight};
solo::Hold g_holds[std::size(kNavKeys)];
solo::Linger g_linger;  // after the menu closed: the keyboard and the pad's menu buttons are still kept from the game
// The pad, asked of ViceHook where it has both of these calls: its buttons (getPadState), which count only while the
// game is in view (gameInView). Both are newer than ViceHook 0.3.2, so they are looked up at the start and not linked.
// Both set, or neither: then the pad's buttons are the ones the key handler passed.
using PadStateFn = BOOL (*)(VhPad*);
using InViewFn = BOOL (*)();
PadStateFn g_padState = nullptr;
InViewFn g_inView = nullptr;
// The kind of pad used last (getPadKind: 2 a PlayStation pad), for the names of its buttons. Newer than the two above
// (ViceHook 0.12.0), so it is looked up on its own and may be missing where they are there.
using PadKindFn = int (*)();
PadKindFn g_padKindOf = nullptr;
solo::PadWatch g_padWatch;  // for the open menu's presses
unsigned g_padHeld = 0;     // the eight buttons down in this frame (PadButton bits); 0 while the pad is not looked at
bool g_padLast = false;     // the open menu's last press was the pad's: the menu names its buttons
int g_padKind = 0;          // getPadKind's answer at that press; 0 where this ViceHook has no getPadKind
bool g_padSaid = false;     // the log has said in this load that a pad's press reached the menu
// The menu's language: Windows' display language, asked once at the start (GetUserDefaultUILanguage, mapped by
// solo::langFromLangId), and the one in effect (solo::langInEffect: the ini's Language setting, or that one for Auto).
// The ini, the log and the banner stay English.
int g_systemLang = solo::kLangEn;
// The notice to players who also run Kerosene: whether Kerosene.asi lies beside RouteArrows.asi (looked for once, at
// the start), what the start decided (solo::noclipNotice), and the ini's Kerosene Notice Shown, which the file is
// written with.
bool g_keroseneBeside = false;
solo::Notice g_notice = solo::Notice::None;
bool g_noticeShown = false;
// Its line in the log, at every start it applies to (English, as the log is); its corner message is kTxNoticeKerosene,
// shown once ever.
const char* const kNoticeLog = "Kerosene.asi is beside RouteArrows.asi, and F11 is Kerosene's Noclip key too unless it "
                               "was changed there (Settings > Hotkeys) or here (Menu Key, in the menu or in "
                               "RouteArrows.ini)";
// The guard: the faults counted; whether it stopped the plugin for this load, what its corner message says, and when
// that was last shown.
solo::Faults g_faults;
bool g_soloStopped = false;
char g_stoppedText[256];
double g_stoppedSaidAt = 0;
constexpr double kStoppedSayEvery = 5.0;  // seconds: a press of the menu key shows the stop's message again this often
// Said once per load: the tick's corner message (ready, or the guards failed), and that the ini could not be written.
bool g_soloSaid = false, g_writeFailSaid = false;
// A change not yet written to the ini, and when the last change was.
bool g_unsaved = false;
double g_changedAt = 0;

// ---- the guard ------------------------------------------------------------------------------------------------------
// fn(arg) under a structured exception handler: 0, or the exception's code (1 for a code of 0). Nothing else is in this
// function: __try takes no object that needs unwinding.
unsigned sehCall(void (*fn)(void*), void* arg) {
    unsigned code = 0;
    __try {
        fn(arg);
    } __except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
        return code ? code : 1;
    }
    return 0;
}

// A piece of the plugin's work, by its name in the log. Nothing C++ may leave it either: an exception is caught and
// logged, as onTick does, and noted (threw).
struct Piece {
    const char* name;
    void (*run)();
    bool threw;
};

void runPiece(void* p) {
    Piece& piece = *static_cast<Piece*>(p);
    try {
        piece.run();
    } catch (...) {
        piece.threw = true;
        plog("unexpected error in the %s", piece.name);
    }
}

// A piece run under the guard, and its fault logged: the fault's code, or 0. After a fault, whatever it was, no region
// of the game's memory kept by readMem is trusted: all are dropped.
unsigned guarded(Piece& piece) {
    const unsigned code = sehCall(runPiece, &piece);
    if (code == EXCEPTION_ACCESS_VIOLATION) plog("the %s faulted (access violation)", piece.name);
    else if (code) plog("the %s faulted (exception 0x%08X)", piece.name, code);
    if (code) probe::regionsDrop(g_regions);
    return code;
}

// The arrows ended under the guard when it stops the plugin: one attempt, so that chevrons still out go where that is
// still allowed. After a fault inside the game's icons the plugin's own latches (noteIconFault) leave the rest, as they
// do for the tick.
void endForStop() {
    probe::regionsDrop(g_regions);  // the regions kept may be gone by now
    endArrows("faults");
}

void endArrowsGuarded() {
    Piece piece{"arrows' end", endForStop, false};
    guarded(piece);
}

// ---- files ----------------------------------------------------------------------------------------------------------
constexpr wchar_t kIniName[] = L"RouteArrows.ini", kIniTemp[] = L"RouteArrows.ini.tmp";
constexpr wchar_t kKeroseneFile[] = L"Kerosene.asi";
constexpr size_t kIniMost = 64 * 1024;  // bytes: a larger file is not ours, and is not read

// A file of that name in the folder of RouteArrows.asi: false while that folder is not known, or the path does not fit.
bool soloPath(const wchar_t* name, wchar_t* out) {
    if (!g_soloDirKnown) return false;
    const int n = swprintf(out, kPathMost, L"%ls%ls", g_soloDir, name);
    return n > 0 && DWORD(n) < kPathMost;
}

// A path as UTF-8, for the log.
void utf8Of(const wchar_t* text, char* out, int cap) {
    if (WideCharToMultiByte(CP_UTF8, 0, text, -1, out, cap, nullptr, nullptr) <= 0) snprintf(out, size_t(cap), "?");
}

// A file named Kerosene.asi beside RouteArrows.asi, for the notice: Kerosene's Noclip is on F11 unless its player moved
// it. The file is only looked for, never opened.
bool keroseneBeside() {
    wchar_t path[kPathMost];
    if (!soloPath(kKeroseneFile, path)) return false;
    const DWORD a = GetFileAttributesW(path);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// The game program's file name without its folder ("larp.exe"), as UTF-8; "" when it cannot be found.
void programName(char* out, int cap) {
    wchar_t path[kPathMost];
    out[0] = 0;
    const DWORD n = GetModuleFileNameW(nullptr, path, kPathMost);
    if (n == 0 || n >= kPathMost) return;
    const wchar_t* name = path;
    for (const wchar_t* c = path; *c; ++c)
        if (*c == L'\\' || *c == L'/') name = c + 1;
    if (WideCharToMultiByte(CP_UTF8, 0, name, -1, out, cap, nullptr, nullptr) <= 0) out[0] = 0;
}

// ViceHook's own two keys, its console's and its plugin reload's, whose presses never reach a plugin. getHookKey is
// newer than ViceHook 0.3.2, so it is looked up and not linked; without it they are 0.3.2's, which cannot be changed
// there.
constexpr int kHookConsoleBefore = 0xC0, kHookReloadBefore = 0x2D;  // ` and Insert
void hookKeys(int* console, int* reload) {
    *console = kHookConsoleBefore;
    *reload = kHookReloadBefore;
    const HMODULE hook = GetModuleHandleW(L"ViceHook.dll");
    const FARPROC found = hook ? GetProcAddress(hook, "getHookKey") : nullptr;
    if (!found) return;
    const auto hookKey = reinterpret_cast<int (*)(int)>(reinterpret_cast<void*>(found));
    *console = hookKey(VH_KEY_CONSOLE);
    *reload = hookKey(VH_KEY_RELOAD);
}

// RouteArrows.ini as found at the start: read and parsed into ini, not there, or there and not read (it could not be
// opened or read, or is larger than kIniMost).
enum class IniFile { Read, Missing, Unreadable };
IniFile readIni(solo::Ini* ini) {
    wchar_t path[kPathMost];
    if (!soloPath(kIniName, path)) return IniFile::Unreadable;
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
        return GetLastError() == ERROR_FILE_NOT_FOUND ? IniFile::Missing : IniFile::Unreadable;
    FILE* f = _wfopen(path, L"rb");
    if (!f) return IniFile::Unreadable;
    std::string text(kIniMost + 1, '\0');
    const size_t n = fread(&text[0], 1, text.size(), f);
    const bool failed = ferror(f) != 0;
    fclose(f);
    if (failed || n > kIniMost) return IniFile::Unreadable;
    *ini = solo::parseIni(text.data(), n);
    return IniFile::Read;
}

// RouteArrows.ini written anew from the menu's positions, the key as read and the notice's setting: to
// RouteArrows.ini.tmp in the same folder, then moved over the old file, so that a reader finds the old file or the new
// one, never half of one. A step that fails after the temporary file was made deletes it again, so that nothing is left
// beside the .asi. C runtime and kernel file calls only, so that DllMain may run it at an unload. One log line either
// way, naming the step that failed.
bool writeIni() {
    const std::string text = solo::formatIni(g_menu.pos, g_keyWanted, g_noticeShown, g_menu.language);
    wchar_t ini[kPathMost], temp[kPathMost];
    const char* step = "open";
    DWORD error = ERROR_PATH_NOT_FOUND;
    if (soloPath(kIniName, ini) && soloPath(kIniTemp, temp)) {
        FILE* f = _wfopen(temp, L"wb");
        error = GetLastError();
        if (f) {
            step = "write";
            const bool written = fwrite(text.data(), 1, text.size(), f) == text.size() && fflush(f) == 0;
            error = GetLastError();
            const bool closed = fclose(f) == 0;
            if (written && !closed) error = GetLastError();
            if (written && closed) {
                step = "rename";
                if (MoveFileExW(temp, ini, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                    plog("RouteArrows.ini written");
                    return true;
                }
                error = GetLastError();
            }
            DeleteFileW(temp);
        }
    }
    plog("RouteArrows.ini could not be written (%s, error %lu): the change holds until the game closes", step, error);
    return false;
}

// The ini written now. The unsaved mark is cleared either way, so that a folder that cannot be written is tried again
// at the next change and not every frame. A failure is said in a corner message once per load, when say is set (not in
// DllMain, which makes file calls only).
void saveNow(bool say) {
    g_unsaved = false;
    if (writeIni() || !say || g_writeFailSaid) return;
    g_writeFailSaid = true;
    showNotification(solo::tx(g_lang, solo::kTxSaveFail));
}

// ---- the pad --------------------------------------------------------------------------------------------------------
// getPadState and gameInView looked up in this ViceHook, at the start: both kept, or neither; and getPadKind, on its
// own.
void padLookUp() {
    const HMODULE hook = GetModuleHandleW(L"ViceHook.dll");
    const FARPROC state = hook ? GetProcAddress(hook, "getPadState") : nullptr;
    const FARPROC inView = hook ? GetProcAddress(hook, "gameInView") : nullptr;
    const FARPROC kind = hook ? GetProcAddress(hook, "getPadKind") : nullptr;
    if (kind) g_padKindOf = reinterpret_cast<PadKindFn>(reinterpret_cast<void*>(kind));
    if (!state || !inView) return;
    g_padState = reinterpret_cast<PadStateFn>(reinterpret_cast<void*>(state));
    g_inView = reinterpret_cast<InViewFn>(reinterpret_cast<void*>(inView));
}

// The eight buttons down now, and whether a press of them counts: with the game in view where the pad is asked; always
// where the key handler is the source, which gets a pad's buttons only then.
unsigned padNow(bool* seen) {
    if (!g_padState) {
        *seen = true;
        return solo::padFromKeys(g_keyDown);
    }
    *seen = g_inView() != FALSE;
    VhPad pad{};
    return *seen && g_padState(&pad) ? solo::padFromButtons(pad.buttons) : 0;
}

// Button b of the PadButton bits.
bool padBit(unsigned buttons, int b) { return ((buttons >> b) & 1u) != 0; }

// ---- from a row to the plugin ---------------------------------------------------------------------------------------
// A kind's row's position handed to its setter. The menu keeps the positions; g_sets is the plugin's copy, written only
// through the setters. A kind that is none changes nothing.
void applyRow(int kind, int row, int pos) {
    if (!solo::kindValid(kind)) return;
    Settings& s = g_sets[kind];
    const double value = solo::rowNumber(row, pos);
    switch (row) {
    case solo::kRowArrows: onArrowsRow(kind, pos != 0); break;
    case solo::kRowColour: onColour(kind, pos); break;
    case solo::kRowSize: onSize(kind, float(value)); break;
    case solo::kRowTilt: onTilt(kind, int(value)); break;
    case solo::kRowPulse: onPulse(kind, pos); break;
    case solo::kRowDistance: onDistance(kind, int(value)); break;
    case solo::kRowSpacing: onSpacing(kind, int(value)); break;
    case solo::kRowLane: onLane(kind, pos); break;
    case solo::kRowHints: onSetting(s.hints, pos != 0); break;
    case solo::kRowVehicleOnly: onSetting(s.vehicleOnly, pos != 0); break;
    case solo::kRowFadeStopped: onSetting(s.fadeStopped, pos != 0); break;
    }
}

// The kind's setting holds what its row's position says: the self-check after the start hands every row its value.
bool rowHolds(int kind, int row, int pos) {
    if (!solo::kindValid(kind)) return false;
    const Settings& s = g_sets[kind];
    const double value = solo::rowNumber(row, pos);
    switch (row) {
    case solo::kRowArrows: return s.arrows == (pos != 0);
    case solo::kRowColour: return s.colour == pos;
    case solo::kRowSize: return s.size == float(value);
    case solo::kRowTilt: return s.tilt == int(value);
    case solo::kRowPulse: return s.pulse == pos;
    case solo::kRowDistance: return s.reach == int(value);
    case solo::kRowSpacing: return s.spacing == int(value);
    case solo::kRowLane: return s.lane == pos;
    case solo::kRowHints: return s.hints == (pos != 0);
    case solo::kRowVehicleOnly: return s.vehicleOnly == (pos != 0);
    case solo::kRowFadeStopped: return s.fadeStopped == (pos != 0);
    }
    return false;
}

// ---- drawing --------------------------------------------------------------------------------------------------------
// The y that puts text of that height in the middle of a line h high whose top is at top.
float textY(float top, float h, float size) { return top + h / 2 - kCapCentre * size; }

// The header line before a row, or null: before the first row of each section but the top's.
const char* headerBefore(int row) {
    if (row == 0 || solo::kRows[row].section == solo::kRows[row - 1].section) return nullptr;
    return solo::sectionText(g_lang, solo::kRows[row].section);
}

// The body's height, the same on every tab so that the panel never changes size: an arrow tab's rows with their
// header lines.
float bodyHeight() {
    float h = 0;
    for (int r = 0; r < solo::kRowCount; ++r) h += kRowH + (headerBefore(r) ? kHeaderH : 0.f);
    return h;
}

// The panel's height: the title bar, the tab line, the body, the State's header and lines, the footer, and the gaps.
float panelHeight() {
    return kTitleH + kTabH + kGap + bodyHeight() + kHeaderH + kStateLines * kStateH + kGap + kFooterH;
}

// A header line: its name in small dim text, and a rule along its foot.
void drawHeader(const char* name, float top) {
    drawText(name, kPanelLeft + kPadX, textY(top, kHeaderH, kSmallText), kSmallText, kDimColour, kAlignLeft);
    drawRect(kPanelLeft + kPadX, top + kHeaderH - kRuleH, kPanelWidth - 2 * kPadX, kRuleH, kRuleColour);
}

// The selected line's fill, and the bar at its left edge.
void drawSelection(float top) {
    drawRect(kPanelLeft, top, kPanelWidth, kRowH, kSelectedFill);
    drawRect(kPanelLeft, top, kSelectedBarW, kRowH, kRouteColour);
}

// The tab line: at each end a button that names the key or button for the tab before and the tab after (names), and
// between them the four tabs, the one shown filled, with a bar in Route's colour along its foot and its name bright;
// then a rule along the line's foot, across the panel.
void drawTabLine(float top, int shown, const solo::MenuNames& names) {
    const float buttonTop = top + (kTabH - kTabButtonH) / 2;
    const float buttonLeft[2] = {kPanelLeft + kTabEdge, kPanelLeft + kPanelWidth - kTabEdge - kTabButtonW};
    const char* const buttonName[2] = {names.before, names.after};
    for (int b = 0; b < 2; ++b) {
        drawRect(buttonLeft[b], buttonTop, kTabButtonW, kTabButtonH, kTabButtonFill);
        drawText(buttonName[b], buttonLeft[b] + kTabButtonW / 2, textY(buttonTop, kTabButtonH, kTabButtonText),
                 kTabButtonText, kTextColour, kAlignCentre);
    }
    const float room = kPanelWidth - 2 * (2 * kTabEdge + kTabButtonW);
    float weights[solo::kTabs], total = 0.f;
    for (int t = 0; t < solo::kTabs; ++t) {
        const char* name = solo::tabText(g_lang, t);
        weights[t] = float(solo::textCols(name, std::strlen(name))) + kTabPad;
        total += weights[t];
    }
    float x = kPanelLeft + 2 * kTabEdge + kTabButtonW;
    for (int t = 0; t < solo::kTabs; ++t) {
        const float cell = total > 0.f ? room * weights[t] / total : room / solo::kTabs;
        if (t == shown) {
            drawRect(x, top, cell, kTabH, kSelectedFill);
            drawRect(x, top + kTabH - kTabBarH, cell, kTabBarH, kRouteColour);
        }
        drawText(solo::tabText(g_lang, t), x + cell / 2, textY(top, kTabH, kTabText), kTabText,
                 t == shown ? kTextColour : kDimColour, kAlignCentre);
        x += cell;
    }
    drawRect(kPanelLeft, top + kTabH - kRuleH, kPanelWidth, kRuleH, kRuleColour);
}

// A row of the arrow tab of that kind: its label at the left and the kind's value at the right edge. A switch shows On
// in Route's colour or Off dim; the selected row has the fill and the bar, and a list's or a number's value there is
// shown as "< value >".
void drawRow(int kind, int row, float top, bool selected) {
    const float y = textY(top, kRowH, kRowText);
    const int pos = g_menu.pos[kind][row];
    if (selected) drawSelection(top);
    drawText(solo::rowText(g_lang, row), kPanelLeft + kPadX, y, kRowText, kTextColour, kAlignLeft);
    char value[48], shown[64];
    solo::shownTextLang(g_lang, row, pos, value, sizeof value);
    uint32_t colour = kTextColour;
    const char* text = value;
    if (solo::kRows[row].kind == solo::kSwitch) {
        colour = pos ? kRouteColour : kDimColour;
    } else if (selected) {
        snprintf(shown, sizeof shown, "< %s >", value);
        text = shown;
    }
    drawText(text, kPanelLeft + kPanelWidth - kPadX, y, kRowText, colour, kAlignRight);
}

// An arrow tab's body: the rows in the menu's order with their header lines, with that kind's values.
void drawRows(int kind, float top) {
    for (int r = 0; r < solo::kRowCount; ++r) {
        if (const char* header = headerBefore(r)) {
            drawHeader(header, top);
            top += kHeaderH;
        }
        drawRow(kind, r, top, r == g_menu.cursor);
        top += kRowH;
    }
}

// The About tab's body: the Language line and the Menu Key line, one of them selected (g_menu.aboutCursor), the
// selected line with the fill and the bar and, for Language, its value between brackets; the Menu Key line shows the
// menu key at the right edge, or, while the menu asks for the new one, what to do, in Route's colour; then the header
// About and its lines, each label dim at the left and its value at the right edge. The rest of the body stays empty.
void drawAbout(float top) {
    const float left = kPanelLeft + kPadX, right = kPanelLeft + kPanelWidth - kPadX;
    const int cursor = g_menu.aboutCursor >= 0 && g_menu.aboutCursor < solo::kAboutRows ? g_menu.aboutCursor
                                                                                        : solo::kAboutLanguage;
    {
        const bool selected = cursor == solo::kAboutLanguage;
        const float y = textY(top, kRowH, kRowText);
        if (selected) drawSelection(top);
        char language[64], shown[72];
        solo::languageShown(g_menu.language, g_systemLang, g_lang, language, sizeof language);
        if (selected) snprintf(shown, sizeof shown, "< %s >", language);
        drawText(solo::tx(g_lang, solo::kTxLanguage), left, y, kRowText, kTextColour, kAlignLeft);
        drawText(selected ? shown : language, right, y, kRowText, kTextColour, kAlignRight);
        top += kRowH;
    }
    {
        const bool selected = cursor == solo::kAboutMenuKey;
        const float y = textY(top, kRowH, kRowText);
        if (selected) drawSelection(top);
        char key[16];
        solo::keyShown(g_menuKey, key, sizeof key);
        drawText(solo::tx(g_lang, solo::kTxMenuKey), left, y, kRowText, kTextColour, kAlignLeft);
        drawText(g_menu.asking ? solo::tx(g_lang, solo::kTxPressAKey) : key, right, y, kRowText,
                 g_menu.asking ? kRouteColour : kTextColour, kAlignRight);
        top += kRowH;
    }
    drawHeader(solo::tx(g_lang, solo::kTxTabAbout), top);
    top += kHeaderH;
    const uint32_t v = getHookVersion();
    char hook[32];
    snprintf(hook, sizeof hook, solo::tx(g_lang, solo::kTxHookFormat), (v >> 16) & 0xFFu, (v >> 8) & 0xFFu, v & 0xFFu);
    const char* const labels[kAboutLines] = {solo::tx(g_lang, solo::kTxVersion), solo::tx(g_lang, solo::kTxRunsOn),
                                             solo::tx(g_lang, solo::kTxSettingsLabel),
                                             solo::tx(g_lang, solo::kTxLogLabel),
                                             solo::tx(g_lang, solo::kTxHomeLabel)};
    const char* const values[kAboutLines] = {kVersion, hook, "RouteArrows.ini", "RouteArrows.log", kHome};
    for (int i = 0; i < kAboutLines; ++i) {
        const float y = textY(top, kRowH, kRowText);
        drawText(labels[i], left, y, kRowText, kDimColour, kAlignLeft);
        drawText(values[i], right, y, kRowText, kTextColour, kAlignRight);
        top += kRowH;
    }
}

// The open menu, drawn in this frame: the panel, the title bar, the tab line, the body of the tab shown (a tab out of
// range counts as the first), the State text (stateText), and the footer, which names the keys or the buttons of the
// input used last, or says how to answer while the menu asks for its new key (solo::menuNames).
void drawMenu() {
    const float left = kPanelLeft + kPadX;
    const int tab = g_menu.tab >= 0 && g_menu.tab < solo::kTabs ? g_menu.tab : 0;
    const solo::MenuNames names =
        solo::menuNames(solo::inputUsed(g_padLast, g_padKind), tab == solo::kTabAbout, g_menu.asking, g_lang);
    float y = kPanelTop;
    drawRect(kPanelLeft, y, kPanelWidth, panelHeight(), kPanelColour);
    drawRect(kPanelLeft, y, kPanelWidth, kTitleH, kRouteColour);
    drawText("Route Arrows", left, textY(y, kTitleH, kTitleText), kTitleText, kTitleTextColour, kAlignLeft);
    y += kTitleH;
    drawTabLine(y, tab, names);
    y += kTabH + kGap;
    if (tab == solo::kTabAbout) drawAbout(y);
    else drawRows(tab, y);
    y += bodyHeight();
    drawHeader(solo::tx(g_lang, solo::kTxState), y);
    y += kHeaderH;
    char state[256], lines[kStateLines][solo::kWrapChars];
    stateText(state, sizeof state, g_lang);
    const int n = solo::wrapText(state, kStateChars, kStateLines, lines);
    for (int i = 0; i < n; ++i) {
        const float top = y + float(i) * kStateH;
        drawText(lines[i], left, textY(top, kStateH, kSmallText), kSmallText, kTextColour, kAlignLeft);
    }
    y += kStateLines * kStateH + kGap;
    char key[16], footer[256];
    solo::keyShown(g_menuKey, key, sizeof key);
    snprintf(footer, sizeof footer, names.bottom, key);
    drawText(footer, left, textY(y, kFooterH, kFooterText), kFooterText, kDimColour, kAlignLeft);
}

// ---- one frame ------------------------------------------------------------------------------------------------------
// A kind's row's position changed in the menu: the plugin takes it at once, and the ini is due to be written.
void rowChanged(int kind, int row, double now) {
    applyRow(kind, row, g_menu.pos[kind][row]);
    g_unsaved = true;
    g_changedAt = now;
}

// The asking menu got its answer: the menu key is that key from now on, also in the ini, which is due to be written.
void menuKeyChanged(int vk, double now) {
    if (vk == g_menuKey && vk == g_keyWanted) return;
    g_keyWanted = g_menuKey = vk;
    g_unsaved = true;
    g_changedAt = now;
    char key[16];
    solo::keyName(vk, key, sizeof key);
    plog("menu key: %s (changed in the menu)", key);
}

// The About tab's Language row changed: the menu speaks the new language from this frame on, and the ini is due to be
// written. The log stays English: its line is the setting's code, as the ini writes it.
void languageChanged(double now) {
    g_lang = solo::langInEffect(g_menu.language, g_systemLang);
    g_unsaved = true;
    g_changedAt = now;
    char code[16];
    solo::languageCode(g_menu.language, code, sizeof code);
    plog("language: %s", code);
}

// Keys: the keyboard's presses since the last frame are taken and every one forgotten, so that a key pressed while the
// menu was closed never acts later. The pad is looked at only while the menu is open, or while B, which closed it, is
// still kept from the game: with the menu closed a frame costs what it did before the controller. The menu key opens
// the closed menu, with every hold forgotten and every pad button taken as held (one already down does nothing until it
// has been let go and pressed again). The open menu closes on the menu key, Esc, Backspace or B, and the game is then
// kept from the keyboard and the pad's menu buttons while that key or button is held (Esc is the game's pause menu, B
// its "back"); else Q or the left bumper goes to the tab before and E or the right bumper to the tab after, once a
// press, and a tab change forgets every hold, so that a direction held across it changes nothing in the new tab until
// it is pressed again; then each direction steps as solo::holdStep says, the keyboard's arrow and the D-pad's sharing
// one Hold, and Enter or A steps once a press. While the menu asks for its new key (Enter or A on the Menu Key line)
// none of that acts: Esc, Backspace or B gives the question up, and a key that can be the menu key, pressed with no
// modifier held (solo::askedKey), answers it; the menu stays open either way, with every hold forgotten. A press of the
// pad's in the open menu makes it the input the menu names, asking ViceHook what kind of pad it is; a key's makes it
// the keyboard again. On About, Up and Down move between Language and Menu Key, Left and Right (or Enter) step the
// language round, and the change is saved like a row's.
void keysPiece() {
    const double now = nowSec();
    const bool menuKey = g_menuKey && g_keyHit[g_menuKey], esc = g_keyHit[solo::kKeyEsc],
               back = g_keyHit[solo::kKeyBack], enter = g_keyHit[solo::kKeyEnter], tabBefore = g_keyHit[solo::kKeyQ],
               tabAfter = g_keyHit[solo::kKeyE];
    bool nav[std::size(kNavKeys)];
    bool typed = menuKey || esc || back || enter || tabBefore || tabAfter;  // any of the keyboard's presses
    for (size_t i = 0; i < std::size(kNavKeys); ++i) {
        nav[i] = g_keyHit[kNavKeys[i]];
        typed = typed || nav[i];
    }
    const int asked = g_menu.asking ? solo::askedKey(g_keyHit, g_keyDown, g_hookConsole, g_hookReload) : 0;
    typed = typed || asked != 0;
    std::fill(std::begin(g_keyHit), std::end(g_keyHit), false);
    g_padHeld = 0;
    bool seen = false;
    if (g_menu.open || g_linger.key == solo::kKeyPadB) g_padHeld = padNow(&seen);
    if (!g_menu.open) {
        if (!menuKey) return;
        g_menu.open = true;
        g_menu.asking = false;
        for (solo::Hold& h : g_holds) h = solo::Hold{};
        g_padWatch = solo::PadWatch{};
        g_padLast = false;
        plog("menu opened");
        return;
    }
    const unsigned pad = solo::padPresses(g_padWatch, seen, g_padHeld);
    if (pad) {
        g_padLast = true;
        g_padKind = g_padKindOf ? g_padKindOf() : 0;
        if (!g_padSaid) plog("controller: a button reached the menu");
        g_padSaid = true;
    } else if (typed) {
        g_padLast = false;
    }
    if (g_menu.asking) {
        const bool givenUp = esc || back || padBit(pad, solo::kPadB);
        if (!givenUp && !asked) return;
        if (!givenUp) menuKeyChanged(asked, now);
        g_menu.asking = false;
        for (solo::Hold& h : g_holds) h = solo::Hold{};
        return;
    }
    if (menuKey || esc || back || padBit(pad, solo::kPadB)) {
        g_menu.open = false;
        solo::lingerStart(g_linger, esc ? solo::kKeyEsc : back ? solo::kKeyBack : menuKey ? g_menuKey : solo::kKeyPadB,
                          now);
        return;
    }
    const int tabWas = g_menu.tab;
    if (tabBefore || padBit(pad, solo::kPadLB)) solo::menuStep(g_menu, solo::kNavTabBefore);
    if (tabAfter || padBit(pad, solo::kPadRB)) solo::menuStep(g_menu, solo::kNavTabAfter);
    if (g_menu.tab != tabWas)
        for (solo::Hold& h : g_holds) h = solo::Hold{};
    for (size_t i = 0; i < std::size(kNavKeys); ++i) {
        const int b = int(i);  // the direction's PadButton: the pads' directions are in Nav's order
        if (!solo::holdStep(g_holds[i], nav[i] || padBit(pad, b), g_keyDown[kNavKeys[i]] || padBit(g_padHeld, b), now))
            continue;
        const solo::MenuChange c = solo::menuStep(g_menu, kNavSteps[i]);
        if (c.row >= 0) rowChanged(c.kind, c.row, now);
        else if (c.language) languageChanged(now);
    }
    if (!enter && !padBit(pad, solo::kPadA)) return;
    const solo::MenuChange c = solo::menuStep(g_menu, solo::kNavEnter);
    if (c.row >= 0) rowChanged(c.kind, c.row, now);
    else if (c.language) languageChanged(now);
}

// Tick: onTick. Then, once per load, the corner message: the guards failed, or, when the game first holds our chevron
// kind, that the plugin is ready and which key opens its menu; and right after it, in the same frame, the notice, when
// the start decided to show it (ViceHook stacks up to five messages). Not at the script's start: during a cold start's
// loading nobody reads a corner message, and after a reload it comes at once anyway. The notice is then remembered in
// the ini, written by the menu piece's ordinary save.
void tickPiece() {
    onTick();
    if (g_soloSaid) return;
    char text[256], key[16];
    if (g_guard < 0) {
        snprintf(text, sizeof text, solo::tx(g_lang, solo::kTxOffReason), kVersion,
                 reasonText(g_blockReason, g_lang));
    } else if (!g_iconsSeen) {
        return;
    } else if (!g_menuKey) {
        snprintf(text, sizeof text, solo::tx(g_lang, solo::kTxNoMenuKey), kVersion);
    } else {
        solo::keyShown(g_menuKey, key, sizeof key);
        snprintf(text, sizeof text, solo::tx(g_lang, solo::kTxReady), kVersion, key,
                 solo::anyArrowsOn(g_sets) ? "" : solo::tx(g_lang, solo::kTxReadyNoArrows));
    }
    showNotification(text);
    g_soloSaid = true;
    if (g_notice != solo::Notice::Show) return;
    showNotification(solo::tx(g_lang, solo::kTxNoticeKerosene));
    g_noticeShown = true;
    g_unsaved = true;
    g_changedAt = nowSec();
}

// Menu: drawn while open; the keyboard and the pad's menu buttons kept from the game while it is open, and after it
// closed while solo::lingerStep says so; a change written when solo::saveDue says so.
void menuPiece() {
    const double now = nowSec();
    if (g_menu.open) drawMenu();
    const bool closerDown = g_linger.key == solo::kKeyPadB ? padBit(g_padHeld, solo::kPadB) : g_keyDown[g_linger.key];
    if (g_menu.open || solo::lingerStep(g_linger, closerDown, now))
        blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);
    if (solo::saveDue(g_unsaved, g_menu.open, now - g_changedAt)) saveNow(true);
}

// ---- start and stop -------------------------------------------------------------------------------------------------
// The start, in the script's first frame: every setting its default and nothing out; the log beside RouteArrows.asi;
// the ini, each kind's rows handed their values in the kinds' and the rows' order and checked; the menu key; the pad;
// the notice. A fault in here stops the plugin at once (soloFaultStop): a half-made start is not ticked.
void soloStart() {
    resetState();
    g_soloDirKnown = asiFolder(g_soloDir, kPathMost);
    if (g_soloDirKnown) g_log = openLogIn(g_soloDir);
    programName(g_program, kProgramMost);
    plog("Route Arrows %s on ViceHook %06X; program %s", kVersion, getHookVersion(), g_program);

    solo::Ini ini{};
    solo::defaultPositions(ini.pos);
    const IniFile found = readIni(&ini);
    static_assert(sizeof g_menu.pos == sizeof ini.pos, "the menu keeps every kind's positions as the ini reads them");
    std::memcpy(g_menu.pos, ini.pos, sizeof g_menu.pos);
    g_keyWanted = ini.menuKey;
    g_noticeShown = ini.noticeShown;
    g_menu.language = ini.language;
    g_systemLang = solo::langFromLangId(GetUserDefaultUILanguage());
    g_lang = solo::langInEffect(g_menu.language, g_systemLang);
    wchar_t path[kPathMost];
    char where[512] = "RouteArrows.ini";
    if (soloPath(kIniName, path)) utf8Of(path, where, int(sizeof where));
    if (found == IniFile::Read) plog("settings %s: read, %d setting(s)", where, ini.found);
    else if (found == IniFile::Missing) plog("settings %s: not there, written with the defaults", where);
    else plog("settings %s: could not be read, the defaults are used", where);
    for (const std::string& note : ini.notes) plog("RouteArrows.ini: %s", note.c_str());
    {
        char chosen[16];
        solo::languageCode(g_menu.language, chosen, sizeof chosen);
        plog("language: %s (Windows: %s), menu in %s", chosen, solo::kLangCodes[g_systemLang], solo::kLangCodes[g_lang]);
    }
    if (found == IniFile::Missing) saveNow(true);

    for (int k = 0; k < solo::kRouteKinds; ++k)
        for (int r = 0; r < solo::kRowCount; ++r) applyRow(k, r, g_menu.pos[k][r]);
    for (int k = 0; k < solo::kRouteKinds; ++k)
        for (int r = 0; r < solo::kRowCount; ++r)
            if (!rowHolds(k, r, g_menu.pos[k][r]))
                plog("row %s under %s did not take its value", solo::kRows[r].label, solo::kKindNames[k].header);

    hookKeys(&g_hookConsole, &g_hookReload);
    bool refused = false;
    g_menuKey = solo::menuKeyFor(g_keyWanted, g_hookConsole, g_hookReload, &refused);
    char key[16], named[16];
    solo::keyName(g_menuKey ? g_menuKey : solo::kMenuKeyDefault, key, sizeof key);
    solo::keyName(g_keyWanted, named, sizeof named);
    if (!g_menuKey)
        plog("menu key: none (%s is one of ViceHook's own keys: name another as Menu Key in RouteArrows.ini)", key);
    else if (refused) plog("menu key: %s (RouteArrows.ini names %s, which is one of ViceHook's own keys)", key, named);
    else plog("menu key: %s", key);

    padLookUp();
    plog("controller: %s", g_padState ? "asked through ViceHook each frame the menu is open"
                                      : "through ViceHook's key handler (this ViceHook has no getPadState or no "
                                        "gameInView)");

    g_keroseneBeside = keroseneBeside();
    g_notice = solo::noclipNotice(g_keroseneBeside, g_menuKey, g_noticeShown, found != IniFile::Unreadable);
    if (g_notice != solo::Notice::None) plog("%s", kNoticeLog);

    char opens[48] = "no menu key (see RouteArrows.ini)", line[192];  // as the corner message says it
    if (g_menuKey) snprintf(opens, sizeof opens, "%s opens its menu", key);
    snprintf(line, sizeof line, "Route Arrows %s: %s; its log and settings are beside RouteArrows.asi", kVersion,
             opens);
    logLine(line);

    // The key handler records from the moment the plugin is loaded: a key pressed during the game's loading must not
    // open the menu in the first frame.
    std::fill(std::begin(g_keyDown), std::end(g_keyDown), false);
    std::fill(std::begin(g_keyHit), std::end(g_keyHit), false);
}

// The guard stops the plugin for this load: at the solo::kFaultLimit-th fault within solo::kFaultWindow, or at a fault
// in its start. The menu closes, the arrows end where that is still allowed, an unsaved change is written. Nothing of
// the stop goes into the ini: the next load tries again, and a start that faults again stops again within seconds,
// with nothing for a player who has no menu to switch back on. An unload afterwards still hides chevrons that could not
// be taken away, because DllMain asks only whether the game was seen to hold our kind.
void soloFaultStop(bool atStart) {
    g_soloStopped = true;
    g_menu.open = false;
    endArrowsGuarded();
    if (g_unsaved) saveNow(true);
    if (atStart) {
        plog("a fault at the start: stopped until the plugins are reloaded or the game restarts");
        snprintf(g_stoppedText, sizeof g_stoppedText, "%s", solo::tx(g_lang, solo::kTxStoppedStart));
    } else {
        plog("%d faults in %.0f s: stopped until the plugins are reloaded or the game restarts", solo::kFaultLimit,
             solo::kFaultWindow);
        snprintf(g_stoppedText, sizeof g_stoppedText, solo::tx(g_lang, solo::kTxStoppedFaults), solo::kFaultLimit);
    }
    showNotification(g_stoppedText);
    g_stoppedSaidAt = nowSec();
}

// One of a frame's pieces under the guard, its fault counted: false when the guard stopped the plugin for it.
bool framePiece(const char* name, void (*run)()) {
    Piece piece{name, run, false};
    if (!guarded(piece)) return true;
    if (solo::faultStep(g_faults, nowSec())) soloFaultStop(false);
    return !g_soloStopped;
}

// After the guard stopped the plugin a frame does one thing: a press of the menu key shows the stop's corner message
// again, at most every kStoppedSayEvery, so that a player who missed it learns why no menu opens.
void stoppedFrame() {
    const bool pressed = g_menuKey && g_keyHit[g_menuKey];
    std::fill(std::begin(g_keyHit), std::end(g_keyHit), false);
    const double now = nowSec();
    if (!pressed || now - g_stoppedSaidAt < kStoppedSayEvery) return;
    showNotification(g_stoppedText);
    g_stoppedSaidAt = now;
}

// One frame: keys first, so that a change takes effect in the same frame; the tick before the menu, so that the State
// line is this frame's. With the menu closed it allocates nothing and logs nothing of its own.
void soloFrame() {
    if (g_soloStopped) return stoppedFrame();
    if (framePiece("keys", keysPiece) && framePiece("tick", tickPiece)) framePiece("menu", menuPiece);
}

// ---- the key handler ------------------------------------------------------------------------------------------------
// Called by ViceHook on the script thread, between scripts, for each key going down or up, a pad's buttons among them.
// It touches the two arrays of flags and nothing else: no native, no drawing, no file, no log. A press is the first
// down call for a key that was up, whatever ViceHook passes as wasDownBefore, so that Windows' auto-repeat is never
// taken for one; repeating while a key is held is the frame's own (solo::holdStep).
void soloKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL, BOOL isUpNow) {
    if (key >= DWORD(solo::kKeyCodes)) return;
    if (isUpNow) {
        g_keyDown[key] = false;
        return;
    }
    if (!g_keyDown[key]) g_keyHit[key] = true;
    g_keyDown[key] = true;
}

// ---- the script -----------------------------------------------------------------------------------------------------
// ViceHook's script for this plugin (DllMain registers it). ViceHook binds the natives and knows the game's build
// before it runs a plugin's script, so the first frame starts at once: the clock's scale, then the start under the
// guard, then that frame's work like any other's. It never returns, and keeps nothing with a destructor alive across
// scriptWait: ViceHook deletes the fiber at a reload without unwinding it.
void soloMain() {
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    g_qpcToSec = 1.0 / double(freq.QuadPart);
    Piece start{"start", soloStart, false};
    if (guarded(start) || start.threw) soloFaultStop(true);
    for (;;) {
        soloFrame();
        scriptWait(0);
    }
}
