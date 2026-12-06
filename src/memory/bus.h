#ifndef BUS_H
#define BUS_H

#include "../types.h"

#define RAM_SIZE        (2 * 1024 * 1024)   // 2MB PS1 Main RAM
#define SCRATCHPAD_SIZE 1024                // 1KB Fast Scratchpad
#define BIOS_SIZE       (512 * 1024)        // 512KB PS1 BIOS ROM

class PS1GPU;
namespace PS1 {
    class PS1DMA;
    class PS1IRQ;
    class PS1Timers;
    class PS1CDROM;
    class PS1SPU;
    class PS1MDEC;
    class PS1Pad;
    class PS1MemCard;
}

class PS1Bus
{
public:
    PS1Bus();
    ~PS1Bus() = default;

    void reset();
    bool load_bios(const u8* bios_data, u32 size);

    u8  read8(u32 addr);
    u16 read16(u32 addr);
    u32 read32(u32 addr);

    void write8(u32 addr, u8 val);
    void write16(u32 addr, u16 val);
    void write32(u32 addr, u32 val);

    void connect_gpu(PS1GPU* gpu);
    void connect_dma(PS1::PS1DMA* dma)     { m_dma = dma; }
    void connect_irq(PS1::PS1IRQ* irq);
    void connect_timers(PS1::PS1Timers* t) { m_timers = t; }
    void connect_cdrom(PS1::PS1CDROM* cd)  { m_cdrom = cd; }
    void connect_spu(PS1::PS1SPU* spu)     { m_spu = spu; }
    void connect_mdec(PS1::PS1MDEC* mdec)  { m_mdec = mdec; }
    void connect_pad(PS1::PS1Pad* pad)     { m_pads[0] = pad; }
    void connect_pad(u32 port, PS1::PS1Pad* pad) {
        if (port < 2u) {
            m_pads[port] = pad;
        }
    }
    void connect_memcard(u32 port, PS1::PS1MemCard* mc) {
        if (port < 2u) {
            m_memcards[port] = mc;
        }
    }

    PS1GPU*           get_gpu()   { return m_gpu; }
    PS1::PS1IRQ*      get_irq()   { return m_irq; }
    PS1::PS1CDROM*    get_cdrom() { return m_cdrom; }
    PS1::PS1SPU*      get_spu()   { return m_spu; }
    bool              is_irq_pending() const;

    u8* get_ram()       { return s_ram; }
    u8* get_bios()      { return s_bios; }
    u8  get_post_code() const { return m_post_code; }

private:
    static u8 s_ram[RAM_SIZE] __attribute__((aligned(4)));
    static u8 s_scratchpad[SCRATCHPAD_SIZE] __attribute__((aligned(4)));
    static u8 s_bios[BIOS_SIZE] __attribute__((aligned(4)));

    bool m_bios_loaded;
    PS1GPU*         m_gpu;
    PS1::PS1DMA*    m_dma;
    PS1::PS1IRQ*    m_irq;
    PS1::PS1Timers* m_timers;
    PS1::PS1CDROM*  m_cdrom;
    PS1::PS1SPU*     m_spu;
    PS1::PS1MDEC*    m_mdec;
    PS1::PS1Pad*     m_pads[2];
    PS1::PS1MemCard* m_memcards[2];

    // Platform/IO housekeeping registers
    u32 m_mem_ctrl[9];
    u32 m_ram_size;
    u32 m_cache_ctrl;
    u8  m_post_code;

    // SIO0 (Joypad & Memory Card) minimal state
    u16  m_joy_mode;
    u16  m_joy_ctrl;
    u16  m_joy_baud;
    u8   m_joy_rx_byte;
    u8   m_sio_device;
    bool m_joy_has_rx;
    bool m_joy_ack;
    bool m_joy_irq;

    u8   read_io8(u32 paddr);
    u16  read_io16(u32 paddr);
    u32  read_io32(u32 paddr);
    void write_io8(u32 paddr, u8 val);
    void write_io16(u32 paddr, u16 val);
    void write_io32(u32 paddr, u32 val);

    // Physical address masking for KUSEG/KSEG0/KSEG1 without folding unmapped KSEG2/invalid prefixes
    static inline u32 mask_address(u32 addr) {
        static constexpr u32 kRegionMask[8] = {
            0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu,
            0x7FFFFFFFu, 0x1FFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu
        };
        return addr & kRegionMask[addr >> 29];
    }
};

#endif // BUS_H
