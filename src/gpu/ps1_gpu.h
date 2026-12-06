#ifndef PS1_GPU_H
#define PS1_GPU_H

#include "../types.h"
#include "gpu_raster.h"

namespace PS1 {
    class PS1IRQ;
}

#define VRAM_WIDTH  1024
#define VRAM_HEIGHT 512
#define VRAM_SIZE   (VRAM_WIDTH * VRAM_HEIGHT) // 1MB 16-bit VRAM

class PS1GPU
{
public:
    PS1GPU();
    ~PS1GPU() = default;

    void reset();
    void connect_irq(PS1::PS1IRQ* irq) { m_irq = irq; }

    // I/O Register reads & writes ($1F801810 / $1F801814)
    u32  read_gpuread();
    u32  read_gpustat();
    void write_gp0(u32 val);
    void write_gp1(u32 val);
    void on_vblank();

    // Get pointer to current display framebuffer inside VRAM
    const u16* get_display_buffer() const;
    const u16* get_vram() const { return s_vram; }

    u32 get_display_width() const   { return m_display_width; }
    u32 get_display_height() const  { return m_display_height; }
    u32 get_display_start_x() const { return m_display_start_x; }
    u32 get_display_start_y() const { return m_display_start_y; }
    bool is_display_disabled() const { return (m_gpustat & (1u << 23)) != 0u; }
    bool is_24bit_mode() const       { return (m_gpustat & (1u << 21)) != 0u; }
    u64 get_gp0_count() const       { return m_gp0_executed; }

private:
    enum class GP0Mode {
        Command,
        Polyline,
        CpuToVram
    };

    static u16 s_vram[VRAM_SIZE] __attribute__((aligned(4)));

    PS1::PS1IRQ* m_irq;
    PS1GPU_Raster::GPUEnv m_env;

    u32  m_gpustat;
    u32  m_gpuread;
    u32  m_display_start_x;
    u32  m_display_start_y;
    u32  m_display_width;
    u32  m_display_height;
    u32  m_dma_dir;

    // GP0 Command FIFO processing
    GP0Mode m_gp0_mode;
    u32  m_gp0_cmd_words[16];
    u32  m_gp0_cmd_count;
    u32  m_gp0_words_remaining;
    u64  m_gp0_executed;

    // Polyline streaming state
    bool m_poly_gouraud;
    bool m_poly_semi;
    bool m_poly_has_prev;
    bool m_poly_waiting_coord;
    PS1GPU_Raster::Vertex m_poly_prev;
    u32  m_poly_pending_color;

    // CPU<->VRAM pixel transfer state
    u32  m_xfer_x;
    u32  m_xfer_y;
    u32  m_xfer_w;
    u32  m_xfer_h;
    u32  m_xfer_cur_x;
    u32  m_xfer_cur_y;
    u32  m_xfer_words_left;

    u32  get_gp0_extra_words(u8 opcode) const;
    void execute_gp0_command();
    void handle_polyline_word(u32 val);
    void handle_cpu_to_vram_word(u32 val);
    void execute_gp0_polygon(u8 opcode);
    void execute_gp0_line(u8 opcode);
    void execute_gp0_rect(u8 opcode);
    void execute_gp0_env(u8 opcode, u32 word);
    void execute_gp1_command(u32 cmd);
    void soft_reset_gp1();
    void update_gpustat_dma();

    PS1GPU_Raster::Vertex parse_vertex(u32 color24, u32 xy_word, u32 uv_word) const;
};

#endif // PS1_GPU_H
