// 3ds-fastfetch — a fastfetch-style system info tool for the Nintendo 3DS.
// Copyright (C) 2026 xPsycho999
//
// This program is free software: you can redistribute it and/or modify it under
// the terms of the GNU General Public License as published by the Free Software
// Foundation, either version 3 of the License, or (at your option) any later
// version. This program is distributed WITHOUT ANY WARRANTY; without even the
// implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
// See the GNU General Public License (LICENSE file) for more details.
//
// Design rule: ONLY display information actually read from the console.
// Every value comes from a libctru/OS call that is checked; if a call fails
// (e.g. a service that doesn't exist under an emulator), that field is simply
// omitted rather than shown with a fabricated placeholder.
//
// Inspiration: joel16/3DSident (the system-info APIs) and aliceinpalth/3dfetch
// (the fastfetch-style logo + columns layout).
//
// Build:  make            -> 3ds-fastfetch.3dsx
// Run:    Homebrew Launcher on CFW (real values), or Azahar/Citra (subset).

#include <3ds.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// ---- ANSI colors (the libctru console understands VT codes) ----
#define RESET     "\x1b[0m"
#define RED       "\x1b[31;1m"
#define GREEN     "\x1b[32;1m"
#define YELLOW    "\x1b[33;1m"
#define BLUE      "\x1b[34;1m"
#define CYAN      "\x1b[36;1m"
#define WHITE     "\x1b[37;1m"
#define DIM       "\x1b[37m"

#define BG_RED    "\x1b[41m"
#define BG_GREEN  "\x1b[42m"
#define BG_YELLOW "\x1b[43m"
#define BG_GRAY   "\x1b[100m"

typedef struct {
    const char *name;
    const char *accent;
    const char *label;
    const char *title;
} Theme;

static const Theme themes[] = {
    { "Cyan",  CYAN,  YELLOW, GREEN },
    { "Red",   RED,   YELLOW, RED   },
    { "Green", GREEN, CYAN,   GREEN },
    { "Mono",  WHITE, WHITE,  WHITE },
};
#define THEME_COUNT ((int)(sizeof(themes) / sizeof(themes[0])))

// ---- model-specific ASCII logos (plain text; colored per-zone on print) ----
#define LOGO_W 14

static const char *logo_old[] = {
    ".------------.",
    "| .--------. |",
    "| |        | |",
    "| '--------' |",
    "|------------|",
    "|(o).----.   |",
    "| + |    | * |",
    "|   '----'   |",
    "'------------'",
};
static const char *logo_new[] = {
    ".------------.",
    "| .--------. |",
    "| |        | |",
    "| '--------' |",
    "|------------|",
    "|(o).----. o |",
    "| + |    | * |",
    "|   '----'   |",
    "'------------'",
};
static const char *logo_2ds[] = {
    ".------------.",
    "| .--------. |",
    "| |        | |",
    "| '--------' |",
    "|(o).----. * |",
    "| + |    |   |",
    "|   '----'   |",
    "'------------'",
};

static const char **select_logo(int model, int *lines) {
    switch (model) {
        case 0: case 1:
            *lines = (int)(sizeof(logo_old) / sizeof(logo_old[0]));
            return logo_old;
        case 3:
            *lines = (int)(sizeof(logo_2ds) / sizeof(logo_2ds[0]));
            return logo_2ds;
        default:
            *lines = (int)(sizeof(logo_new) / sizeof(logo_new[0]));
            return logo_new;
    }
}

// ---- lookup helpers ------------------------------------------------------
static const char *model_name(u8 m) {
    switch (m) {
        case 0: return "Old 3DS (CTR)";
        case 1: return "Old 3DS XL (SPR)";
        case 2: return "New 3DS (KTR)";
        case 3: return "2DS (FTR)";
        case 4: return "New 3DS XL (RED)";
        case 5: return "New 2DS XL (JAN)";
        default: return NULL;
    }
}
static int model_is_new(u8 m) { return m == 2 || m == 4 || m == 5; }

static const char *region_name(u8 r) {
    static const char *n[] = {"Japan","USA","Europe","Australia","China","Korea","Taiwan"};
    return r < 7 ? n[r] : NULL;
}
static const char *language_name(u8 l) {
    static const char *n[] = {"Japanese","English","French","German","Italian","Spanish",
                              "Simp. Chinese","Korean","Dutch","Portuguese","Russian","Trad. Chinese"};
    return l < 12 ? n[l] : NULL;
}
static const char *vendor_panel(u8 nibble) {
    switch (nibble) {
        case 0x01: return "IPS";   // JDI
        case 0x0C: return "TN";    // SHARP
        default:   return NULL;
    }
}

static int serial_check_digit(const u8 *s) {
    int odd = 0, even = 0, idx = 1;
    for (int i = 0; s[i]; i++) {
        if (s[i] >= '0' && s[i] <= '9') {
            int d = s[i] - '0';
            if (idx % 2 == 0) even += d; else odd += d;
            idx++;
        }
    }
    int c = ((3 * even) + odd) % 10;
    return c == 0 ? 0 : 10 - c;
}

// ---- collected console data ----------------------------------------------
typedef struct {
    const char *label;
    int  present;
    u64  used;
    u64  total;
    u64  pct;
} StorageEntry;

typedef struct {
    char username[32];
    int  have_username;
    u8   model;
    int  have_model;
    int  is_new;
    int  have_is_new;
    u8   region;
    int  have_region;
    u8   language;
    int  have_language;
    u8   bday_month, bday_day;
    int  have_birthday;
    char serial[20];
    int  have_serial;

    char os_ver[32];
    int  have_os;
    char cfw[32];
    int  have_cfw;
    char kernel[24];
    int  is_homebrew;

    u32  ram_total_mib;
    u32  ram_app_mib;

    const char *screen_top;
    const char *screen_bot;
    int  have_screens;

    u32  titles_sd;
    int  have_titles_sd;
    u32  titles_nand;
    int  have_titles_nand;

    StorageEntry storage[4];
    u8   mac[6];
    int  have_mac;
} SystemInfo;

typedef struct {
    u8     batt_pct;
    int    have_batt_pct;
    u8     batt_level;      // 0-5, only read if the percentage isn't available
    int    have_batt_level;
    u8     batt_charging;
    int    have_batt_charge;
    double batt_volts;
    int    have_batt_volts;

    u32    wifi_status;     // ACU_GetStatus: 1 = disconnected, 3 = connected
    int    have_wifi_status;
    u8     wifi_bars;       // 0-3

    char   ip[16];
    int    have_ip;

    char   time_str[24];
    int    have_time;
} LiveInfo;

static void query_storage(StorageEntry *e, const char *label, FS_SystemMediaType mt) {
    memset(e, 0, sizeof(*e));
    e->label = label;
    FS_ArchiveResource res = {0};
    if (R_FAILED(FSUSER_GetArchiveResource(&res, mt)) || res.totalClusters == 0)
        return;
    u64 total = (u64)res.totalClusters * res.clusterSize;
    u64 freeb = (u64)res.freeClusters  * res.clusterSize;
    u64 used  = total - freeb;
    e->present = 1;
    e->used    = used;
    e->total   = total;
    e->pct     = total ? (used * 100 / total) : 0;
}

static void fetch_system_info(SystemInfo *info) {
    memset(info, 0, sizeof(*info));

    if (R_SUCCEEDED(cfguInit())) {
        struct { u16 name[10]; u32 zero; u32 ngword; } ub;
        if (R_SUCCEEDED(CFGU_GetConfigInfoBlk2(sizeof(ub), 0x000A0000, &ub))) {
            utf16_to_utf8((u8 *)info->username, ub.name, sizeof(info->username) - 1);
            if (info->username[0]) info->have_username = 1;
        }
        u8 m = 0;
        if (R_SUCCEEDED(CFGU_GetSystemModel(&m)) && model_name(m)) {
            info->model = m;
            info->have_model = 1;
        }
        u8 r = 0;
        if (R_SUCCEEDED(CFGU_SecureInfoGetRegion(&r)) && region_name(r)) {
            info->region = r;
            info->have_region = 1;
        }
        u8 l = 0;
        if (R_SUCCEEDED(CFGU_GetSystemLanguage(&l)) && language_name(l)) {
            info->language = l;
            info->have_language = 1;
        }
        struct { u8 month; u8 day; } bd = {0};
        if (R_SUCCEEDED(CFGU_GetConfigInfoBlk2(sizeof(bd), 0x000A0001, &bd)) &&
            bd.month >= 1 && bd.month <= 12 && bd.day >= 1 && bd.day <= 31) {
            info->bday_month = bd.month;
            info->bday_day   = bd.day;
            info->have_birthday = 1;
        }
        u8 serial[16] = {0};
        if (R_SUCCEEDED(CFGI_SecureInfoGetSerialNumber(serial)) && serial[0]) {
            snprintf(info->serial, sizeof(info->serial), "%s%d",
                     (char *)serial, serial_check_digit(serial));
            info->have_serial = 1;
        }
        cfguExit();
    }

    if (info->have_model) {
        info->is_new = model_is_new(info->model);
        info->have_is_new = 1;
    } else {
        bool is_new = false;
        if (R_SUCCEEDED(APT_CheckNew3DS(&is_new))) {
            info->is_new = is_new ? 1 : 0;
            info->have_is_new = 1;
        }
    }

    if (R_SUCCEEDED(osGetSystemVersionDataString(NULL, NULL, info->os_ver, sizeof(info->os_ver))) &&
        info->os_ver[0]) {
        info->have_os = 1;
    }

    if (R_SUCCEEDED(amInit())) {
        u32 cnt = 0;
        if (R_SUCCEEDED(AM_GetTitleCount(MEDIATYPE_SD, &cnt))) {
            info->titles_sd = cnt;
            info->have_titles_sd = 1;
        }
        if (R_SUCCEEDED(AM_GetTitleCount(MEDIATYPE_NAND, &cnt))) {
            info->titles_nand = cnt;
            info->have_titles_nand = 1;
        }
        amExit();
    }

    {
        s64 out = 0;
        if (R_SUCCEEDED(svcGetSystemInfo(&out, 0x10000, 0)) && out != 0) {
            u32 v = (u32)out;
            snprintf(info->cfw, sizeof(info->cfw), "Luma3DS %lu.%lu.%lu",
                     (unsigned long)GET_VERSION_MAJOR(v),
                     (unsigned long)GET_VERSION_MINOR(v),
                     (unsigned long)GET_VERSION_REVISION(v));
            info->have_cfw = 1;
        }
    }

    {
        u32 k = osGetKernelVersion();
        snprintf(info->kernel, sizeof(info->kernel), "%lu.%lu.%lu",
                 (unsigned long)GET_VERSION_MAJOR(k),
                 (unsigned long)GET_VERSION_MINOR(k),
                 (unsigned long)GET_VERSION_REVISION(k));
    }

    info->is_homebrew   = envIsHomebrew() ? 1 : 0;
    info->ram_total_mib = osGetMemRegionSize(MEMREGION_ALL) / (1024 * 1024);
    info->ram_app_mib   = osGetMemRegionSize(MEMREGION_APPLICATION) / (1024 * 1024);

    if (info->have_model && info->is_new) {
        if (R_SUCCEEDED(gspLcdInit())) {
            u8 v = 0;
            if (R_SUCCEEDED(GSPLCD_GetVendors(&v))) {
                info->screen_top = vendor_panel((v >> 4) & 0xF);
                info->screen_bot = vendor_panel(v & 0xF);
                info->have_screens = info->screen_top && info->screen_bot;
            }
            gspLcdExit();
        }
    }

    query_storage(&info->storage[0], "SD",        SYSTEM_MEDIATYPE_SD);
    query_storage(&info->storage[1], "CTR NAND",  SYSTEM_MEDIATYPE_CTR_NAND);
    query_storage(&info->storage[2], "TWL NAND",  SYSTEM_MEDIATYPE_TWL_NAND);
    query_storage(&info->storage[3], "TWL Photo", SYSTEM_MEDIATYPE_TWL_PHOTO);

    memcpy(info->mac, OS_SharedConfig->wifi_macaddr, sizeof(info->mac));
    for (size_t i = 0; i < sizeof(info->mac); i++)
        if (info->mac[i]) info->have_mac = 1;
}

static void fetch_live_info(LiveInfo *live, int soc_ok) {
    memset(live, 0, sizeof(*live));

    if (R_SUCCEEDED(mcuHwcInit())) {
        u8 pct = 0, raw_v = 0;
        if (R_SUCCEEDED(MCUHWC_GetBatteryLevel(&pct))) {
            live->batt_pct = pct;
            live->have_batt_pct = 1;
        }
        // MCUHWC_GetBatteryVoltage returns voltage in 20 mV increments.
        if (R_SUCCEEDED(MCUHWC_GetBatteryVoltage(&raw_v)) && raw_v > 0) {
            live->batt_volts = (double)raw_v * 0.02;
            live->have_batt_volts = 1;
        }
        mcuHwcExit();
    }

    if (R_SUCCEEDED(ptmuInit())) {
        u8 charging = 0;
        if (R_SUCCEEDED(PTMU_GetBatteryChargeState(&charging))) {
            live->batt_charging = charging;
            live->have_batt_charge = 1;
        }
        if (!live->have_batt_pct) {
            u8 lvl = 0;
            if (R_SUCCEEDED(PTMU_GetBatteryLevel(&lvl))) {
                live->batt_level = lvl;
                live->have_batt_level = 1;
            }
        }
        ptmuExit();
    }

    live->wifi_bars = osGetWifiStrength();
    if (R_SUCCEEDED(acInit())) {
        u32 st = 0;
        if (R_SUCCEEDED(ACU_GetStatus(&st))) {
            live->wifi_status = st;
            live->have_wifi_status = 1;
        }
        acExit();
    }

    if (soc_ok) {
        struct in_addr ip = {0}, mask = {0}, bcast = {0};
        if (SOCU_GetIPInfo(&ip, &mask, &bcast) == 0 && ip.s_addr != 0) {
            u32 a = ip.s_addr;
            snprintf(live->ip, sizeof(live->ip), "%lu.%lu.%lu.%lu",
                     (unsigned long)(a & 0xFF),
                     (unsigned long)((a >> 8) & 0xFF),
                     (unsigned long)((a >> 16) & 0xFF),
                     (unsigned long)((a >> 24) & 0xFF));
            live->have_ip = 1;
        }
    }

    time_t t = time(NULL);
    struct tm *lt = localtime(&t);
    if (lt) {
        strftime(live->time_str, sizeof(live->time_str), "%Y-%m-%d %H:%M:%S", lt);
        live->have_time = 1;
    }
}

// ---- top screen rendering (50x30) ----------------------------------------
#define MAX_ROWS 24
static char top_rows[MAX_ROWS][96];
static int  top_row_count = 0;

static void top_add_row(const Theme *t, const char *label, const char *fmt, ...) {
    if (top_row_count >= MAX_ROWS) return;
    char val[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(val, sizeof(val), fmt, ap);
    va_end(ap);
    snprintf(top_rows[top_row_count], sizeof(top_rows[top_row_count]),
             "%s%-8s" RESET " %s", t->label, label, val);
    top_row_count++;
}

static void top_add_raw(const char *fmt, ...) {
    if (top_row_count >= MAX_ROWS) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(top_rows[top_row_count], sizeof(top_rows[top_row_count]), fmt, ap);
    va_end(ap);
    top_row_count++;
}

static void render_top(PrintConsole *con, const SystemInfo *info, int privacy, const Theme *t) {
    top_row_count = 0;

    if (info->have_username)
        top_add_raw("%s%s" RESET "@" "%s3ds" RESET, t->title,
                    privacy ? "********" : info->username, t->title);
    else
        top_add_raw("%s3ds-fastfetch" RESET, t->title);
    top_add_raw(WHITE "-----------------------" RESET);

    if (info->have_model)
        top_add_row(t, "Model", "%s", model_name(info->model));
    if (info->have_os)
        top_add_row(t, "OS", "%s", info->os_ver);
    if (info->have_cfw)
        top_add_row(t, "CFW", "%s", info->cfw);
    top_add_row(t, "Kernel", "%s", info->kernel);
    top_add_row(t, "Entry", "%s", info->is_homebrew ? "Homebrew (.3dsx)" : "Installed (.cia)");
    if (info->have_is_new)
        top_add_row(t, "CPU", "ARM11 %s", info->is_new ? "4x @ 804 MHz" : "2x @ 268 MHz");
    if (info->ram_total_mib > 0)
        top_add_row(t, "RAM", "%lu MiB (%luM app)",
                    (unsigned long)info->ram_total_mib, (unsigned long)info->ram_app_mib);
    if (info->have_screens)
        top_add_row(t, "Screens", "Top %s / Bot %s", info->screen_top, info->screen_bot);
    if (info->have_region)
        top_add_row(t, "Region", "%s", region_name(info->region));
    if (info->have_language)
        top_add_row(t, "Language", "%s", language_name(info->language));
    if (info->have_birthday) {
        static const char *months[] = {"Jan","Feb","Mar","Apr","May","Jun",
                                       "Jul","Aug","Sep","Oct","Nov","Dec"};
        if (privacy)
            top_add_row(t, "Birthday", "******");
        else
            top_add_row(t, "Birthday", "%s %u", months[info->bday_month - 1], info->bday_day);
    }
    if (info->have_titles_sd || info->have_titles_nand) {
        if (info->have_titles_sd && info->have_titles_nand)
            top_add_row(t, "Titles", "%lu SD / %lu NAND",
                        (unsigned long)info->titles_sd, (unsigned long)info->titles_nand);
        else if (info->have_titles_sd)
            top_add_row(t, "Titles", "%lu SD", (unsigned long)info->titles_sd);
        else
            top_add_row(t, "Titles", "%lu NAND", (unsigned long)info->titles_nand);
    }
    if (info->have_serial)
        top_add_row(t, "Serial", "%s", privacy ? "***********" : info->serial);

    // Neofetch-style 2x8 ANSI background color palette
    top_add_raw("%s", "");
    {
        char line[96];
        int n = 0;
        for (int c = 40; c <= 47; c++)
            n += snprintf(line + n, sizeof(line) - n, "\x1b[%dm   ", c);
        snprintf(line + n, sizeof(line) - n, RESET);
        top_add_raw("%s", line);

        n = 0;
        for (int c = 100; c <= 107; c++)
            n += snprintf(line + n, sizeof(line) - n, "\x1b[%dm   ", c);
        snprintf(line + n, sizeof(line) - n, RESET);
        top_add_raw("%s", line);
    }

    int logo_lines = 0;
    const char **logo = select_logo(info->have_model ? (int)info->model : -1, &logo_lines);
    int total = logo_lines > top_row_count ? logo_lines : top_row_count;
    int top_pad = (30 - total) / 2;
    if (top_pad < 1) top_pad = 1;

    consoleSelect(con);
    consoleClear();
    for (int i = 0; i < top_pad; i++) putchar('\n');
    for (int i = 0; i < total; i++) {
        const char *l = i < logo_lines ? logo[i] : "";
        printf(" %s%-*s" RESET "  %s\n", t->accent, LOGO_W, l, i < top_row_count ? top_rows[i] : "");
    }
}

// ---- bottom screen rendering (40x30) -------------------------------------
static void print_bar(u64 pct, int invert_color) {
    if (pct > 100) pct = 100;
    int filled = (int)((pct * 10 + 50) / 100);
    if (pct > 0 && filled == 0) filled = 1;
    if (filled > 10) filled = 10;

    const char *bg;
    if (invert_color) {
        bg = pct >= 50 ? BG_GREEN : (pct >= 20 ? BG_YELLOW : BG_RED);
    } else {
        bg = pct < 70 ? BG_GREEN : (pct < 90 ? BG_YELLOW : BG_RED);
    }

    putchar('[');
    if (filled > 0) printf("%s%*s" RESET, bg, filled, "");
    if (filled < 10) printf(BG_GRAY "%*s" RESET, 10 - filled, "");
    putchar(']');
}

#define LIVE_ROWS 6   // battery, voltage, Wi-Fi, IP, MAC, time

static void render_bottom_live(PrintConsole *con, const SystemInfo *info,
                               const LiveInfo *live, int start_row,
                               int privacy, const Theme *t) {
    consoleSelect(con);
    int row = start_row;

    if (live->have_batt_pct || live->have_batt_level) {
        printf("\x1b[%d;1H  %s%-9s" RESET " ", row++, t->label, "Battery");
        if (live->have_batt_pct) {
            print_bar(live->batt_pct, 1);
            printf(" %3u%%", live->batt_pct);
        } else {
            print_bar(live->batt_level * 20, 1);
            printf(" %2u/5", live->batt_level);
        }
        printf("%s\x1b[K", (live->have_batt_charge && live->batt_charging) ? " (AC)" : "");
    }
    if (live->have_batt_volts) {
        printf("\x1b[%d;1H  %s%-9s" RESET " %.2f V\x1b[K",
               row++, t->label, "Voltage", live->batt_volts);
    }
    if (live->have_wifi_status) {
        if (live->wifi_status == 3)
            printf("\x1b[%d;1H  %s%-9s" RESET " Connected (%u/3 bars)\x1b[K",
                   row++, t->label, "Wi-Fi", live->wifi_bars);
        else
            printf("\x1b[%d;1H  %s%-9s" RESET " Disconnected\x1b[K",
                   row++, t->label, "Wi-Fi");
    } else {
        printf("\x1b[%d;1H  %s%-9s" RESET " %u/3 bars\x1b[K",
               row++, t->label, "Wi-Fi", live->wifi_bars);
    }
    if (live->have_ip) {
        printf("\x1b[%d;1H  %s%-9s" RESET " %s\x1b[K",
               row++, t->label, "IP", privacy ? "***.***.***.***" : live->ip);
    }
    if (info->have_mac) {
        printf("\x1b[%d;1H  %s%-9s" RESET " ", row++, t->label, "MAC");
        if (privacy) {
            printf("**:**:**:**:**:**\x1b[K");
        } else {
            printf("%02X:%02X:%02X:%02X:%02X:%02X\x1b[K",
                   info->mac[0], info->mac[1], info->mac[2],
                   info->mac[3], info->mac[4], info->mac[5]);
        }
    }
    if (live->have_time) {
        printf("\x1b[%d;1H  %s%-9s" RESET " %s\x1b[K",
               row++, t->label, "Time", live->time_str);
    }
    // A failed read drops its row and moves the rest up: blank what's left below.
    for (; row < start_row + LIVE_ROWS; row++)
        printf("\x1b[%d;1H\x1b[K", row);
}

static int render_bottom_full(PrintConsole *con, const SystemInfo *info,
                              const LiveInfo *live, int privacy, const Theme *t) {
    consoleSelect(con);
    consoleClear();

    int row = 2;
    int any_storage = 0;
    for (int i = 0; i < 4; i++) {
        const StorageEntry *e = &info->storage[i];
        if (!e->present) continue;
        if (!any_storage) {
            printf("\x1b[%d;1H  %sSTORAGE" RESET, row++, t->accent);
            printf("\x1b[%d;1H  " DIM "------------------------------------" RESET, row++);
        }
        any_storage = 1;
        printf("\x1b[%d;1H  %s%-9s" RESET " ", row++, t->label, e->label);
        print_bar(e->pct, 0);
        printf(" %3llu%%", (unsigned long long)e->pct);

        if (e->total >= (1ULL << 30)) {
            double gib = (double)(1ULL << 30);
            printf("\x1b[%d;1H            %.1f / %.1f GiB",
                   row++, e->used / gib, e->total / gib);
        } else {
            double mib = (double)(1ULL << 20);
            printf("\x1b[%d;1H            %.0f / %.0f MiB",
                   row++, e->used / mib, e->total / mib);
        }
    }
    if (any_storage) row++;
    printf("\x1b[%d;1H  %sPOWER & NETWORK" RESET " " DIM "(live)" RESET, row++, t->accent);
    printf("\x1b[%d;1H  " DIM "------------------------------------" RESET, row++);

    int live_start_row = row;
    render_bottom_live(con, info, live, live_start_row, privacy, t);

    // Controls pinned to bottom rows (27-29) of the 30-row screen
    printf("\x1b[27;1H  " DIM "------------------------------------" RESET);
    printf("\x1b[28;1H  %s[X]" RESET " Privacy: %-3s   %s[Y]" RESET " Theme: %-5s",
           t->accent, privacy ? "ON" : "OFF", t->accent, t->name);
    printf("\x1b[29;1H  %s[A]" RESET " Refresh        " RED "[START]" RESET " Exit",
           t->accent);

    return live_start_row;
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    gfxInitDefault();
    // Single buffering keeps consoleInit bound to the displayed framebuffer
    // on both screens (no flicker and clean screenshots).
    gfxSetDoubleBuffering(GFX_TOP, false);
    gfxSetDoubleBuffering(GFX_BOTTOM, false);

    PrintConsole top_con, bot_con;
    consoleInit(GFX_TOP, &top_con);
    consoleInit(GFX_BOTTOM, &bot_con);

    // Optional SOC init for local IPv4 query; omitted gracefully if unavailable.
    u32 *soc_buf = (u32 *)memalign(0x1000, 0x10000);
    int soc_ok = 0;
    if (soc_buf) {
        if (R_SUCCEEDED(socInit(soc_buf, 0x10000))) {
            soc_ok = 1;
        } else {
            free(soc_buf);
            soc_buf = NULL;
        }
    }

    SystemInfo info;
    LiveInfo live;
    int privacy = 0;
    int theme_idx = 0;

    fetch_system_info(&info);
    fetch_live_info(&live, soc_ok);

    render_top(&top_con, &info, privacy, &themes[theme_idx]);
    int live_start_row = render_bottom_full(&bot_con, &info, &live, privacy, &themes[theme_idx]);
    u64 last_live_ms = osGetTime();

    while (aptMainLoop()) {
        hidScanInput();
        u32 kdown = hidKeysDown();
        if (kdown & KEY_START) break;

        if (kdown & KEY_X) {
            privacy = !privacy;
            render_top(&top_con, &info, privacy, &themes[theme_idx]);
            live_start_row = render_bottom_full(&bot_con, &info, &live, privacy, &themes[theme_idx]);
        } else if (kdown & KEY_Y) {
            theme_idx = (theme_idx + 1) % THEME_COUNT;
            render_top(&top_con, &info, privacy, &themes[theme_idx]);
            live_start_row = render_bottom_full(&bot_con, &info, &live, privacy, &themes[theme_idx]);
        } else if (kdown & KEY_A) {
            fetch_system_info(&info);
            fetch_live_info(&live, soc_ok);
            render_top(&top_con, &info, privacy, &themes[theme_idx]);
            live_start_row = render_bottom_full(&bot_con, &info, &live, privacy, &themes[theme_idx]);
            last_live_ms = osGetTime();
        } else {
            u64 now = osGetTime();
            if (now - last_live_ms >= 1000) {
                fetch_live_info(&live, soc_ok);
                render_bottom_live(&bot_con, &info, &live, live_start_row, privacy, &themes[theme_idx]);
                last_live_ms = now;
            }
        }

        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }

    if (soc_ok) socExit();
    free(soc_buf);
    gfxExit();
    return 0;
}
