/*
 * Paradise Eco — Power and Fine-UI Payload (ARMv7-M Thumb-2)
 *
 * 100% clean-room freestanding C compiled to a position-independent flat binary
 * (zero absolute relocations). Works across Tamagotchi Paradise Wave 1 (Land,
 * Water, Sky), Wave 2 (Jade Forest, Tropical, Glacier), and Wave 3 (Neon Planets)
 * by reading all ROM-specific addresses from the PC-relative EcoConfig header
 * populated dynamically by the Paradise Eco patcher.
 *
 * License: GNU GPL v3 or later (see LICENSE).
 */

#include "eco_battery.h"
#include <stdint.h>

/* ---- Feature flags set by Paradise Eco patcher in ECO_CFG.feature_flags ---- */
#define FEAT_POWER_CORE     (1u << 0) /* WFI, 32-strip partial LCD blit, 93% SAR ADC HW gate, fast SysTick */
#define FEAT_STOCK_VISUALS  (1u << 1) /* Keep active stock FPS & skip idle auto-dim/IDMON */
#define FEAT_FINE_UI_ECO    (1u << 2) /* 16-step BL, 11-step Vol, 5-row native ECO menu */
#define FEAT_WAVE1_PRAM     (1u << 3) /* Wave 1 PRAM-main hooks (te_wait / dma_start / dma_busy / adc) */
#define FEAT_MYLAB          (1u << 4) /* Tamagotchi MyLab (128x160 LCD, 60 Hz tick, 0..100 BL PWM, 5-item Settings) */

/* ---- Pre-Flash QoL Feature Flags set in ECO_CFG.qol_flags ---- */
#define QOL_F_WAKE_FIX      (1u << 0) /* Fix Bandai EM_REQ_WAKE retroactive-06:00 catch-up bug */
#define QOL_F_AUTO_SITTER   (1u << 1) /* Auto-engage Sitter on wake (OFF/300G/FREE in ECO menu) */
#define QOL_F_DAY_PASS      (1u << 2) /* Pay 300 GP at most once per day across re-bookings */
#define QOL_F_WAKE_SHIFT    (1u << 3) /* Sleep-In biological shift (STOCK/+1H..+4H in ECO menu) */
#define QOL_F_NO_PENALTY    (1u << 4) /* Remove -5 happiness penalty at Sitter 19:00 cutoff */
#define QOL_F_ALERT_VOL     (1u << 5) /* Independent Care-Call Alert volume (OFF..100% in ECO menu) */
#define QOL_F_TELEMETRY_HUD (1u << 6) /* Stock-styled BATT / MISS / FUEL rows in ECO menu */
#define QOL_F_TRAVEL_FREEZE (1u << 7) /* Pause / Travel Freeze toggle in ECO menu */

/* ---- Standalone App & Codec Feature Flags in ECO_CFG.apps_flags ---- */
#define APP_F_DEFLATE_CODEC (1u << 0) /* Wave-3 XIP RFC 1951 raw Deflate sprite decompressor hook */
#define APP_F_TOTP_VAULT    (1u << 1) /* Air-Gapped RFC 6238 Hardware 2FA Vault in ECO menu */
#define APP_F_PICO8         (1u << 2) /* Native 128x128 PICO-8 Fantasy Console in ECO menu */
#define APP_F_MINER         (1u << 3) /* TAMAMINE: ARMv7-M Thumb-2 Bitcoin SHA-256d UART1 Miner */
#define APP_F_BATTLAB       (1u << 4) /* BATTLAB: Active Battery Impedance & Chemistry Fingerprinter */
#define APP_F_CHIRP         (1u << 5) /* PARACHIRP: Zero-Cable Acoustic 4-FSK Data Modem + Tuner */
#define APP_F_FOCUS         (1u << 6) /* PARAFOCUS: Ultra-Low-Power IDMON Pomodoro & Productivity */
#define APP_F_THERMO        (1u << 7) /* THERMODRIFT: Dual-Oscillator RC-vs-Quartz Drift Lab */
#define APP_F_ANKI          (1u << 8) /* TAMANKI: 1:1 Offline Anki SM-2 Clone */
#define APP_F_SCREEN        (1u << 9) /* PARASCREEN: Live Mac Sub-Display over UART1 */
#define APP_F_DOCKS         (1u << 10)/* PARADOCKS: Live Desk Companion over UART1 */
#define APP_F_ARCADE        (1u << 11)/* PARACADE: 36-Game Offline Classic Arcade */
#define APP_F_MEDIA         (1u << 12)/* PARAMEDIA: Offline Video & GIF Viewer (PMV1) */
#define APP_F_KNOB          (1u << 13)/* PARAKNOB: CNC Rotary Mac Controller + Analog VU */
#define APP_F_BEAT          (1u << 14)/* TAMABEAT: TE Pocket Drum Machine & Sequencer */
#define APP_F_MORSE         (1u << 15)/* PARAMORSE: Brass Telegraph Morse Trainer & Keyer */
#define APP_F_PROGRAMS_MASK (APP_F_TOTP_VAULT | APP_F_PICO8 | APP_F_MINER | APP_F_BATTLAB | APP_F_CHIRP | APP_F_FOCUS | APP_F_THERMO | APP_F_ANKI | APP_F_SCREEN | APP_F_DOCKS | APP_F_ARCADE | APP_F_MEDIA | APP_F_KNOB | APP_F_BEAT | APP_F_MORSE)

typedef struct __attribute__((packed, aligned(4))) {
    char     label[12];            /* ASCII issuer name (null-terminated) */
    uint8_t  secret_enc[20];       /* SHA-1(PIN) keystream-encrypted TOTP secret */
    uint8_t  secret_len;           /* 1..20 bytes */
    uint8_t  _pad[3];
} EcoTotpEntry;

/* ---- Save Header Byte +1 (`save_base + 1`, `reg_save_cfg - 3`) Persistent QoL Bits ---- */
/* Stock only uses bits [1:0]; bits [7:2] are unused across Wave 1, Wave 2, and Wave 3. */
#define QOL_B_PAID_TODAY    (1u << 2)
#define QOL_B_AUTO_TODAY    (1u << 3)
#define QOL_B_TRAVEL_FREEZE (1u << 5)
#define QOL_B_INIT_MAGIC    (1u << 6)

/* ---- Transient Catch-Up State Flags (in EcoScratch.cu_flags, zeroed on exit) ---- */
#define CU_F_ACTIVE         (1u << 0) /* Inside v2_qol_catchup_entry_hook */
#define CU_F_DEFER_WAKE     (1u << 1) /* QOL_F_WAKE_FIX: defer EM_REQ_WAKE done until shifted 10:00 */
#define CU_F_ARM_AUTO       (1u << 2) /* QOL_F_AUTO_SITTER: auto-book sitter at shifted 10:00..18:59 */
#define CU_F_WAKE_DONE_NOW  (1u << 3) /* EM_REQ_WAKE completed during this catchup for s_now_day */

/* ---- Save Header Byte +3 (`save_base + 3`, `reg_save_cfg - 1`) Persistent QoL Byte ---- */
/* Verified 0 direct references in Wave 1, Wave 2, and Wave 3 XIP. */
#define QOL_ALERT_VOL_SHIFT 0u       /* [3:0] 4-bit Alert Vol (0=OFF, 1=10%..10=100%, uses fine_vol_lut) */
#define QOL_WAKE_HRS_SHIFT  4u       /* [6:4] 3-bit Sleep-In shift (0=STOCK, 1=+1H..4=+4H) */
#define QOL_EXT_MAGIC       (1u << 7)

#define V2_SITTER_SHIFT     27u      /* [28:27] 2-bit Auto-Sitter mode (0=OFF, 1=300G, 2=FREE) */

/* ---- Fixed hardware MMIO addresses (SONiX SNC73410, identical across all waves) ---- */
#define REG_CT2_TC          (*(volatile uint32_t *)0x40002008u)
#define REG_CT2_MR1         (*(volatile uint32_t *)0x4000201Cu)
#define REG_CT2_MR3         (*(volatile uint32_t *)0x40002024u)
#define REG_GPIO_P2_DATA    (*(volatile uint32_t *)0x4001A000u)
#define REG_SAR_ADC_CMD     (*(volatile uint32_t *)0x4003A004u)
#define SYS0_BASE_ADDR      0x45000000u
#define REG_AHBCLKEN        (*(volatile uint32_t *)0x45000100u)
#define REG_NVIC_ISER0      (*(volatile uint32_t *)0xE000E100u)
#define REG_NVIC_ICER0      (*(volatile uint32_t *)0xE000E180u)
#define REG_NVIC_ICPR0      (*(volatile uint32_t *)0xE000E280u)
#define REG_SYST_RVR        (*(volatile uint32_t *)0xE000E014u)
#define REG_SYST_CVR        (*(volatile uint32_t *)0xE000E018u)

/* ---- Exact Bandai Stock RGB565 Palette ---- */
#define COL_WHITE           0xFFFFu
#define COL_BANDAI_NAVY     0x000Cu
#define COL_PILL_RIM        0x4C37u
#define COL_ARROW_PINK      0xF23Fu
#define COL_ARROW_SHINE     0xF9BFu
#define COL_VAL_ACCENT      0xD814u

#define COL_BAR_GRAY        0xC638u
#define COL_BL_BEVEL        0xFD80u
#define COL_BL_FILL         0xFEE0u
#define COL_VOL_BEVEL       0x059Fu
#define COL_VOL_FILL        0x071Fu

/* ---- Save Word Bit-Field Layout (bits [31:7] free on Wave 1, 2, and 3) ---- */
#define V2_MAGIC_BIT        (1u << 31)
#define V2_BL_SHIFT         7u       /* [10:7]  4-bit fine brightness (0..15) */
#define V2_VOL_SHIFT        11u      /* [14:11] 4-bit fine volume (0..10) */
#define V2_DIM_SHIFT        15u      /* [17:15] 3-bit auto-dim delay (0..5) */
#define V2_SLEEP_SHIFT      18u      /* [20:18] 3-bit auto-sleep DPD delay (0..5) */
#define V2_FLOOR_SHIFT      21u      /* [22:21] 2-bit dim floor duty (0..3) */
#define V2_IDLE_SHIFT       23u      /* [24:23] 2-bit idle mode (0=MAX, 1=ECO, 2=STOCK) */
#define V2_FPS_SHIFT        25u      /* [26:25] 2-bit active FPS (0=27, 1=20, 2=16) */

#define STRIP_MAGIC_VAL     0x5441u     /* 'TA' */
#define ECO_CFG_MAGIC       0x4F434550u /* 'PECO' */

/* ---- ROM Function Pointer Typedefs ---- */
typedef void *(*menu_create_fn)(void *spr_mgr, void *parent, uint8_t layout, uint16_t flags, int16_t count, const void *items, uint32_t bg_style);
typedef void (*menu_set_cursor_fn)(void *menu, int16_t idx);
typedef uint32_t (*menu_poll_fn)(void *menu, int16_t *out_sel);
typedef uint32_t (*menu_is_ok_fn)(void *menu);
typedef const uint16_t *(*str_lookup_fn)(uint32_t str_id);
typedef void *(*malloc_fn)(uint32_t size, uint32_t flags);
typedef void (*free_fn)(void *ptr);
typedef uint32_t *(*timer_cfg_fn)(uint32_t idx);
typedef void (*timer_apply_fn)(uint32_t idx);
typedef void (*timer_stop_fn)(uint32_t idx, uint32_t ch);
typedef uint32_t (*btn_trig_fn)(uint32_t mask);
typedef void (*sfx_play_fn)(uint32_t id, uint32_t vol);
typedef void (*state_set_fn)(void *obj, uint32_t state);
typedef void (*substate_set_fn)(void *obj, int32_t sub);
typedef void (*scene_draw_fn)(void *spr_mgr);
typedef void (*spr_clear_fn)(void *spr_mgr);
typedef void *(*spr_spawn_fn)(void *spr_mgr, void *parent, uint32_t obj_id, uint32_t flags, void *cb);
typedef void (*save_flash_fn)(uint32_t force);
typedef uint32_t (*spi_status_fn)(void *handle);
typedef void (*spi_reconf_fn)(void *handle);
typedef void (*spi_write_fn)(void *handle, const void *buf, uint32_t len, uint32_t flags);
typedef void (*gpio_set_fn)(uint32_t pin, uint32_t dir, uint32_t mode, uint32_t val);
typedef void (*set_next_scene_fn)(uint16_t sid);
typedef uint16_t *(*menu_get_item_fn)(void *menu_obj);
typedef void (*void_fn)(void);
typedef uint32_t (*u32_void_fn)(void);
typedef uint32_t (*u32_u32_fn)(uint32_t);
typedef void (*rtc_read_fn)(void *rtc_buf);
typedef uint32_t (*rtc_to_epoch_fn)(const void *rtc_buf);
typedef void (*ev_done_fn)(uint32_t ev, uint32_t arg);
typedef void (*care_tick_fn)(uint32_t ts_epoch, int32_t dt);
typedef uint8_t *(*ptr_void_fn)(void);
typedef void (*i32_fn)(int32_t);
typedef void (*lcd_win_fn)(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1);
typedef void (*lcd_rect_dma_fn)(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, const void *buf);
typedef const uint16_t *(*str_lookup_lang_fn)(uint32_t str_id, uint32_t lang);
typedef uint32_t (*flash_read_fn)(uint32_t mode, uint32_t flash_addr, uint32_t len, void *buf, uint32_t wait);
typedef uint32_t (*flash_erase_fn)(uint32_t mode, uint32_t flash_addr, uint32_t count);
typedef uint32_t (*flash_write_fn)(uint32_t mode, uint32_t flash_addr, uint32_t len, const void *buf, uint32_t wait);

/*
 * EcoConfig — Populated dynamically by the host patcher at offset 0x0000 of
 * eco_payload.bin. All function pointers MUST have Thumb bit 0 set (va | 1).
 * All tables and UI strings live inline here -> ZERO absolute relocations!
 */
typedef struct __attribute__((packed, aligned(4))) {
    uint32_t magic;                /* 0x000: ECO_CFG_MAGIC */
    uint32_t version;              /* 0x004: payload format version */
    uint32_t feature_flags;        /* 0x008: FEAT_* bitmask */
    uint32_t bg_obj_id;            /* 0x00C: Pink gingham background obj ID (0x275 W1, 0x288 W2, 0x2BA W3) */

    /* Dynamically resolved SRAM globals (all 0x1800xxxx..0x1801xxxx) */
    uint32_t reg_save_cfg;         /* 0x010: save_base + 4 */
    uint32_t reg_audio_gain;       /* 0x014 */
    uint32_t reg_idle_base;        /* 0x018: +7=flags, +8=bypass, +e=dpd_frames, +10=dim_frames */
    uint32_t reg_bl_state;         /* 0x01C */
    uint32_t reg_snd_tempo_div;    /* 0x020 */
    uint32_t reg_dial_prev;        /* 0x024: +0=prev, +1=anchor, +3=detent */
    uint32_t reg_adc_ready_flag;   /* 0x028: +0=ready, +1=active, +2=snd_init, +4=snd_playing */
    uint32_t reg_snd_tick;         /* 0x02C */
    uint32_t reg_fps_stat;         /* 0x030 */
    uint32_t reg_tick_80hz;        /* 0x034 */
    uint32_t reg_fb_ptr;           /* 0x038 */
    uint32_t reg_spi_lcd_handle;   /* 0x03C */
    uint32_t ptr_settings_obj;     /* 0x040 */
    uint32_t ptr_sound_obj;        /* 0x044 */
    uint32_t ptr_contrast_obj;     /* 0x048 */
    uint32_t rom_font_bitmaps;     /* 0x04C: 8x8 2bpp built-in ASCII font in XIP */
    uint32_t scratch_base;         /* 0x050: 256 B reclaimed dead-UART0 RAM */

    /* Dynamically resolved ROM helper function pointers (Thumb bit 0 = 1) */
    uint32_t fn_adc_update;        /* 0x054 */
    uint32_t fn_lcd_dma_rect;      /* 0x058 */
    uint32_t fn_lcd_set_window;    /* 0x05C */
    uint32_t fn_timer_cfg_ptr;     /* 0x060 */
    uint32_t fn_timer_apply;       /* 0x064 */
    uint32_t fn_timer_stop;        /* 0x068 */
    uint32_t fn_btn_trig;          /* 0x06C */
    uint32_t fn_sfx_play;          /* 0x070 */
    uint32_t fn_state_set;         /* 0x074 */
    uint32_t fn_substate_set;      /* 0x078 */
    uint32_t fn_scene_draw;        /* 0x07C */
    uint32_t fn_spr_clear_all;     /* 0x080 */
    uint32_t fn_spr_spawn;         /* 0x084 */
    uint32_t fn_dma_busy;          /* 0x088 */
    uint32_t fn_dma_busy_inner;    /* 0x08C: raw inner DMA status check for Wave-1 WFI wrapper */
    uint32_t fn_te_wait;           /* 0x090 */
    uint32_t fn_audio_step;        /* 0x094 */
    uint32_t fn_save_flash;        /* 0x098 */
    uint32_t fn_spi_ready;         /* 0x09C */
    uint32_t fn_spi_reconf;        /* 0x0A0 */
    uint32_t fn_spi_tx;            /* 0x0A4 */
    uint32_t fn_gpio_set;          /* 0x0A8 */
    uint32_t fn_set_next_scene;    /* 0x0AC */
    uint32_t fn_menu_get_item;     /* 0x0B0 */
    uint32_t fn_w1_adc_inner;      /* 0x0B4: optional Wave-1 continuation */

    /* Inline Lookup Tables (max BL duty customized per wave: 281 / 290 / 316) */
    uint16_t fine_bl_lut[16];      /* 0x0B8 (32 B) */
    uint8_t  fine_vol_lut[11];     /* 0x0D8 (11 B) */
    uint8_t  _pad0;                /* 0x0E3 */
    uint16_t dim_delay_ds[6];      /* 0x0E4 (12 B) */
    uint16_t sleep_delay_ds[6];    /* 0x0F0 (12 B) */
    uint8_t  dim_floor_duty[4];    /* 0x0FC (4 B) */
    uint8_t  migrate_bl[8];        /* 0x100 (8 B) */
    uint8_t  migrate_vol[4];       /* 0x108 (4 B) */

    /* 4-item SETTINGS menu table (3 rows copied verbatim from stock ROM + 4th ECO row) */
    uint16_t settings_menu_table[4 * 6]; /* 0x10C (48 B) */

    /* Inline fixed-stride UI strings & shapes (zero pointer relocations!) */
    char     str_dim_val[6][6];    /* 0x13C (36 B) */
    char     str_sleep_val[6][6];  /* 0x160 (36 B) */
    char     str_floor_val[4][6];  /* 0x184 (24 B) */
    char     str_idle_val[3][6];   /* 0x19C (18 B) */
    char     str_fps_val[3][4];    /* 0x1AE (12 B) */
    char     str_pwr_lbl[5][6];    /* 0x1BA (30 B) */
    uint8_t  pill_inset[23];       /* 0x1D8 (23 B) */
    uint8_t  arrow_w[11];          /* 0x1EF (11 B) */
    uint16_t fb_height;            /* 0x1FA: 128 (Paradise) or 160 (MyLab) */
    uint32_t reg_stock_cfg_byte;   /* 0x1FC: 0 (Paradise) or save_base+0x0C (MyLab BL/Vol stock byte) */
    uint32_t settings_menu_table_mylab[5 * 2]; /* 0x200 (40 B): 5x { str_id, scene_id } for MyLab */
    uint32_t fn_stock_bl_set;      /* 0x228: unmodified stock setter when Fine UI is off */

    /* ---- QoL Extension (v8+, Paradise Wave 1/2/3 only; 0 on MyLab) ---- */
    uint32_t qol_flags;            /* 0x22C: QOL_F_* pre-flash feature mask */
    uint32_t qol_reserved;         /* 0x230: reserved (0) */
    uint32_t reg_sitter_state;     /* 0x234: DAT_18000d08 */
    uint32_t reg_care_miss;        /* 0x238: DAT_18000d16 */
    uint32_t reg_bio_fuel;         /* 0x23C: DAT_18000d13 */
    uint32_t reg_rtc_last;         /* 0x240: DAT_18000c00 (12 B) */
    uint32_t reg_rtc_now;          /* 0x244: DAT_18001bec (12 B) */

    uint32_t fn_batt_get;          /* 0x248: Q16.16 calibrated voltage */
    uint32_t fn_get_gp;            /* 0x24C */
    uint32_t fn_spend_gp;          /* 0x250 */
    uint32_t fn_rtc_read;          /* 0x254 */
    uint32_t fn_rtc_to_epoch;      /* 0x258 */
    uint32_t fn_event_done;        /* 0x25C */
    uint32_t fn_event_clear;       /* 0x260 */
    uint32_t fn_event_req;         /* 0x264 */
    uint32_t fn_get_chara_info;    /* 0x268 */
    uint32_t fn_care_tick;         /* 0x26C */
    uint32_t fn_daily_rollover;    /* 0x270 */
    uint32_t fn_catchup_orig;      /* 0x274: 8B prologue trampoline for FUN_10012c90 */
    uint32_t fn_add_happy;         /* 0x278: FUN_1000f23c */

    char     str_qol_lbl[7][7];    /* 0x27C (49 B): SITTER, WAKE, ALERT, FREEZE, BATT, MISS, FUEL */
    char     str_sitter_val[3][5]; /* 0x2AD (15 B): OFF, 300G, FREE */
    char     str_wake_val[5][6];   /* 0x2BC (30 B): STOCK, +1H, +2H, +3H, +4H */
    char     str_alert_val[11][5]; /* 0x2DA (55 B): OFF, 10%, 20%, ..., 100% */
    char     str_onoff_val[2][4];  /* 0x311 (8 B): OFF, ON */
    uint8_t  _pad1[3];             /* 0x319 (3 B): 4-byte align */

    /* ---- Native Bandai OEM Menu Engine Pointers (v7+, Paradise Wave 1/2/3) ---- */
    uint32_t fn_menu_create;       /* 0x31C */
    uint32_t fn_menu_set_cursor;   /* 0x320 */
    uint32_t fn_menu_poll;         /* 0x324 */
    uint32_t fn_menu_is_ok;        /* 0x328 */
    uint32_t fn_str_lookup;        /* 0x32C */
    uint32_t fn_malloc;            /* 0x330 */
    uint32_t fn_free;              /* 0x334 */

    /* ---- QoL Event-State Queries (v10+, Paradise Wave 1/2/3) ---- */
    uint32_t fn_is_ev_requested;   /* 0x338: save+0x106 bit check (0x10011BC4 on W3) */
    uint32_t fn_is_ev_pending;     /* 0x33C: requested && !done check (0x10011B74 on W3) */

    /* ---- v11+ Lossless Deflate Codec + 2FA TOTP Vault + PICO-8 Runtime ---- */
    uint32_t fn_lz4_decompress;    /* 0x340: stock PRAM LZ4_decompress_safe (0x00002F49 on W3) */
    uint32_t apps_flags;           /* 0x344: APP_F_* bitmask */
    uint8_t  totp_pin_hash[4];     /* 0x348: SHA1("PECO-2FAC"+pin)[0..3] */
    int8_t   totp_utc_off;         /* 0x34C: default UTC offset (-12..+14) */
    uint8_t  totp_count;           /* 0x34D: active accounts (1..4) */
    uint8_t  _pad2[2];             /* 0x34E */
    EcoTotpEntry totp_entries[4];  /* 0x350 (144 B: 4 x 36 B) */
    char     str_app_lbl[2][8];    /* 0x3E0 (16 B): "2FA", "PICO-8" */
    char     str_app_val[6];       /* 0x3F0 (6 B): "OPEN" */
    uint8_t  _pad3[2];             /* 0x3F6 (2 B -> 0x3F8) */

    /* ---- v12+ Programs Menu + Flash Persistence + Real PICO-8 Bank ---- */
    uint16_t settings_menu_table_ext[5 * 6]; /* 0x3F8 (60 B): SOUND, BRIGHT, TIME, ECO, PROGRAMS */
    uint32_t fn_str_lookup_lang;   /* 0x434: inner fn_str_lookup_lang(str_id, lang) */
    uint32_t fn_flash_read;        /* 0x438: PRAM quad flash read veneer */
    uint32_t fn_flash_erase;       /* 0x43C: PRAM 4KB sector erase veneer */
    uint32_t fn_flash_write;       /* 0x440: PRAM quad flash write veneer */
    uint32_t p8_bank_va;           /* 0x444: XIP VA of P8BK multi-cart bank (0 = none) */
    uint32_t reg_lz4_stage_buf;    /* 0x448: idle 16 KiB LZ4 staging RAM (0x180013D0 on W3) */
    uint32_t totp_vault_flash_addr;/* 0x44C: isolated 4 KiB 2FA vault sector (0x00D20000) */
    uint8_t  totp_pin_enabled;     /* 0x450: 0 = PIN OFF, 1 = PIN ON */
    char     str_prog_title[10];   /* 0x451: "PROGRAMS" */
    uint8_t  _pad4;
    uint32_t program_font;         /* 0x45C: optional local 12 px menu font */
    /* ---- v13+ Phase-2 Programs Banks ---- */
    uint32_t anki_bank_va;         /* 0x460: XIP VA of TAD1 Anki deck bank (0 = built-in 12 cards) */
    uint32_t media_bank_va;        /* 0x464: XIP VA of PMV1 video/GIF bank (0 = built-in demo) */
    uint32_t arcade_save_addr;     /* 0x468: isolated 4 KiB high-score sector (0x00D22000 or 0) */
    uint32_t anki_save_addr;       /* 0x46C: isolated 4 KiB SM-2 save sector (0x00D21000 or 0) */
} EcoConfig;

__attribute__((section(".eco_cfg"), used))
const EcoConfig ECO_CFG = {
    .magic = ECO_CFG_MAGIC,
    .version = 12u,
    .feature_flags = FEAT_POWER_CORE | FEAT_FINE_UI_ECO,
    .bg_obj_id = 0x2BAu,
    .fine_bl_lut = { 4, 7, 10, 15, 20, 25, 30, 37, 45, 55, 68, 85, 110, 150, 220, 316 },
    .fine_vol_lut = { 0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 },
    .dim_delay_ds = { 30, 45, 60, 100, 150, 0xFFFFu },
    .sleep_delay_ds = { 60, 85, 120, 180, 225, 300 },
    .dim_floor_duty = { 3, 5, 8, 0xFFu },
    .migrate_bl = { 3, 6, 8, 9, 10, 11, 12, 15 },
    .migrate_vol = { 0, 3, 6, 10 },
    .settings_menu_table = {
        28, 0, 0x49, 0, 0, 0,
        27, 0, 0x4A, 0, 0, 0,
        26, 0, 0x00, 0, 0, 0,
        49, 0, 0x00, 0, 0, 0,
    },
    .str_dim_val   = { "3.0S", "4.5S", "6.0S", "10S", "15S", "OFF" },
    .str_sleep_val = { "6.0S", "8.5S", "12S", "18S", "22.5S", "30S" },
    .str_floor_val = { "LOW", "MID", "HI", "OFF" },
    .str_idle_val  = { "MAX", "ECO", "STOCK" },
    .str_fps_val   = { "27", "20", "16" },
    .str_pwr_lbl   = { "DIM", "SLEEP", "FLOOR", "IDLE", "FPS" },
    .pill_inset    = { 6, 4, 3, 2, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2, 3, 4, 6 },
    .arrow_w       = { 1, 2, 3, 4, 5, 6, 5, 4, 3, 2, 1 },
    .fb_height     = 128u,
    .reg_stock_cfg_byte = 0u,
    .settings_menu_table_mylab = {
        71u, 0x5Fu,
        72u, 0x60u,
        73u, 0x5Au,
        74u, 0x21u,
        9u,  0x00u,
    },
    .str_qol_lbl      = { "SITTER", "WAKE", "ALERT", "FREEZE", "BATT", "MISS", "FUEL" },
    .str_sitter_val   = { "OFF", "300G", "FREE" },
    .str_wake_val     = { "STOCK", "+1H", "+2H", "+3H", "+4H" },
    .str_alert_val    = { "OFF", "10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%" },
    .str_onoff_val    = { "OFF", "ON" },
    .fn_lz4_decompress = 0u,
    .apps_flags        = 0u,
    .totp_pin_hash     = { 0x12u, 0xCDu, 0xFCu, 0x5Eu }, /* Default PIN: 0000 */
    .totp_utc_off      = -8,
    .totp_count        = 0u,
    .str_app_lbl       = { "2FA", "PICO-8" },
    .str_app_val       = "OPEN",
    .settings_menu_table_ext = {
        28, 0, 0x49, 0, 0, 0,
        27, 0, 0x4A, 0, 0, 0,
        26, 0, 0x00, 0, 0, 0,
        49, 0, 0x00, 0, 0, 0,
        0x80FFu, 0, 0x00, 0, 0, 0,
    },
    .fn_str_lookup_lang = 0u,
    .fn_flash_read      = 0u,
    .fn_flash_erase     = 0u,
    .fn_flash_write     = 0u,
    .p8_bank_va         = 0u,
    .reg_lz4_stage_buf  = 0u,
    .totp_vault_flash_addr = 0x00D20000u,
    .totp_pin_enabled   = 0u,
    .str_prog_title     = "PROGRAMS",
    .anki_bank_va       = 0u,
    .media_bank_va      = 0u,
    .arcade_save_addr   = 0u,
    .anki_save_addr     = 0u,
};

/*
 * PC-relative anchor placed in `.text.eco_anchor` IMMEDIATELY after `.eco_cfg`,
 * so `adr.w` is always within ~512 bytes of ECO_CFG (well inside ±4095 B range),
 * and every other function calls eco_cfg() via PC-relative BL (±16 MB range).
 */
__attribute__((section(".text.eco_anchor"), noinline, used))
static const EcoConfig *eco_cfg(void) {
    const EcoConfig *p;
    __asm volatile("adr.w %0, ECO_CFG" : "=r"(p));
    return p;
}

/*
 * Clock scaling disabled in v1.5.1 hotfix until verified on real SNC73410 silicon
 * with hardware recovery. Keeping 96 MHz PLL active avoids unverified Data-SRAM
 * stub execution and QSPI XIP clock glitches during dimmed-idle.
 */
static inline uint32_t eco_clk_set_ihrc(const EcoConfig *c, uint32_t enable) {
    (void)c;
    (void)enable;
    return 1u;
}

/* ---- Reclaimed 256 B Scratch RAM Accessors ---- */
typedef struct {
    uint16_t strip_magic;      /* +0x00 */
    uint8_t  win_y0;           /* +0x02 */
    uint8_t  win_y1;           /* +0x03 */
    uint8_t  adc_warmup;       /* +0x04 */
    uint8_t  adc_state;        /* +0x05 */
    uint8_t  adc_div;          /* +0x06 */
    uint8_t  prev_idle;        /* +0x07 */
    uint8_t  idmon_act;        /* +0x08 */
    uint8_t  pwr_row;          /* +0x09 */
    uint8_t  sitter_hold;       /* +0x0A: Neon hold count, 0x80 while in Settings */
    uint8_t  cu_flags;         /* +0x0B: transient catch-up flags (CU_F_*) */
    uint8_t  anim_score;       /* +0x0C: sustained multi-strip motion score (0..12) */
    uint8_t  adc_suspended;    /* +0x0D */
    uint16_t cu_cur_day;        /* +0x0E: calendar day tracked inside catch-up loop */
    uint32_t cu_cur_sday;      /* +0x10: shifted day tracked inside catch-up loop */
    uint32_t oem_str_buf;      /* +0x14: heap buffer for OEM menu glyph rows */
    uint32_t strip_hash[32];   /* +0x18..0x97 (128 B) */
    uint16_t prev_scene_id;    /* +0x98: scene transition detector for smart auto-dim */
    uint16_t sfx_hold_frames;  /* +0x9A: audio activity hold for smart auto-dim */
    uint32_t sitter_str_buf;   /* +0x9C: lazily allocated 160B Sitter 0 GP string buf */
    uint32_t app_buf[20];      /* +0xA0..0xEF: private to the foreground application */
    uint32_t app_notice;        /* +0xF0: launch or memory error awaiting display */
    uint32_t app_owner;         /* +0xF4: settings state and outer scene */
    uint16_t lcd_cmd;          /* +0xF8: persistent until SPI is ready again */
    uint16_t sleep_limit;      /* Original frame deadline before animation grace */
    uint16_t motion_ticks;     /* Elapsed 80 Hz ticks since the dim threshold */
    uint16_t motion_frame;     /* Last counted idle frame, zero outside grace */
} EcoScratch;

_Static_assert(sizeof(EcoScratch) <= 256u, "EcoScratch exceeds 256B UART0 scratch block");

static inline volatile EcoScratch *eco_scratch(const EcoConfig *c) {
    return (volatile EcoScratch *)(uintptr_t)c->scratch_base;
}

static inline volatile uint32_t *reg32(uint32_t addr) { return (volatile uint32_t *)(uintptr_t)addr; }
static inline volatile uint16_t *reg16(uint32_t addr) { return (volatile uint16_t *)(uintptr_t)addr; }
static inline volatile uint8_t  *reg8(uint32_t addr)  { return (volatile uint8_t  *)(uintptr_t)addr; }

static uint32_t eco_app_sync(const EcoConfig *c);

/* eco_clk_set_ihrc stubbed above (96 MHz PLL retained for real-silicon stability) */

/* ---- Core Save Migration & Helpers ---- */

__attribute__((used))
uint32_t v2_ensure_migrated(void) {
    const EcoConfig *c = eco_cfg();
    volatile uint32_t *save_p = reg32(c->reg_save_cfg);
    uint32_t cfg = *save_p;
    if ((cfg & V2_MAGIC_BIT) == 0u) {
        uint32_t old_bl;
        uint32_t old_vol;
        uint32_t keep_low;
        if (c->reg_stock_cfg_byte != 0u) {
            uint8_t sb = *reg8(c->reg_stock_cfg_byte);
            old_bl  = (uint32_t)(sb & 7u);
            old_vol = (uint32_t)((sb >> 3) & 3u);
            keep_low = 0u;
        } else {
            old_bl  = cfg & 7u;
            old_vol = (cfg >> 3) & 3u;
            keep_low = cfg & 0x7Fu;
        }
        uint32_t fine_bl  = c->migrate_bl[old_bl];
        uint32_t fine_vol = c->migrate_vol[old_vol];
        uint32_t stock_vis = (c->feature_flags & FEAT_STOCK_VISUALS) != 0u;
        uint32_t def_dim   = stock_vis ? 5u : 1u; /* OFF if stock visuals, else 4.5s */
        uint32_t def_sleep = stock_vis ? 4u : 1u; /* 22.5s if stock visuals, else 8.5s */
        uint32_t def_floor = stock_vis ? 3u : 1u; /* OFF if stock visuals, else duty 5 */
        uint32_t def_idle  = stock_vis ? 2u : 0u; /* STOCK if stock visuals, else MAX */
        cfg = keep_low
            | (fine_bl   << V2_BL_SHIFT)
            | (fine_vol  << V2_VOL_SHIFT)
            | (def_dim   << V2_DIM_SHIFT)
            | (def_sleep << V2_SLEEP_SHIFT)
            | (def_floor << V2_FLOOR_SHIFT)
            | (def_idle  << V2_IDLE_SHIFT)
            | (0u        << V2_FPS_SHIFT)
            | V2_MAGIC_BIT;
        *save_p = cfg;
    }
    return cfg;
}

static uint32_t get_active_fps_div(uint32_t cfg) {
    uint32_t m = (cfg >> V2_FPS_SHIFT) & 3u;
    if (m == 1u) return 4u; /* 80/4 = 20.00 FPS */
    if (m == 2u) return 5u; /* 80/5 = 16.00 FPS */
    return 3u;              /* 80/3 = 26.67 FPS (100% stock) */
}

static uint32_t vol_to_legacy_bar(uint32_t lv) {
    if (lv == 0u) return 0u;
    if (lv <= 3u) return 1u;
    if (lv <= 7u) return 2u;
    return 3u;
}

static void set_sprite_frame(uint32_t *spr_obj, uint32_t frame) {
    volatile uint16_t *freg = (volatile uint16_t *)((uintptr_t)spr_obj + 0x0Au);
    *freg = (uint16_t)((*freg & 0xFE00u) | (frame & 0x01FFu));
}

/* Forward declarations */
void v2_idle_dim_hook(void);
static void qol_ensure_init(const EcoConfig *c);
static uint32_t qol_alert_vol_gain(const EcoConfig *c);
static uint32_t qol_alert_vol_gain_isr(const EcoConfig *c);

/* ---- 1. 32-Strip Dirty-Bounding-Box Partial LCD Blit + Adaptive WFI ---- */

/*
 * Alignment-safe 32-strip dirty hash. Bandai's RGB565 framebuffer is 2-byte aligned
 * (NOT guaranteed 4-byte aligned on Wave 2/3!), so we read strictly through `uint16_t`
 * (emitting `ldrh`, never `ldrd`/`ldmia`/unaligned `ldr`).
 */
__attribute__((noinline))
static void compute_dirty_strips(const EcoConfig *c, const uint16_t *fb, uint32_t *out_min, uint32_t *out_max) {
    volatile EcoScratch *sc = eco_scratch(c);
    const uint16_t *hp = fb;
    uint32_t valid = (sc->strip_magic == STRIP_MAGIC_VAL);
    uint32_t s_min = 32u;
    uint32_t s_max = 0u;
    uint32_t dirty_cnt = 0u;
    uint32_t strip_pixels = (c->feature_flags & FEAT_MYLAB) ? 640u : 512u;

    for (uint32_t s = 0u; s < 32u; ++s) {
        uint32_t h = 0x811C9DC5u ^ (s * 0x01000193u);
        const uint16_t *end = hp + strip_pixels;
        while (hp < end) {
            uint32_t w0 = (uint32_t)hp[0] | ((uint32_t)hp[1] << 16);
            uint32_t w1 = (uint32_t)hp[2] | ((uint32_t)hp[3] << 16);
            uint32_t w2 = (uint32_t)hp[4] | ((uint32_t)hp[5] << 16);
            uint32_t w3 = (uint32_t)hp[6] | ((uint32_t)hp[7] << 16);
            hp += 8;
            h = ((h << 5) | (h >> 27)) ^ w0; h += 0x9E3779B9u;
            h = ((h << 5) | (h >> 27)) ^ w1; h += 0x9E3779B9u;
            h = ((h << 5) | (h >> 27)) ^ w2; h += 0x9E3779B9u;
            h = ((h << 5) | (h >> 27)) ^ w3; h += 0x9E3779B9u;
        }
        if (!valid || sc->strip_hash[s] != h) {
            sc->strip_hash[s] = h;
            if (s < s_min) s_min = s;
            s_max = s;
            dirty_cnt++;
        }
    }
    if (!valid) {
        sc->strip_magic = STRIP_MAGIC_VAL;
        sc->win_y0 = 0xFFu;
        s_min = 0u;
        s_max = 31u;
    } else {
        /* A brief blink or a single moving strip should not defer dimming. */
        uint32_t score = sc->anim_score;
        if (dirty_cnt >= 3u) {
            score = score < 10u ? score + 2u : 12u;
        } else if (score != 0u) {
            --score;
        }
        sc->anim_score = (uint8_t)score;
    }
    *out_min = s_min;
    *out_max = s_max;
}

__attribute__((used))
void v2_dma_start_guard(const uint16_t *fb) {
    const EcoConfig *c = eco_cfg();
    volatile EcoScratch *sc = eco_scratch(c);
    uint32_t max_y = (uint32_t)c->fb_height - 1u;
    if (sc->win_y0 != 0u || (uint32_t)sc->win_y1 != max_y) {
        ((lcd_win_fn)c->fn_lcd_set_window)(0u, 0u, 127u, max_y);
        sc->win_y0 = 0u;
        sc->win_y1 = (uint8_t)max_y;
    }
    sc->strip_magic = 0u;
    ((lcd_rect_dma_fn)c->fn_lcd_dma_rect)(0u, 0u, 127u, max_y, fb);
}

/* Wave 2, Wave 3 & MyLab main-loop unified dirty-strip partial blit + adaptive WFI */
__attribute__((used))
void v2_dirty_sync_and_blit(void) {
    const EcoConfig *c = eco_cfg();
    volatile EcoScratch *sc = eco_scratch(c);
    const uint32_t app_active = eco_app_sync(c);
    const uint16_t *fb = (const uint16_t *)(uintptr_t)(*reg32(c->reg_fb_ptr));
    uint32_t s_min = 32u, s_max = 0u;
    compute_dirty_strips(c, fb, &s_min, &s_max);

    volatile uint8_t  *idle_flags   = reg8(c->reg_idle_base + 7u);
    volatile uint16_t *bypass_flags = reg16(c->reg_idle_base + 8u);
    volatile uint32_t *tick_hz_reg  = reg32(c->reg_tick_80hz);
    volatile uint32_t *save_cfg     = reg32(c->reg_save_cfg);

    uint32_t is_mylab    = (c->feature_flags & FEAT_MYLAB) != 0u;
    uint32_t dim_mask    = is_mylab ? 0x20u : 0x10u;
    uint32_t bypass_mask = is_mylab ? 4u : 2u;
    uint32_t idle_div    = is_mylab ? 6u : 8u;   /* 60/6 or 80/8 = 10.00 FPS idle */
    uint32_t tick_hz     = is_mylab ? 60u : 80u;
    uint32_t strip_rows  = is_mylab ? 5u : 4u;

    /* A bright panel still needs normal animation pacing. Only count time
     * during an actual hold, once per advancing stock inactivity frame. */
    uint32_t hold = !is_mylab && sc->motion_frame != 0u &&
        (*idle_flags & dim_mask) != 0u && (*bypass_flags & bypass_mask) == 0u;
    uint32_t slept = 0u;
    for (;;) {
        if ((*bypass_flags & bypass_mask) != 0u) break;
        uint32_t cfg = *save_cfg;
        uint32_t stock = c->feature_flags & FEAT_STOCK_VISUALS;
        uint32_t target = stock ? 3u : get_active_fps_div(cfg);
        if (!stock && !app_active && !(hold && (sc->anim_score >= 6u || sc->sfx_hold_frames || !sc->prev_idle)) && (*idle_flags & dim_mask) != 0u) {
            uint32_t imode = (cfg >> V2_IDLE_SHIFT) & 3u;
            if (imode <= 1u) target = idle_div;
        }
        if (*tick_hz_reg >= target) break;
        slept = 1u;
        __asm volatile("wfi");
    }

    uint32_t ticks = *tick_hz_reg;
    if (ticks == 0u) ticks = 1u;
    *reg32(c->reg_fps_stat) = tick_hz / ticks;
    *tick_hz_reg = 0u;
    if (hold && sc->motion_frame == *reg16(c->reg_idle_base + 10u)) {
        uint32_t dim = *reg16(c->reg_idle_base + 16u);
        uint32_t elapsed = sc->motion_ticks + (ticks > 160u ? 160u : ticks);
        sc->motion_ticks = (uint16_t)(elapsed > 65535u ? 65535u : elapsed);
        if (((*save_cfg >> V2_IDLE_SHIFT) & 3u) <= 1u && sc->sleep_limit > dim) {
            /* Convert only the remaining tail to 10 FPS. Stock still owns
             * the counter, scene exclusions and the actual sleep request. */
            uint32_t tail = (sc->sleep_limit - dim) * 8u;
            uint32_t left = elapsed < tail ? (tail - elapsed + 7u) / 8u : 0u;
            *reg16(c->reg_idle_base + 14u) = (uint16_t)(sc->motion_frame + 1u + left);
        }
        sc->motion_frame = 0u;
    }

    if (s_min > s_max) {
        return;
    }

    uint32_t y0 = s_min * strip_rows;
    uint32_t y1 = s_max * strip_rows + (strip_rows - 1u);
    /* A late paced frame has already spent its entire interval rendering.
     * Waiting for another TE edge adds jitter and can hang if TE is absent.
     * Only bypass scenes rely on TE as their sole pacing source. */
    if (!slept && (*bypass_flags & bypass_mask)) {
        if (is_mylab) {
            ((void_fn)c->fn_te_wait)();
        } else {
            volatile uint32_t *port = reg32(0x40019000u);
            uint32_t budget = 480000u;
            while (budget && (*port & (1u << 10))) --budget;
            while (budget && !(*port & (1u << 10))) --budget;
        }
    }
    if (y0 != (uint32_t)sc->win_y0 || y1 != (uint32_t)sc->win_y1) {
        ((lcd_win_fn)c->fn_lcd_set_window)(0u, y0, 127u, y1);
        sc->win_y0 = (uint8_t)y0;
        sc->win_y1 = (uint8_t)y1;
    }
    ((lcd_rect_dma_fn)c->fn_lcd_dma_rect)(0u, y0, 127u, y1, fb + (y0 << 7));
    u32_void_fn busy_fn = (u32_void_fn)c->fn_dma_busy;
    while (busy_fn() != 0u) {
        __asm volatile("wfi");
    }
}

/* Wave 1 PRAM-main hooks (main() lives in encrypted PRAM, calls these XIP entry points) */
__attribute__((used))
uint32_t v2_w1_dma_busy_wfi(void) {
    const EcoConfig *c = eco_cfg();
    uint32_t busy = ((u32_void_fn)c->fn_dma_busy_inner)();
    if (busy != 0u) {
        __asm volatile("wfi");
    }
    return busy;
}

__attribute__((used))
void v2_w1_dma_start_dirty(const uint16_t *fb) {
    const EcoConfig *c = eco_cfg();
    volatile EcoScratch *sc = eco_scratch(c);
    /* Also keep Wave-1 idle dim / ST7735S IDMON synced every frame! */
    v2_idle_dim_hook();

    uint32_t s_min = 32u, s_max = 0u;
    compute_dirty_strips(c, fb, &s_min, &s_max);
    if (s_min > s_max) {
        return; /* Static frame: skip SPI0 DMA completely! */
    }
    uint32_t y0 = s_min << 2;
    uint32_t y1 = (s_max << 2) + 3u;
    if (y0 != (uint32_t)sc->win_y0 || y1 != (uint32_t)sc->win_y1) {
        ((lcd_win_fn)c->fn_lcd_set_window)(0u, y0, 127u, y1);
        sc->win_y0 = (uint8_t)y0;
        sc->win_y1 = (uint8_t)y1;
    }
    ((lcd_rect_dma_fn)c->fn_lcd_dma_rect)(0u, y0, 127u, y1, fb + (y0 << 7));
}

/* ---- 2. True SAR ADC Hardware Power-Gating (0x4003A004 bit 15) ---- */

__attribute__((used))
void v2_adc_power_gate_hook(void) {
    const EcoConfig *c = eco_cfg();
    volatile uint8_t *adc_ready  = reg8(c->reg_adc_ready_flag);
    volatile uint8_t *adc_active = reg8(c->reg_adc_ready_flag + 1u);
    volatile EcoScratch *sc = eco_scratch(c);
    if (*adc_active == 0u) {
        if (sc->adc_state != 0u || (sc->adc_warmup != 0u && sc->adc_warmup < 32u)) {
            REG_NVIC_ICER0 = (1u << 9);
            REG_NVIC_ICPR0 = (1u << 9);
            REG_SAR_ADC_CMD &= ~0x8001u;
            sc->adc_suspended = 1u;
            sc->adc_warmup = 0u;
        }
        *adc_ready = 0u;
        sc->adc_state = 0u;
        sc->adc_div = 0u;
        return;
    }

    if (sc->adc_suspended != 0u) {
        REG_SAR_ADC_CMD |= 0x8000u;
        REG_NVIC_ICPR0 = (1u << 9);
        REG_NVIC_ISER0 = (1u << 9);
        sc->adc_suspended = 0u;
    }

    uint8_t w = sc->adc_warmup;
    if (w < 32u) {
        w++;
        sc->adc_warmup = w;
        ((void_fn)c->fn_adc_update)();
        if (w == 32u) {
            REG_NVIC_ICER0 = (1u << 9);
            REG_NVIC_ICPR0 = (1u << 9);
            REG_SAR_ADC_CMD &= ~0x8000u;
            sc->adc_state = 0u;
            sc->adc_div = 0u;
        }
        return;
    }

    uint8_t st = sc->adc_state;
    if (st == 0u) {
        uint8_t d = (uint8_t)(sc->adc_div + 1u);
        if (d >= 30u) {
            sc->adc_div = 0u;
            REG_SAR_ADC_CMD |= 0x8000u;
            sc->adc_state = 1u;
        } else {
            sc->adc_div = d;
        }
        return;
    }

    if (st == 1u) {
        *adc_ready = 0u;
        REG_NVIC_ICPR0 = (1u << 9);
        REG_NVIC_ISER0 = (1u << 9);
        REG_SAR_ADC_CMD |= 1u;
        sc->adc_state = 2u;
        return;
    }

    ((void_fn)c->fn_adc_update)();
    REG_NVIC_ICER0 = (1u << 9);
    REG_NVIC_ICPR0 = (1u << 9);
    REG_SAR_ADC_CMD &= ~0x8000u;
    sc->adc_state = 0u;
}

/* ---- 3. Ultra-Fast 1 kHz SysTick XIP Callbacks (Dial + Silent/MUTE Audio) ---- */

__attribute__((used))
void v2_dial_systick_hook(void) {
    const EcoConfig *c = eco_cfg();
    volatile uint8_t *prev_p   = reg8(c->reg_dial_prev);
    volatile uint8_t *anchor_p = reg8(c->reg_dial_prev + 1u);
    volatile uint8_t *detent_p = reg8(c->reg_dial_prev + 3u);

    uint32_t cur = REG_GPIO_P2_DATA & 3u;
    uint32_t prev = *prev_p;
    if (cur == prev) {
        return;
    }
    if (*anchor_p == 0u) {
        if (cur == 3u) {
            if (prev == 2u) *detent_p = (uint8_t)(*detent_p - 1u);
            if (prev == 1u) *detent_p = (uint8_t)(*detent_p + 1u);
            *anchor_p = 3u;
        }
    } else {
        if (cur == 0u) {
            if (prev == 1u) *detent_p = (uint8_t)(*detent_p - 1u);
            if (prev == 2u) *detent_p = (uint8_t)(*detent_p + 1u);
            *anchor_p = 0u;
        }
    }
    *prev_p = (uint8_t)cur;
}

__attribute__((used))
void v2_audio_systick_hook(void) {
    const EcoConfig *c = eco_cfg();
    volatile uint8_t *snd_init    = reg8(c->reg_adc_ready_flag + 2u);
    volatile uint8_t *snd_playing = reg8(c->reg_adc_ready_flag + 4u);
    if (*snd_init == 0u || *snd_playing == 0u) {
        return;
    }
    volatile uint32_t *gain_p = reg32(c->reg_audio_gain);
    uint32_t saved_gain = *gain_p;
    uint32_t is_alert = ((c->feature_flags & FEAT_MYLAB) == 0u)
        && ((c->qol_flags & QOL_F_ALERT_VOL) != 0u)
        && (*reg16(c->reg_snd_tempo_div + 2u) == 3u);
    uint32_t eff_gain = is_alert ? qol_alert_vol_gain_isr(c) : saved_gain;
    if (eff_gain == 0u) {
        ((timer_stop_fn)c->fn_timer_stop)(7u, 0u);
        *snd_playing = 0u;
        return;
    }
    if (eco_clk_set_ihrc(c, 0u) == 0u) return;
    volatile uint32_t *tick_p = reg32(c->reg_snd_tick);
    uint32_t t = *tick_p;
    *tick_p = t + 1u;
    if ((int32_t)t >= (int32_t)(*reg16(c->reg_snd_tempo_div))) {
        if (is_alert) {
            *gain_p = eff_gain;
            ((void_fn)c->fn_audio_step)();
            *gain_p = saved_gain;
        } else {
            ((void_fn)c->fn_audio_step)();
        }
        *tick_p = 0u;
    }
}

/* ---- 4. 16-Step Backlight & 11-Step Audio Hardware Drivers ---- */

__attribute__((used))
void v2_bl_set(uint32_t level) {
    const EcoConfig *c = eco_cfg();
    if (eco_clk_set_ihrc(c, 0u) == 0u) return;
    uint32_t lv = level & 0x0Fu;
    volatile uint16_t *bl_st = reg16(c->reg_bl_state);
    uint16_t st = *bl_st;
    uint32_t duty = (st & 1u) ? (uint32_t)c->fine_bl_lut[lv] : 0u;
    if (eco_scratch(c)->prev_idle && !(c->feature_flags & FEAT_STOCK_VISUALS)) {
        uint32_t floor = (*reg32(c->reg_save_cfg) >> V2_FLOOR_SHIFT) & 3u;
        if (floor < 3u && duty > c->dim_floor_duty[floor]) duty = c->dim_floor_duty[floor];
    }
    uint32_t *tcfg = ((timer_cfg_fn)c->fn_timer_cfg_ptr)(2u);
    tcfg[8] = duty;
    ((timer_apply_fn)c->fn_timer_apply)(2u);
    *bl_st = (uint16_t)((st & ~0x001Eu) | (lv << 1));
}

__attribute__((used))
void v2_boot_apply_contrast(void) {
    uint32_t cfg = v2_ensure_migrated();
    uint32_t lv = (cfg >> V2_BL_SHIFT) & 0x0Fu;
    v2_bl_set(lv);
}

__attribute__((used))
void v2_audio_set(uint32_t level) {
    const EcoConfig *c = eco_cfg();
    if (level > 10u) level = 10u;
    *reg32(c->reg_audio_gain) = (uint32_t)c->fine_vol_lut[level];
    if (level == 0u && *reg8(c->reg_adc_ready_flag + 2u) != 0u) {
        ((timer_stop_fn)c->fn_timer_stop)(7u, 0u);
        *reg8(c->reg_adc_ready_flag + 4u) = 0u;
    }
}

__attribute__((used))
void v2_boot_apply_sound(void) {
    uint32_t cfg = v2_ensure_migrated();
    uint32_t lv = (cfg >> V2_VOL_SHIFT) & 0x0Fu;
    if (lv > 10u) lv = 7u;
    v2_audio_set(lv);
}

/* ---- 5. Safe ST7735S 1-Byte SPI Command ---- */

__attribute__((used))
uint32_t v2_send_lcd_cmd(uint32_t cmd) {
    const EcoConfig *c = eco_cfg();
    volatile uint8_t *h = reg8(c->reg_spi_lcd_handle);
    spi_status_fn spi_ready = (spi_status_fn)c->fn_spi_ready;
    volatile EcoScratch *sc = eco_scratch(c);
    uint32_t budget = 65536u;
    while (spi_ready((void *)h) != 1u) if (--budget == 0u) return 0u;
    h[0x1A] = 8u;
    ((spi_reconf_fn)c->fn_spi_reconf)((void *)h);
    while (spi_ready((void *)h) != 1u) if (--budget == 0u) return 0u;
    ((gpio_set_fn)c->fn_gpio_set)(5u, 1u, 2u, 0u);
    sc->lcd_cmd = (uint16_t)(cmd & 0xFFu);
    ((spi_write_fn)c->fn_spi_tx)((void *)h, (const void *)&sc->lcd_cmd, 1u, 0u);
    while (spi_ready((void *)h) != 1u) if (--budget == 0u) return 0u;
    return 1u;
}

/* ---- 6. Dynamic Power Policy: FPS-Aware Idle Timeouts, Auto-Dim Floor, ST7735S IDMON ---- */

__attribute__((used))
void v2_apply_idle_timeouts(void) {
    const EcoConfig *c = eco_cfg();
    if (c->feature_flags & (FEAT_STOCK_VISUALS | FEAT_WAVE1_PRAM)) return;
    uint32_t cfg = v2_ensure_migrated();
    uint32_t dim_i   = (cfg >> V2_DIM_SHIFT)   & 7u;
    uint32_t sleep_i = (cfg >> V2_SLEEP_SHIFT) & 7u;
    uint32_t imode   = (cfg >> V2_IDLE_SHIFT)  & 3u;
    uint32_t adiv    = get_active_fps_div(cfg);
    if (dim_i > 5u)   dim_i = 1u;
    if (sleep_i > 5u) sleep_i = 1u;

    uint32_t dim_ds      = c->dim_delay_ds[dim_i];
    uint32_t sleep_ds    = c->sleep_delay_ds[sleep_i];
    uint32_t tick_per_ds = (c->feature_flags & FEAT_MYLAB) ? 6u : 8u;

    uint32_t dim_frames;
    uint32_t dpd_frames;
    if (dim_i == 5u || dim_ds >= sleep_ds) {
        dim_frames = 0x7FFFu;
        dpd_frames = (sleep_ds * tick_per_ds) / adiv;
    } else {
        dim_frames = (dim_ds * tick_per_ds) / adiv;
        uint32_t tail_ds = sleep_ds - dim_ds;
        if (imode <= 1u) {
            dpd_frames = dim_frames + tail_ds;
        } else {
            dpd_frames = (sleep_ds * tick_per_ds) / adiv;
        }
    }

    *reg16(c->reg_idle_base + 0x10u) = (uint16_t)dim_frames;
    *reg16(c->reg_idle_base + 0x0Eu) = (uint16_t)dpd_frames;
    volatile EcoScratch *sc = eco_scratch(c);
    sc->sleep_limit = (uint16_t)dpd_frames;
    sc->motion_ticks = 0u;
    sc->motion_frame = 0u;
}

__attribute__((used))
void v2_idle_dim_hook(void) {
    const EcoConfig *c = eco_cfg();
    if (c->feature_flags & FEAT_STOCK_VISUALS) return;
    volatile EcoScratch *sc = eco_scratch(c);
    uint32_t is_mylab    = (c->feature_flags & FEAT_MYLAB) != 0u;
    uint32_t dim_mask    = is_mylab ? 0x20u : 0x10u;
    uint32_t bypass_mask = is_mylab ? 4u : 2u;

    uint8_t panel_idle = (*reg8(c->reg_idle_base + 7u) & dim_mask) ? 1u : 0u;
    uint32_t cfg     = v2_ensure_migrated();
    uint32_t floor_i = (cfg >> V2_FLOOR_SHIFT) & 3u;
    uint32_t imode   = (cfg >> V2_IDLE_SHIFT)  & 3u;

    uint32_t bypass_on = (*reg16(c->reg_idle_base + 8u) & bypass_mask) != 0u;
    uint32_t is_alert_snd = ((c->feature_flags & FEAT_MYLAB) == 0u)
        && ((c->qol_flags & QOL_F_ALERT_VOL) != 0u)
        && (*reg16(c->reg_snd_tempo_div + 2u) == 3u);
    uint32_t eff_gain  = is_alert_snd ? qol_alert_vol_gain(c) : (*reg32(c->reg_audio_gain));
    uint32_t snd_raw   = (*reg8(c->reg_adc_ready_flag + 4u) != 0u);
    uint32_t snd_on    = snd_raw && (eff_gain != 0u);

    const uint32_t app_active = eco_app_sync(c);
    const uint32_t dpd_req  = (*reg8(c->reg_idle_base + 6u) & 0x40u) != 0u;
    const uint32_t idle_cnt = *reg16(c->reg_idle_base + 0x0Au);
    const uint32_t dpd_lim  = *reg16(c->reg_idle_base + 0x0Eu);
    const uint32_t near_dpd = dpd_req || (dpd_lim && idle_cnt + 2u >= dpd_lim);

    if (!is_mylab) {
        const uint16_t scene = *reg16(c->reg_idle_base);
        if (scene != sc->prev_scene_id) {
            /* Let the new scene collect its own motion samples. */
            sc->prev_scene_id = scene;
            sc->anim_score = 0u;
        }
        if (snd_on) sc->sfx_hold_frames = 8u;
        else if (sc->sfx_hold_frames) --sc->sfx_hold_frames;

        /* Delay the panel transition only. Sleep counts paced frames using
         * the stock dim flag, so clearing it would change the sleep deadline. */
        const uint32_t dim_lim = *reg16(c->reg_idle_base + 0x10u);
        const uint32_t wave1 = c->feature_flags & FEAT_WAVE1_PRAM;
        sc->motion_frame = 0u;
        if (!panel_idle || idle_cnt < dim_lim) {
            if (!app_active && !wave1 && sc->motion_ticks && sc->sleep_limit)
                *reg16(c->reg_idle_base + 14u) = sc->sleep_limit;
            sc->motion_ticks = 0u;
        }
        uint32_t grace = 160u / get_active_fps_div(cfg);
        if (!app_active && panel_idle && !near_dpd && !bypass_on && idle_cnt >= dim_lim) {
            /* Keep accounting for the entire dim tail, including quiet
             * intervals. Motion may resume after the backlight has dimmed. */
            uint32_t moving = sc->anim_score >= 6u || sc->sfx_hold_frames;
            if (moving && !sc->prev_idle && idle_cnt - dim_lim < grace && sc->motion_ticks < 160u)
                panel_idle = 0u;
            if (!wave1 && sc->sleep_limit > dim_lim && imode <= 1u)
                sc->motion_frame = (uint16_t)idle_cnt;
        }
    }

    uint32_t want_ihrc = (panel_idle != 0u) && (imode == 0u) && !bypass_on && !snd_on && !near_dpd && (sc->adc_state == 0u);

    /* Restore 96 MHz PLL BEFORE waking LCD/BL or entering DPD / audio / bypass */
    if (!want_ihrc && eco_clk_set_ihrc(c, 0u) == 0u) return;

    if (panel_idle && floor_i < 3u && (*reg16(c->reg_bl_state) & 1u)) {
        uint32_t *tcfg = ((timer_cfg_fn)c->fn_timer_cfg_ptr)(2u);
        if (tcfg[8] > c->dim_floor_duty[floor_i]) {
            tcfg[8] = c->dim_floor_duty[floor_i];
            ((timer_apply_fn)c->fn_timer_apply)(2u);
        }
    }
    if (panel_idle != sc->prev_idle) {
        sc->prev_idle = panel_idle;
        if (panel_idle != 0u) {
            if (imode == 0u && sc->idmon_act == 0u) {
                /* A timed-out transfer may still arrive. Schedule IDMOFF on wake. */
                sc->idmon_act = 1u;
                if (!v2_send_lcd_cmd(0x39u)) return;
            }
        } else {
            if (sc->idmon_act != 0u) {
                if (v2_send_lcd_cmd(0x38u)) sc->idmon_act = 0u;
                else sc->prev_idle = 1u; /* Retry on the next awake hook. */
            }
            uint32_t level = *reg16(c->reg_bl_state) >> 1;
            if (c->feature_flags & FEAT_FINE_UI_ECO) {
                v2_bl_set(level & 0x0Fu);
            } else if (c->fn_stock_bl_set != 0u) {
                ((void (*)(uint32_t))c->fn_stock_bl_set)(level & 7u);
            }
        }
    }

    /* Enter 12 MHz IHRC AFTER dim-floor PWM and ST7735S IDMON 0x39 are applied */
    if (want_ihrc) {
        eco_clk_set_ihrc(c, 1u);
    }
}

/* ---- Stock-Matched RGB565 Drawing & Solid-Ink Font Primitives ---- */

static void fb_fill_rect(const EcoConfig *c, int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color) {
    uint16_t *fb = (uint16_t *)(uintptr_t)(*reg32(c->reg_fb_ptr));
    int32_t fb_h = (int32_t)c->fb_height;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > 128) w = 128 - x;
    if (y + h > fb_h) h = fb_h - y;
    if (w <= 0 || h <= 0) return;
    for (int32_t row = y; row < y + h; ++row) {
        uint16_t *dst = fb + (row << 7) + x;
        for (int32_t col = 0; col < w; ++col) {
            dst[col] = color;
        }
    }
}

static void fb_hline(const EcoConfig *c, int32_t x0, int32_t x1, int32_t y, uint16_t color) {
    if (y < 0 || y >= (int32_t)c->fb_height || x1 < x0) return;
    fb_fill_rect(c, x0, y, x1 - x0 + 1, 1, color);
}

static void fb_draw_stock_text(const EcoConfig *c, int32_t x, int32_t y, uint16_t color, uint32_t align, uint32_t bold, const char *s) {
    uint16_t *fb = (uint16_t *)(uintptr_t)(*reg32(c->reg_fb_ptr));
    const uint8_t *font = (const uint8_t *)(uintptr_t)c->rom_font_bitmaps;
    int32_t fb_h = (int32_t)c->fb_height;
    int32_t pitch = bold ? 8 : 7;
    int32_t len = 0;
    while (s[len] != '\0') len++;
    if (len == 0) return;

    int32_t total_w = len * pitch;
    int32_t cx = x;
    if (align == 1u)      cx = x - (total_w >> 1);
    else if (align == 2u) cx = x - total_w;

    for (int32_t i = 0; i < len; ++i) {
        uint8_t ch = (uint8_t)s[i];
        if (ch >= 0x20u && ch <= 0x7Eu) {
            const uint8_t *glyph = font + ((uint32_t)(ch - 0x20u) << 4);
            for (int32_t row = 0; row < 8; ++row) {
                int32_t py = y + row;
                if (py < 0 || py >= fb_h) continue;
                uint16_t bits = (uint16_t)glyph[row * 2] | ((uint16_t)glyph[row * 2 + 1] << 8);
                uint16_t *dst = fb + (py << 7);
                for (int32_t col = 0; col < 8; ++col) {
                    if (((bits >> (col * 2)) & 3u) == 1u) {
                        int32_t px = cx + col;
                        if (px >= 0 && px < 128) dst[px] = color;
                        if (bold && (px + 1) >= 0 && (px + 1) < 128) dst[px + 1] = color;
                    }
                }
            }
        }
        cx += pitch;
    }
}

static void fb_draw_stock_pill(const EcoConfig *c, int32_t y) {
    for (int32_t dy = 0; dy < 23; ++dy) {
        int32_t py = y + dy;
        int32_t ins = (int32_t)c->pill_inset[dy];
        int32_t x0 = ins;
        int32_t x1 = 127 - ins;
        if (dy == 0) {
            fb_hline(c, x0, x1, py, COL_PILL_RIM);
        } else if (dy == 21 || dy == 22) {
            fb_hline(c, x0, x1, py, COL_BANDAI_NAVY);
        } else {
            fb_hline(c, x0, x1, py, COL_WHITE);
            uint16_t rim = (dy >= 16) ? COL_BANDAI_NAVY : COL_PILL_RIM;
            int32_t prev_ins = (int32_t)c->pill_inset[dy - 1];
            int32_t next_ins = (int32_t)c->pill_inset[dy + 1];
            int32_t edge_w = (prev_ins > ins) ? (prev_ins - ins) : ((next_ins > ins) ? (next_ins - ins) : 1);
            if (edge_w < 1) edge_w = 1;
            fb_hline(c, x0, x0 + edge_w - 1, py, rim);
            fb_hline(c, x1 - edge_w + 1, x1, py, rim);
            if (dy == 20 && x0 + 1 <= x1 - 1) {
                fb_hline(c, x0 + 1, x1 - 1, py, COL_WHITE);
            }
        }
    }
}

static void fb_draw_stock_arrow(const EcoConfig *c, int32_t pill_y) {
    for (int32_t dy = 0; dy < 11; ++dy) {
        int32_t w = (int32_t)c->arrow_w[dy];
        int32_t py = pill_y + 5 + dy;
        fb_hline(c, 3, 3 + w - 1, py, COL_ARROW_PINK);
        if (w >= 4) {
            fb_hline(c, 4, 3 + w - 3, py, COL_ARROW_SHINE);
        }
    }
}

static char *append_u_compact(char *dst, uint32_t v) {
    if (v >= 10u) {
        *dst++ = (char)('0' + (v / 10u));
        *dst++ = (char)('0' + (v % 10u));
    } else {
        *dst++ = (char)('0' + v);
    }
    return dst;
}

/* ---- 16-Step Fine Brightness UI ---- */

__attribute__((used))
void v2_brightness_init_hook(void) {
    const EcoConfig *c = eco_cfg();
    uint32_t cfg = v2_ensure_migrated();
    uint32_t lv = (cfg >> V2_BL_SHIFT) & 0x0Fu;
    uint32_t *obj = (uint32_t *)(uintptr_t)(*reg32(c->ptr_contrast_obj));
    obj[0x30 / 4] = lv;
    obj[0x34 / 4] = 0u;
    set_sprite_frame((uint32_t *)(uintptr_t)obj[0x2C / 4], lv >> 2);
}

__attribute__((used))
void v2_brightness_update_hook(void) {
    const EcoConfig *c = eco_cfg();
    uint32_t *obj = (uint32_t *)(uintptr_t)(*reg32(c->ptr_contrast_obj));
    uint32_t lv = obj[0x30 / 4];
    btn_trig_fn btn_trig = (btn_trig_fn)c->fn_btn_trig;
    sfx_play_fn sfx_play = (sfx_play_fn)c->fn_sfx_play;

    if (btn_trig(1u) != 0u) {
        if (lv > 0u) lv -= 1u;
        obj[0x30 / 4] = lv;
        obj[0x34 / 4] = 0u;
        set_sprite_frame((uint32_t *)(uintptr_t)obj[0x2C / 4], lv >> 2);
        v2_bl_set(lv);
        sfx_play(0u, 100u);
        return;
    }
    if (btn_trig(2u) != 0u) {
        if (lv < 15u) lv += 1u;
        obj[0x30 / 4] = lv;
        obj[0x34 / 4] = 0u;
        set_sprite_frame((uint32_t *)(uintptr_t)obj[0x2C / 4], lv >> 2);
        v2_bl_set(lv);
        sfx_play(0u, 100u);
        return;
    }

    uint32_t t = obj[0x34 / 4];
    obj[0x34 / 4] = t + 1u;
    if (btn_trig(4u) != 0u || t >= 200u) {
        uint32_t cfg = v2_ensure_migrated();
        uint32_t leg = (lv >> 2) & 3u;
        if (c->reg_stock_cfg_byte != 0u) {
            cfg = (cfg & ~(0x0Fu << V2_BL_SHIFT))
                | ((lv & 0x0Fu) << V2_BL_SHIFT)
                | V2_MAGIC_BIT;
            volatile uint8_t *sb = reg8(c->reg_stock_cfg_byte);
            *sb = (uint8_t)((*sb & ~7u) | leg);
        } else {
            cfg = (cfg & ~((0x0Fu << V2_BL_SHIFT) | 7u))
                | ((lv & 0x0Fu) << V2_BL_SHIFT)
                | leg
                | V2_MAGIC_BIT;
        }
        *reg32(c->reg_save_cfg) = cfg;
        ((save_flash_fn)c->fn_save_flash)(1u);
        sfx_play(1u, 100u);
        ((state_set_fn)c->fn_state_set)(obj, 0x7FE0u);
    }
}

__attribute__((used))
uint32_t v2_brightness_draw_hook(void) {
    const EcoConfig *c = eco_cfg();
    uint32_t *obj = (uint32_t *)(uintptr_t)(*reg32(c->ptr_contrast_obj));
    ((scene_draw_fn)c->fn_scene_draw)((void *)(uintptr_t)obj[0x18 / 4]);

    uint32_t lv = obj[0x30 / 4] & 0x0Fu;
    int32_t fill_w = (int32_t)((lv + 1u) * 4u);
    fb_hline(c, 32, 95, 23, COL_BANDAI_NAVY);
    fb_hline(c, 32, 95, 34, COL_BANDAI_NAVY);
    fb_fill_rect(c, 31, 24, 1, 10, COL_BANDAI_NAVY);
    fb_fill_rect(c, 96, 24, 1, 10, COL_BANDAI_NAVY);
    fb_fill_rect(c, 32, 24, 64, 10, COL_BAR_GRAY);
    fb_fill_rect(c, 32, 24, fill_w, 10, COL_BL_BEVEL);
    if (fill_w > 2) {
        fb_fill_rect(c, 33, 26, fill_w - 2, 7, COL_BL_FILL);
    }
    return 0u;
}

/* ---- 11-Step Fine Volume UI ---- */

__attribute__((used))
void v2_sound_init_hook(void) {
    const EcoConfig *c = eco_cfg();
    uint32_t cfg = v2_ensure_migrated();
    uint32_t lv = (cfg >> V2_VOL_SHIFT) & 0x0Fu;
    if (lv > 10u) lv = 7u;
    uint32_t *obj = (uint32_t *)(uintptr_t)(*reg32(c->ptr_sound_obj));
    obj[0x30 / 4] = lv;
    obj[0x34 / 4] = 0u;
    set_sprite_frame((uint32_t *)(uintptr_t)obj[0x28 / 4], vol_to_legacy_bar(lv));
}

__attribute__((used))
void v2_sound_update_hook(void) {
    const EcoConfig *c = eco_cfg();
    uint32_t *obj = (uint32_t *)(uintptr_t)(*reg32(c->ptr_sound_obj));
    uint32_t lv = obj[0x30 / 4];
    btn_trig_fn btn_trig = (btn_trig_fn)c->fn_btn_trig;
    sfx_play_fn sfx_play = (sfx_play_fn)c->fn_sfx_play;

    if (btn_trig(1u) != 0u) {
        if (lv > 0u) lv -= 1u;
        obj[0x30 / 4] = lv;
        obj[0x34 / 4] = 0u;
        set_sprite_frame((uint32_t *)(uintptr_t)obj[0x28 / 4], vol_to_legacy_bar(lv));
        v2_audio_set(lv);
        sfx_play(0u, 100u);
        return;
    }
    if (btn_trig(2u) != 0u) {
        if (lv < 10u) lv += 1u;
        obj[0x30 / 4] = lv;
        obj[0x34 / 4] = 0u;
        set_sprite_frame((uint32_t *)(uintptr_t)obj[0x28 / 4], vol_to_legacy_bar(lv));
        v2_audio_set(lv);
        sfx_play(0u, 100u);
        return;
    }

    uint32_t t = obj[0x34 / 4];
    obj[0x34 / 4] = t + 1u;
    if (btn_trig(4u) != 0u || t >= 200u) {
        uint32_t cfg = v2_ensure_migrated();
        uint32_t leg = vol_to_legacy_bar(lv);
        if (c->reg_stock_cfg_byte != 0u) {
            cfg = (cfg & ~(0x0Fu << V2_VOL_SHIFT))
                | ((lv & 0x0Fu) << V2_VOL_SHIFT)
                | V2_MAGIC_BIT;
            volatile uint8_t *sb = reg8(c->reg_stock_cfg_byte);
            *sb = (uint8_t)((*sb & ~0x18u) | (leg << 3));
        } else {
            cfg = (cfg & ~((0x0Fu << V2_VOL_SHIFT) | 0x18u))
                | ((lv & 0x0Fu) << V2_VOL_SHIFT)
                | (leg << 3)
                | V2_MAGIC_BIT;
        }
        *reg32(c->reg_save_cfg) = cfg;
        ((save_flash_fn)c->fn_save_flash)(1u);
        sfx_play(1u, 100u);
        ((state_set_fn)c->fn_state_set)(obj, 0x7FE0u);
    }
}

__attribute__((used))
uint32_t v2_sound_draw_hook(void) {
    const EcoConfig *c = eco_cfg();
    uint32_t *obj = (uint32_t *)(uintptr_t)(*reg32(c->ptr_sound_obj));
    ((scene_draw_fn)c->fn_scene_draw)((void *)(uintptr_t)obj[0x18 / 4]);

    uint32_t lv = obj[0x30 / 4];
    if (lv > 10u) lv = 10u;
    if (lv == 0u) {
        return 0u;
    }

    int32_t fill_w = (int32_t)((lv * 64u + 5u) / 10u);
    if (fill_w > 64) fill_w = 64;
    fb_hline(c, 32, 95, 23, COL_BANDAI_NAVY);
    fb_hline(c, 32, 95, 34, COL_BANDAI_NAVY);
    fb_fill_rect(c, 31, 24, 1, 10, COL_BANDAI_NAVY);
    fb_fill_rect(c, 96, 24, 1, 10, COL_BANDAI_NAVY);
    fb_fill_rect(c, 32, 24, 64, 10, COL_BAR_GRAY);
    fb_fill_rect(c, 32, 24, fill_w, 10, COL_VOL_BEVEL);
    if (fill_w > 2) {
        fb_fill_rect(c, 33, 26, fill_w - 2, 7, COL_VOL_FILL);
    }
    return 0u;
}

/* ---- Quality-of-Life (QoL) Runtime & Catch-Up Hooks (Paradise Wave 1/2/3) ---- */

static inline volatile uint8_t *qol_flags_byte(const EcoConfig *c) {
    return reg8(c->reg_save_cfg - 3u);
}

static inline volatile uint8_t *qol_ext_byte(const EcoConfig *c) {
    return reg8(c->reg_save_cfg - 1u);
}

static void qol_ensure_init(const EcoConfig *c) {
    if ((c->feature_flags & FEAT_MYLAB) != 0u || c->qol_flags == 0u) {
        return;
    }
    volatile uint8_t *qb = qol_flags_byte(c);
    if ((*qb & QOL_B_INIT_MAGIC) == 0u) {
        uint32_t cfg = *reg32(c->reg_save_cfg);
        uint32_t def_sitter = (c->qol_flags & QOL_F_AUTO_SITTER) ? 1u : 0u;
        cfg = (cfg & ~(3u << V2_SITTER_SHIFT)) | (def_sitter << V2_SITTER_SHIFT);
        *reg32(c->reg_save_cfg) = cfg;
        *qb = (uint8_t)((*qb & 0x03u) | QOL_B_INIT_MAGIC);
    }
    volatile uint8_t *qx = qol_ext_byte(c);
    if ((*qx & QOL_EXT_MAGIC) == 0u) {
        *qx = (uint8_t)(QOL_EXT_MAGIC | (10u << QOL_ALERT_VOL_SHIFT) | (0u << QOL_WAKE_HRS_SHIFT));
    }
}

static uint32_t qol_wake_shift_hrs(const EcoConfig *c) {
    if ((c->qol_flags & QOL_F_WAKE_SHIFT) == 0u || (c->feature_flags & FEAT_MYLAB) != 0u) {
        return 0u;
    }
    qol_ensure_init(c);
    uint32_t h = ((uint32_t)*qol_ext_byte(c) >> QOL_WAKE_HRS_SHIFT) & 7u;
    return (h > 4u) ? 0u : h;
}

static uint32_t qol_alert_vol_idx(const EcoConfig *c) {
    if ((c->qol_flags & QOL_F_ALERT_VOL) == 0u || (c->feature_flags & FEAT_MYLAB) != 0u) {
        return 10u;
    }
    qol_ensure_init(c);
    uint32_t lv = ((uint32_t)*qol_ext_byte(c) >> QOL_ALERT_VOL_SHIFT) & 0x0Fu;
    return (lv > 10u) ? 10u : lv;
}

static uint32_t qol_alert_vol_gain(const EcoConfig *c) {
    return (uint32_t)c->fine_vol_lut[qol_alert_vol_idx(c)];
}

/* Pure read-only variant safe for 1 kHz SysTick ISR (never mutates SRAM) */
static uint32_t qol_alert_vol_gain_isr(const EcoConfig *c) {
    if ((c->qol_flags & QOL_F_ALERT_VOL) == 0u || (c->feature_flags & FEAT_MYLAB) != 0u) {
        return (uint32_t)c->fine_vol_lut[10];
    }
    uint8_t qx = *qol_ext_byte(c);
    if ((qx & QOL_EXT_MAGIC) == 0u) {
        return (uint32_t)c->fine_vol_lut[10];
    }
    uint32_t lv = ((uint32_t)qx >> QOL_ALERT_VOL_SHIFT) & 0x0Fu;
    if (lv > 10u) lv = 10u;
    return (uint32_t)c->fine_vol_lut[lv];
}

static uint32_t qol_is_wake_stage(const EcoConfig *c) {
    if (c->fn_get_chara_info == 0u) return 0u;
    uint8_t *ch = ((ptr_void_fn)c->fn_get_chara_info)();
    return ((((uint32_t)ch[0x18] & 0x1Fu) >> 2u) >= 3u) ? 1u : 0u;
}

static uint32_t qol_sitter_mode(const EcoConfig *c) {
    if ((c->qol_flags & QOL_F_AUTO_SITTER) == 0u || (c->feature_flags & FEAT_MYLAB) != 0u) {
        return 0u;
    }
    qol_ensure_init(c);
    uint32_t m = (*reg32(c->reg_save_cfg) >> V2_SITTER_SHIFT) & 3u;
    return (m > 2u) ? 1u : m;
}

static void qol_sync_rtc_last(const EcoConfig *c) {
    ((rtc_read_fn)c->fn_rtc_read)((void *)(uintptr_t)c->reg_rtc_now);
    const volatile uint16_t *rn = reg16(c->reg_rtc_now);
    volatile uint16_t *rl = reg16(c->reg_rtc_last);
    if ((c->qol_flags & QOL_F_DAY_PASS) != 0u &&
        ((rtc_to_epoch_fn)c->fn_rtc_to_epoch)((const void *)(uintptr_t)c->reg_rtc_now) / 86400u !=
        ((rtc_to_epoch_fn)c->fn_rtc_to_epoch)((const void *)(uintptr_t)c->reg_rtc_last) / 86400u) {
        *qol_flags_byte(c) &= (uint8_t)~QOL_B_PAID_TODAY;
    }
    for (uint32_t i = 0u; i < 6u; ++i) {
        rl[i] = rn[i];
    }
}

__attribute__((used))
uint32_t v2_qol_time_bucket_hook(const uint16_t *rtc) {
    const EcoConfig *c = eco_cfg();
    uint32_t h = (uint32_t)rtc[3];
    uint32_t sh = qol_wake_shift_hrs(c);
    h = (h + 24u - sh) % 24u;
    if (h < 6u)  return 4u;
    if (h < 10u) return 0u;
    if (h < 16u) return 1u;
    if (h < 19u) return 2u;
    if (h < 22u) return 3u;
    return 4u;
}

__attribute__((used))
uint32_t v2_qol_sitter_now_epoch_hook(const void *rtc) {
    const EcoConfig *c = eco_cfg();
    uint32_t ep = ((rtc_to_epoch_fn)c->fn_rtc_to_epoch)(rtc);
    uint32_t shift_s = qol_wake_shift_hrs(c) * 3600u;
    return (ep >= shift_s) ? (ep - shift_s) : 0u;
}

__attribute__((used))
uint32_t v2_qol_sitter_gp_check_hook(void) {
    const EcoConfig *c = eco_cfg();
    qol_ensure_init(c);
    if ((c->qol_flags & QOL_F_DAY_PASS) != 0u && (*qol_flags_byte(c) & QOL_B_PAID_TODAY) != 0u) {
        return 300u;
    }
    return ((u32_void_fn)c->fn_get_gp)();
}

__attribute__((used))
uint32_t v2_qol_sitter_spend_hook(uint32_t cost) {
    const EcoConfig *c = eco_cfg();
    qol_ensure_init(c);
    if ((c->qol_flags & QOL_F_DAY_PASS) != 0u) {
        volatile uint8_t *qb = qol_flags_byte(c);
        if ((*qb & QOL_B_PAID_TODAY) != 0u) {
            return 1u;
        }
        if ((int32_t)cost < 0) {
            ((i32_fn)c->fn_spend_gp)((int32_t)cost);
            *qb |= (uint8_t)QOL_B_PAID_TODAY;
            return 1u;
        }
        uint32_t ok = ((u32_u32_fn)c->fn_spend_gp)(cost);
        if (ok != 0u) {
            *qb |= (uint8_t)QOL_B_PAID_TODAY;
        }
        return ok;
    }
    return ((u32_u32_fn)c->fn_spend_gp)(cost);
}

__attribute__((used))
void v2_qol_alert_sfx_hook(uint32_t sfx_id, uint32_t vol) {
    const EcoConfig *c = eco_cfg();
    qol_ensure_init(c);
    if ((c->qol_flags & QOL_F_ALERT_VOL) != 0u && qol_alert_vol_gain(c) == 0u) {
        return;
    }
    ((sfx_play_fn)c->fn_sfx_play)(sfx_id, vol);
}

__attribute__((used))
void v2_qol_defer_wake_done_hook(uint32_t ev, uint32_t arg) {
    const EcoConfig *c = eco_cfg();
    qol_ensure_init(c);
    volatile EcoScratch *sc = eco_scratch(c);
    if (ev == 2u && qol_is_wake_stage(c) != 0u) {
        if ((c->qol_flags & QOL_F_WAKE_FIX) != 0u) {
            sc->cu_flags |= (uint8_t)CU_F_DEFER_WAKE;
            if ((c->qol_flags & QOL_F_AUTO_SITTER) != 0u) {
                sc->cu_flags |= (uint8_t)CU_F_ARM_AUTO;
            }
            return;
        }
        /* Wake Fix is OFF, Auto Sitter is ON: keep stock wake timing, arm Auto Sitter & record wake done */
        if ((c->qol_flags & QOL_F_AUTO_SITTER) != 0u) {
            sc->cu_flags |= (uint8_t)(CU_F_ARM_AUTO | CU_F_WAKE_DONE_NOW);
        }
    }
    ((ev_done_fn)c->fn_event_done)(ev, arg);
}

static void qol_try_auto_sitter(const EcoConfig *c) {
    uint32_t smode = qol_sitter_mode(c);
    volatile uint8_t *qb = qol_flags_byte(c);
    if (smode == 0u || (*qb & QOL_B_AUTO_TODAY) != 0u) {
        return;
    }
    uint8_t *ch = ((ptr_void_fn)c->fn_get_chara_info)();
    uint32_t stage = ((uint32_t)ch[0x18] & 0x1Fu) >> 2u;
    uint32_t sick = (uint32_t)ch[0x10];
    volatile uint8_t *st = reg8(c->reg_sitter_state);
    if (stage < 3u || sick != 0u || *st != 0u) {
        return;
    }
    uint32_t paid = ((c->qol_flags & QOL_F_DAY_PASS) != 0u) && ((*qb & QOL_B_PAID_TODAY) != 0u);
    uint32_t ok = (smode == 2u) || paid;
    if (!ok && ((u32_void_fn)c->fn_get_gp)() >= 300u) {
        if ((c->feature_flags & FEAT_WAVE1_PRAM) != 0u) {
            ((i32_fn)c->fn_spend_gp)(-300);
            ok = 1u;
            *qb |= (uint8_t)QOL_B_PAID_TODAY;
        } else {
            ok = ((u32_u32_fn)c->fn_spend_gp)(300u);
            if (ok != 0u) {
                *qb |= (uint8_t)QOL_B_PAID_TODAY;
            }
        }
    }
    if (ok != 0u) {
        *st = 1u;
        *qb |= (uint8_t)QOL_B_AUTO_TODAY;
    }
}

__attribute__((used))
void v2_qol_tick_hook(uint32_t ts_epoch, int32_t dt) {
    const EcoConfig *c = eco_cfg();
    qol_ensure_init(c);
    volatile EcoScratch *sc = eco_scratch(c);
    volatile uint8_t *qb = qol_flags_byte(c);
    uint32_t sh_s = qol_wake_shift_hrs(c) * 3600u;
    uint32_t sep = (ts_epoch >= sh_s) ? (ts_epoch - sh_s) : 0u;
    uint32_t tick_day = sep / 86400u;
    uint32_t tick_h = (sep % 86400u) / 3600u;
    uint32_t wake_stage = qol_is_wake_stage(c);

    uint16_t calendar_day = (uint16_t)(ts_epoch / 86400u);
    if ((sc->cu_flags & CU_F_ACTIVE) != 0u && calendar_day != sc->cu_cur_day) {
        sc->cu_cur_day = calendar_day;
        *qb &= (uint8_t)~QOL_B_PAID_TODAY;
    }

    /* The automatic booking schedule follows the shifted care day. */
    if ((sc->cu_flags & CU_F_ACTIVE) != 0u && tick_day != sc->cu_cur_sday) {
        sc->cu_cur_sday = tick_day;
        *qb &= (uint8_t)~QOL_B_AUTO_TODAY;
        if (wake_stage != 0u) {
            if ((c->qol_flags & QOL_F_WAKE_FIX) != 0u) {
                sc->cu_flags |= (uint8_t)CU_F_DEFER_WAKE;
            }
            if ((c->qol_flags & QOL_F_AUTO_SITTER) != 0u) {
                sc->cu_flags |= (uint8_t)CU_F_ARM_AUTO;
            }
        }
    }

    /* During shifted 06:00..09:59 with Wake Fix deferred, keep EM_REQ_WAKE pending (asleep, 0 drain) */
    if (wake_stage != 0u && (sc->cu_flags & CU_F_DEFER_WAKE) != 0u && tick_h >= 6u && tick_h < 10u) {
        if (c->fn_is_ev_pending != 0u && ((u32_u32_fn)c->fn_is_ev_pending)(2u) == 0u) {
            ((void (*)(uint32_t))c->fn_event_clear)(2u);
            ((void (*)(uint32_t))c->fn_event_req)(2u);
        }
    }

    /* Shifted 10:00..21:59: complete deferred wake & trigger Auto Sitter (10:00..18:59) */
    if (tick_h >= 10u && tick_h < 22u) {
        if ((sc->cu_flags & CU_F_DEFER_WAKE) != 0u) {
            if (wake_stage != 0u) {
                ((ev_done_fn)c->fn_event_done)(2u, 0u);
                sc->cu_flags |= (uint8_t)CU_F_WAKE_DONE_NOW;
            }
            sc->cu_flags &= (uint8_t)~CU_F_DEFER_WAKE;
        }
        if ((sc->cu_flags & CU_F_ARM_AUTO) != 0u) {
            sc->cu_flags &= (uint8_t)~CU_F_ARM_AUTO;
            if (tick_h < 19u) {
                qol_try_auto_sitter(c);
            }
        }
    }

    if (tick_h >= 19u && tick_h < 22u && *reg8(c->reg_sitter_state) == 1u) {
        *reg8(c->reg_sitter_state) = 0u;
        if ((c->qol_flags & QOL_F_NO_PENALTY) == 0u) {
            ((i32_fn)c->fn_add_happy)(-5);
        }
    }
    ((care_tick_fn)c->fn_care_tick)(ts_epoch, dt);
}

__attribute__((used))
void v2_qol_rollover_hook(void) {
    const EcoConfig *c = eco_cfg();
    volatile EcoScratch *sc = eco_scratch(c);
    /*
     * Catch-up resets the pass on the calendar boundary and automatic booking
     * on the shifted care boundary. Keep flags set by the new day's ticks.
     */
    if ((sc->cu_flags & CU_F_ACTIVE) == 0u) {
        *qol_flags_byte(c) &= (uint8_t)~(QOL_B_PAID_TODAY | QOL_B_AUTO_TODAY);
    }
    ((void_fn)c->fn_daily_rollover)();
}

__attribute__((used))
void v2_qol_catchup_entry_hook(void) {
    const EcoConfig *c = eco_cfg();
    qol_ensure_init(c);
    volatile EcoScratch *sc = eco_scratch(c);
    volatile uint8_t *qb = qol_flags_byte(c);
    sc->cu_flags = 0u;

    uint8_t save0 = *reg8(c->reg_save_cfg - 4u);
    uint8_t rtc_flags = *reg8(c->reg_rtc_now - 4u);
    if ((save0 & 1u) == 0u || (save0 & 0x80u) != 0u || (rtc_flags & 0x40u) != 0u) {
        ((void_fn)c->fn_catchup_orig)();
        return;
    }

    if ((c->qol_flags & QOL_F_TRAVEL_FREEZE) != 0u && (*qb & QOL_B_TRAVEL_FREEZE) != 0u) {
        qol_sync_rtc_last(c);
        return;
    }

    ((rtc_read_fn)c->fn_rtc_read)((void *)(uintptr_t)c->reg_rtc_now);
    uint32_t ep_now = ((rtc_to_epoch_fn)c->fn_rtc_to_epoch)((const void *)(uintptr_t)c->reg_rtc_now);
    uint32_t ep_last = ((rtc_to_epoch_fn)c->fn_rtc_to_epoch)((const void *)(uintptr_t)c->reg_rtc_last);
    uint32_t sh = qol_wake_shift_hrs(c);
    uint32_t sh_s = sh * 3600u;
    uint32_t sep_now = (ep_now >= sh_s) ? (ep_now - sh_s) : 0u;
    uint32_t sep_last = (ep_last >= sh_s) ? (ep_last - sh_s) : 0u;
    uint32_t s_last_day = sep_last / 86400u;
    uint32_t s_now_day = sep_now / 86400u;
    uint32_t s_last_h = (sep_last % 86400u) / 3600u;
    uint32_t s_now_h = (sep_now % 86400u) / 3600u;
    uint16_t cal_last_day = *reg16(c->reg_rtc_last + 4u);
    uint16_t cal_now_day = *reg16(c->reg_rtc_now + 4u);
    uint32_t crossed_cal_day = (cal_last_day != cal_now_day) ? 1u : 0u;
    uint32_t wake_stage = qol_is_wake_stage(c);

    /* Snapshot EM_REQ_WAKE state BEFORE Bandai's fn_catchup_orig mutates it */
    uint32_t was_req = (c->fn_is_ev_requested != 0u) ? ((u32_u32_fn)c->fn_is_ev_requested)(2u) : 0u;
    uint32_t was_pend = (c->fn_is_ev_pending != 0u) ? ((u32_u32_fn)c->fn_is_ev_pending)(2u) : 0u;
    uint32_t already_woken_same_day = (s_now_day == s_last_day) && (was_req != 0u) && (was_pend == 0u);

    sc->cu_cur_sday = s_last_day;
    sc->cu_cur_day = (uint16_t)(ep_last / 86400u);
    sc->cu_flags = CU_F_ACTIVE;

    if (ep_now < ep_last) {
        if (s_now_day != s_last_day) {
            *qb &= (uint8_t)~QOL_B_AUTO_TODAY;
            sc->cu_cur_sday = s_now_day;
        }
    } else if (ep_now > ep_last) {
        if (s_now_day != s_last_day) {
            /*
             * Crossed a shifted day boundary. Keep sc->cu_cur_sday = s_last_day so the tick loop
             * cleanly detects shifted 00:00 when ticking across midnight (post-catchup handles zero-tick jumps).
             */
            if (wake_stage != 0u) {
                if (sh > 0u && s_now_h >= 6u && s_now_h < 22u && (c->qol_flags & (QOL_F_WAKE_FIX | QOL_F_AUTO_SITTER)) == 0u) {
                    /* Sleep-In Shift without Wake Fix / Auto Sitter: ensure shifted Day 2 gets a fresh EM_REQ_WAKE */
                    ((void (*)(uint32_t))c->fn_event_clear)(2u);
                } else if (s_last_h >= 22u) {
                    if (s_now_h >= 6u && s_now_h < 22u) {
                        if ((c->qol_flags & (QOL_F_WAKE_FIX | QOL_F_AUTO_SITTER)) != 0u) {
                            ((void (*)(uint32_t))c->fn_event_clear)(2u);
                            ((void (*)(uint32_t))c->fn_event_req)(2u);
                        }
                        if ((c->qol_flags & QOL_F_WAKE_FIX) != 0u) {
                            sc->cu_flags |= (uint8_t)CU_F_DEFER_WAKE;
                        }
                        if ((c->qol_flags & QOL_F_AUTO_SITTER) != 0u) {
                            sc->cu_flags |= (uint8_t)CU_F_ARM_AUTO;
                        }
                    } else if (s_now_h >= 22u) {
                        if ((c->qol_flags & QOL_F_WAKE_FIX) != 0u) {
                            sc->cu_flags |= (uint8_t)CU_F_DEFER_WAKE;
                        }
                        if ((c->qol_flags & QOL_F_AUTO_SITTER) != 0u) {
                            sc->cu_flags |= (uint8_t)CU_F_ARM_AUTO;
                        }
                    }
                }
            }
        } else if (wake_stage != 0u && !already_woken_same_day && s_last_h < 10u && s_now_h >= 10u && s_now_h < 22u) {
            /* Same day, stage >= 3, Tama was NOT manually woken before 10:00, and clock crossed 10:00 */
            if (was_req == 0u && (c->qol_flags & (QOL_F_WAKE_FIX | QOL_F_AUTO_SITTER)) != 0u) {
                ((void (*)(uint32_t))c->fn_event_req)(2u);
            }
            if ((c->qol_flags & QOL_F_WAKE_FIX) != 0u) {
                sc->cu_flags |= (uint8_t)CU_F_DEFER_WAKE;
            }
            if ((c->qol_flags & QOL_F_AUTO_SITTER) != 0u) {
                sc->cu_flags |= (uint8_t)CU_F_ARM_AUTO;
            }
        }
    }

    ((void_fn)c->fn_catchup_orig)();

    /* Post-catchup reconciliation */
    if (sc->cu_cur_day != ep_now / 86400u) {
        *qb &= (uint8_t)~QOL_B_PAID_TODAY;
    }
    if (ep_now > ep_last) {
        if (sc->cu_cur_sday != s_now_day) {
            *qb &= (uint8_t)~QOL_B_AUTO_TODAY;
            sc->cu_cur_sday = s_now_day;
        }
        uint32_t wake_stage_post = qol_is_wake_stage(c);
        if (s_now_h >= 10u && s_now_h < 22u) {
            if ((sc->cu_flags & CU_F_DEFER_WAKE) != 0u) {
                sc->cu_flags &= (uint8_t)~CU_F_DEFER_WAKE;
                if (wake_stage_post != 0u) {
                    ((ev_done_fn)c->fn_event_done)(2u, 0u);
                    sc->cu_flags |= (uint8_t)CU_F_WAKE_DONE_NOW;
                }
            }
            if ((sc->cu_flags & CU_F_ARM_AUTO) != 0u) {
                sc->cu_flags &= (uint8_t)~CU_F_ARM_AUTO;
                if (s_now_h < 19u) {
                    qol_try_auto_sitter(c);
                }
            }
        }
        /* Restore EM_REQ_WAKE state if Bandai's end-of-catchup fn_daily_rollover just cleared it */
        if (crossed_cal_day != 0u && wake_stage_post != 0u && c->fn_is_ev_requested != 0u && ((u32_u32_fn)c->fn_is_ev_requested)(2u) == 0u) {
            if (((sc->cu_flags & CU_F_WAKE_DONE_NOW) != 0u || already_woken_same_day != 0u)
                && s_now_h >= 10u && s_now_h < 22u) {
                ((void (*)(uint32_t))c->fn_event_req)(2u);
                ((ev_done_fn)c->fn_event_done)(2u, 0u);
            } else if (s_now_h >= 6u && s_now_h < 10u) {
                ((void (*)(uint32_t))c->fn_event_req)(2u);
            }
        }
    }

    sc->cu_flags = 0u;
}

static uint32_t qol_build_menu_rows(const EcoConfig *c, uint8_t *out) {
    uint32_t n = 0u;
    if ((c->feature_flags & FEAT_WAVE1_PRAM) != 0u) {
        out[n++] = 2u; /* FLOOR */
        out[n++] = 3u; /* IDLE */
    } else {
        for (uint8_t i = 0u; i < 5u; ++i) out[n++] = i;
    }
    if ((c->feature_flags & FEAT_MYLAB) == 0u) {
        if (c->qol_flags & QOL_F_AUTO_SITTER)   out[n++] = 5u;  /* SITTER */
        if (c->qol_flags & QOL_F_WAKE_SHIFT)    out[n++] = 6u;  /* WAKE */
        if (c->qol_flags & QOL_F_ALERT_VOL)     out[n++] = 7u;  /* ALERT */
        if (c->qol_flags & QOL_F_TRAVEL_FREEZE) out[n++] = 8u;  /* FREEZE */
        if (c->qol_flags & QOL_F_TELEMETRY_HUD) {
            out[n++] = 9u;  /* BATT */
            out[n++] = 10u; /* MISS */
            out[n++] = 11u; /* FUEL */
        }
    }
    return n;
}

static uint32_t qol_build_program_rows(const EcoConfig *c, uint8_t out[16]) {
    uint32_t n = 0u;
    if ((c->feature_flags & FEAT_MYLAB) == 0u) {
        if (c->apps_flags & APP_F_TOTP_VAULT) out[n++] = 0u;  /* 2FA VAULT */
        if (c->apps_flags & APP_F_PICO8)      out[n++] = 1u;  /* PICO-8 */
        if (c->apps_flags & APP_F_MINER)      out[n++] = 2u;  /* TAMAMINE */
        if (c->apps_flags & APP_F_FOCUS)      out[n++] = 3u;  /* PARAFOCUS */
        if (c->apps_flags & APP_F_BATTLAB)    out[n++] = 4u;  /* BATTLAB */
        if (c->apps_flags & APP_F_CHIRP)      out[n++] = 5u;  /* PARACHIRP */
        if (c->apps_flags & APP_F_THERMO)     out[n++] = 6u;  /* THERMODRIFT */
        if (c->apps_flags & APP_F_ANKI)       out[n++] = 7u;  /* TAMANKI */
        if (c->apps_flags & APP_F_SCREEN)     out[n++] = 8u;  /* PARASCREEN */
        if (c->apps_flags & APP_F_DOCKS)      out[n++] = 9u;  /* PARADOCKS */
        if (c->apps_flags & APP_F_ARCADE)     out[n++] = 10u; /* PARACADE */
        if (c->apps_flags & APP_F_MEDIA)      out[n++] = 11u; /* PARAMEDIA */
        if (c->apps_flags & APP_F_KNOB)       out[n++] = 12u; /* PARAKNOB */
        if (c->apps_flags & APP_F_BEAT)       out[n++] = 13u; /* TAMABEAT */
        if (c->apps_flags & APP_F_MORSE)      out[n++] = 14u; /* PARAMORSE */
    }
    return n;
}

static void qol_fmt_batt(const EcoConfig *c, uint32_t show_volts, char *dst) {
    uint32_t v = ((u32_void_fn)c->fn_batt_get)();
    if (show_volts != 0u) {
        uint32_t whole = v >> 16u;
        uint32_t frac = ((v * 100u) >> 16u) % 100u;
        if (whole > 9u) whole = 9u;
        *dst++ = (char)('0' + whole);
        *dst++ = '.';
        *dst++ = (char)('0' + (frac / 10u));
        *dst++ = (char)('0' + (frac % 10u));
        *dst++ = 'V';
        *dst = '\0';
        return;
    }
    uint32_t pct = eco_battery_percent(v);
    if (pct >= 100u) {
        *dst++ = '1'; *dst++ = '0'; *dst++ = '0';
    } else {
        dst = append_u_compact(dst, pct);
    }
    *dst++ = '%';
    *dst = '\0';
}

static uint16_t oem_ascii_to_glyph(char ch) {
    if (ch == ' ')                     return 0x0131u;
    if (ch >= '0' && ch <= '9')        return (uint16_t)(0x0132u + (uint32_t)(ch - '0'));
    if (ch == '+')                     return 0x013Cu;
    if (ch == '-')                     return 0x013Du;
    if (ch >= 'A' && ch <= 'Z')        return (uint16_t)(0x013Eu + (uint32_t)(ch - 'A'));
    if (ch >= 'a' && ch <= 'z')        return (uint16_t)(0x0158u + (uint32_t)(ch - 'a'));
    if (ch == '%')                     return 0x0176u;
    if (ch == '.')                     return 0x017Du;
    if (ch == '/')                     return 0x017Eu;
    if (ch == ':')                     return 0x017Fu;
    return 0x0131u;
}

static uint32_t qol_mutate_row(const EcoConfig *c, uint8_t rid) {
    uint32_t cfg = v2_ensure_migrated();
    volatile EcoScratch *sc = eco_scratch(c);
    uint32_t wave1 = c->feature_flags & FEAT_WAVE1_PRAM;
    if (rid == 0u) {
        uint32_t v = ((cfg >> V2_DIM_SHIFT) & 7u) + 1u;
        if (v >= 6u) v = 0u;
        cfg = (cfg & ~(7u << V2_DIM_SHIFT)) | (v << V2_DIM_SHIFT);
    } else if (rid == 1u) {
        uint32_t v = ((cfg >> V2_SLEEP_SHIFT) & 7u) + 1u;
        if (v >= 6u) v = 0u;
        cfg = (cfg & ~(7u << V2_SLEEP_SHIFT)) | (v << V2_SLEEP_SHIFT);
    } else if (rid == 2u) {
        uint32_t v = ((cfg >> V2_FLOOR_SHIFT) & 3u) + 1u;
        if (v >= 4u) v = 0u;
        cfg = (cfg & ~(3u << V2_FLOOR_SHIFT)) | (v << V2_FLOOR_SHIFT);
    } else if (rid == 3u) {
        uint32_t v = ((cfg >> V2_IDLE_SHIFT) & 3u) + 1u;
        if (wave1 && v == 1u) v = 2u;
        if (v >= 3u) v = 0u;
        cfg = (cfg & ~(3u << V2_IDLE_SHIFT)) | (v << V2_IDLE_SHIFT);
    } else if (rid == 4u) {
        uint32_t v = ((cfg >> V2_FPS_SHIFT) & 3u) + 1u;
        if (v >= 3u) v = 0u;
        cfg = (cfg & ~(3u << V2_FPS_SHIFT)) | (v << V2_FPS_SHIFT);
    } else if (rid == 5u) {
        qol_ensure_init(c);
        uint32_t v = ((cfg >> V2_SITTER_SHIFT) & 3u) + 1u;
        if (v >= 3u) v = 0u;
        cfg = (cfg & ~(3u << V2_SITTER_SHIFT)) | (v << V2_SITTER_SHIFT);
    } else if (rid == 6u) {
        qol_ensure_init(c);
        volatile uint8_t *qx = qol_ext_byte(c);
        uint32_t v = (((uint32_t)*qx >> QOL_WAKE_HRS_SHIFT) & 7u) + 1u;
        if (v >= 5u) v = 0u;
        *qx = (uint8_t)((*qx & ~(7u << QOL_WAKE_HRS_SHIFT)) | (v << QOL_WAKE_HRS_SHIFT) | QOL_EXT_MAGIC);
    } else if (rid == 7u) {
        qol_ensure_init(c);
        volatile uint8_t *qx = qol_ext_byte(c);
        uint32_t v = (((uint32_t)*qx >> QOL_ALERT_VOL_SHIFT) & 0x0Fu) + 1u;
        if (v > 10u) v = 0u;
        *qx = (uint8_t)((*qx & ~(0x0Fu << QOL_ALERT_VOL_SHIFT)) | (v << QOL_ALERT_VOL_SHIFT) | QOL_EXT_MAGIC);
        if (v == 0u) {
            if (*reg8(c->reg_adc_ready_flag + 2u) != 0u && *reg16(c->reg_snd_tempo_div + 2u) == 3u) {
                ((timer_stop_fn)c->fn_timer_stop)(7u, 0u);
                *reg8(c->reg_adc_ready_flag + 4u) = 0u;
            }
        } else {
            ((sfx_play_fn)c->fn_sfx_play)(3u, 100u);
        }
        *reg32(c->reg_save_cfg) = cfg | V2_MAGIC_BIT;
        v2_apply_idle_timeouts();
        return 2u;
    } else if (rid == 8u) {
        qol_ensure_init(c);
        volatile uint8_t *qb = qol_flags_byte(c);
        *qb ^= (uint8_t)QOL_B_TRAVEL_FREEZE;
        if ((*qb & QOL_B_TRAVEL_FREEZE) == 0u && c->fn_rtc_read != 0u) {
            qol_sync_rtc_last(c);
        }
    } else if (rid == 9u) {
        sc->pwr_row ^= 0x80u;
    } else {
        return 0u;
    }
    *reg32(c->reg_save_cfg) = cfg | V2_MAGIC_BIT;
    v2_apply_idle_timeouts();
    return 1u;
}

/* Dynamic Sitter 0 GP string rewrite (str_id == 220 across all 9 languages) */
__attribute__((noinline))
static const uint16_t *qol_maybe_rewrite_sitter_str(const EcoConfig *c, const uint16_t *orig) {
    if (orig == 0) return orig;
    qol_ensure_init(c);
    uint32_t free_now = ((c->qol_flags & QOL_F_DAY_PASS) != 0u)
        && ((*qol_flags_byte(c) & QOL_B_PAID_TODAY) != 0u);
    if (!free_now) return orig;
    volatile EcoScratch *sc = eco_scratch(c);
    if (sc->sitter_str_buf == 0u && c->fn_malloc != 0u) {
        sc->sitter_str_buf = (uint32_t)(uintptr_t)((malloc_fn)c->fn_malloc)(160u, 0u);
    }
    if (sc->sitter_str_buf == 0u) return orig;
    uint16_t *dst = (uint16_t *)(uintptr_t)sc->sitter_str_buf;
    uint32_t si = 0u, di = 0u;
    while (orig[si] != 0u && di < 78u) {
        /* Rewrite Bandai glyph sequence "300" (0x0135, 0x0132, 0x0132) -> "0" (0x0132) */
        if (orig[si] == 0x0135u && orig[si + 1u] == 0x0132u && orig[si + 2u] == 0x0132u) {
            dst[di++] = 0x0132u;
            si += 3u;
        } else {
            dst[di++] = orig[si++];
        }
    }
    if (orig[si] != 0u) return orig;
    dst[di] = 0u;
    return dst;
}

/* Global hook inside fn_str_lookup (called with str_id, lang) */
__attribute__((used))
const uint16_t *v2_str_lookup_lang_hook(uint32_t str_id, uint32_t lang) {
    const EcoConfig *c = eco_cfg();
    if (str_id == 0x80FFu) {
        /* Render "PROGRAMS" in Bandai OEM menu glyphs */
        volatile EcoScratch *sc = eco_scratch(c);
        if (sc->sitter_str_buf == 0u && c->fn_malloc != 0u) {
            sc->sitter_str_buf = (uint32_t)(uintptr_t)((malloc_fn)c->fn_malloc)(160u, 0u);
        }
        if (sc->sitter_str_buf != 0u) {
            uint16_t *dst = (uint16_t *)(uintptr_t)sc->sitter_str_buf;
            uint32_t k = 0u;
            while (k < 12u && c->str_prog_title[k] != '\0') {
                dst[k] = oem_ascii_to_glyph(c->str_prog_title[k]);
                k++;
            }
            dst[k] = 0u;
            return dst;
        }
        str_id = 49u; /* Never send a synthetic ID to the stock table. */
    }
    const uint16_t *res = ((str_lookup_lang_fn)c->fn_str_lookup_lang)(str_id, lang);
    if (str_id == 220u && (c->feature_flags & FEAT_MYLAB) == 0u) {
        return qol_maybe_rewrite_sitter_str(c, res);
    }
    return res;
}

__attribute__((used))
const uint16_t *v2_oem_menu_str_hook(uint32_t str_id) {
    const EcoConfig *c = eco_cfg();
    if ((str_id & 0x8000u) == 0u) {
        return ((str_lookup_fn)c->fn_str_lookup)(str_id);
    }
    if (str_id == 0x80FFu) {
        return v2_str_lookup_lang_hook(str_id, 0u);
    }
    volatile EcoScratch *sc = eco_scratch(c);
    if (sc->oem_str_buf == 0u) {
        return ((str_lookup_fn)c->fn_str_lookup)(49u);
    }
    /* PROGRAMS submenu items encoded as 0x8100 | (slot << 4) | prog_id */
    if ((str_id & 0xFF00u) == 0x8100u) {
        static const char prog_lbls[15][10] = {
            "2FA", "PICO-8", "TAMAMINE", "PARAFOCUS", "BATTLAB", "PARACHIRP",
            "THERMODRF", "TAMANKI", "PARASCRN", "PARADOCKS", "PARACADE", "PARAMEDIA",
            "PARAKNOB", "TAMABEAT", "PARAMORSE"
        };
        uint32_t slot = (str_id >> 4) & 0x0Fu;
        if (slot >= 16u) slot = 0u;
        uint32_t pid = str_id & 0x0Fu;
        const char *plbl = (pid < 15u) ? prog_lbls[pid] : "APP";
        uint16_t *dst = ((uint16_t *)(uintptr_t)sc->oem_str_buf) + (slot * 16u);
        uint32_t k = 0u;
        while (plbl[k] != '\0' && k < 14u) {
            dst[k] = oem_ascii_to_glyph(plbl[k]);
            k++;
        }
        dst[k] = 0x0000u;
        return dst;
    }
    uint32_t slot = (str_id >> 4) & 0x0Fu;
    if (slot >= 14u) slot = 0u;
    uint32_t rid = str_id & 0x0Fu;

    uint32_t cfg = v2_ensure_migrated();
    qol_ensure_init(c);
    uint32_t dim_i   = (cfg >> V2_DIM_SHIFT)    & 7u; if (dim_i > 5u) dim_i = 1u;
    uint32_t sleep_i = (cfg >> V2_SLEEP_SHIFT)  & 7u; if (sleep_i > 5u) sleep_i = 1u;
    uint32_t floor_i = (cfg >> V2_FLOOR_SHIFT)  & 3u;
    uint32_t imode   = (cfg >> V2_IDLE_SHIFT)   & 3u; if (imode > 2u) imode = 0u;
    uint32_t fps_i   = (cfg >> V2_FPS_SHIFT)    & 3u; if (fps_i > 2u) fps_i = 0u;
    uint32_t sit_i   = (cfg >> V2_SITTER_SHIFT) & 3u; if (sit_i > 2u) sit_i = 1u;
    uint32_t wake_i  = qol_wake_shift_hrs(c);
    uint32_t alert_i = qol_alert_vol_idx(c);
    if ((c->feature_flags & FEAT_WAVE1_PRAM) != 0u && imode == 1u) {
        imode = 2u;
    }
    uint8_t qf = *qol_flags_byte(c);
    uint8_t batt_mode = sc->pwr_row & 0x80u;

    const char *lbl = 0;
    const char *val = 0;
    char val_buf[8];
    if (rid < 5u) {
        lbl = c->str_pwr_lbl[rid];
        const char *const pwr_vals[5] = {
            c->str_dim_val[dim_i],
            c->str_sleep_val[sleep_i],
            c->str_floor_val[floor_i],
            c->str_idle_val[imode],
            c->str_fps_val[fps_i],
        };
        val = pwr_vals[rid];
        if (rid == 0u && dim_i != 5u && c->dim_delay_ds[dim_i] >= c->sleep_delay_ds[sleep_i])
            lbl = "SKIP";
    } else if (rid <= 11u) {
        lbl = c->str_qol_lbl[rid - 5u];
        if (rid == 5u)      val = c->str_sitter_val[sit_i];
        else if (rid == 6u) val = c->str_wake_val[wake_i];
        else if (rid == 7u) val = c->str_alert_val[alert_i];
        else if (rid == 8u) val = c->str_onoff_val[(qf & QOL_B_TRAVEL_FREEZE) ? 1u : 0u];
        else if (rid == 9u) {
            qol_fmt_batt(c, batt_mode, val_buf);
            val = val_buf;
        } else if (rid == 10u) {
            uint32_t miss = (uint32_t)(*reg8(c->reg_care_miss));
            if (miss > 99u) miss = 99u;
            char *mp = append_u_compact(val_buf, miss);
            *mp = '\0';
            val = val_buf;
        } else {
            uint32_t fuel = (uint32_t)(*reg8(c->reg_bio_fuel));
            if (fuel > 60u) fuel = 60u;
            char *fp = append_u_compact(val_buf, fuel);
            *fp++ = '/'; *fp++ = '6'; *fp++ = '0'; *fp = '\0';
            val = val_buf;
        }
    } else if (rid == 12u || rid == 13u) {
        lbl = c->str_app_lbl[rid - 12u];
        val = c->str_app_val;
    }

    uint16_t *dst = ((uint16_t *)(uintptr_t)sc->oem_str_buf) + (slot * 16u);
    uint32_t k = 0u;
    if (lbl != 0) {
        while (lbl[k] != '\0' && k < 14u) {
            dst[k] = oem_ascii_to_glyph(lbl[k]);
            k++;
        }
    }
    if (k < 15u) {
        dst[k++] = 0x0131u; /* ' ' */
    }
    if (val != 0) {
        uint32_t v = 0u;
        while (val[v] != '\0' && k < 15u) {
            dst[k++] = oem_ascii_to_glyph(val[v++]);
        }
    }
    dst[k] = 0x0000u;
    return dst;
}

/* ---- Native 4th "ECO" Item + Native Bandai OEM POWER SETTINGS UI ---- */

static void menu_open_failed(const EcoConfig *c, uint32_t *obj, uint16_t row) {
    volatile EcoScratch *sc = eco_scratch(c);
    if (sc->oem_str_buf) {
        ((free_fn)c->fn_free)((void *)(uintptr_t)sc->oem_str_buf);
        sc->oem_str_buf = 0u;
    }
    obj[0x24 / 4] = 0u;
    *(volatile int16_t *)((uintptr_t)obj + 0x28u) = row;
    ((state_set_fn)c->fn_state_set)(obj, 0x3E8u);
    ((substate_set_fn)c->fn_substate_set)(obj, 0);
}

__attribute__((used))
uint32_t v2_settings_select_hook(void) {
    const EcoConfig *c = eco_cfg();
    uint32_t *obj = (uint32_t *)(uintptr_t)(*reg32(c->ptr_settings_obj));
    uint32_t is_mylab = (c->feature_flags & FEAT_MYLAB) != 0u;
    if (!obj) return 0u;
    int16_t cur = *(volatile int16_t *)((uintptr_t)obj + (is_mylab ? 0x24u : 0x28u));
    int16_t eco_idx = is_mylab ? 4 : 3;
    if (cur == eco_idx) {
        v2_ensure_migrated();
        qol_ensure_init(c);
        eco_scratch(c)->pwr_row = 0u;
        if (is_mylab || c->fn_menu_create == 0u) {
            void *spr_mgr = (void *)(uintptr_t)obj[0x18 / 4];
            ((spr_clear_fn)c->fn_spr_clear_all)(spr_mgr);
            ((spr_spawn_fn)c->fn_spr_spawn)(spr_mgr, 0, c->bg_obj_id, 0u, 0);
            ((sfx_play_fn)c->fn_sfx_play)(0u, 100u);
        }
        ((state_set_fn)c->fn_state_set)(obj, 0xBB8u);
        ((substate_set_fn)c->fn_substate_set)(obj, 0);
        return 1u;
    }
    if (!is_mylab && cur == 4 && (c->apps_flags & APP_F_PROGRAMS_MASK) != 0u) {
        v2_ensure_migrated();
        qol_ensure_init(c);
        ((state_set_fn)c->fn_state_set)(obj, 0xBD0u);
        ((substate_set_fn)c->fn_substate_set)(obj, 0);
        return 1u;
    }
    if (is_mylab) {
        if (cur >= 0 && cur < 4) {
            uint16_t sid = (uint16_t)c->settings_menu_table_mylab[(uint32_t)cur * 2u + 1u];
            ((set_next_scene_fn)c->fn_set_next_scene)(sid);
        }
        return 0u;
    }
    uint16_t *item = ((menu_get_item_fn)c->fn_menu_get_item)((void *)(uintptr_t)obj[0x24 / 4]);
    ((set_next_scene_fn)c->fn_set_next_scene)(item[2]);
    ((state_set_fn)c->fn_state_set)(obj, 0x7FE0u);
    return 0u;
}

/* ---- Modular Subsystems (Deflate + 2FA + PICO-8 + Programs Suite) ---- */
/* Neon allocator calls the stock fatal handler on exhaustion. Validate its
 * forward gap list and reserve the header before calling it. The instruction
 * signature binds this layout to the allocator used by this revision. */
static void *eco_app_malloc(const EcoConfig *c, uint32_t size) {
    if (!c->fn_malloc || !c->fn_free) return 0;
    const uint32_t va = c->fn_malloc & ~1u;
    if (*reg32(va + 0x74u) != 0x40A8F245u || *reg32(va + 0x78u) != 0x0000F6C1u ||
        *reg32(va + 0x7Cu) != 0x90016880u) return 0;
    uint32_t mask;
    __asm volatile("mrs %0, primask\ncpsid i" : "=r"(mask) :: "memory");
    uint32_t node = *reg32(0x180054B0u);
    void *ptr = 0;
    const uint32_t requested = ((size + 3u) & ~3u) + 12u;
    for (uint32_t count = 0u; node >= 0x18005500u && node <= 0x1800D4E0u && !(node & 3u) && count < 2048u; ++count) {
        const uint32_t next = *reg32(node);
        const uint32_t used = *reg32(node + 8u);
        if (next <= node || next > 0x1800D4E0u || (next & 3u) || *reg32(next + 4u) != node ||
            used < 12u || used > next - node) break;
        if (next - node - used >= requested) {
            ptr = ((malloc_fn)c->fn_malloc)(size, 0u);
            break;
        }
        node = next;
    }
    __asm volatile("msr primask, %0" :: "r"(mask) : "memory");
    return ptr;
}

#include "eco_deflate.h"
#include "eco_totp.h"
#include "eco_prog_common.h"
#include "eco_pico8.h"
#include "eco_uart1.h"
#include "eco_hw_aes.h"
#include "eco_sha256.h"
#include "eco_miner.h"
#include "eco_focus.h"
#include "eco_battlab.h"
#include "eco_chirp.h"
#include "eco_thermo.h"
#include "eco_anki.h"
#include "eco_screen.h"
#include "eco_docks.h"
#include "eco_arcade.h"
#include "eco_media.h"
#include "eco_knob.h"
#include "eco_beat.h"
#include "eco_morse.h"

static void v2_power_ui_update(const EcoConfig *c, uint32_t *obj) {
    uint32_t cfg = v2_ensure_migrated();
    volatile EcoScratch *sc = eco_scratch(c);
    uint8_t row_ids[14];
    uint32_t rows = qol_build_menu_rows(c, row_ids);

    if ((c->feature_flags & FEAT_MYLAB) == 0u && c->fn_menu_create != 0u) {
        uint32_t sub = obj[2];
        if (sub == 0u) {
            void *spr_mgr = (void *)(uintptr_t)obj[0x18 / 4];
            ((spr_clear_fn)c->fn_spr_clear_all)(spr_mgr);
            if (sc->oem_str_buf == 0u) {
                sc->oem_str_buf = (uint32_t)(uintptr_t)((malloc_fn)c->fn_malloc)(448u, 0u);
            }
            if (!sc->oem_str_buf) return menu_open_failed(c, obj, 3u);
            uint16_t items[14 * 6];
            for (uint32_t i = 0u; i < 14u * 6u; ++i) {
                items[i] = 0u;
            }
            for (uint32_t i = 0u; i < rows && i < 14u; ++i) {
                items[i * 6u] = (uint16_t)(0x8000u | (i << 4) | (uint32_t)row_ids[i]);
            }
            void *menu = ((menu_create_fn)c->fn_menu_create)(spr_mgr, 0, 0u, 0u, (int16_t)rows, items, 6u);
            if (!menu) return menu_open_failed(c, obj, 3u);
            obj[0x24 / 4] = (uint32_t)(uintptr_t)menu;
            ((menu_set_cursor_fn)c->fn_menu_set_cursor)(menu, 0);
            ((substate_set_fn)c->fn_substate_set)(obj, 1);
            return;
        }
        if (sub == 1u) {
            void *menu = (void *)(uintptr_t)obj[0x24 / 4];
            int16_t sel = -1;
            if (((menu_poll_fn)c->fn_menu_poll)(menu, &sel) == 0u) {
                return;
            }
            if (((menu_is_ok_fn)c->fn_menu_is_ok)(menu) != 0u) {
                if (sel >= 0 && (uint32_t)sel < rows) {
                    uint8_t rid = row_ids[(uint32_t)sel];
                    if (rid == 12u || rid == 13u) {
                        ((spr_clear_fn)c->fn_spr_clear_all)((void *)(uintptr_t)obj[0x18 / 4]);
                        if (sc->oem_str_buf != 0u) {
                            ((free_fn)c->fn_free)((void *)(uintptr_t)sc->oem_str_buf);
                            sc->oem_str_buf = 0u;
                        }
                        if (rid == 12u) {
                            totp_app_enter(c);
                            ((state_set_fn)c->fn_state_set)(obj, 0xBC0u);
                        } else {
                            pico8_app_enter(c);
                            ((state_set_fn)c->fn_state_set)(obj, 0xBC8u);
                        }
                        ((substate_set_fn)c->fn_substate_set)(obj, 0);
                        return;
                    }
                    qol_mutate_row(c, rid);
                }
                uint8_t *mdata = (uint8_t *)(uintptr_t)(*(uint32_t *)((uintptr_t)menu + 0x11Cu));
                if (mdata != 0) {
                    mdata[0x18] &= (uint8_t)~6u;
                }
                ((menu_set_cursor_fn)c->fn_menu_set_cursor)(menu, sel);
                return;
            }
            *reg32(c->reg_save_cfg) = v2_ensure_migrated() | V2_MAGIC_BIT;
            v2_apply_idle_timeouts();
            ((save_flash_fn)c->fn_save_flash)(1u);
            ((spr_clear_fn)c->fn_spr_clear_all)((void *)(uintptr_t)obj[0x18 / 4]);
            if (sc->oem_str_buf != 0u) {
                ((free_fn)c->fn_free)((void *)(uintptr_t)sc->oem_str_buf);
                sc->oem_str_buf = 0u;
            }
            *(volatile int16_t *)((uintptr_t)obj + 0x28u) = 3;
            ((state_set_fn)c->fn_state_set)(obj, 0x3E8u);
            ((substate_set_fn)c->fn_substate_set)(obj, 0);
        }
        return;
    }

    btn_trig_fn btn_trig = (btn_trig_fn)c->fn_btn_trig;
    sfx_play_fn sfx_play = (sfx_play_fn)c->fn_sfx_play;
    uint8_t batt_mode = sc->pwr_row & 0x80u;
    uint8_t row = sc->pwr_row & 0x7Fu;
    if (row >= (uint8_t)rows) row = 0u;

    if (btn_trig(1u) != 0u) {
        row = (uint8_t)(row + 1u);
        if (row >= (uint8_t)rows) row = 0u;
        sc->pwr_row = (uint8_t)(row | batt_mode);
        sfx_play(0u, 100u);
        return;
    }

    if (btn_trig(2u) != 0u) {
        uint32_t mr = qol_mutate_row(c, row_ids[row]);
        if (mr == 1u) {
            sfx_play(0u, 100u);
        }
        return;
    }

    if (btn_trig(4u) != 0u) {
        *reg32(c->reg_save_cfg) = cfg | V2_MAGIC_BIT;
        v2_apply_idle_timeouts();
        ((save_flash_fn)c->fn_save_flash)(1u);
        sfx_play(1u, 100u);
        if ((c->feature_flags & FEAT_MYLAB) != 0u) {
            *(volatile int16_t *)((uintptr_t)obj + 0x24u) = 4;
            ((state_set_fn)c->fn_state_set)(obj, 0u);
        } else {
            *(volatile int16_t *)((uintptr_t)obj + 0x28u) = 3;
            ((state_set_fn)c->fn_state_set)(obj, 0x3E8u);
        }
        ((substate_set_fn)c->fn_substate_set)(obj, 0);
    }
}

/* Keep dispatch position-independent on the target. Numeric states remain
 * compatible with the settings hooks in every supported image. */
#define ECO_APPS(X) \
    X( 0u, 0xBC0u, totp) \
    X( 1u, 0xBC8u, pico8) \
    X( 2u, 0xBD8u, tamamine) \
    X( 3u, 0xBF0u, focus) \
    X( 4u, 0xBE0u, battlab) \
    X( 5u, 0xBE8u, chirp) \
    X( 6u, 0xBF8u, thermo) \
    X( 7u, 0xC00u, anki) \
    X( 8u, 0xC08u, screen) \
    X( 9u, 0xC10u, docks) \
    X(10u, 0xC18u, arcade) \
    X(11u, 0xC20u, media) \
    X(12u, 0xC28u, knob) \
    X(13u, 0xC30u, beat) \
    X(14u, 0xC38u, morse)

__attribute__((used, noinline))
static uint32_t eco_app_launch(const EcoConfig *c, uint32_t id, uint32_t *obj) {
    uint32_t st = 0u;
    switch (id) {
#define ECO_START(id, state, name) case id: if (name##_app_enter(c)) st = state; break;
        ECO_APPS(ECO_START)
#undef ECO_START
        default: break;
    }
    volatile EcoScratch *sc = eco_scratch(c);
    if (!st) {
        sc->app_notice = 1u;
        return 0u;
    }
    sc->app_notice = 0u;
    sc->app_owner = (*reg16(c->reg_idle_base) << 16) | st;
    *reg16(c->reg_idle_base + 0x0Eu) = 0x7FFFu;
    ((state_set_fn)c->fn_state_set)(obj, st);
    return 1u;
}

__attribute__((used, noinline))
static uint32_t eco_app_sync(const EcoConfig *c) {
    if (!(c->apps_flags & APP_F_PROGRAMS_MASK)) return 0u;
    volatile EcoScratch *sc = eco_scratch(c);
    uint32_t owner = sc->app_owner;
    if (!owner) return 0u;
    uint16_t state = (uint16_t)owner;
    uint32_t *obj = (uint32_t *)(uintptr_t)*reg32(c->ptr_settings_obj);
    if (*reg16(c->reg_idle_base) == (owner >> 16) && obj && obj[0] == state) {
        *reg16(c->reg_idle_base + 0x0Eu) = 0x7FFFu;
        volatile uint16_t *idle = reg16(c->reg_idle_base + 0x0Au);
        if (*idle >= 0x7FF0u) *idle = 0x7FE0u;
        return 1u;
    }
    sc->app_owner = 0u;
    switch (state) {
#define ECO_STOP(id, st, name) case st: name##_app_exit(c, 0); break;
        ECO_APPS(ECO_STOP)
#undef ECO_STOP
        default: return 0u;
    }
    v2_apply_idle_timeouts();
    return 0u;
}

static uint32_t eco_app_check_memory(const EcoConfig *c, uint32_t *obj) {
    uint32_t owner = eco_scratch(c)->app_owner;
    if (!owner || (uint16_t)owner != obj[0] || obj[0] == 0xBC0u) return 1u;
    uint32_t p8 = obj[0] == 0xBC8u;
    ProgScratch *ps = prog_sc(c);
    uint32_t ptr = p8 ? p8_shell(c)->vm_ptr : ps->arena_ptr;
    uint32_t size = p8 ? sizeof(P8VmArena) : ps->arena_size;
    if (prog_heap_valid(ptr, size)) return 1u;
    eco_scratch(c)->app_notice = 2u;
    // The guard protects the payload boundary. Stop application logic and
    // use its shutdown path to restore any peripheral it acquired.
    switch (obj[0]) {
#define ECO_STOP(id, st, name) case st: name##_app_exit(c, obj); break;
        ECO_APPS(ECO_STOP)
#undef ECO_STOP
    }
    return 0u;
}

/* Separate Native Bandai OEM "PROGRAMS" Page in SETTINGS (state 0xBD0) */
__attribute__((noinline))
static void v2_programs_ui_update(const EcoConfig *c, uint32_t *obj) {
    volatile EcoScratch *sc = eco_scratch(c);
    uint8_t row_ids[16];
    uint32_t rows = qol_build_program_rows(c, row_ids);
    if (rows == 0u || c->fn_menu_create == 0u) {
        *(volatile int16_t *)((uintptr_t)obj + 0x28u) = 4;
        ((state_set_fn)c->fn_state_set)(obj, 0x3E8u);
        ((substate_set_fn)c->fn_substate_set)(obj, 0);
        return;
    }
    uint32_t sub = obj[2];
    if (sub == 0u) {
        void *spr_mgr = (void *)(uintptr_t)obj[0x18 / 4];
        ((spr_clear_fn)c->fn_spr_clear_all)(spr_mgr);
        if (sc->oem_str_buf == 0u) {
            sc->oem_str_buf = (uint32_t)(uintptr_t)((malloc_fn)c->fn_malloc)(512u, 0u);
        }
        if (!sc->oem_str_buf) return menu_open_failed(c, obj, 4u);
        uint16_t items[16 * 6];
        for (uint32_t i = 0u; i < 16u * 6u; ++i) items[i] = 0u;
        for (uint32_t i = 0u; i < rows && i < 16u; ++i) {
            items[i * 6u] = (uint16_t)(0x8100u | (i << 4) | (uint32_t)row_ids[i]);
        }
        void *menu = ((menu_create_fn)c->fn_menu_create)(spr_mgr, 0, 0u, 0u, (int16_t)rows, items, 6u);
        if (!menu) return menu_open_failed(c, obj, 4u);
        obj[0x24 / 4] = (uint32_t)(uintptr_t)menu;
        ((menu_set_cursor_fn)c->fn_menu_set_cursor)(menu, 0);
        ((substate_set_fn)c->fn_substate_set)(obj, 1);
        return;
    }
    if (sub == 1u) {
        void *menu = (void *)(uintptr_t)obj[0x24 / 4];
        int16_t sel = -1;
        if (((menu_poll_fn)c->fn_menu_poll)(menu, &sel) == 0u) {
            return;
        }
        if (((menu_is_ok_fn)c->fn_menu_is_ok)(menu) != 0u) {
            if (sel >= 0 && (uint32_t)sel < rows) {
                uint8_t pid = row_ids[(uint32_t)sel];
                ((spr_clear_fn)c->fn_spr_clear_all)((void *)(uintptr_t)obj[0x18 / 4]);
                if (sc->oem_str_buf != 0u) {
                    ((free_fn)c->fn_free)((void *)(uintptr_t)sc->oem_str_buf);
                    sc->oem_str_buf = 0u;
                }
                eco_app_launch(c, pid, obj);
                ((substate_set_fn)c->fn_substate_set)(obj, 0);
                return;
            }
        }
        ((spr_clear_fn)c->fn_spr_clear_all)((void *)(uintptr_t)obj[0x18 / 4]);
        if (sc->oem_str_buf != 0u) {
            ((free_fn)c->fn_free)((void *)(uintptr_t)sc->oem_str_buf);
            sc->oem_str_buf = 0u;
        }
        *(volatile int16_t *)((uintptr_t)obj + 0x28u) = 4;
        ((state_set_fn)c->fn_state_set)(obj, 0x3E8u);
        ((substate_set_fn)c->fn_substate_set)(obj, 0);
    }
}

__attribute__((used))
void v2_settings_switch_tail(void) {
    const EcoConfig *c = eco_cfg();
    uint32_t *obj = (uint32_t *)(uintptr_t)(*reg32(c->ptr_settings_obj));
    if (!obj) return;
    if (!eco_app_check_memory(c, obj)) return;
    switch (obj[0]) {
        case 0x7FF0u: obj[0x0C / 4] = 1u; break;
        case 0xBB8u: v2_power_ui_update(c, obj); break;
        case 0xBD0u: v2_programs_ui_update(c, obj); break;
#define ECO_UPDATE(id, st, name) case st: name##_app_update(c, obj); break;
        ECO_APPS(ECO_UPDATE)
#undef ECO_UPDATE
        default: break;
    }
}

static void v2_power_ui_draw(const EcoConfig *c, uint32_t *obj) {
    ((scene_draw_fn)c->fn_scene_draw)((void *)(uintptr_t)obj[0x18 / 4]);

    uint32_t cfg = v2_ensure_migrated();
    qol_ensure_init(c);
    uint32_t dim_i    = (cfg >> V2_DIM_SHIFT)    & 7u;
    uint32_t sleep_i  = (cfg >> V2_SLEEP_SHIFT)  & 7u;
    uint32_t floor_i  = (cfg >> V2_FLOOR_SHIFT)  & 3u;
    uint32_t imode    = (cfg >> V2_IDLE_SHIFT)   & 3u;
    uint32_t fps_i    = (cfg >> V2_FPS_SHIFT)    & 3u;
    uint32_t sit_i    = (cfg >> V2_SITTER_SHIFT) & 3u;
    uint32_t wake_i   = qol_wake_shift_hrs(c);
    uint32_t alert_i  = qol_alert_vol_idx(c);
    if (dim_i > 5u)   dim_i = 1u;
    if (sleep_i > 5u) sleep_i = 1u;
    if (imode > 2u)   imode = 0u;
    if (fps_i > 2u)   fps_i = 0u;
    if (sit_i > 2u)   sit_i = 1u;

    uint32_t wave1 = c->feature_flags & FEAT_WAVE1_PRAM;
    if (wave1 && imode == 1u) imode = 2u;

    uint8_t row_ids[14];
    uint32_t n_rows = qol_build_menu_rows(c, row_ids);
    uint8_t batt_mode = eco_scratch(c)->pwr_row & 0x80u;
    uint32_t sel = eco_scratch(c)->pwr_row & 0x7Fu;
    if (sel >= n_rows) sel = 0u;

    uint32_t show_all = (c->fb_height >= 160u);
    uint32_t max_vis  = show_all ? 5u : 4u;
    uint32_t n_slots  = (n_rows < max_vis) ? n_rows : max_vis;
    uint32_t top      = (n_rows > n_slots && sel >= n_slots) ? (sel - (n_slots - 1u)) : 0u;
    int32_t  y_base   = show_all ? 10 : 7;
    uint32_t y_step   = show_all ? 29u : 28u;

    uint8_t qf = *qol_flags_byte(c);
    char batt_buf[8];
    char miss_buf[4];
    char fuel_buf[8];
    if (c->qol_flags & QOL_F_TELEMETRY_HUD) {
        qol_fmt_batt(c, batt_mode, batt_buf);
        uint32_t miss = (uint32_t)(*reg8(c->reg_care_miss));
        if (miss > 99u) miss = 99u;
        char *mp = append_u_compact(miss_buf, miss);
        *mp = '\0';
        uint32_t fuel = (uint32_t)(*reg8(c->reg_bio_fuel));
        if (fuel > 60u) fuel = 60u;
        char *fp = append_u_compact(fuel_buf, fuel);
        *fp++ = '/'; *fp++ = '6'; *fp++ = '0'; *fp = '\0';
    } else {
        batt_buf[0] = '\0';
        miss_buf[0] = '\0';
        fuel_buf[0] = '\0';
    }

    const char *pwr_vals[5] = {
        c->str_dim_val[dim_i],
        c->str_sleep_val[sleep_i],
        c->str_floor_val[floor_i],
        c->str_idle_val[imode],
        c->str_fps_val[fps_i],
    };

    for (uint32_t slot = 0u; slot < n_slots; ++slot) {
        uint32_t idx = top + slot;
        uint8_t rid = row_ids[idx];
        int32_t py = y_base + (int32_t)(slot * y_step);
        uint32_t is_sel = (idx == sel);
        fb_draw_stock_pill(c, py);
        if (is_sel) {
            fb_draw_stock_arrow(c, py);
        }
        const char *lbl;
        const char *val;
        if (rid < 5u) {
            lbl = c->str_pwr_lbl[rid];
            val = pwr_vals[rid];
        } else if (rid <= 11u) {
            lbl = c->str_qol_lbl[rid - 5u];
            if (rid == 5u)      val = c->str_sitter_val[sit_i];
            else if (rid == 6u) val = c->str_wake_val[wake_i];
            else if (rid == 7u) val = c->str_alert_val[alert_i];
            else if (rid == 8u) val = c->str_onoff_val[(qf & QOL_B_TRAVEL_FREEZE) ? 1u : 0u];
            else if (rid == 9u) val = batt_buf;
            else if (rid == 10u) val = miss_buf;
            else                val = fuel_buf;
        } else {
            lbl = c->str_app_lbl[rid - 12u];
            val = c->str_app_val;
        }
        fb_draw_stock_text(c, 15, py + 7, COL_BANDAI_NAVY, 0u, 1u, lbl);
        fb_draw_stock_text(c, 120, py + 7, is_sel ? COL_VAL_ACCENT : COL_BANDAI_NAVY, 2u, 1u, val);
    }

    if (n_rows > n_slots && !show_all) {
        if (top > 0u) {
            fb_hline(c, 63, 64, 2, COL_ARROW_PINK);
            fb_hline(c, 62, 65, 3, COL_ARROW_PINK);
            fb_hline(c, 61, 66, 4, COL_ARROW_PINK);
        }
        if (top + n_slots < n_rows) {
            fb_hline(c, 61, 66, 120, COL_ARROW_PINK);
            fb_hline(c, 62, 65, 121, COL_ARROW_PINK);
            fb_hline(c, 63, 64, 122, COL_ARROW_PINK);
        }
    }
}

__attribute__((used))
uint32_t v2_settings_draw_hook(void) {
    const EcoConfig *c = eco_cfg();
    uint32_t *obj = (uint32_t *)(uintptr_t)(*reg32(c->ptr_settings_obj));
    if (obj != 0) {
        switch (obj[0]) {
#define ECO_DRAW(id, st, name) case st: name##_app_draw(c); return 0u;
            ECO_APPS(ECO_DRAW)
#undef ECO_DRAW
            default: break;
        }
        if (obj[0] == 0xBB8u && ((c->feature_flags & FEAT_MYLAB) != 0u || c->fn_menu_create == 0u)) {
            v2_power_ui_draw(c, obj);
            return 0u;
        }
    }
    if (obj) {
        ((scene_draw_fn)c->fn_scene_draw)((void *)(uintptr_t)obj[0x18 / 4]);
        if (obj[0] == 0xBD0u && eco_scratch(c)->app_notice) {
            const char *label = eco_scratch(c)->app_notice == 1u ? "Not enough RAM" : "Program stopped";
            fb_fill_rect(c, 0, 116, 128, 12, P_COL_PANEL);
            fb_draw_stock_text(c, 64, 118, P_COL_TEXT, 1u, 0u, label);
        }
    }
    return 0u;
}

/* Only installed for the matching Neon code image. The two stock Connection
 * menus use 12-byte rows and store their cursors in the scene, before the rows.
 * Leave bedtime events, time, save memory and other scene gates untouched. */
__attribute__((used))
void *v2_night_menu(void *manager, void *parent, uint8_t layout, uint16_t flags,
                    int16_t count, uint8_t *rows, uint32_t style) {
    if ((count == 7 || count == 2) && ((int (*)(void))0x10011b8du)()) {
        unsigned allowed = count == 7 ? 3u : 0u;
        uint8_t *scene = *(uint8_t *volatile *)0x18013930u;
        if (rows == scene + 0x30) {
            *(uint16_t *)(scene + (count == 7 ? 0x2a : 0x2c)) = allowed;
            for (unsigned i = 0; i < (unsigned)count; i++)
                if (i != allowed) rows[12*i + 8] |= 1u;
        }
    }
    return ((menu_create_fn)0x1002dbd5u)(manager, parent, layout, flags, count, rows, style);
}

/* These two sites are installed only on the verified Neon executable. Use
 * the stock scene exit protocol so sprite managers are retired normally.
 * The 0x44 waiting state normally treats any click as a pickup request. */
__attribute__((used))
uint32_t v2_sitter_buttons(uint32_t mask) {
    const EcoConfig *c = eco_cfg();
    volatile EcoScratch *sc = eco_scratch(c);
    btn_trig_fn trigger = (btn_trig_fn)c->fn_btn_trig;
    uint32_t buttons = trigger(mask & 7u);
    uint32_t held = sc->sitter_hold;
    if (held >= 0x80u) held = 0;
    if (buttons || *reg8(0x180003b4u) != 1u) {
        sc->sitter_hold = 0;
        return buttons;
    }
    if (REG_GPIO_P0_DATA & PIN_BIT_DIAL_CLICK) {
        sc->sitter_hold = 0;
        return held != 0u; /* a short click keeps stock pickup behavior */
    }
    sc->sitter_hold = (uint8_t)(held + 1u);
    if (held + 1u >= 80u / get_active_fps_div(*reg32(c->reg_save_cfg))) {
        uint32_t *obj = (uint32_t *)(uintptr_t)(*reg32(0x180138e0u));
        if (obj && obj[0] == 0x7d0u) {
            sc->sitter_hold = 0x80u;
            ((set_next_scene_fn)c->fn_set_next_scene)(0x3au);
            ((state_set_fn)c->fn_state_set)(obj, 0x7fe0u);
        }
    }
    return 0;
}

__attribute__((used))
void v2_settings_back(uint32_t destination) {
    const EcoConfig *c = eco_cfg();
    volatile EcoScratch *sc = eco_scratch(c);
    if (sc->sitter_hold == 0x80u)
        destination = *reg8(0x180003b4u) == 1u ? 0x44u : 0x1cu;
    sc->sitter_hold = 0;
    ((set_next_scene_fn)c->fn_set_next_scene)(destination);
}
