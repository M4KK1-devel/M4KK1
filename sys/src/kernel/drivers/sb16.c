/*
 * M4KK1 4P1 - sb16.c
 * Description: Sound Blaster 16 (SB16) ISA audio driver.
 *              DSP reset/version detection, stereo L/R mixer setup,
 *              8-bit & 16-bit mono/stereo DMA playback, saturating
 *              software stereo mixer, and square-wave beeps.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sb16.h"
#include <sb16_mix_core.h>
#include <power.h>
#include <sysbus.h>
#include <console.h>
#include <idt.h>
#include <kernel.h>
#include <string.h>

extern void pic_unmask_irq(uint32_t irq_num);

static bool sb16_present = false;
static bool sb16_rate_set = false;
static uint8_t sb16_dsp_major = 0;
static uint8_t sb16_vol_l_pct = 80;
static uint8_t sb16_vol_r_pct = 80;
static bool sb16_muted = false;
static uint32_t sb16_cur_rate = M4K_SB16_SAMPLE_RATE;
static uint32_t sb16_play_count = 0;
static uint8_t sb16_spectrum[16];

static volatile int sb16_irq_pending = 0;

/* 32 KB bounce buffer in kernel .bss below 16 MB (kernel base 0x100000). */
static uint8_t sb16_dma_buf[M4K_SB16_MAX_SINGLE] __attribute__((aligned(16)));

/* Software stereo mixer accumulation buffer (4096 stereo 16-bit frames = 16 KB). */
static int16_t sb16_mix_buf[M4K_SB16_MIX_MAX_FRAMES * 2] __attribute__((aligned(16)));
static uint32_t sb16_mix_frames = 0;

static inline void outb(uint16_t u16Port, uint8_t u8Value)
{
    __asm__ volatile("outb %0, %1" : : "a"(u8Value), "Nd"(u16Port));
}

static inline uint8_t inb(uint16_t u16Port)
{
    uint8_t u8Value;
    __asm__ volatile("inb %1, %0" : "=a"(u8Value) : "Nd"(u16Port));
    return u8Value;
}

static inline void sb16_io_wait(void)
{
    outb(0x80, 0x00);
}

static int
sb16_dsp_write(uint8_t u8Cmd)
{
    for (uint32_t i = 0; i < 100000; i++) {
        if ((inb(M4K_SB16_DSP_WRITE) & 0x80) == 0) {
            outb(M4K_SB16_DSP_WRITE, u8Cmd);
            return 0;
        }
        sb16_io_wait();
    }
    return -1;
}

static int
sb16_dsp_read(uint8_t *pOut)
{
    for (uint32_t i = 0; i < 100000; i++) {
        if (inb(M4K_SB16_DSP_STATUS) & 0x80) {
            *pOut = inb(M4K_SB16_DSP_READ);
            return 0;
        }
        sb16_io_wait();
    }
    return -1;
}

static int
sb16_dsp_reset(void)
{
    outb(M4K_SB16_DSP_RESET, 0x01);
    sb16_io_wait();
    sb16_io_wait();
    outb(M4K_SB16_DSP_RESET, 0x00);

    uint8_t u8Byte;
    for (uint32_t i = 0; i < 100000; i++) {
        if (sb16_dsp_read(&u8Byte) == 0) {
            if (u8Byte == 0xAA)
                return 0;
            return -1;
        }
        sb16_io_wait();
    }
    return -1;
}

static int
sb16_set_mixer(uint8_t u8Reg, uint8_t u8Value)
{
    outb(M4K_SB16_MIXER_ADDR, u8Reg);
    sb16_io_wait();
    outb(M4K_SB16_MIXER_DATA, u8Value);
    return 0;
}

static uint8_t
sb16_get_mixer(uint8_t u8Reg)
{
    outb(M4K_SB16_MIXER_ADDR, u8Reg);
    sb16_io_wait();
    return inb(M4K_SB16_MIXER_DATA);
}

static void
mkrn_sb16_irq_handler(void)
{
    sb16_irq_pending = 1;
    uint8_t status = sb16_get_mixer(M4K_SB16_MIX_IRQ_STATUS);
    if (status & 0x02)
        (void)inb(M4K_SB16_DSP_ACK16);
    if (status & 0x01)
        (void)inb(M4K_SB16_DSP_STATUS);
    if ((status & 0x03) == 0)
        (void)inb(M4K_SB16_DSP_STATUS);
}

int
mkrn_sb16_set_volume(uint8_t u8Left, uint8_t u8Right)
{
    if (!sb16_present)
        return -1;
    if (u8Left > 15)
        u8Left = 15;
    if (u8Right > 15)
        u8Right = 15;
    sb16_set_mixer(M4K_SB16_MIX_MASTER_VOL,
                   (uint8_t)((u8Left << 4) | u8Right));
    /* DSP 4.xx per-channel master volume (5-bit value in bits 7..3) */
    if (sb16_dsp_major >= 4) {
        sb16_set_mixer(M4K_SB16_MIX_MASTER_L, (uint8_t)(u8Left << 4));
        sb16_set_mixer(M4K_SB16_MIX_MASTER_R, (uint8_t)(u8Right << 4));
    }
    return 0;
}

int
mkrn_sb16_init(void)
{
    if (sb16_present)
        return 0;

    mkrn_console_write("[SB16] Probing base 0x220, IRQ 5, DMA 1/5...\n");

    if (sb16_dsp_reset() != 0) {
        mkrn_console_write("[SB16] No DSP response (not present).\n");
        return -1;
    }

    if (sb16_dsp_write(M4K_SB16_CMD_GET_VERSION) != 0) {
        mkrn_console_write("[SB16] DSP version read failed.\n");
        return -1;
    }

    uint8_t u8Major = 0, u8Minor = 0;
    if (sb16_dsp_read(&u8Major) != 0 || sb16_dsp_read(&u8Minor) != 0) {
        mkrn_console_write("[SB16] DSP version read failed.\n");
        return -1;
    }
    sb16_dsp_major = u8Major;

    mkrn_console_write("[SB16] DSP detected, version ");
    mkrn_console_write_dec((uint32_t)u8Major);
    mkrn_console_write(".");
    if (u8Minor < 10) {
        mkrn_console_write("0");
        mkrn_console_write_dec((uint32_t)u8Minor);
    } else {
        mkrn_console_write_dec((uint32_t)u8Minor);
    }
    mkrn_console_write("\n");

    mkrn_idt_register_handler(0x20 + M4K_SB16_IRQ,
                              (mkrn_int_handler_t)mkrn_sb16_irq_handler);
    pic_unmask_irq(M4K_SB16_IRQ);

    sb16_present = true;
    /* Master volume ~8/15 balanced stereo */
    mkrn_sb16_set_volume(8, 8);
    return 0;
}

bool
mkrn_sb16_available(void)
{
    return sb16_present;
}

int
mkrn_sb16_set_rate(uint32_t u32Hz)
{
    if (!sb16_present)
        return -1;
    if (u32Hz < 5000)
        u32Hz = 5000;
    if (u32Hz > 44100)
        u32Hz = 44100;

    if (sb16_dsp_write(M4K_SB16_CMD_SET_RATE) != 0)
        return -1;
    if (sb16_dsp_write((uint8_t)((u32Hz >> 8) & 0xFF)) != 0)
        return -1;
    if (sb16_dsp_write((uint8_t)(u32Hz & 0xFF)) != 0)
        return -1;

    sb16_rate_set = true;
    return 0;
}

static void
sb16_program_dma_ch1(uint32_t u32Phys, uint32_t u32Count)
{
    outb(M4K_DMA_MASK_REG, 0x05);
    outb(M4K_DMA_FF_CLEAR, 0x00);
    outb(M4K_DMA_MODE_REG, 0x45);
    outb(M4K_DMA_ADDR_1, (uint8_t)(u32Phys & 0xFF));
    outb(M4K_DMA_ADDR_1, (uint8_t)((u32Phys >> 8) & 0xFF));
    outb(M4K_DMA_PAGE_1, (uint8_t)((u32Phys >> 16) & 0xFF));
    outb(M4K_DMA_COUNT_1, (uint8_t)(u32Count & 0xFF));
    outb(M4K_DMA_COUNT_1, (uint8_t)((u32Count >> 8) & 0xFF));
    outb(M4K_DMA_MASK_REG, 0x01);
}

static void
sb16_program_dma_ch5(uint32_t u32Phys, uint32_t u32WordCountMinus1)
{
    /* 16-bit DMA channel 5 (controller 2 channel 1): address is in 16-bit words
     * within a 128 KB page; page register holds bits 23..17 (even page). */
    uint32_t u32WordOff = (u32Phys >> 1) & 0xFFFFu;
    uint8_t u8Page = (uint8_t)((u32Phys >> 16) & 0xFEu);

    outb(M4K_DMA2_MASK_REG, 0x05); /* mask ch5 (4 | 1) */
    outb(M4K_DMA2_FF_CLEAR, 0x00);
    outb(M4K_DMA2_MODE_REG, 0x49); /* single, increment, read-from-mem, ch1(5) */
    outb(M4K_DMA2_ADDR_5, (uint8_t)(u32WordOff & 0xFFu));
    outb(M4K_DMA2_ADDR_5, (uint8_t)((u32WordOff >> 8) & 0xFFu));
    outb(M4K_DMA2_PAGE_5, u8Page);
    outb(M4K_DMA2_COUNT_5, (uint8_t)(u32WordCountMinus1 & 0xFFu));
    outb(M4K_DMA2_COUNT_5, (uint8_t)((u32WordCountMinus1 >> 8) & 0xFFu));
    outb(M4K_DMA2_MASK_REG, 0x01); /* unmask ch5 */
}

static int
sb16_wait_irq(uint32_t u32Bytes, uint32_t u32Rate)
{
    uint32_t u32Eflags;
    __asm__ volatile("pushfl; pop %0" : "=g"(u32Eflags));
    if (u32Eflags & 0x200U) {
        if (u32Rate == 0)
            u32Rate = M4K_SB16_SAMPLE_RATE;
        uint32_t u32WaitMs = (u32Bytes * 1000U) / u32Rate + 500U;
        volatile uint32_t u32Spin = u32WaitMs * 150000U;
        while (!sb16_irq_pending && u32Spin-- > 0)
            ;
        return sb16_irq_pending ? 0 : -1;
    }
    return 0;
}

static uint32_t
sb16_prepare_dma_buf(const void *pSrc, uint32_t *pLen, uint32_t u32BoundaryMask)
{
    uint32_t u32Len = *pLen;
    uint32_t u32Phys = (uint32_t)(uintptr_t)pSrc;
    if (u32Phys >= 0x1000000u
        || ((u32Phys ^ (u32Phys + u32Len - 1)) & u32BoundaryMask) != 0) {
        uint32_t u32Bounce = (uint32_t)(uintptr_t)sb16_dma_buf;
        uint32_t u32Boundary = (~u32BoundaryMask) + 1u;
        uint32_t u32Run = u32Boundary - (u32Bounce & (u32Boundary - 1u));
        if (u32Run > M4K_SB16_MAX_SINGLE)
            u32Run = M4K_SB16_MAX_SINGLE;
        if (u32Run == 0)
            return 0;
        if (u32Len > u32Run)
            u32Len = u32Run;
        mkrn_memcpy(sb16_dma_buf, pSrc, u32Len);
        *pLen = u32Len;
        return u32Bounce;
    }
    return u32Phys;
}

int
mkrn_sb16_play_8bit(const uint8_t *pBuf, uint32_t u32Len)
{
    if (!sb16_present)
        return -1;
    if (pBuf == NULL || u32Len == 0 || u32Len > M4K_SB16_MAX_SINGLE)
        return -1;

    if (!sb16_rate_set) {
        if (mkrn_sb16_set_rate(M4K_SB16_SAMPLE_RATE) != 0)
            return -1;
    }

    uint32_t u32Phys = sb16_prepare_dma_buf(pBuf, &u32Len, 0xFFFF0000u);
    if (u32Phys == 0)
        return -1;

    sb16_program_dma_ch1(u32Phys, u32Len - 1);

    sb16_irq_pending = 0;
    if (sb16_dsp_write(M4K_SB16_CMD_OUT8_SINGLE) != 0)
        return -1;
    if (sb16_dsp_write((uint8_t)((u32Len >> 8) & 0xFF)) != 0)
        return -1;
    if (sb16_dsp_write((uint8_t)(u32Len & 0xFF)) != 0)
        return -1;

    return sb16_wait_irq(u32Len, M4K_SB16_SAMPLE_RATE);
}

int
mkrn_sb16_play_stereo_8bit(const uint8_t *pBuf, uint32_t u32Bytes,
                           uint32_t u32Rate)
{
    if (!sb16_present || !pBuf || u32Bytes < 2 || u32Bytes > M4K_SB16_MAX_SINGLE)
        return -1;
    u32Bytes &= ~1u; /* keep L/R pair aligned */

    if (mkrn_sb16_set_rate(u32Rate ? u32Rate : M4K_SB16_SAMPLE_RATE) != 0)
        return -1;

    uint32_t u32Phys = sb16_prepare_dma_buf(pBuf, &u32Bytes, 0xFFFF0000u);
    if (u32Phys == 0 || u32Bytes < 2)
        return -1;
    u32Bytes &= ~1u;

    sb16_program_dma_ch1(u32Phys, u32Bytes - 1);

    sb16_irq_pending = 0;
    uint32_t cnt = u32Bytes - 1;
    if (sb16_dsp_write(M4K_SB16_CMD_OUT8_FIFO) != 0)
        return -1;
    if (sb16_dsp_write(M4K_SB16_MODE_U8_STEREO) != 0)
        return -1;
    /* DSP 4.xx length is little-endian (low byte then high byte) */
    if (sb16_dsp_write((uint8_t)(cnt & 0xFFu)) != 0)
        return -1;
    if (sb16_dsp_write((uint8_t)((cnt >> 8) & 0xFFu)) != 0)
        return -1;

    return sb16_wait_irq(u32Bytes, (u32Rate ? u32Rate : M4K_SB16_SAMPLE_RATE) * 2u);
}

int
mkrn_sb16_play_16bit(const int16_t *pBuf, uint32_t u32Bytes,
                     uint32_t u32Rate, bool bStereo)
{
    if (!sb16_present || !pBuf || u32Bytes < 4 || u32Bytes > M4K_SB16_MAX_SINGLE)
        return -1;
    uint32_t align = bStereo ? 4u : 2u;
    u32Bytes &= ~(align - 1u);

    if (mkrn_sb16_set_rate(u32Rate ? u32Rate : M4K_SB16_SAMPLE_RATE) != 0)
        return -1;

    /* 16-bit DMA boundary is 128 KB (mask 0xFFFE0000) */
    uint32_t u32Phys = sb16_prepare_dma_buf(pBuf, &u32Bytes, 0xFFFE0000u);
    if (u32Phys == 0 || u32Bytes < align)
        return -1;
    u32Bytes &= ~(align - 1u);

    uint32_t u32Words = u32Bytes >> 1;
    sb16_program_dma_ch5(u32Phys, u32Words - 1);

    sb16_irq_pending = 0;
    uint32_t cnt = u32Words - 1;
    uint8_t mode = bStereo ? M4K_SB16_MODE_S16_STEREO : M4K_SB16_MODE_S16_MONO;
    if (sb16_dsp_write(M4K_SB16_CMD_OUT16_FIFO) != 0)
        return -1;
    if (sb16_dsp_write(mode) != 0)
        return -1;
    if (sb16_dsp_write((uint8_t)(cnt & 0xFFu)) != 0)
        return -1;
    if (sb16_dsp_write((uint8_t)((cnt >> 8) & 0xFFu)) != 0)
        return -1;

    uint32_t bps = (u32Rate ? u32Rate : M4K_SB16_SAMPLE_RATE) * (bStereo ? 4u : 2u);
    return sb16_wait_irq(u32Bytes, bps);
}

void
mkrn_sb16_mixer_clear(uint32_t u32Frames)
{
    if (u32Frames > M4K_SB16_MIX_MAX_FRAMES)
        u32Frames = M4K_SB16_MIX_MAX_FRAMES;
    sb16_mix_frames = u32Frames;
    mkrn_memset(sb16_mix_buf, 0, u32Frames * 2u * sizeof(int16_t));
}

int
mkrn_sb16_mixer_add_s16(const int16_t *pStereoLR, uint32_t u32Frames,
                        uint8_t u8GainL, uint8_t u8GainR)
{
    if (!pStereoLR || u32Frames == 0 || sb16_mix_frames == 0)
        return -1;
    if (u32Frames > sb16_mix_frames)
        u32Frames = sb16_mix_frames;
    m4k_sb16_mix_s16_stereo(sb16_mix_buf, pStereoLR, u32Frames,
                            u8GainL, u8GainR, 1);
    return 0;
}

int
mkrn_sb16_mixer_flush(uint32_t u32Rate)
{
    if (sb16_mix_frames == 0)
        return -1;
    return mkrn_sb16_play_16bit(sb16_mix_buf,
                                sb16_mix_frames * 2u * sizeof(int16_t),
                                u32Rate, true);
}

int
mkrn_sb16_beep(uint32_t u32Hz, uint32_t u32Ms)
{
    if (!sb16_present)
        return -1;
    if (u32Hz == 0)
        u32Hz = 440;
    if (u32Ms == 0)
        u32Ms = 200;

    uint32_t u32Rate = M4K_SB16_SAMPLE_RATE;
    uint32_t u32Samples = (u32Ms * u32Rate) / 1000U;
    if (u32Samples > M4K_SB16_MAX_SINGLE)
        u32Samples = M4K_SB16_MAX_SINGLE;

    uint32_t u32HalfPeriod = u32Rate / (2U * u32Hz);
    if (u32HalfPeriod == 0)
        u32HalfPeriod = 1;

    for (uint32_t i = 0; i < u32Samples; i++) {
        uint8_t u8Sample = (((i / u32HalfPeriod) & 1U) != 0)
                               ? 0x20U
                               : 0xE0U;
        sb16_dma_buf[i] = u8Sample;
    }

    if (mkrn_sb16_set_rate(u32Rate) != 0)
        return -1;

    return mkrn_sb16_play_8bit(sb16_dma_buf, u32Samples);
}

/* ── 16-band energy estimator for Now Playing live waveform ── */
static void
sb16_analyze_u8(const uint8_t *pBuf, uint32_t u32Len)
{
    if (!pBuf || u32Len == 0)
        return;
    uint32_t step = u32Len / 16u;
    if (step == 0)
        step = 1u;
    for (uint32_t b = 0; b < 16u; b++) {
        uint32_t start = (b * u32Len) / 16u;
        uint32_t end = ((b + 1u) * u32Len) / 16u;
        if (end <= start)
            end = start + 1u;
        if (end > u32Len)
            end = u32Len;
        uint32_t acc = 0;
        uint32_t cnt = 0;
        for (uint32_t i = start; i < end && cnt < 64u; i += (step > 64u ? step / 64u : 1u)) {
            int32_t v = (int32_t)pBuf[i] - 128;
            if (v < 0)
                v = -v;
            acc += (uint32_t)v;
            cnt++;
        }
        uint32_t avg = cnt ? (acc / cnt) : 0u;
        uint32_t pct = (avg * 100u) / 128u;
        if (sb16_muted)
            pct = 0u;
        else
            pct = (pct * ((uint32_t)sb16_vol_l_pct + sb16_vol_r_pct)) / 200u;
        if (pct > 100u)
            pct = 100u;
        sb16_spectrum[b] = (uint8_t)pct;
    }
    mkrn_sysbus_media_update_bands(sb16_spectrum);
}

static void
sb16_analyze_s16(const int16_t *pBuf, uint32_t u32Samples)
{
    if (!pBuf || u32Samples == 0)
        return;
    uint32_t step = u32Samples / 16u;
    if (step == 0)
        step = 1u;
    for (uint32_t b = 0; b < 16u; b++) {
        uint32_t start = (b * u32Samples) / 16u;
        uint32_t end = ((b + 1u) * u32Samples) / 16u;
        if (end <= start)
            end = start + 1u;
        if (end > u32Samples)
            end = u32Samples;
        uint32_t acc = 0;
        uint32_t cnt = 0;
        for (uint32_t i = start; i < end && cnt < 64u; i += (step > 64u ? step / 64u : 1u)) {
            int32_t v = (int32_t)pBuf[i];
            if (v < 0)
                v = -v;
            acc += (uint32_t)(v >> 8);
            cnt++;
        }
        uint32_t avg = cnt ? (acc / cnt) : 0u;
        uint32_t pct = (avg * 100u) / 128u;
        if (sb16_muted)
            pct = 0u;
        else
            pct = (pct * ((uint32_t)sb16_vol_l_pct + sb16_vol_r_pct)) / 200u;
        if (pct > 100u)
            pct = 100u;
        sb16_spectrum[b] = (uint8_t)pct;
    }
    mkrn_sysbus_media_update_bands(sb16_spectrum);
}

static void
sb16_apply_hw_volume(void)
{
    if (!sb16_present)
        return;
    uint8_t l = sb16_muted ? 0u : (uint8_t)((sb16_vol_l_pct * 15u + 50u) / 100u);
    uint8_t r = sb16_muted ? 0u : (uint8_t)((sb16_vol_r_pct * 15u + 50u) / 100u);
    (void)mkrn_sb16_set_volume(l, r);
}

int
mkrn_sb16_get_info(struct m4k_audio_info *pOut)
{
    if (!pOut)
        return -1;
    pOut->present = sb16_present ? 1u : 0u;
    pOut->vol_left = sb16_vol_l_pct;
    pOut->vol_right = sb16_vol_r_pct;
    pOut->muted = sb16_muted ? 1u : 0u;
    pOut->sample_rate = sb16_cur_rate;
    pOut->play_count = sb16_play_count;
    return 0;
}

int
mkrn_sb16_set_volume_pct(uint8_t u8LeftPct, uint8_t u8RightPct)
{
    if (u8LeftPct > 100u)
        u8LeftPct = 100u;
    if (u8RightPct > 100u)
        u8RightPct = 100u;
    sb16_vol_l_pct = u8LeftPct;
    sb16_vol_r_pct = u8RightPct;
    sb16_apply_hw_volume();
    return 0;
}

int
mkrn_sb16_set_mute(bool bMuted)
{
    sb16_muted = bMuted;
    sb16_apply_hw_volume();
    if (sb16_muted) {
        mkrn_memset(sb16_spectrum, 0, sizeof(sb16_spectrum));
        mkrn_sysbus_media_update_bands(sb16_spectrum);
    }
    return 0;
}

int
mkrn_sb16_get_spectrum(uint8_t u8Bands[16])
{
    if (!u8Bands)
        return -1;
    mkrn_memcpy(u8Bands, sb16_spectrum, 16u);
    return 0;
}

int
mkrn_sb16_play_req(const struct m4k_audio_play_req *pReq)
{
    if (!pReq || !pReq->buf || pReq->bytes == 0)
        return -1;
    uint32_t rate = pReq->sample_rate ? pReq->sample_rate : M4K_SB16_SAMPLE_RATE;
    sb16_cur_rate = rate;
    sb16_play_count++;

    if (pReq->format == M4K_AUDIO_FMT_U8_MONO ||
        pReq->format == M4K_AUDIO_FMT_U8_STEREO) {
        sb16_analyze_u8((const uint8_t *)pReq->buf, pReq->bytes);
    } else {
        sb16_analyze_s16((const int16_t *)pReq->buf, pReq->bytes >> 1);
    }

    if (!sb16_present || sb16_muted)
        return 0;

    switch (pReq->format) {
    case M4K_AUDIO_FMT_U8_MONO:
        (void)mkrn_sb16_set_rate(rate);
        return mkrn_sb16_play_8bit((const uint8_t *)pReq->buf, pReq->bytes);
    case M4K_AUDIO_FMT_U8_STEREO:
        return mkrn_sb16_play_stereo_8bit((const uint8_t *)pReq->buf,
                                          pReq->bytes, rate);
    case M4K_AUDIO_FMT_S16_MONO:
        return mkrn_sb16_play_16bit((const int16_t *)pReq->buf,
                                    pReq->bytes, rate, false);
    case M4K_AUDIO_FMT_S16_STEREO:
        return mkrn_sb16_play_16bit((const int16_t *)pReq->buf,
                                    pReq->bytes, rate, true);
    default:
        return -1;
    }
}
