/*
 * M4KK1 4P1 - sb16.h
 * Description: Sound Blaster 16 (SB16) ISA audio driver interface.
 *              DSP detection, mixer/volume control, 8-bit & 16-bit
 *              mono/stereo DMA playback, saturating software mixer,
 *              and square-wave beep generation.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_SB16_H_
#define _M4KK1_SB16_H_

#include <stdint.h>
#include <stdbool.h>

#define M4K_SB16_IRQ            5
#define M4K_SB16_DMA_CHANNEL    1
#define M4K_SB16_DMA16_CHANNEL  5

/* Classic ISA base port of the Sound Blaster 16 */
#define M4K_SB16_BASE           0x220
#define M4K_SB16_DSP_RESET      (M4K_SB16_BASE + 0x06)  /* 0x226 */
#define M4K_SB16_DSP_READ       (M4K_SB16_BASE + 0x0A)  /* 0x22A */
#define M4K_SB16_DSP_WRITE      (M4K_SB16_BASE + 0x0C)  /* 0x22C */
#define M4K_SB16_DSP_STATUS     (M4K_SB16_BASE + 0x0E)  /* 0x22E (8-bit IRQ ack) */
#define M4K_SB16_DSP_ACK16      (M4K_SB16_BASE + 0x0F)  /* 0x22F (16-bit IRQ ack) */
#define M4K_SB16_MIXER_ADDR     (M4K_SB16_BASE + 0x04)  /* 0x224 */
#define M4K_SB16_MIXER_DATA     (M4K_SB16_BASE + 0x05)  /* 0x225 */

/* 8237 DMA controller ports (channel 1, 8-bit) */
#define M4K_DMA_ADDR_1          0x02
#define M4K_DMA_COUNT_1         0x03
#define M4K_DMA_PAGE_1          0x83
#define M4K_DMA_MASK_REG        0x0A
#define M4K_DMA_MODE_REG        0x0B
#define M4K_DMA_FF_CLEAR        0x0C

/* 8237 DMA2 controller ports (channel 5, 16-bit) */
#define M4K_DMA2_ADDR_5         0xC4
#define M4K_DMA2_COUNT_5        0xC6
#define M4K_DMA2_PAGE_5         0x8B
#define M4K_DMA2_MASK_REG       0xD4
#define M4K_DMA2_MODE_REG       0xD6
#define M4K_DMA2_FF_CLEAR       0xD8

/* DSP commands */
#define M4K_SB16_CMD_OUT8_SINGLE   0x14
#define M4K_SB16_CMD_SET_RATE      0x41
#define M4K_SB16_CMD_OUT16_FIFO    0xB0
#define M4K_SB16_CMD_OUT8_FIFO     0xC0
#define M4K_SB16_CMD_GET_VERSION   0xE1

/* DSP 4.xx transfer mode bytes */
#define M4K_SB16_MODE_U8_MONO      0x00
#define M4K_SB16_MODE_S16_MONO     0x10
#define M4K_SB16_MODE_U8_STEREO    0x20
#define M4K_SB16_MODE_S16_STEREO   0x30

/* Mixer registers */
#define M4K_SB16_MIX_MASTER_VOL    0x22
#define M4K_SB16_MIX_MASTER_L      0x30
#define M4K_SB16_MIX_MASTER_R      0x31
#define M4K_SB16_MIX_IRQ_STATUS    0x82

/* Single-cycle transfer limits */
#define M4K_SB16_MAX_SINGLE        0x8000
#define M4K_SB16_MIX_MAX_FRAMES    4096

/* Default sample rate used for beep generation */
#define M4K_SB16_SAMPLE_RATE       22050

int  mkrn_sb16_init(void);
bool mkrn_sb16_available(void);
int  mkrn_sb16_set_rate(uint32_t u32Hz);
int  mkrn_sb16_set_volume(uint8_t u8Left, uint8_t u8Right);
int  mkrn_sb16_play_8bit(const uint8_t *pBuf, uint32_t u32Len);
int  mkrn_sb16_play_stereo_8bit(const uint8_t *pBuf, uint32_t u32Bytes,
                                uint32_t u32Rate);
int  mkrn_sb16_play_16bit(const int16_t *pBuf, uint32_t u32Bytes,
                          uint32_t u32Rate, bool bStereo);
int  mkrn_sb16_beep(uint32_t u32Hz, uint32_t u32Ms);

/* Software stereo mixer (saturating 16-bit accumulation) */
void mkrn_sb16_mixer_clear(uint32_t u32Frames);
int  mkrn_sb16_mixer_add_s16(const int16_t *pStereoLR, uint32_t u32Frames,
                             uint8_t u8GainL, uint8_t u8GainR);
int  mkrn_sb16_mixer_flush(uint32_t u32Rate);

/* Control Center / Now Playing audio control & live spectrum tap */
struct m4k_audio_info;
struct m4k_audio_play_req;
int  mkrn_sb16_get_info(struct m4k_audio_info *pOut);
int  mkrn_sb16_set_volume_pct(uint8_t u8LeftPct, uint8_t u8RightPct);
int  mkrn_sb16_set_mute(bool bMuted);
int  mkrn_sb16_get_spectrum(uint8_t u8Bands[16]);
int  mkrn_sb16_play_req(const struct m4k_audio_play_req *pReq);

#endif /* _M4KK1_SB16_H_ */
