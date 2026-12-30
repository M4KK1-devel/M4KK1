/*
 * M4KK1 4P1 - power.h
 * Description: Hardware power management, ACPI/QEMU shutdown & reboot,
 *              battery telemetry, and Control Center radio/power state.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_POWER_H_
#define _M4KK1_POWER_H_

#include <stdint.h>

/* ── Power syscall ops (M4K_SYS_POWER) ── */
#define M4K_PWR_OP_GET_INFO      0u
#define M4K_PWR_OP_SHUTDOWN      1u
#define M4K_PWR_OP_REBOOT        2u
#define M4K_PWR_OP_SLEEP         3u
#define M4K_PWR_OP_SET_STATE     4u

/* ── Battery states (matching Control Center icon color rules) ── */
#define M4K_BAT_DISCHARGING      0u   /* white (or red if <= 20%) */
#define M4K_BAT_CHARGING         1u   /* green */
#define M4K_BAT_FULL             2u   /* white / green */
#define M4K_BAT_LOW_POWER        3u   /* yellow */

/* ── Capability flags ── */
#define M4K_PWR_CAP_ACPI_OFF     0x00000001u
#define M4K_PWR_CAP_QEMU_OFF     0x00000002u
#define M4K_PWR_CAP_REBOOT       0x00000004u
#define M4K_PWR_CAP_SLEEP        0x00000008u

/* ── SET_STATE bitmask ── */
#define M4K_PWR_SET_WIFI         0x00000001u
#define M4K_PWR_SET_BT           0x00000002u
#define M4K_PWR_SET_LOW_POWER    0x00000004u
#define M4K_PWR_SET_VIRT_BAT     0x00000008u

struct m4k_power_info {
	uint8_t  battery_present;  /* 0 = desktop/no battery (hide icon), 1 = present */
	uint8_t  battery_pct;      /* 0..100 */
	uint8_t  battery_state;    /* M4K_BAT_* */
	uint8_t  low_power_mode;   /* 0/1 */
	uint8_t  ac_online;        /* 0/1 */
	uint8_t  wifi_enabled;     /* 0/1 */
	uint8_t  bt_enabled;       /* 0/1 */
	uint8_t  brightness_pct;   /* 10..100 */
	uint32_t uptime_ms;
	uint32_t caps;             /* M4K_PWR_CAP_* */
	uint16_t acpi_pm1a_port;   /* 0 if FADT not found */
	uint16_t reserved;
};

struct m4k_power_set_req {
	uint32_t mask;             /* M4K_PWR_SET_* */
	uint8_t  wifi_enabled;
	uint8_t  bt_enabled;
	uint8_t  low_power_mode;
	uint8_t  battery_present;
	uint8_t  battery_pct;
	uint8_t  battery_state;
	uint8_t  pad[2];
};

void mkrn_power_init(void);
int  mkrn_power_get_info(struct m4k_power_info *out);
int  mkrn_power_set_state(const struct m4k_power_set_req *req);
void mkrn_power_shutdown(void);
void mkrn_power_reboot(void);
int  mkrn_power_sleep_ms(uint32_t ms);

/* ── Audio control contract (M4K_SYS_AUDIO_CTL / M4K_SYS_AUDIO_PLAY) ── */

#define M4K_AUDIO_OP_GET_INFO     0u
#define M4K_AUDIO_OP_SET_VOL      1u
#define M4K_AUDIO_OP_SET_MUTE     2u
#define M4K_AUDIO_OP_GET_SPECTRUM 3u

#define M4K_AUDIO_FMT_U8_MONO     0u
#define M4K_AUDIO_FMT_U8_STEREO   1u
#define M4K_AUDIO_FMT_S16_MONO    2u
#define M4K_AUDIO_FMT_S16_STEREO  3u

struct m4k_audio_info {
	uint8_t  present;          /* 1 = SB16 detected */
	uint8_t  vol_left;         /* 0..100 */
	uint8_t  vol_right;        /* 0..100 */
	uint8_t  muted;            /* 0/1 */
	uint32_t sample_rate;
	uint32_t play_count;
};

struct m4k_audio_play_req {
	const void *buf;
	uint32_t    bytes;
	uint32_t    sample_rate;   /* 0 = 22050 */
	uint32_t    format;        /* M4K_AUDIO_FMT_* */
};

#endif /* _M4KK1_POWER_H_ */
