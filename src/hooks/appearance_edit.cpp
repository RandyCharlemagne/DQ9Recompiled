// Profile Settings, opened from the camp menu (Misc.), gets an "Appearance"
// row, before Confirm. It leaves Profile Settings as Confirm does, then runs
// the game's own character editor (ov9, the one Patty's "create a
// character" uses) on the player's character: the editor starts on its
// looks and name, and its last step writes them back to that character
// instead of adding one to the character list, gender included. Then the game goes on
// in the field.
//
// Profile Settings (ov12, the field task 0x2F at 0x021C17FC): its menu
// window (state 1, 0x02186A7C) is laid out by 0x0218943C from the window
// table 0x0218B008 (state 1: 15 tiles high, 11 lines) and filled by
// 0x021894B4: <N=i>text</N> rows separated by the scene's line break, with
// <WH=3,3> before the last one, Confirm (row 5). The chosen row is switched
// on at 0x02186B3C, where 5 (Confirm) and B leave the scene (state 15).
// When the task ends and it came from the camp menu, it either queues the
// camp menu again (0x021A5530) or, with scene+0x14BC set, goes back to the
// field (0x020397D0, 0x020A28C0, 0x0203B4F8: the field's display and
// flags back). The editor needs the field's display, as at Patty's: with
// the camp menu's still in place both screens come out broken. So
// Appearance takes the way back to the field.
//
// The editor is Patty's field task 0x18 (code in ov3, which the task 0x2F
// keeps loaded when it comes from the camp menu): its node is field+0x3B04,
// set up as 0x0217E630 does; 0x0217E5DC queues it. Its handler 0x0217E6B0
// loads ov9 and makes its object (cc) with a new blank character at
// cc+0xD88, mode 1 (Patty's) at cc+0xD95. It first fades both screens to
// black; the editor fades them in only if both are. Afterwards (step 5, 0x0217ED6C)
// it queues the bar's menu (0x021B66B8 / 0x021B66F0), skipped here; at its
// end it lets the field go on (0x020397D0, 0x0203B4F8).
//
// The editor (ov9): cc+0xC58 the page (state), set by 0x021855DC, which
// also raises cc+0xDA0[gender], the furthest page the tabs reach. Pages: 1
// gender, 2 body, 3..7 the other looks, 8 the name, 9 the confirmation, 11
// the exit. The choices, per gender g = cc+0xDA3: +0xDA4 body (the height
// and width of table 0x0218AA70), +0xDA6 face, +0xDA8 and +0xDAA two colour
// fields, +0xDAC hairstyle, +0xDAE hair colour. The first page's code
// (0x02185940) turns them into the character's looks, at character+0x488:
//   +0x04 u16  face: 9020 + face map[choice] (0x02188B14 kind 5)
//   +0x06 u16  hair: 9000 + hair map[choice] (kind 3)
//   +0x14 u8   bit 0 gender, bits 1-3 cc+0xDAA, bits 4-7 cc+0xDA8
//   +0x15 u8   low nibble: hair colour
//   +0x18 s16  height, +0x1A s16 width
// (the rest of the 20 bytes from +0 are the equipment's looks, reset to
// none for the preview). The gender is also bit 30 of the character's
// u32 at +120.
//
// The name page (8) types into cc+0xDB0 -> u32[2], a 0x48-byte buffer per
// gender (0x021843C0, empty at first); leaving it for the confirmation
// prints it into the character's name at +0x3C (0x0218731C). The buffers
// start with the player's name here.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "lang.h"
#include "title_hooks.h"
#include "vram.h"

namespace {

// ---- Field ---------------------------------------------------------------

constexpr uint32_t kFieldPointer = 0x021D82E4u;  // 0x0218B5B0
constexpr uint32_t kFieldQueue = 0x36FCu;        // {head, tail}
constexpr uint32_t kFieldProfileTask = 0x3B54u;  // the task 0x2F's node
constexpr uint32_t kFieldEditorTask = 0x3B04u;   // the task 0x18's node
constexpr uint32_t kProfileFromCamp = 0x1Du;     // u8 in the 0x2F node
// The field starts with its screen fader (0x0203AEF0), per engine (A at
// +0x0C, B at +0x18): the brightness (f32), its target (s32, -16 = black)
// and the frames left (s32, done when <= 0); 0x0203B550 writes the
// brightness to MASTER_BRIGHT.
constexpr uint32_t kFaderB = 0x18u;
constexpr uint32_t kBlackF32 = 0xC1800000u;  // -16.0f
constexpr int32_t kBlack = -16;

// The slot-0 overlay stack's pop (r0 != 0: reload the one under it).
constexpr uint32_t kOverlayPop = 0x020A1E64u;

// A queued node: +0 type, +1 done, +2 queued, +3 started, +4 next.
constexpr uint8_t kTaskEditor = 0x18u;

// ---- Profile Settings (ov12) --------------------------------------------

constexpr uint32_t kSceneState = 0x1371u;
constexpr uint32_t kSceneLineBreak = 0x1378u;  // u32: its text
constexpr uint32_t kStateMenu = 1u;
// The menu window's next size (window manager at scene+0xAC, + 0xA2 and
// + 0xAA): 3 tiles + 2 per row, and its lines.
constexpr uint32_t kMenuHeight = 0xACu + 0xA2u;
constexpr uint32_t kMenuLines = 0xACu + 0xAAu;
constexpr uint32_t kConfirmRow = 5u;  // the game's; Appearance takes it
constexpr uint32_t kRowPixels = 0x10u;

// ---- Character editor (ov9) ----------------------------------------------

constexpr uint32_t kCcCharacter = 0xD88u;
constexpr uint32_t kClothesVariant = 0x56Au;  // character byte
constexpr uint32_t kCcReach = 0xDA0u;  // s8 per gender
constexpr uint32_t kCcGender = 0xDA3u;
constexpr uint32_t kCcBody = 0xDA4u, kCcFace = 0xDA6u, kCcColourA = 0xDA8u,
                   kCcColourB = 0xDAAu, kCcHair = 0xDACu, kCcHairColour = 0xDAEu;
constexpr uint32_t kBodyTable = 0x0218AA70u;  // s16 height, width; 5 per gender
constexpr uint32_t kBodies = 5u;
constexpr uint32_t kPageName = 8u;  // the last the tabs reach
constexpr uint32_t kCcNames = 0xDB0u;  // u32 -> u32[2] -> 0x48 bytes
constexpr uint32_t kNameBuffer = 0x48u;

// A character's looks.
constexpr uint32_t kLooks = 0x488u;
constexpr uint32_t kName = 0x3Cu;  // up to the flags
constexpr uint32_t kCharacterFlags = 120u;
constexpr uint32_t kNameSize = kCharacterFlags - kName;
constexpr uint32_t kFlagsFemale = 1u << 30;
constexpr uint32_t kLooksFace = 0x04u, kLooksHair = 0x06u, kLooksBits = 0x14u,
                   kLooksHairColour = 0x15u, kLooksHeight = 0x18u,
                   kLooksWidth = 0x1Au;
constexpr uint32_t kFaceBase = 9020u, kHairBase = 9000u;
constexpr uint8_t kFaceMap[2][10] = {{4, 0, 1, 2, 3, 5, 6, 7, 8, 9},
                                     {1, 0, 2, 3, 4, 5, 6, 7, 8, 9}};
constexpr uint8_t kHairMap[2][10] = {{0, 1, 2, 3, 4, 5, 6, 7, 8, 9},
                                     {6, 0, 1, 2, 3, 4, 5, 7, 8, 9}};

// The player's character (as discord_presence.cpp finds it).
constexpr uint32_t kCtx = 0x020F33D8u;
constexpr uint32_t kCtxEntities = kCtx + 8u;
constexpr uint32_t kCtxOwnId = kCtx + 940u;
constexpr uint32_t kEntityCharacter = 336u;

// ---- State ---------------------------------------------------------------

bool g_pending = false;  // Appearance was chosen in Profile Settings
bool g_editing = false;  // the editor task runs for it
bool g_pop = false;      // its overlay pop is due, at the handler's return


// ---- Texture memory ------------------------------------------------------
//
// The preview's two models (ov23 0x021E4FD8) take each of their 10 parts'
// texture and palette space through 0x0207DE58, from the NitroSystem frame
// managers: textures 0x020BB598 (5 regions at 0x020F1F14, 0x18 bytes each:
// lo, hi (taken from the top), enabled, 4x4 half; 0x020BB524 resets them to
// 0 / 0x20000, or 0x10000 for the 4x4 one), palettes 0x020BB7DC ({lo, hi}
// at 0x0210CF88, + 8 the size). A part that gets no space is left out, and
// in a town or on the overworld the field's models hold much of it. The
// field's texture banks and the managers' state are saved before the
// editor, the managers emptied, and both put back before the field shows
// again.
constexpr uint32_t kTexRegions = 0x020F1F14u;
constexpr uint32_t kTexRegionCount = 5u, kTexRegionSize = 0x18u;
constexpr uint32_t kTexRegionEnabled = 0x08u, kTexRegionHalf = 0x0Cu;
constexpr uint32_t kTexRegionFull = 0x20000u, kTexRegionHalfFull = 0x10000u;
constexpr uint32_t kPlttManager = 0x0210CF88u;  // lo, hi, size
constexpr unsigned kVramBanks = 7u;  // A..G: those that take textures or palettes

struct SavedVram {
    bool saved = false;
    uint32_t tex[kTexRegionCount][2] = {};
    uint32_t pltt[2] = {};
    uint8_t cnt[kVramBanks] = {};
    std::vector<uint8_t> bank[kVramBanks];
};
SavedVram g_vram;

// The bank holds texture images (A-D) or texture palettes (E-G).
bool TextureBank(unsigned bank, uint8_t cnt) {
    if (!(cnt & 0x80u)) return false;
    const unsigned mst = bank < 2u ? (cnt & 3u) : (cnt & 7u);
    return mst == 3u;
}

constexpr uint32_t kBankBytes[kVramBanks] = {0x20000u, 0x20000u, 0x20000u, 0x20000u,
                                             0x10000u, 0x4000u, 0x4000u};

bool InMainRam(uint32_t address, uint32_t size) {
    return address >= 0x02000000u && address + size <= 0x02400000u;
}

uint32_t Field() {
    const uint32_t field = bus_read_u32(kFieldPointer);
    return InMainRam(field, 0x4000u) ? field : 0u;
}

// Profile Settings runs as the task the camp menu queued.
bool FromCamp() {
    const uint32_t field = Field();
    if (!field) return false;
    const uint32_t node = bus_read_u32(field + kFieldProfileTask);
    return InMainRam(node, 0x40u) && bus_read_u8(node + kProfileFromCamp) != 0;
}

uint32_t PlayerCharacter() {
    const uint32_t id = bus_read_u32(kCtxOwnId);
    if (id >= 4u) return 0;
    const uint32_t entity = bus_read_u32(kCtxEntities + 4u * id);
    if (!InMainRam(entity, 0x200u)) return 0;
    const uint32_t character = bus_read_u32(entity + kEntityCharacter);
    return InMainRam(character, 0x964u) ? character : 0u;
}

uint32_t StrLen(uint32_t address, uint32_t max) {
    uint32_t n = 0;
    while (n < max && bus_read_u8(address + n)) ++n;
    return n;
}

void Append(uint32_t buffer, uint32_t size, const std::string& text) {
    uint32_t at = StrLen(buffer, size);
    for (const char c : text) {
        if (at + 1u >= size) break;
        bus_write_u8(buffer + at++, static_cast<uint8_t>(c));
    }
    bus_write_u8(buffer + at, 0u);
}

// A string of at most size - 1 bytes and its 0.
void CopyString(uint32_t to, uint32_t from, uint32_t size) {
    const uint32_t n = StrLen(from, size - 1u);
    for (uint32_t i = 0; i < n; ++i) bus_write_u8(to + i, bus_read_u8(from + i));
    bus_write_u8(to + n, 0u);
}

uint8_t Inverse(const uint8_t (&map)[10], int value) {
    for (uint8_t i = 0; i < 10; ++i)
        if (map[i] == value) return i;
    return 0;
}

}  // namespace

// ---- Profile Settings ------------------------------------------------------

// 0x0218945C in 0x0218943C, after the window's size is read from the table:
// r4 = the scene. The menu gets a row: 2 tiles and a line more.
NDS_TITLE_HOOK void Dq9AppearanceMenuSize(uint32_t* r4) {
    if (bus_read_u8(*r4 + kSceneState) != kStateMenu) return;
    g_pending = false;
    if (!FromCamp()) return;
    bus_write_u16(*r4 + kMenuHeight,
                  static_cast<uint16_t>(bus_read_u16(*r4 + kMenuHeight) + 2u));
    bus_write_u16(*r4 + kMenuLines,
                  static_cast<uint16_t>(bus_read_u16(*r4 + kMenuLines) + 1u));
}

// 0x02189594 in the menu's text builder, after a row's line break: r6 = the
// row about to be written, r9 = the text (0x960 bytes), r10 = the scene.
// Before Confirm: our row, then the line break and the gap the game puts
// before Confirm, which becomes row 6.
NDS_TITLE_HOOK void Dq9AppearanceMenuRow(uint32_t* r6, uint32_t* r9, uint32_t* r10) {
    if (*r6 != kConfirmRow || !FromCamp()) return;
    const uint32_t line_break = bus_read_u32(*r10 + kSceneLineBreak);
    std::string text = "<N=5>";
    text += dq9::Tr("profile_settings", "appearance", dq9::TextLanguage());
    text += "</N>";
    if (InMainRam(line_break, 1u)) {
        for (uint32_t i = 0, n = StrLen(line_break, 64u); i < n; ++i)
            text += static_cast<char>(bus_read_u8(line_break + i));
    }
    text += "<WH=3,3>";
    Append(*r9, 0x960u, text);
    *r6 = kConfirmRow + 1u;
}

// 0x021895EC in the menu's text builder: the horizontal line under the
// rows (0x02041D04, y on the stack, 0x66: under the fifth row) goes under
// Appearance, one row (16 pixels) lower.
NDS_TITLE_HOOK void Dq9AppearanceMenuLine(uint32_t* sp) {
    if (!FromCamp()) return;
    bus_write_u32(*sp, bus_read_u32(*sp) + kRowPixels);
}

// 0x02189604: the line between the columns (0x02041D58, its length on the
// stack, 0x66) reaches down to it, past Appearance.
NDS_TITLE_HOOK void Dq9AppearanceMenuColumnLine(uint32_t* sp) {
    if (!FromCamp()) return;
    bus_write_u32(*sp, bus_read_u32(*sp) + kRowPixels);
}

// 0x02186B3C, the switch on the chosen row (r1). Appearance leaves as
// Confirm does, and Confirm, now row 6, is the game's row 5.
NDS_TITLE_HOOK void Dq9AppearanceMenuChoose(uint32_t* r1) {
    if (!FromCamp()) return;
    if (*r1 == kConfirmRow) {
        g_pending = true;
    } else if (*r1 == kConfirmRow + 1u) {
        *r1 = kConfirmRow;
    }
}

// 0x021C1980 in the task 0x2F's end, from the camp menu: r7 = back to the
// field instead of the camp menu, r6 = the field. Appearance goes back to
// the field, with the editor task next.
NDS_TITLE_HOOK void Dq9AppearanceQueue(uint32_t* r7, uint32_t* r6) {
    if (!g_pending) return;
    g_pending = false;
    *r7 = 1u;
    const uint32_t field = *r6;
    const uint32_t node = bus_read_u32(field + kFieldEditorTask);
    const uint32_t queue = bus_read_u32(field + kFieldQueue);
    if (!InMainRam(node, 0xB8u) || !InMainRam(queue, 8u)) return;
    // 0x0217E630(node, 0)
    bus_write_u8(node + 0u, kTaskEditor);
    bus_write_u8(node + 1u, 0u);
    bus_write_u8(node + 2u, 0u);
    bus_write_u8(node + 3u, 0u);
    bus_write_u32(node + 0x20u, 0u);
    bus_write_u32(node + 0x1Cu, 0u);
    bus_write_u32(node + 0x08u, 0u);
    bus_write_u8(node + 0xB4u, 0u);
    bus_write_u16(node + 0xA0u, 0u);
    for (uint32_t o = 0xA4u; o <= 0xB0u; o += 4u) bus_write_u32(node + o, 0u);
    // 0x02046A4C(queue, node): after the head.
    const uint32_t head = bus_read_u32(queue);
    if (head && bus_read_u32(queue + 4u)) {
        bus_write_u32(node + 4u, bus_read_u32(head + 4u));
        bus_write_u32(head + 4u, node);
        if (!bus_read_u32(node + 4u)) bus_write_u32(queue + 4u, node);
    } else {
        bus_write_u32(queue, node);
        bus_write_u32(queue + 4u, node);
        bus_write_u32(node + 4u, 0u);
    }
    bus_write_u8(node + 2u, 1u);
    g_editing = true;
}

// ---- The editor task (ov3) -------------------------------------------------

// 0x0217ED74, step 5: true skips queueing the bar's menu.
NDS_TITLE_HOOK bool Dq9AppearanceNoBarMenu() { return g_editing; }

// 0x0217EE30, the task done.
NDS_TITLE_HOOK void Dq9AppearanceDone() {
    if (g_editing) g_pop = true;
    g_editing = false;
}

// 0x0217EE6C, the handler's epilogue (add sp, #0x2C; pop {r4-r7, pc}),
// once the task is done: Profile Settings left ov3 on the overlay stack
// (0x021C1A4C), so it is popped now, reloading what was under it (the
// battle overlay on the overworld; nothing in towns). The epilogue is done
// here and the pop (0x020A1E64, r0 = 1) entered through a veneer's bx r12,
// so it returns to the dispatcher (lr) and not into the replaced overlay.
NDS_TITLE_HOOK bool Dq9AppearancePopOverlay(uint32_t* r0, uint32_t* r4, uint32_t* r5,
                                            uint32_t* r6, uint32_t* r7, uint32_t* r12,
                                            uint32_t* sp, uint32_t* lr) {
    if (!g_pop) return false;
    g_pop = false;
    const uint32_t frame = *sp + 0x2Cu;
    *r4 = bus_read_u32(frame + 0u);
    *r5 = bus_read_u32(frame + 4u);
    *r6 = bus_read_u32(frame + 8u);
    *r7 = bus_read_u32(frame + 12u);
    *lr = bus_read_u32(frame + 16u);
    *sp = frame + 20u;
    *r0 = 1u;
    *r12 = kOverlayPop;
    return true;
}

// 0x021C1A4C in Profile Settings' end: true skips its overlay pop when
// Appearance was chosen (the editor task's end does it).
NDS_TITLE_HOOK bool Dq9AppearanceKeepOverlay() { return g_pending; }

// 0x0217E750, step 1: the task's fade to black done (r7 = the field). The
// camp menu's way out fades engine B back in meanwhile, and the editor
// fades in (ov9 0x021863F4) only when both engines are black: else the top
// screen stays black. Engine B is set black as Patty's way leaves it.
//
// The field's display is still in place here: its texture memory is saved
// and the managers emptied for the editor (see SavedVram).
NDS_TITLE_HOOK void Dq9AppearanceFadedOut(uint32_t* r7) {
    if (!g_editing || !InMainRam(*r7, 0x4000u)) return;
    const uint32_t b = *r7 + kFaderB;
    bus_write_u32(b + 0u, kBlackF32);
    bus_write_u32(b + 4u, static_cast<uint32_t>(kBlack));
    bus_write_u32(b + 8u, 0u);

    if (g_vram.saved) return;
    g_vram.saved = true;
    for (uint32_t i = 0; i < kTexRegionCount; ++i) {
        const uint32_t region = kTexRegions + kTexRegionSize * i;
        g_vram.tex[i][0] = bus_read_u32(region + 0u);
        g_vram.tex[i][1] = bus_read_u32(region + 4u);
        bus_write_u32(region + 0u, 0u);
        bus_write_u32(region + 4u, bus_read_u32(region + kTexRegionHalf)
                                       ? kTexRegionHalfFull : kTexRegionFull);
    }
    g_vram.pltt[0] = bus_read_u32(kPlttManager + 0u);
    g_vram.pltt[1] = bus_read_u32(kPlttManager + 4u);
    bus_write_u32(kPlttManager + 0u, 0u);
    bus_write_u32(kPlttManager + 4u, bus_read_u32(kPlttManager + 8u));
    for (unsigned bank = 0; bank < kVramBanks; ++bank) {
        g_vram.cnt[bank] = nds_vramcnt(bank);
        g_vram.bank[bank].clear();
        if (!TextureBank(bank, g_vram.cnt[bank])) continue;
        const uint8_t* data = nds_vram_bank_data(bank);
        g_vram.bank[bank].assign(data, data + kBankBytes[bank]);
    }
}

// 0x0217EDE4, step 6: the editor gone, before the field's display comes
// back: the field's texture memory and the managers' state are put back.
NDS_TITLE_HOOK void Dq9AppearanceRestoreVram() {
    if (!g_vram.saved) return;
    g_vram.saved = false;
    for (uint32_t i = 0; i < kTexRegionCount; ++i) {
        const uint32_t region = kTexRegions + kTexRegionSize * i;
        bus_write_u32(region + 0u, g_vram.tex[i][0]);
        bus_write_u32(region + 4u, g_vram.tex[i][1]);
    }
    bus_write_u32(kPlttManager + 0u, g_vram.pltt[0]);
    bus_write_u32(kPlttManager + 4u, g_vram.pltt[1]);
    for (unsigned bank = 0; bank < kVramBanks; ++bank) {
        if (g_vram.bank[bank].empty()) continue;
        std::copy(g_vram.bank[bank].begin(), g_vram.bank[bank].end(),
                  nds_vram_bank_data(bank));
        g_vram.bank[bank].clear();
    }
    nds_vram_note_capture_write();
}

// ---- The editor (ov9) ------------------------------------------------------

// 0x02185940 on the first page, the choices just set to their defaults
// (r9 = cc): the player's character's instead, with its name in the name
// page's buffers, and every page up to the name open for both genders.
NDS_TITLE_HOOK void Dq9AppearanceLoad(uint32_t* r9) {
    if (!g_editing) return;
    const uint32_t character = PlayerCharacter();
    if (!character) return;
    const uint32_t cc = *r9;
    const uint32_t looks = character + kLooks;
    const uint8_t bits = bus_read_u8(looks + kLooksBits);
    const uint32_t g = bits & 1u;
    bus_write_u8(cc + kCcGender, static_cast<uint8_t>(g));
    const int height = static_cast<int16_t>(bus_read_u16(looks + kLooksHeight));
    const int width = static_cast<int16_t>(bus_read_u16(looks + kLooksWidth));
    uint32_t body = 0;
    int best = -1;
    for (uint32_t i = 0; i < kBodies; ++i) {
        const uint32_t entry = kBodyTable + g * 4u * kBodies + 4u * i;
        const int d = std::abs(static_cast<int16_t>(bus_read_u16(entry)) - height) +
                      std::abs(static_cast<int16_t>(bus_read_u16(entry + 2u)) - width);
        if (best < 0 || d < best) {
            best = d;
            body = i;
        }
    }
    bus_write_u8(cc + kCcBody + g, static_cast<uint8_t>(body));
    bus_write_u8(cc + kCcFace + g, Inverse(kFaceMap[g],
        static_cast<int>(bus_read_u16(looks + kLooksFace)) - static_cast<int>(kFaceBase)));
    bus_write_u8(cc + kCcHair + g, Inverse(kHairMap[g],
        static_cast<int>(bus_read_u16(looks + kLooksHair)) - static_cast<int>(kHairBase)));
    bus_write_u8(cc + kCcColourA + g, static_cast<uint8_t>(bits >> 4));
    bus_write_u8(cc + kCcColourB + g, static_cast<uint8_t>((bits >> 1) & 7u));
    bus_write_u8(cc + kCcHairColour + g,
                 static_cast<uint8_t>(bus_read_u8(looks + kLooksHairColour) & 0xFu));
    // The preview's default clothes are d_b<790 + character+0x56A> (ov23
    // 0x021E5C98), and chara_pd.gp2 only has 790, 791 and 793. The new
    // character here can carry another value from the memory it was made
    // in: then the body (with the skeleton) does not load, so the preview
    // has no torso or head and no animation. Patty's editor shows variant
    // 0 until Yes picks one; the player's own is left as it is.
    const uint32_t made = bus_read_u32(cc + kCcCharacter);
    if (InMainRam(made, 0x964u)) bus_write_u8(made + kClothesVariant, 0u);
    bus_write_u8(cc + kCcReach + 0u, static_cast<uint8_t>(kPageName));
    bus_write_u8(cc + kCcReach + 1u, static_cast<uint8_t>(kPageName));
    const uint32_t names = bus_read_u32(cc + kCcNames);
    if (!InMainRam(names, 8u)) return;
    for (uint32_t i = 0; i < 2u; ++i) {
        const uint32_t buffer = bus_read_u32(names + 4u * i);
        if (InMainRam(buffer, kNameBuffer))
            CopyString(buffer, character + kName, std::min(kNameBuffer, kNameSize));
    }
}

// 0x021876AC, Yes on the confirmation in Patty's mode (r10 = cc): the looks
// go to the player's character, and true skips adding a character to the
// list (on to 0x02187A1C: "created", then the exit).
NDS_TITLE_HOOK bool Dq9AppearanceApply(uint32_t* r10) {
    if (!g_editing) return false;
    const uint32_t character = PlayerCharacter();
    const uint32_t made = bus_read_u32(*r10 + kCcCharacter);
    if (character && InMainRam(made, 0x964u)) {
        const uint32_t from = made + kLooks, to = character + kLooks;
        bus_write_u16(to + kLooksFace, bus_read_u16(from + kLooksFace));
        bus_write_u16(to + kLooksHair, bus_read_u16(from + kLooksHair));
        const uint8_t bits = bus_read_u8(from + kLooksBits);
        bus_write_u8(to + kLooksBits, bits);
        const uint32_t flags = bus_read_u32(character + kCharacterFlags);
        bus_write_u32(character + kCharacterFlags,
                      (bits & 1u) ? flags | kFlagsFemale : flags & ~kFlagsFemale);
        bus_write_u8(to + kLooksHairColour, static_cast<uint8_t>(
            (bus_read_u8(to + kLooksHairColour) & 0xF0u) |
            (bus_read_u8(from + kLooksHairColour) & 0x0Fu)));
        bus_write_u16(to + kLooksHeight, bus_read_u16(from + kLooksHeight));
        bus_write_u16(to + kLooksWidth, bus_read_u16(from + kLooksWidth));
        if (bus_read_u8(made + kName))
            CopyString(character + kName, made + kName, kNameSize);
    }
    return true;
}
