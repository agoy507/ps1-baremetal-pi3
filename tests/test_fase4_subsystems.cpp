#include <cstdio>
#include <cstring>
#include <vector>

#include "../src/types.h"
#include "../src/memory/bus.h"
#include "../src/dma/ps1_dma.h"
#include "../src/irq/ps1_irq.h"
#include "../src/cdrom/ps1_cdrom.h"
#include "../src/cdrom/iso_reader.h"
#include "../src/spu/ps1_spu.h"
#include "../src/spu/audio_driver.h"
#include "../src/pad/ps1_pad.h"
#include "../src/pad/ps1_memcard.h"
#include "../src/storage/sd_driver.h"
#include "../src/storage/fat32.h"

static int g_failures = 0;

#define CHECK_EQ(actual, expected, msg) do { \
    u64 _a = static_cast<u64>(actual); \
    u64 _e = static_cast<u64>(expected); \
    if (_a != _e) { \
        std::printf("[FAIL] %s:%d (%s): got 0x%llx, expected 0x%llx\n", \
                    __FILE__, __LINE__, (msg), \
                    static_cast<unsigned long long>(_a), \
                    static_cast<unsigned long long>(_e)); \
        g_failures++; \
    } \
} while (0)

#define CHECK_TRUE(cond, msg) do { \
    if (!(cond)) { \
        std::printf("[FAIL] %s:%d (%s): condition false\n", __FILE__, __LINE__, (msg)); \
        g_failures++; \
    } \
} while (0)

struct MockDisk {
    std::vector<u8> sectors;

    explicit MockDisk(u32 count) : sectors(count * 512u, 0u) {}

    static void wr16(u8* p, u16 v) {
        p[0] = static_cast<u8>(v & 0xFFu);
        p[1] = static_cast<u8>(v >> 8);
    }

    static void wr32(u8* p, u32 v) {
        p[0] = static_cast<u8>(v & 0xFFu);
        p[1] = static_cast<u8>((v >> 8) & 0xFFu);
        p[2] = static_cast<u8>((v >> 16) & 0xFFu);
        p[3] = static_cast<u8>((v >> 24) & 0xFFu);
    }

    static bool read_cb(u32 lba, u8* buf, void* ctx) {
        MockDisk* d = static_cast<MockDisk*>(ctx);
        if ((lba + 1u) * 512u > d->sectors.size()) return false;
        std::memcpy(buf, &d->sectors[lba * 512u], 512u);
        return true;
    }

    static bool write_cb(u32 lba, const u8* buf, void* ctx) {
        MockDisk* d = static_cast<MockDisk*>(ctx);
        if ((lba + 1u) * 512u > d->sectors.size()) return false;
        std::memcpy(&d->sectors[lba * 512u], buf, 512u);
        return true;
    }

    void write_dirent(u32 lba, u32 slot, const char sfn[11], u8 attr, u32 cluster, u32 size) {
        u8* e = &sectors[lba * 512u + slot * 32u];
        std::memcpy(e, sfn, 11u);
        e[11] = attr;
        wr16(&e[20], static_cast<u16>(cluster >> 16));
        wr16(&e[26], static_cast<u16>(cluster & 0xFFFFu));
        wr32(&e[28], size);
    }
};

static void test_cdrom_disc_stream_and_dma3()
{
    const char cue[] =
        "FILE \"roms\\\\Tekken 3 (USA) (Track 1).bin\" BINARY\r\n"
        "  TRACK 01 MODE2/2352\r\n"
        "    INDEX 01 00:00:00\r\n";
    char parsed[128] = {};
    CHECK_TRUE(PS1::ISOReader::parse_cue_bin_filename(cue, static_cast<u32>(std::strlen(cue)), parsed, sizeof(parsed)),
               "Parse CUE BIN filename");
    CHECK_TRUE(std::strcmp(parsed, "Tekken 3 (USA) (Track 1).bin") == 0, "Stripped folder prefix from CUE filename");

    CHECK_EQ(PS1::ISOReader::bcd_to_dec(0x19u), 19u, "BCD 0x19 -> 19");
    CHECK_EQ(PS1::ISOReader::dec_to_bcd(45u), 0x45u, "DEC 45 -> 0x45");
    CHECK_EQ(PS1::ISOReader::msf_to_lba(0u, 2u, 16u), 16u, "00:02:16 -> LBA 16");
    u8 rm = 0, rs = 0, rf = 0;
    PS1::ISOReader::lba_to_msf(16u, rm, rs, rf);
    CHECK_TRUE(rm == 0u && rs == 2u && rf == 16u, "LBA 16 -> 00:02:16");

    static PS1Bus bus;
    static PS1::PS1DMA dma;
    static PS1::PS1IRQ irq;
    static PS1::PS1CDROM cdrom;
    static PS1::CDDiscImage disc;

    bus.reset();
    dma.reset();
    irq.reset();
    cdrom.reset();
    bus.connect_dma(&dma);
    bus.connect_irq(&irq);
    bus.connect_cdrom(&cdrom);
    cdrom.connect_disc(&disc);

    // 1. No-disc GetID must still return INT3 then INT5 (BIOS compatibility)
    bus.write8(0x1F801800u, 1u);
    bus.write8(0x1F801802u, 0x1Fu); // enable all CDROM INTs
    bus.write8(0x1F801800u, 0u);
    bus.write8(0x1F801801u, 0x1Au); // GetID
    CHECK_EQ(bus.read8(0x1F801801u), PS1::STATUS_MOTOR_ON, "No-disc GetID INT3 status");
    bus.write8(0x1F801800u, 1u);
    CHECK_EQ(bus.read8(0x1F801803u) & 0x1Fu, 0x03u, "No-disc GetID INT3");
    bus.write8(0x1F801803u, 0x07u);
    cdrom.step(20000u, irq);
    CHECK_EQ(bus.read8(0x1F801803u) & 0x1Fu, 0x05u, "No-disc GetID INT5 error");
    CHECK_EQ(bus.read8(0x1F801801u), PS1::STATUS_ID_ERR, "No-disc INT5 status byte");
    bus.write8(0x1F801803u, 0x07u);

    // 2. Mount 20 raw Mode2/2352 sectors and place ISO9660 header at LBA 16
    std::vector<u8> raw_disc(20u * 2352u, 0u);
    for (u32 lba = 0; lba < 20u; ++lba) {
        u8* sec = &raw_disc[lba * 2352u];
        sec[0] = 0x00u;
        for (u32 b = 1u; b <= 10u; ++b) sec[b] = 0xFFu;
        sec[11] = 0x00u;
        sec[15] = 0x02u; // Mode 2
    }
    u8* lba16 = &raw_disc[16u * 2352u + 24u];
    lba16[0] = 0x01u;
    std::memcpy(&lba16[1], "CD001", 5u);
    for (u32 i = 6u; i < 2048u; ++i) {
        lba16[i] = static_cast<u8>((i * 13u + 7u) & 0xFFu);
    }
    u8* lba17 = &raw_disc[17u * 2352u + 24u];
    lba17[0] = 0x34u;
    lba17[1] = 0x12u;

    CHECK_TRUE(disc.mount_memory(raw_disc.data(), static_cast<u32>(raw_disc.size()), true), "Mount raw 2352 image");
    CHECK_EQ(disc.get_sector_count(), 20u, "Mounted sector count");

    // GetID with mounted disc -> INT2 'SCEA'
    bus.write8(0x1F801800u, 0u);
    bus.write8(0x1F801801u, 0x1Au);
    bus.write8(0x1F801800u, 1u);
    CHECK_EQ(bus.read8(0x1F801803u) & 0x1Fu, 0x03u, "Disc GetID INT3");
    bus.write8(0x1F801803u, 0x07u);
    cdrom.step(20000u, irq);
    CHECK_EQ(bus.read8(0x1F801803u) & 0x1Fu, 0x02u, "Disc GetID INT2");
    u8 id_resp[8] = {};
    for (u32 i = 0; i < 8u; ++i) id_resp[i] = bus.read8(0x1F801801u);
    CHECK_EQ(id_resp[4], 'S', "Disc GetID region 'S'");
    CHECK_EQ(id_resp[5], 'C', "Disc GetID region 'C'");
    CHECK_EQ(id_resp[6], 'E', "Disc GetID region 'E'");
    CHECK_EQ(id_resp[7], 'A', "Disc GetID region 'A'");
    bus.write8(0x1F801803u, 0x07u);

    // Setloc (00:02:16 -> LBA 16) + ReadN -> INT1 + BFRD + DMA3 -> PS1 RAM
    bus.write8(0x1F801800u, 0u);
    bus.write8(0x1F801802u, 0x00u);
    bus.write8(0x1F801802u, 0x02u);
    bus.write8(0x1F801802u, 0x16u);
    bus.write8(0x1F801801u, 0x02u); // Setloc
    bus.write8(0x1F801800u, 1u);
    bus.write8(0x1F801803u, 0x07u); // Ack INT3

    bus.write8(0x1F801800u, 0u);
    bus.write8(0x1F801801u, 0x06u); // ReadN
    bus.write8(0x1F801800u, 1u);
    bus.write8(0x1F801803u, 0x07u); // Ack INT3

    cdrom.step(50000u, irq);
    CHECK_EQ(bus.read8(0x1F801803u) & 0x1Fu, 0x01u, "ReadN fires INT1 sector ready");
    bus.write8(0x1F801803u, 0x07u); // Ack INT1

    // Enable BFRD -> check DRQSTS bit 6 -> DMA3 512 words to RAM 0x10000
    bus.write8(0x1F801800u, 0u);
    bus.write8(0x1F801803u, 0x80u);
    CHECK_TRUE((bus.read8(0x1F801800u) & (1u << 6)) != 0u, "CDROM DRQSTS set after BFRD");

    bus.write32(0x1F8010F0u, 0x0765C321u); // Enable DMA Ch3
    bus.write32(0x1F8010B0u, 0x00010000u); // Ch3 MADR = 0x10000
    bus.write32(0x1F8010B4u, 512u);        // 512 words = 2048 bytes
    bus.write32(0x1F8010B8u, 0x11000000u); // Start Ch3 CDROM -> RAM

    const u8* ram = bus.get_ram() + 0x10000u;
    CHECK_EQ(ram[0], 0x01u, "DMA3 ISO9660 volume type");
    CHECK_TRUE(PS1::ISOReader::parse_iso_header(ram), "DMA3 transferred CD001 signature");
    for (u32 i = 6u; i < 2048u; ++i) {
        u8 exp = static_cast<u8>((i * 13u + 7u) & 0xFFu);
        if (ram[i] != exp) {
            CHECK_EQ(ram[i], exp, "DMA3 byte mismatch");
            break;
        }
    }

    // Stream next sector (LBA 17) and verify 16-bit CPU halfword read from 0x1F801802
    bus.write8(0x1F801800u, 0u);
    bus.write8(0x1F801803u, 0x00u); // clear BFRD
    cdrom.step(50000u, irq);
    bus.write8(0x1F801800u, 1u);
    CHECK_EQ(bus.read8(0x1F801803u) & 0x1Fu, 0x01u, "LBA 17 ReadN INT1");
    bus.write8(0x1F801803u, 0x07u);
    bus.write8(0x1F801800u, 0u);
    bus.write8(0x1F801803u, 0x80u);
    CHECK_EQ(bus.read16(0x1F801802u), 0x1234u, "16-bit CPU read from CDROM Data FIFO");

    disc.unmount();
}

static void test_spu_dma4_brr_adpcm_and_pwm()
{
    static PS1Bus bus;
    static PS1::PS1DMA dma;
    static PS1::PS1IRQ irq;
    static PS1::PS1SPU spu;

    bus.reset();
    dma.reset();
    irq.reset();
    spu.reset();
    bus.connect_dma(&dma);
    bus.connect_irq(&irq);
    bus.connect_spu(&spu);

    // Build 16-byte BRR block: filter=0, shift=2 (scaled +3*1024 = +3072), flags=3 (end+repeat)
    u8 brr[16] = {};
    brr[0] = 0x02u;
    brr[1] = 0x03u;
    for (u32 i = 2u; i < 16u; ++i) brr[i] = 0x33u;

    for (u32 w = 0; w < 4u; ++w) {
        u32 word = static_cast<u32>(brr[w * 4u + 0u]) |
                   (static_cast<u32>(brr[w * 4u + 1u]) << 8) |
                   (static_cast<u32>(brr[w * 4u + 2u]) << 16) |
                   (static_cast<u32>(brr[w * 4u + 3u]) << 24);
        bus.write32(0x00020000u + w * 4u, word);
    }

    // DMA4 upload RAM -> SPU RAM at 0x1000 (transfer reg = 0x0200)
    bus.write32(0x1F8010F0u, 0x07684321u); // Enable DMA Ch4
    bus.write16(0x1F801DA6u, 0x0200u);
    bus.write32(0x1F8010C0u, 0x00020000u);
    bus.write32(0x1F8010C4u, (1u << 16) | 4u);
    bus.write32(0x1F8010C8u, 0x01000001u); // RAM -> SPU

    for (u32 i = 0; i < 16u; ++i) {
        if (spu.get_ram()[0x1000u + i] != brr[i]) {
            CHECK_EQ(spu.get_ram()[0x1000u + i], brr[i], "DMA4 SPU RAM mismatch");
            break;
        }
    }

    // Read back via DMA4 SPU -> RAM
    bus.write16(0x1F801DA6u, 0x0200u);
    bus.write32(0x1F8010C0u, 0x00021000u);
    bus.write32(0x1F8010C4u, (1u << 16) | 4u);
    bus.write32(0x1F8010C8u, 0x01000000u); // SPU -> RAM
    for (u32 i = 0; i < 16u; ++i) {
        if (bus.read8(0x00021000u + i) != brr[i]) {
            CHECK_EQ(bus.read8(0x00021000u + i), brr[i], "DMA4 SPU read-back mismatch");
            break;
        }
    }

    // Configure Voice 0 & trigger KEY_ON
    bus.write16(0x1F801C00u, 0x3FFFu); // Vol L max positive
    bus.write16(0x1F801C02u, 0x3FFFu); // Vol R max positive
    bus.write16(0x1F801C04u, 0x1000u); // Pitch 1.0x (44.1 kHz)
    bus.write16(0x1F801C06u, 0x0200u); // Start addr = 0x1000
    bus.write16(0x1F801DAAu, 0xC000u); // SPU Enable + Unmute
    bus.write16(0x1F801D88u, 0x0001u); // KEY_ON voice 0

    s16 pcm[64 * 2] = {};
    spu.generate_samples(pcm, 64u);
    CHECK_TRUE(pcm[0] > 100 && pcm[1] > 100, "SPU BRR decoded positive stereo output");
    CHECK_TRUE((bus.read16(0x1F801D9Cu) & 0x0001u) != 0u, "SPU ENDX bit 0 set on loop/end block");

    // KEY_OFF decays voice amplitude to 0 cleanly
    bus.write16(0x1F801D8Cu, 0x0001u);
    s16 tail[256 * 2] = {};
    spu.generate_samples(tail, 256u);
    CHECK_EQ(tail[255 * 2 + 0], 0, "KEY_OFF decays voice L to silence");
    CHECK_EQ(tail[255 * 2 + 1], 0, "KEY_OFF decays voice R to silence");

    // 4-voice max-volume saturation check (4 * 28672 * 32766 > INT32_MAX without s64)
    u8 loud_brr[16] = {};
    loud_brr[0] = 0x00u; // shift=0, filter=0
    loud_brr[1] = 0x03u; // end + repeat
    for (u32 i = 2u; i < 16u; ++i) loud_brr[i] = 0x77u;
    bus.write16(0x1F801DA6u, 0x0400u); // SPU addr 0x2000
    for (u32 w = 0; w < 8u; ++w) {
        u16 half = static_cast<u16>(loud_brr[w * 2u]) |
                   (static_cast<u16>(loud_brr[w * 2u + 1u]) << 8);
        bus.write16(0x1F801DA8u, half);
    }
    for (u32 vi = 1u; vi <= 4u; ++vi) {
        u32 base = 0x1F801C00u + vi * 0x10u;
        bus.write16(base + 0x00u, 0x3FFFu);
        bus.write16(base + 0x02u, 0x3FFFu);
        bus.write16(base + 0x04u, 0x1000u);
        bus.write16(base + 0x06u, 0x0400u);
    }
    bus.write16(0x1F801D88u, 0x001Eu); // KEY_ON voices 1..4
    s16 loud_pcm[16 * 2] = {};
    spu.generate_samples(loud_pcm, 16u);
    CHECK_EQ(loud_pcm[0], 32767, "SPU 4-voice s64 mix saturates positive L");
    CHECK_EQ(loud_pcm[1], 32767, "SPU 4-voice s64 mix saturates positive R");

    // AudioDriver ring buffer & PWM scaling boundaries
    CHECK_TRUE(Platform::AudioDriver::init(), "AudioDriver init");
    CHECK_EQ(Platform::AudioDriver::get_buffered_frames(), 0u, "AudioDriver ring initially empty");
    Platform::AudioDriver::output_samples(loud_pcm, 16u);
    CHECK_EQ(Platform::AudioDriver::get_buffered_frames(), 16u, "AudioDriver ring enqueues frames");

    CHECK_EQ(Platform::AudioDriver::pcm16_to_pwm(-32768), 0u, "PWM min sample -> 0");
    CHECK_EQ(Platform::AudioDriver::pcm16_to_pwm(32767), Platform::AudioDriver::PWM_AUDIO_RANGE, "PWM max sample -> range");
    u32 mid = Platform::AudioDriver::pcm16_to_pwm(0);
    CHECK_TRUE(mid >= 217u && mid <= 218u, "PWM zero sample -> ~half range");
}

static u8 sio_tx_byte(PS1Bus& bus, u8 val, bool* out_ack = nullptr)
{
    bus.write8(0x1F801040u, val);
    u16 stat = bus.read16(0x1F801044u);
    if (out_ack) {
        *out_ack = (stat & 0x0080u) != 0u;
    }
    return bus.read8(0x1F801040u);
}

static void test_memcard_sio0_protocol_and_fat32_flush()
{
    // Format 4096-sector (2 MB) FAT32 mock SD disk with /memcard/memcard1.mcr (128 KB = 64 clusters)
    MockDisk disk(4096u);
    constexpr u32 kPartLba = 2048u;
    constexpr u32 kResSecs = 32u;
    constexpr u32 kFatSecs = 16u;
    constexpr u32 kFatLba  = kPartLba + kResSecs;     // 2080
    constexpr u32 kDataLba = kFatLba + 2u * kFatSecs; // 2112
    constexpr u32 kSpc     = 4u;                      // 2048 B / cluster
    auto cl_lba = [&](u32 c) { return kDataLba + (c - 2u) * kSpc; };

    disk.sectors[446 + 4] = 0x0Cu;
    MockDisk::wr32(&disk.sectors[446 + 8], kPartLba);
    MockDisk::wr32(&disk.sectors[446 + 12], 2048u);
    MockDisk::wr16(&disk.sectors[510], 0xAA55u);

    u8* vbr = &disk.sectors[kPartLba * 512u];
    MockDisk::wr16(&vbr[11], 512u);
    vbr[13] = static_cast<u8>(kSpc);
    MockDisk::wr16(&vbr[14], kResSecs);
    vbr[16] = 2u;
    MockDisk::wr32(&vbr[32], 2048u);
    MockDisk::wr32(&vbr[36], kFatSecs);
    MockDisk::wr32(&vbr[44], 2u);
    MockDisk::wr16(&vbr[510], 0xAA55u);

    u8* fat = &disk.sectors[kFatLba * 512u];
    MockDisk::wr32(&fat[0 * 4u], 0x0FFFFFF8u);
    MockDisk::wr32(&fat[1 * 4u], 0x0FFFFFFFu);
    MockDisk::wr32(&fat[2 * 4u], 0x0FFFFFFFu); // root dir
    MockDisk::wr32(&fat[3 * 4u], 0x0FFFFFFFu); // memcard dir
    // Contiguous chain clusters 4..67 (64 clusters * 2048 = 131072 bytes)
    for (u32 c = 4u; c < 67u; ++c) {
        MockDisk::wr32(&fat[c * 4u], c + 1u);
    }
    MockDisk::wr32(&fat[67 * 4u], 0x0FFFFFFFu);

    disk.write_dirent(cl_lba(2u), 0u, "MEMCARD    ", 0x10u, 3u, 0u);
    disk.write_dirent(cl_lba(3u), 0u, "MEMCARD1MCR", 0x20u, 4u, PS1::MEMCARD_SIZE);

    // Format frame 0 ('MC' + XOR checksum) directly inside cluster 4 on disk
    u8* mc_disk = &disk.sectors[cl_lba(4u) * 512u];
    mc_disk[0] = 0x4Du;
    mc_disk[1] = 0x43u;
    mc_disk[127] = static_cast<u8>(0x4Du ^ 0x43u);

    Platform::SDDriver::set_mock_backend(MockDisk::read_cb, MockDisk::write_cb, &disk);
    CHECK_TRUE(Platform::FAT32Reader::mount(), "Mount FAT32 for MemCard test");

    static PS1Bus bus;
    static PS1::PS1Pad pad1;
    static PS1::PS1MemCard mc1;
    static u8 mc_ram[PS1::MEMCARD_SIZE];

    bus.reset();
    pad1.reset();
    mc1.attach_buffer(mc_ram);
    CHECK_TRUE(mc1.load_from_fat32("memcard/memcard1.mcr"), "Load 128 KB memcard1.mcr from FAT32");
    bus.connect_pad(0u, &pad1);
    bus.connect_memcard(0u, &mc1);

    // 1. SIO0 MemCard Read Sector 0 (0x81, 0x52)
    bool ack = false;
    bus.write16(0x1F80104Au, 0x0003u); // Select Port 0
    CHECK_EQ(sio_tx_byte(bus, 0x81u, &ack), 0xFFu, "MC Read byte 0"); CHECK_TRUE(ack, "MC ACK 0");
    CHECK_EQ(sio_tx_byte(bus, 0x52u, &ack), 0x08u, "MC Read flag"); CHECK_TRUE(ack, "MC ACK 1");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x5Au, "MC ID 1");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x5Du, "MC ID 2");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x00u, "MC MSB");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x00u, "MC LSB");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x5Cu, "MC CmdAck 1");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x5Du, "MC CmdAck 2");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x00u, "MC Confirm MSB");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x00u, "MC Confirm LSB");
    u8 rd[128] = {};
    for (u32 i = 0; i < 128u; ++i) rd[i] = sio_tx_byte(bus, 0x00u);
    CHECK_EQ(rd[0], 'M', "MC frame 0 'M'");
    CHECK_EQ(rd[1], 'C', "MC frame 0 'C'");
    // XOR over all 128 frame bytes (including byte 127 frame checksum 0x0E) yields 0x00
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x00u, "MC read checksum");
    CHECK_EQ(sio_tx_byte(bus, 0x00u, &ack), 0x47u, "MC read status 'G'");
    CHECK_TRUE(!ack, "No ACK after final MC read byte");
    bus.write16(0x1F80104Au, 0x0000u); // Deselect

    // 2. SIO0 MemCard Write Sector 16: bad checksum must reply 'N' (0x4E) and NOT mark dirty
    bus.write16(0x1F80104Au, 0x0003u);
    sio_tx_byte(bus, 0x81u);
    sio_tx_byte(bus, 0x57u);
    sio_tx_byte(bus, 0x00u);
    sio_tx_byte(bus, 0x00u);
    sio_tx_byte(bus, 0x00u); // MSB = 0
    sio_tx_byte(bus, 0x10u); // LSB = 16
    for (u32 i = 0; i < 128u; ++i) sio_tx_byte(bus, 0xAAu);
    sio_tx_byte(bus, 0x00u); // Wrong checksum (expected 0x10)
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x5Cu, "MC Write CmdAck 1");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x5Du, "MC Write CmdAck 2");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x4Eu, "MC bad checksum rejected 'N'");
    CHECK_TRUE(!mc1.is_dirty(), "Rejected write leaves card clean");
    bus.write16(0x1F80104Au, 0x0000u);

    // 3. Valid write to Sector 16 -> commit -> flush_to_fat32 -> verify on mock SD disk
    u8 payload[128];
    u8 chk = 0x00u ^ 0x10u;
    for (u32 i = 0; i < 128u; ++i) {
        payload[i] = static_cast<u8>((i * 5u + 3u) & 0xFFu);
        chk ^= payload[i];
    }
    bus.write16(0x1F80104Au, 0x0003u);
    sio_tx_byte(bus, 0x81u);
    sio_tx_byte(bus, 0x57u);
    sio_tx_byte(bus, 0x00u);
    sio_tx_byte(bus, 0x00u);
    sio_tx_byte(bus, 0x00u);
    sio_tx_byte(bus, 0x10u);
    for (u32 i = 0; i < 128u; ++i) sio_tx_byte(bus, payload[i]);
    sio_tx_byte(bus, chk);
    sio_tx_byte(bus, 0x00u);
    sio_tx_byte(bus, 0x00u);
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x47u, "MC valid write accepted 'G'");
    CHECK_TRUE(mc1.is_dirty(), "Valid write marks dirty sector");
    bus.write16(0x1F80104Au, 0x0000u);

    // 4. Verify SIO0 GetID (0x53) right after valid write sees flag bit 3 cleared (0x00)
    bus.write16(0x1F80104Au, 0x0003u);
    sio_tx_byte(bus, 0x81u);
    CHECK_EQ(sio_tx_byte(bus, 0x53u), 0x00u, "MC GetID flag cleared after write");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x5Au, "GetID 0x5A");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x5Du, "GetID 0x5D");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x5Cu, "GetID 0x5C");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x5Du, "GetID 0x5D");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x04u, "GetID 0x04");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x00u, "GetID 0x00");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x00u, "GetID 0x00");
    CHECK_EQ(sio_tx_byte(bus, 0x00u), 0x80u, "GetID 0x80");
    bus.write16(0x1F80104Au, 0x0000u);

    CHECK_TRUE(mc1.flush_to_fat32(), "Flush dirty memcard sector to FAT32");
    CHECK_TRUE(!mc1.is_dirty(), "Card clean after flush");

    // Reload fresh from FAT32 and verify Sector 16 (offset 2048 -> cluster 5 byte 0) persisted
    static u8 mc_verify[PS1::MEMCARD_SIZE];
    mc1.attach_buffer(mc_verify);
    CHECK_TRUE(mc1.load_from_fat32("memcard/memcard1.mcr"), "Reload memcard1.mcr from FAT32");
    CHECK_EQ(mc_verify[2048u + 0u], payload[0], "Persisted save byte 0 matches");
    CHECK_EQ(mc_verify[2048u + 127u], payload[127], "Persisted save byte 127 matches");

    Platform::FAT32Reader::unmount();
    Platform::SDDriver::clear_mock_backend();
}

static void test_bugfix_regressions_fase4()
{
    static PS1Bus bus;
    static PS1::PS1DMA dma;
    static PS1::PS1IRQ irq;
    static PS1::PS1CDROM cdrom;
    static PS1::CDDiscImage disc;
    static PS1::PS1SPU spu;
    static PS1::PS1Pad pad;

    bus.reset();
    dma.reset();
    irq.reset();
    cdrom.reset();
    spu.reset();
    pad.reset();
    bus.connect_dma(&dma);
    bus.connect_irq(&irq);
    bus.connect_cdrom(&cdrom);
    bus.connect_spu(&spu);
    bus.connect_pad(0u, &pad);
    cdrom.connect_disc(&disc);

    // 1. SIO0 IRQ7 triggers when JOY_CTRL bit 12 is set, and last byte of Digital Pad has no ACK
    CHECK_TRUE(!pad.is_analog(), "PS1Pad defaults to digital mode (0x41)");
    bool ack = false;
    bus.write16(0x1F80104Au, 0x1003u); // Select port 0 + ACK IRQ Enable (bit 12)
    CHECK_EQ(sio_tx_byte(bus, 0x01u, &ack), 0xFFu, "Pad byte 0");
    CHECK_TRUE(ack, "Pad byte 0 asserts ACK");
    CHECK_TRUE((irq.read(0x00u) & PS1::IRQ_CONTROLLER) != 0u, "SIO0 ACK triggers IRQ_CONTROLLER (IRQ7)");
    irq.write(0x00u, ~PS1::IRQ_CONTROLLER);
    bus.write16(0x1F80104Au, 0x1013u); // Acknowledge JOY_IRQ
    CHECK_TRUE((bus.read16(0x1F801044u) & 0x0200u) == 0u, "JOY_CTRL bit 4 clears JOY_STAT IRQ bit 9");
    CHECK_EQ(sio_tx_byte(bus, 0x42u, &ack), 0x41u, "Pad ID 0x41"); CHECK_TRUE(ack, "Pad byte 1 ACK");
    CHECK_EQ(sio_tx_byte(bus, 0x00u, &ack), 0x5Au, "Pad 0x5A");    CHECK_TRUE(ack, "Pad byte 2 ACK");
    CHECK_EQ(sio_tx_byte(bus, 0x00u, &ack), 0xFFu, "Pad btns lo"); CHECK_TRUE(ack, "Pad byte 3 ACK");
    CHECK_EQ(sio_tx_byte(bus, 0x00u, &ack), 0xFFu, "Pad btns hi"); CHECK_TRUE(!ack, "Pad final byte does NOT assert ACK");

    // 2. SPU 8-byte aligned sample start (0x1008 -> reg 0x0201) & preserved custom repeat_addr
    bus.write16(0x1F801DA6u, 0x0201u); // SPU RAM offset 0x1008
    bus.write16(0x1F801DA8u, 0x0300u); // shift=0, filter=0, flags=end+repeat
    for (int w = 0; w < 7; ++w) bus.write16(0x1F801DA8u, 0x2222u);
    bus.write16(0x1F801C00u, 0x3FFFu);
    bus.write16(0x1F801C02u, 0x3FFFu);
    bus.write16(0x1F801C04u, 0x1000u);
    bus.write16(0x1F801C06u, 0x0201u); // odd 8-byte start_addr
    bus.write16(0x1F801C0Eu, 0x0400u); // custom repeat_addr
    bus.write16(0x1F801DAAu, 0xC000u);
    bus.write16(0x1F801D88u, 0x0001u); // KEY_ON voice 0
    CHECK_EQ(bus.read16(0x1F801C0Eu), 0x0400u, "SPU KEY_ON preserves explicitly written repeat_addr");
    s16 spu_out[8 * 2] = {};
    spu.generate_samples(spu_out, 8u);
    CHECK_TRUE(spu_out[0] > 1000, "SPU decodes 8-byte-aligned BRR block cleanly");

    // 3. DMA DICR force_irq triggers IRQ_DMA, and DMA4 SyncMode=0 obeys low 16 bits
    irq.reset();
    bus.write32(0x1F8010F4u, 0x00008000u); // force_irq bit 15
    CHECK_TRUE((irq.read(0x00u) & PS1::IRQ_DMA) != 0u, "DICR force_irq write triggers IRQ_DMA");
    bus.write32(0x1F8010F0u, 0x07684321u); // Enable DMA Ch4
    bus.write16(0x1F801DA6u, 0x0600u);     // SPU offset 0x3000
    bus.write32(0x00030000u, 0xDEADBEEFu);
    bus.write32(0x1F8010C0u, 0x00030000u);
    bus.write32(0x1F8010C4u, 0x00100001u); // upper BA=0x10 stale, SyncMode=0 -> only 1 word
    bus.write32(0x1F8010C8u, 0x01000001u); // SyncMode=0, from RAM
    CHECK_EQ(spu.get_ram()[0x3000u], 0xEFu, "DMA4 SyncMode=0 transfers word 0");
    CHECK_EQ(spu.get_ram()[0x3004u], 0x00u, "DMA4 SyncMode=0 does not overrun using upper BA bits");

    // 4. CD-ROM MotorOn (INT3+INT2), Getparam (5 bytes), GetlocP LBA, BFRD latched across sectors, 32-bit FIFO read
    std::vector<u8> disc_img(4u * 2048u, 0u);
    disc_img[0 * 2048u + 0] = 0x11u;
    disc_img[0 * 2048u + 1] = 0x22u;
    disc_img[0 * 2048u + 2] = 0x33u;
    disc_img[0 * 2048u + 3] = 0x44u;
    disc_img[1 * 2048u + 0] = 0x55u;
    disc_img[1 * 2048u + 1] = 0x66u;
    disc_img[1 * 2048u + 2] = 0x77u;
    disc_img[1 * 2048u + 3] = 0x88u;
    CHECK_TRUE(disc.mount_memory(disc_img.data(), static_cast<u32>(disc_img.size()), false), "Mount 4-sector disc");

    bus.write8(0x1F801800u, 0u);
    bus.write8(0x1F801801u, 0x07u); // MotorOn
    bus.write8(0x1F801800u, 1u);
    CHECK_EQ(bus.read8(0x1F801803u) & 0x1Fu, 0x03u, "MotorOn INT3");
    bus.write8(0x1F801803u, 0x07u);
    cdrom.step(15000u, irq);
    CHECK_EQ(bus.read8(0x1F801803u) & 0x1Fu, 0x02u, "MotorOn INT2");
    bus.write8(0x1F801803u, 0x07u);

    bus.write8(0x1F801800u, 0u);
    bus.write8(0x1F801802u, 0x20u); // raw mode
    bus.write8(0x1F801801u, 0x0Eu); // Setmode
    bus.write8(0x1F801800u, 1u);
    bus.write8(0x1F801803u, 0x07u);
    bus.write8(0x1F801800u, 0u);
    bus.write8(0x1F801801u, 0x0Fu); // Getparam
    CHECK_EQ(bus.read8(0x1F801801u) & PS1::STATUS_MOTOR_ON, PS1::STATUS_MOTOR_ON, "Getparam byte 0 status");
    CHECK_EQ(bus.read8(0x1F801801u), 0x20u, "Getparam byte 1 mode");
    bus.read8(0x1F801801u); bus.read8(0x1F801801u); bus.read8(0x1F801801u);
    bus.write8(0x1F801800u, 1u);
    bus.write8(0x1F801803u, 0x07u);

    // Clear raw mode & stream LBA 0 then LBA 1 with BFRD kept high
    bus.write8(0x1F801800u, 0u);
    bus.write8(0x1F801802u, 0x00u);
    bus.write8(0x1F801801u, 0x0Eu);
    bus.write8(0x1F801800u, 1u);
    bus.write8(0x1F801803u, 0x07u);

    bus.write8(0x1F801800u, 0u);
    bus.write8(0x1F801802u, 0x00u);
    bus.write8(0x1F801802u, 0x02u);
    bus.write8(0x1F801802u, 0x00u);
    bus.write8(0x1F801801u, 0x02u); // Setloc LBA 0
    bus.write8(0x1F801800u, 1u);
    bus.write8(0x1F801803u, 0x07u);
    bus.write8(0x1F801800u, 0u);
    bus.write8(0x1F801801u, 0x06u); // ReadN
    bus.write8(0x1F801800u, 1u);
    bus.write8(0x1F801803u, 0x07u);

    cdrom.step(50000u, irq);
    bus.write8(0x1F801803u, 0x07u); // Ack INT1
    bus.write8(0x1F801800u, 0u);
    bus.write8(0x1F801801u, 0x11u); // GetlocP must report LBA 0 (00:02:00)
    bus.read8(0x1F801801u); bus.read8(0x1F801801u);
    bus.read8(0x1F801801u); bus.read8(0x1F801801u); bus.read8(0x1F801801u);
    CHECK_EQ(bus.read8(0x1F801801u), 0x00u, "GetlocP AM = 00");
    CHECK_EQ(bus.read8(0x1F801801u), 0x02u, "GetlocP AS = 02");
    CHECK_EQ(bus.read8(0x1F801801u), 0x00u, "GetlocP AF = 00 (not +1 off)");
    bus.write8(0x1F801800u, 1u);
    bus.write8(0x1F801803u, 0x07u);

    bus.write8(0x1F801800u, 0u);
    bus.write8(0x1F801803u, 0x80u); // Keep BFRD = 1
    CHECK_EQ(bus.read32(0x1F801802u), 0x44332211u, "32-bit CDROM FIFO read returns LBA 0 first word");

    cdrom.step(50000u, irq);        // Read LBA 1 with BFRD still 1!
    bus.write8(0x1F801800u, 1u);
    bus.write8(0x1F801803u, 0x07u);
    CHECK_EQ(bus.read32(0x1F801802u), 0x88776655u, "BFRD kept high still latches next sector LBA 1");
    disc.unmount();
}

int main()
{
    test_cdrom_disc_stream_and_dma3();
    test_spu_dma4_brr_adpcm_and_pwm();
    test_memcard_sio0_protocol_and_fat32_flush();
    test_bugfix_regressions_fase4();

    if (g_failures == 0) {
        std::printf("[PASS] All Fase 4 subsystem tests passed cleanly.\n");
        return 0;
    }
    std::printf("[FAIL] %d assertion(s) failed.\n", g_failures);
    return 1;
}
