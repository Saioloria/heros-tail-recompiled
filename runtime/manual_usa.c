#include "activity.h"
#include "atlas.h"
#include "breath.h"
#include "controls.h"
#include "d3d.h"
#include "disc.h"
#include "disc_constants.h"
#include "font_places.h"
#include "frame_rate.h"
#include "game_menu.h"
#include "game_options.h"
#include "gems.h"
#include "menu_pointer.h"
#include "rate_display.h"
#include "recomp_types.h"
#include "saves.h"
#include "seek.h"
#include "shader_notice.h"
#include "shop.h"
#include "skip.h"
#include "start_map.h"
#include "startup.h"
#include "light.h"
#include "links.h"
#include "probe.h"
#include "style.h"
#include "sun.h"
#include "volume_bars.h"
#include "wide_pages.h"
#include "widescreen.h"

/* Direct3D calls this with its device right after it made the GPU semaphore. */
static void device_made(void)
{
    d3d_semaphore_created(g_ecx);
}

static void new_game(void)
{
    static const MapList list = { .maps = 0x00446008, .count = 0x00446000, .start = 0x00448AB0,
                                  .kinds = 0x004464D4, .kind_count = 0x004464D8 };
    start_map_print_kinds(&list);
    start_map_choose(&list);
}

static const ProbeAddresses probe = { .save = 0x0042AA00, .empty = 0x00021D00, .maps = 0x00446008, .map_count = 0x00446000 };

static const ControlAddresses controls = {
    .read_pads = 0x001D2200, .follow = 0x00143BE0, .follow_ball = 0x001397B0, .port = 0x0044CC90,
    .breath = 0x0043CD10, .breaths = 0x0043CD38,
    .turret_angle = 0x000A93A0, .cannon_angle = 0x0007DE20, .sparx_flight = 0x00114AB0,
    .pads = 0x0046FF98, .frame_time = 0x0034EC5C, .sparx_invert = 0x00347618, .played = 0x0043CD08,
    .active = 0x0034761C,
    .pictures = { .table = 0x00347F10, .archives = 0x0034ECA4 }, .room = { .ray = 0x0014BF50, .push_out = 0x00144320 }
};

static const SaveAddresses saves = {
    .maps = 0x00446008, .map_count = 0x00446000, .map_title = 0x00022C90, .text = 0x00017610, .texts = 0x0042ADD0
};

static const FrameRateAddresses frame_rate = { .device = 0x004703F0, .rates = 0x0034EC40 };

static void frame_length(void)
{
    frame_rate_length(&frame_rate, 0x001C0EC0);
}

static void fall(void)
{
    frame_rate_fall(0x000CC920, 20);
}

static void object_fall(void)
{
    frame_rate_fall(0x0001B6F0, 0);
}

/* What a boss throws, and pickups and eggs that jump out of something */
static void object_move(void)
{
    static const uint32_t callers[] = { 0x00030217, 0x0009258A, 0x0016CEAA };

    frame_rate_move(callers, 3);
}

/* The butterfly that stays gets no speed from the game, and would begin with what was in memory, often far off the map. */
static void butterfly_start(void)
{
    MEMF(g_ecx + 0x4BC) = 0;
}

/* A cloud gets its effect in its first frame, but ends it when the level goes, which can be before. */
static void cloud_start(void)
{
    MEM32(g_ecx + 0x400) = 0;
}

static void way(void)
{
    frame_rate_way(0x000527A0);
}

static void camera_shape(void)
{
    widescreen_camera(0x001E0460, 0x004703F0);
}

static void sees(void)
{
    widescreen_sees(0x0014C680);
}

static void ball(void)
{
    widescreen_ball(0x001D1250);
}

static void display_item(void)
{
    widescreen_part(0x0019E730);
}

static void screen_item(void)
{
    widescreen_part(0x001B2BD0);
}

static void point_on_screen(void)
{
    widescreen_point(0x001C1970);
}

static void field_status(void)
{
    frame_rate_field_status(0x00286D90);
}

static const SkipAddresses skipping = {
    .text = 0x00017610, .texts = 0x0042ADD0,
    .scenes = 0x00446528, .paint = 0x0001DA30, .painter = 0x00335AF0, .style = 0x0001CAB0, .write = 0x0001CA20, .fonts = 0x0042AE04,
    .fill = 0x0001C720, .dialog = { .state = 0x30, .draw = 0x001A2690, .painter = 0x2C, .letters = 0x1C },
    .sound = 0x00470410, .hush = 0x001CCD40, .language = 0x0042ADD4,
    .archives = 0x004375A0, .loading = 0x0001E520,
    .views = { 0x0042BB18, 0x0042BB20 }, .fades = 0x000182C0
};

static const LevelChange levels = {
    .ready = 0x000200C0, .go = 0x000203B0, .mode = 0x0043A9E8, .maps = 0x00446008, .number = 0x0043ACF0
};

static const LevelAddresses level = { .archives = 0x0034ECA4, .maps = 0x00446008, .map_count = 0x00446000, .number = 0x0043ACF0 };

static const GameOptionAddresses options = { .words = 0x00347604, .pads = 0x0046FF98, .port = 0x0044CC90, .vibrate = 0x000152F0 };

static const ActivityAddresses activity = { .mode = 0x0043AA40, .state = 0x0043ACE8, .language = 0x0042ADD4 };

static void read_pads(void)
{
    frame_rate_frame(&frame_rate);
    saves_from_console(&saves);
    game_options_frame(&options);
    activity_frame(&activity, &saves);
    controls_read(&controls);
    skip_frame(&skipping);
    seek_level(&levels);
    sun_frame(&level);
    light_frame(0x00470590);
}

static void paint(void)
{
    const uint32_t painter = g_ecx;

    font_places_fit(skipping.fonts);
    wide_pages_lay();
    skip_paint(&skipping);
    wide_pages_take_back();
    if (MEM32(painter) == skipping.painter)
        wide_pages_were_drawn();
    rate_display_paint(&skipping, painter);
    style_paint(&skipping, painter);
    shader_notice_paint(&skipping, painter);
    game_menu_paint(&skipping, painter);
    links_paint(&skipping, painter);
}

static void draw_frame(void)
{
    skip_draw(0x001C0DA0);
}

static void hand_over(void)
{
    skip_hand_over(0x001CFF20);
}

static void page_map(void)
{
    atlas_map(0x001B0010);
}

static void line_drawn(void)
{
    dialog_draw(&skipping.dialog);
}

static void line_frame(void)
{
    dialog_frame(&skipping.dialog);
}

static void follow(void)
{
    controls_follow(controls.follow);
}

static void follow_frame(void)
{
    controls_follow_frame(&controls, 0x00144940);
}

static void follow_ball(void)
{
    controls_follow(controls.follow_ball);
}

static void turret_angle(void)
{
    controls_turret_angle(controls.turret_angle);
}

static void cannon_angle(void)
{
    controls_cannon_angle(controls.cannon_angle);
}

static void sparx_flight(void)
{
    controls_sparx_flight(&controls);
}

static const MenuAddresses menus = {
    .choose = 0x001AE780, .place = 0x001AB100, .sound = 0x001542E0, .bar_frame = 0x000157A0, .choice_frame = 0x00014C60,
    .question = 0x0034E6C0, .saving = 0x00348578, .abilities = 0x0034E914,
    .places = { .list = 0x0043ACE8, .find = 0x00021BA0, .counts = 0x001AF130, .level = 0x0034E610, .next = 0x001AF370 }
};

static void menu_frame(void)
{
    volume_bars_menu(&menus, &skipping);
    game_menu_title_frame();
    menu_pointer_menu(&menus);
}

static void atlas_frame(void)
{
    seek_pads(menus.places.list);
    atlas_page(&menus);
}

static void shop(void)
{
    shop_wares();
    controls_reads(0x001A6D50);
}

static void extras_frame(void)
{
    atlas_extras(&menus);
}

static const GameMenuAddresses option_pages = {
    .text = 0x00017610, .language = 0x0042ADD4, .row_table = 0x002EF1FC, .row_class = 0x0033627C,
    .row_frame = 0x001AE260, .lay_out = 0x001AB240,
    .choice_table = 0x002EF5A8, .choice_make = 0x00015150, .menu_table = 0x002EF4F8,
    .menu_init = 0x000125F0, .menu_setup = 0x00014210, .menu_frame = 0x001AE640, .menu_rows = 0x001AECC0,
    .title_make = 0x00014890, .hold = 0x00022840, .attach = 0x000260F0, .answer = 0x00013E90, .title_confirm = 0x00033000,
    .rows = { .music = 1001, .effects = 1004, .save = 1007 }
};

static void menu_rows(void)
{
    game_menu_rows(&option_pages);
}

static void letter_measured(void)
{
    button_pictures_letter(&controls.pictures, 0x0001B000);
}

static void letter_drawn(void)
{
    button_pictures_letter(&controls.pictures, 0x0001B200);
}

static void text(void)
{
    game_menu_text(&option_pages);
}

/* Functions that look at the controller themselves: figures, then menus, pages and films. */
#define READS(address) static void reads_##address(void) { controls_reads(0x##address); }
READS(000C49E0) READS(000C4B90) READS(000C6D80) READS(000C76B0) READS(000C8230) READS(000E01B0) READS(000EE550)
READS(000F2F10) READS(000FBBC0) READS(00105070) READS(00106960) READS(00112B20) READS(00113730) READS(00130FB0)
READS(0011AD70) READS(0011BED0) READS(0011EFE0) READS(0011F2A0) READS(0011FDE0) READS(00141CA0) READS(0014B200)
READS(0014B9A0) READS(0008F1E0) READS(00098680) READS(00098C00) READS(00157550) READS(00157520) READS(00014A70)
READS(00016790) READS(0019DB30) READS(001A30A0) READS(001A3160) READS(001A4770) READS(001A88C0)
READS(001B1770) READS(001B6160) READS(001C8690) READS(001F2540)
READS(000C5260) READS(00014C60) READS(000157A0)
#undef READS

static void direction(void)
{
    controls_direction_taken(0x000C4A20);
}

static void action_held(void)
{
    controls_action_held(0x000C49A0);
}

static void action_begun(void)
{
    controls_action_begun(0x000C79B0);
}

static void game_loop(void)
{
    controls_loop(0x00020C90);
}

static void title(void)
{
    seek_extras(0x00445FF0);
    probe_title(&probe);
    controls_title(0x00033190);
}

static const BreathAddresses breath = { .figure = 0x0044C704, .held = 0x000C49A0, .animate = 0x000C2D20, .frame_time = 0x0034EC5C };

static void breath_goes_on(void)
{
    breath_frame(&breath);
}

static void lightning_goes_on(void)
{
    breath_lightning(&breath);
}

static void breathing_pose(void)
{
    breath_pose(&breath);
}

static const DiscHook hooks[] = {
    HOOK_REPLACE(0x001C0EC0, frame_length),
    HOOK_REPLACE(0x000CC920, fall),
    HOOK_REPLACE(0x0001B6F0, object_fall),
    HOOK_ENTER(0x0001B5D0, object_move),
    HOOK_REPLACE(0x000527A0, way),
    HOOK_REPLACE(0x001E0460, camera_shape),
    HOOK_REPLACE(0x0014C680, sees),
    HOOK_REPLACE(0x001D1250, ball),
    HOOK_REPLACE(0x0019E730, display_item),
    HOOK_REPLACE(0x001B2BD0, screen_item),
    HOOK_REPLACE(0x001C1970, point_on_screen),
    HOOK_REPLACE(0x00286D90, field_status),
    HOOK_ENTER(0x00283020, device_made),
    HOOK_ENTER(0x00021D00, new_game),
    HOOK_ENTER(0x0002D810, seek_object),
    HOOK_ENTER(0x000376D0, seek_effect),
    HOOK_ENTER(0x00174390, butterfly_start),
    HOOK_ENTER(0x000437E0, cloud_start),
    HOOK_ENTER(0x00013040, startup_sequence),
    HOOK_ENTER(0x00012F70, startup_notice),
    HOOK_REPLACE(0x001D2200, read_pads),
    HOOK_REPLACE(0x0001DA30, paint),
    HOOK_REPLACE(0x001C0DA0, draw_frame),
    HOOK_REPLACE(0x001CFF20, hand_over),
    HOOK_ENTER(0x000122C0, skip_film),
    HOOK_ENTER(0x001A2A20, dialog_begins),
    HOOK_REPLACE(0x001A2690, line_drawn),
    HOOK_ENTER(0x001A3240, line_frame),
    HOOK_REPLACE(0x00143BE0, follow),
    HOOK_REPLACE(0x00144940, follow_frame),
    HOOK_REPLACE(0x001397B0, follow_ball),
    HOOK_ENTER(0x0013E3E0, controls_eyes),
    HOOK_REPLACE(0x000C4A20, direction),
    HOOK_ENTER(0x000C23A0, controls_turns),
    HOOK_REPLACE(0x000C49A0, action_held),
    HOOK_REPLACE(0x000C79B0, action_begun),
    HOOK_REPLACE(0x00020C90, game_loop),
    HOOK_ENTER(0x000123C0, controls_idle),
    HOOK_ENTER(0x0007DAF0, controls_ease),
    HOOK_REPLACE(0x00033190, title),
    HOOK_ENTER(0x000F8C80, controls_figure),
    HOOK_ENTER(0x00177900, gems_reach),
    HOOK_ENTER(0x000E30D0, breath_goes_on),
    HOOK_ENTER(0x000E9C60, lightning_goes_on),
    HOOK_ENTER(0x000F65F0, breathing_pose),
    HOOK_REPLACE(0x000A93A0, turret_angle),
    HOOK_ENTER(0x000F6BA0, controls_cannon),
    HOOK_REPLACE(0x0007DE20, cannon_angle),
    HOOK_REPLACE(0x00114AB0, sparx_flight),
    HOOK_ENTER(0x001AE640, menu_frame),
    HOOK_ENTER(0x001B5200, atlas_frame),
    HOOK_ENTER(0x001A4D10, atlas_frame),
    HOOK_ENTER(0x001B41F0, extras_frame),
    HOOK_ENTER(0x001B0010, page_map),
    HOOK_ENTER(0x001AF1D0, atlas_places),
    HOOK_ENTER(0x001AECC0, menu_rows),
    HOOK_REPLACE(0x00033000, game_menu_title_confirm),
    HOOK_REPLACE(0x00013E90, game_menu_answer),
    HOOK_REPLACE(0x00017610, text),
    HOOK_REPLACE(0x0001B000, letter_measured),
    HOOK_REPLACE(0x0001B200, letter_drawn),
    HOOK_REPLACE(0x000C49E0, reads_000C49E0),
    HOOK_REPLACE(0x000C4B90, reads_000C4B90),
    HOOK_REPLACE(0x000C6D80, reads_000C6D80),
    HOOK_REPLACE(0x000C76B0, reads_000C76B0),
    HOOK_REPLACE(0x000C8230, reads_000C8230),
    HOOK_REPLACE(0x000E01B0, reads_000E01B0),
    HOOK_REPLACE(0x000EE550, reads_000EE550),
    HOOK_REPLACE(0x000F2F10, reads_000F2F10),
    HOOK_REPLACE(0x000FBBC0, reads_000FBBC0),
    HOOK_REPLACE(0x00105070, reads_00105070),
    HOOK_REPLACE(0x00106960, reads_00106960),
    HOOK_REPLACE(0x00112B20, reads_00112B20),
    HOOK_REPLACE(0x00113730, reads_00113730),
    HOOK_REPLACE(0x00130FB0, reads_00130FB0),
    HOOK_REPLACE(0x0011AD70, reads_0011AD70),
    HOOK_REPLACE(0x0011BED0, reads_0011BED0),
    HOOK_REPLACE(0x0011EFE0, reads_0011EFE0),
    HOOK_REPLACE(0x0011F2A0, reads_0011F2A0),
    HOOK_REPLACE(0x0011FDE0, reads_0011FDE0),
    HOOK_REPLACE(0x00141CA0, reads_00141CA0),
    HOOK_REPLACE(0x0014B200, reads_0014B200),
    HOOK_REPLACE(0x0014B9A0, reads_0014B9A0),
    HOOK_REPLACE(0x0008F1E0, reads_0008F1E0),
    HOOK_REPLACE(0x00098680, reads_00098680),
    HOOK_REPLACE(0x00098C00, reads_00098C00),
    HOOK_REPLACE(0x00157550, reads_00157550),
    HOOK_REPLACE(0x00157520, reads_00157520),
    HOOK_REPLACE(0x00014A70, reads_00014A70),
    HOOK_REPLACE(0x00016790, reads_00016790),
    HOOK_REPLACE(0x0019DB30, reads_0019DB30),
    HOOK_REPLACE(0x001A30A0, reads_001A30A0),
    HOOK_REPLACE(0x001A3160, reads_001A3160),
    HOOK_REPLACE(0x001A4770, reads_001A4770),
    HOOK_REPLACE(0x001A6D50, shop),
    HOOK_REPLACE(0x001A88C0, reads_001A88C0),
    HOOK_REPLACE(0x001B1770, reads_001B1770),
    HOOK_REPLACE(0x001B6160, reads_001B6160),
    HOOK_REPLACE(0x001C8690, reads_001C8690),
    HOOK_REPLACE(0x001F2540, reads_001F2540),
    HOOK_REPLACE(0x000C5260, reads_000C5260),
    HOOK_REPLACE(0x00014C60, reads_00014C60),
    HOOK_REPLACE(0x000157A0, reads_000157A0),
};

const Disc disc_usa = {
    "usa", USA_TITLE, USA_XBE_SHA256, USA_ALSO_SHA256, USA_REFRESH,
    USA_BUILT_DAY, USA_BUILT_TIME, USA_SAVE_MAPS,
    0, hooks, sizeof hooks / sizeof *hooks
};
