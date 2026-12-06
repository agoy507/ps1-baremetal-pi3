#include "audio_driver.h"
#include "../platform/runtime.h"

#if defined(__arm__) && !defined(HOST_TEST)
#include "../platform/mailbox.h"
#include "../platform/timer.h"
#endif

namespace Platform {

namespace {

static constexpr u32 RING_MASK = AudioDriver::RING_FRAMES - 1u;

static s16  s_audio_ring[AudioDriver::RING_FRAMES * 2u] __attribute__((aligned(4)));
static u32  s_ring_head = 0u;
static u32  s_ring_tail = 0u;
static bool s_audio_ready = false;
static bool s_has_pending_right = false;
static u32  s_pending_right_val = 0u;

#if defined(__arm__) && !defined(HOST_TEST)

constexpr u32 GPIO_BASE      = BCM2837_MMIO_BASE + 0x200000u;
constexpr u32 GPIO_GPFSEL4   = GPIO_BASE + 0x10u;

constexpr u32 CM_BASE        = BCM2837_MMIO_BASE + 0x101000u;
constexpr u32 CM_PWMCTL      = CM_BASE + 0xA0u;
constexpr u32 CM_PWMDIV      = CM_BASE + 0xA4u;
constexpr u32 CM_PASSWD      = 0x5A000000u;

constexpr u32 PWM_BASE       = BCM2837_MMIO_BASE + 0x20C000u;
constexpr u32 PWM_CTL        = PWM_BASE + 0x00u;
constexpr u32 PWM_STA        = PWM_BASE + 0x04u;
constexpr u32 PWM_RNG1       = PWM_BASE + 0x10u;
constexpr u32 PWM_FIF1       = PWM_BASE + 0x18u;
constexpr u32 PWM_RNG2       = PWM_BASE + 0x20u;

constexpr u32 PWM_STA_FULL1  = 1u << 0;

constexpr u32 PWM_CTL_PWEN1  = 1u << 0;
constexpr u32 PWM_CTL_USEF1  = 1u << 5;
constexpr u32 PWM_CTL_CLRF1  = 1u << 6;
constexpr u32 PWM_CTL_PWEN2  = 1u << 8;
constexpr u32 PWM_CTL_USEF2  = 1u << 13;

#endif // defined(__arm__) && !defined(HOST_TEST)

} // namespace

u32 AudioDriver::pcm16_to_pwm(s16 sample, u32 range) {
    if (range == 0u) return 0u;
    u32 shifted = static_cast<u32>(static_cast<s32>(sample) + 32768);
    return (shifted * range) / 65535u;
}

bool AudioDriver::is_ready() {
    return s_audio_ready;
}

u32 AudioDriver::get_buffered_frames() {
    return (s_ring_head - s_ring_tail) & RING_MASK;
}

bool AudioDriver::init() {
    memset(s_audio_ring, 0, sizeof(s_audio_ring));
    s_ring_head = 0u;
    s_ring_tail = 0u;
    s_has_pending_right = false;
    s_pending_right_val = 0u;

#if defined(__arm__) && !defined(HOST_TEST)
    // GPIO 40 (PWM0 left) & GPIO 41 (PWM1 right) -> Alt0 (4) on Raspberry Pi 3 3.5mm jack
    u32 sel4 = mmio_read32(GPIO_GPFSEL4);
    sel4 &= ~((7u << 0) | (7u << 3));
    sel4 |= (4u << 0) | (4u << 3);
    mmio_write32(GPIO_GPFSEL4, sel4);

    // Stop PWM peripheral
    mmio_write32(PWM_CTL, 0u);
    timer_wait_us(10u);

    // Disable PWM clock and wait for BUSY flag to clear (PLLD SRC=6, DIVI >= 2)
    mmio_write32(CM_PWMCTL, CM_PASSWD | 0x06u);
    u64 start = timer_get_ticks_us();
    while ((mmio_read32(CM_PWMCTL) & (1u << 7)) != 0u) {
        if (static_cast<u32>(timer_get_ticks_us() - start) >= 50000u) break;
        memory_barrier();
    }

    // PLLD 500 MHz, SRC=6, DIVI=26 -> 19.230769 MHz (~44.2 kHz at range = 435; valid DIVI >= 2)
    mmio_write32(CM_PWMDIV, CM_PASSWD | (26u << 12));
    mmio_write32(CM_PWMCTL, CM_PASSWD | (1u << 4) | 0x06u);
    timer_wait_us(10u);

    mmio_write32(PWM_RNG1, PWM_AUDIO_RANGE);
    mmio_write32(PWM_RNG2, PWM_AUDIO_RANGE);
    mmio_write32(PWM_CTL, PWM_CTL_CLRF1);
    timer_wait_us(10u);

    mmio_write32(PWM_CTL, PWM_CTL_PWEN1 | PWM_CTL_USEF1 | PWM_CTL_PWEN2 | PWM_CTL_USEF2);
    s_audio_ready = true;
    return true;
#else
    s_audio_ready = true;
    return true;
#endif
}

void AudioDriver::service() {
    if (!s_audio_ready) return;

#if defined(__arm__) && !defined(HOST_TEST)
    if (s_has_pending_right) {
        if ((mmio_read32(PWM_STA) & PWM_STA_FULL1) != 0u) {
            return;
        }
        mmio_write32(PWM_FIF1, s_pending_right_val);
        s_has_pending_right = false;
        s_ring_tail = (s_ring_tail + 1u) & RING_MASK;
    }

    while (s_ring_tail != s_ring_head) {
        if ((mmio_read32(PWM_STA) & PWM_STA_FULL1) != 0u) {
            break;
        }
        u32 left  = pcm16_to_pwm(s_audio_ring[s_ring_tail * 2u + 0u], PWM_AUDIO_RANGE);
        u32 right = pcm16_to_pwm(s_audio_ring[s_ring_tail * 2u + 1u], PWM_AUDIO_RANGE);
        mmio_write32(PWM_FIF1, left);

        // Keep L/R pairs atomic if FIFO hit capacity after writing the left word
        u64 wait_start = timer_get_ticks_us();
        while ((mmio_read32(PWM_STA) & PWM_STA_FULL1) != 0u) {
            if (static_cast<u32>(timer_get_ticks_us() - wait_start) >= 40u) {
                break;
            }
            memory_barrier();
        }
        if ((mmio_read32(PWM_STA) & PWM_STA_FULL1) != 0u) {
            s_pending_right_val = right;
            s_has_pending_right = true;
            break;
        }
        mmio_write32(PWM_FIF1, right);
        s_ring_tail = (s_ring_tail + 1u) & RING_MASK;
    }
#endif
}

void AudioDriver::output_samples(const s16* samples, u32 frame_count) {
    if (!samples || frame_count == 0u || !s_audio_ready) return;

    for (u32 i = 0; i < frame_count; ++i) {
        u32 next_head = (s_ring_head + 1u) & RING_MASK;
        if (next_head == s_ring_tail) {
            s_ring_tail = (s_ring_tail + 1u) & RING_MASK;
        }
        s_audio_ring[s_ring_head * 2u + 0u] = samples[i * 2u + 0u];
        s_audio_ring[s_ring_head * 2u + 1u] = samples[i * 2u + 1u];
        s_ring_head = next_head;
    }

    service();
}

} // namespace Platform
