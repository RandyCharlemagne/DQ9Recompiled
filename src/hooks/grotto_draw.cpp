// Whole grottoes (Quality of life > Whole grottoes, [title] whole_grottoes
// in settings.toml, off by default): a grotto floor is a grid of up to 16x16 tiles (the field's
// tile array, field+0x420, 72 bytes a tile, built once for the whole floor
// at 0x02019738, one shared model per tile kind), but the field draws only
// the tiles round the party, five columns by four rows (nine by six in
// fire grottoes), so the rest of the floor pops in and out as it walks.
// These hooks draw the whole grid every frame, and in fire grottoes the
// lava round its edges too. See config/hooks/dq9_arm9.toml for the guest
// code. That is far more ARM9 work per pass than the game's budget, so
// frame_rate.cpp doubles the emulated ARM9 clock in grottoes while it is on.
#include "grotto_draw.h"

#include <cstdint>

#include "title_hooks.h"
#include "title_settings.h"

namespace {

constexpr const char* kChoices[] = {"Off", "On"};

constexpr NdsTitleSetting kWholeGrottoes = {
    "whole_grottoes",
    "Whole grottoes",
    "Draws a whole grotto floor at once, not just the part round the "
    "party. Needs more CPU.",
    0, 1, 1,
    kChoices, sizeof(kChoices) / sizeof(kChoices[0]), nullptr,
    0,
};

const int kWholeGrottoesId = nds_title_setting_register(&kWholeGrottoes);

constexpr uint32_t kGrid = 16;     // tiles a side of the field's tile array
constexpr int32_t kLavaBorder = 4; // lava tiles past an edge (fire grottoes)

// The floor's height in tiles (10 to 16; the width, field+0x2644, is at
// sp+0 below).
constexpr uint32_t kFloorHeight = 0x2648;

// 0x02016884's frame: sp+0 the floor width, sp+0xC the first column of the
// tile loop, sp+0x14 (free after the tile loop) the floor height for the
// lava loops.
constexpr uint32_t kSpWidth = 0x00;
constexpr uint32_t kSpFirstColumn = 0x0C;
constexpr uint32_t kSpHeight = 0x14;
constexpr uint32_t kSpLavaColumn = 0x18;

int32_t StackWord(uint32_t sp, uint32_t offset) {
    return static_cast<int32_t>(bus_read_u32(sp + offset));
}

}  // namespace

bool Dq9WholeGrottoes() {
    return nds_title_setting_value(kWholeGrottoesId) != 0;
}

// At 0x020169B4, with the tile loop's bounds set: rows r9..r7, columns
// [sp+0xC]..r6. Every tile instead.
NDS_TITLE_HOOK void Dq9GrottoDrawAll(uint32_t* r6, uint32_t* r7, uint32_t* r9,
                                     uint32_t* sp) {
    if (!Dq9WholeGrottoes()) return;
    *r9 = 0;
    *r7 = kGrid;
    *r6 = kGrid;
    bus_write_u32(*sp + kSpFirstColumn, 0);
}

// At 0x02016B1C, fire grottoes only (r10 = the field): keeps the floor
// height for the lava loops (with the setting off too, so the hooks below
// read it whatever the setting does mid-pass) and always runs the top
// edge's.
NDS_TITLE_HOOK bool Dq9GrottoLavaTop(uint32_t* r10, uint32_t* sp) {
    bus_write_u32(*sp + kSpHeight, bus_read_u32(*r10 + kFloorHeight));
    return Dq9WholeGrottoes();
}

// At 0x02016B34: the top edge's rows r8..r5 (drawn while negative), columns
// [sp+0x18]..r11. The four rows above the floor, its whole width and four
// tiles past each side.
NDS_TITLE_HOOK void Dq9GrottoLavaTopBounds(uint32_t* r8, uint32_t* r11,
                                           uint32_t* sp) {
    if (!Dq9WholeGrottoes()) return;
    const int32_t width = StackWord(*sp, kSpWidth);
    *r8 = static_cast<uint32_t>(-kLavaBorder);
    bus_write_u32(*sp + kSpLavaColumn, static_cast<uint32_t>(-kLavaBorder));
    *r11 = static_cast<uint32_t>(width + kLavaBorder);
}

// At 0x02016BD0 and 0x02016C88: always run the left and right edges' loops.
NDS_TITLE_HOOK bool Dq9GrottoLavaEdge() { return Dq9WholeGrottoes(); }

// At 0x02016BE4: the left edge's rows r8..r5, columns r11..r4 (drawn while
// negative). Every row of the floor and one past it, as the game does with
// the party on its last row.
NDS_TITLE_HOOK void Dq9GrottoLavaLeftBounds(uint32_t* r5, uint32_t* r8,
                                            uint32_t* r11, uint32_t* sp) {
    if (!Dq9WholeGrottoes()) return;
    *r8 = 0;
    *r5 = static_cast<uint32_t>(StackWord(*sp, kSpHeight) + 1);
    *r11 = static_cast<uint32_t>(-kLavaBorder);
}

// At 0x02016C9C: the right edge's rows r9..r7, columns r4..r5 (drawn from
// the floor width on).
NDS_TITLE_HOOK void Dq9GrottoLavaRightBounds(uint32_t* r5, uint32_t* r7,
                                             uint32_t* r9, uint32_t* sp) {
    if (!Dq9WholeGrottoes()) return;
    *r9 = 0;
    *r7 = static_cast<uint32_t>(StackWord(*sp, kSpHeight) + 1);
    *r5 = static_cast<uint32_t>(StackWord(*sp, kSpWidth) + kLavaBorder);
}
