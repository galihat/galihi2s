/*
 * Langkah 3 - echo full-duplex I2S lewat core + uDMA (Pmod I2S2 di FPGA).
 *
 *   ADC (Pmod I2S2 baris bawah, pin 7-10) --RX--> ring buffer di L2
 *   ring buffer di L2 --TX--> DAC (Pmod I2S2 baris atas, pin 1-4)
 *
 * RX dan TX sama-sama memakai uDMA continuous mode di ATAS RING YANG SAMA:
 * di akhir ring, alamat & ukuran di-reload otomatis (udma_ch_addrgen), jadi
 * CPU tidak perlu apa-apa. RX dan TX memakai clkgen1 + ws_gen_1 yang sama
 * (sel_slave_num = sel_master_num = 1) -> rate identik, tidak ada drift.
 * TX membaca word yang ditulis RX pada putaran sebelumnya, jadi latency
 * kira-kira = panjang ring (RING_WORDS/2 frame).
 *
 * Semua register ditulis bare-metal (driver i2s.c tidak punya TX).
 * Di FPGA program jalan selamanya dan mencetak level L/R tiap ~1 detik.
 * Di simulasi RTL hanya jalan beberapa putaran ring lalu berhenti.
 */

#include "pulp.h"

// Sama dengan Langkah 1/2: MCLK = 512 x 44.1 kHz, hw_div = 3
//   -> SCK = MCLK/8 = 2.8224 MHz, LRCK = MCLK/512 = 44.1 kHz.
#define PERIPH_FREQ_HZ 22579200
#define I2S_HW_DIV     3

// Ring buffer di alamat tetap, area L2 yang sudah terbukti aman di FPGA
// (di bawah 0x1c070000 yang alias ke 0x1c010000).
// RING_WORDS harus GENAP supaya urutan L/R tidak bergeser tiap putaran.
#define RING_ADDR   0x1c020000u
#define RING_WORDS  512                       // 2 KB = 256 frame ~ 5.8 ms
#define RING_BYTES  (RING_WORDS * 4)
#define ring        ((volatile int32_t *)RING_ADDR)

#define RX_CH(base) ((base) + UDMA_CHANNEL_RX_OFFSET)
#define TX_CH(base) ((base) + UDMA_CHANNEL_TX_OFFSET)
#define CFG_RING    (UDMA_CHANNEL_CFG_EN | UDMA_CHANNEL_CFG_CONT | UDMA_CHANNEL_CFG_SIZE_32)

// Ada di kernel/freq-domains.c, tapi tidak dideklarasikan di header runtime.
extern int pos_freq_set_and_get(pi_freq_domain_e domain, unsigned int freq, unsigned int *out_freq);

static inline uint32_t i2s_base(void)
{
  return ARCHI_UDMA_ADDR + UDMA_PERIPH_OFFSET(ARCHI_UDMA_I2S_ID(0));
}

// Tunggu kira-kira 'us' mikrodetik (busy loop, perkiraan ~4 siklus/iterasi).
static void wait_us(int us)
{
  int fc_freq = pos_freq_domains[PI_FREQ_DOMAIN_FC];
  volatile int n = (fc_freq / 1000000) * us / 4;
  while (n-- > 0);
}

// Cetak amplitudo puncak kanal L (word genap) dan R (word ganjil) di ring,
// plus posisi RX/TX uDMA saat ini (harus berubah-ubah kalau uDMA jalan).
static void report(uint32_t base, int n)
{
  int32_t pk_l = 0, pk_r = 0;
  for (int i = 0; i < RING_WORDS; i++)
  {
    int32_t s = ring[i] >> 8;               // 24 bit rata kiri dalam slot 32 bit
    if (s < 0) s = -s;
    if (i & 1) { if (s > pk_r) pk_r = s; }
    else       { if (s > pk_l) pk_l = s; }
  }
  printf("[%d] puncak L=%7d R=%7d  rx_addr=0x%05x tx_addr=0x%05x\n", n,
         (int)pk_l, (int)pk_r,
         (unsigned int)pulp_read32(RX_CH(base) + UDMA_CHANNEL_SADDR_OFFSET),
         (unsigned int)pulp_read32(TX_CH(base) + UDMA_CHANNEL_SADDR_OFFSET));
}

int main()
{
  printf("\n=== i2s_echo (Langkah 3, ADC -> L2 -> DAC) ===\n");

#if __PLATFORM__ != ARCHI_PLATFORM_FPGA
  unsigned int fll_freq = 0;
  pos_freq_set_and_get(PI_FREQ_DOMAIN_PERIPH, PERIPH_FREQ_HZ, &fll_freq);
  printf("Periph freq: diminta %d Hz, FLL %d Hz\n", PERIPH_FREQ_HZ, (int)fll_freq);
#else
  printf("periph = %d Hz\n", pos_freq_domains[PI_FREQ_DOMAIN_PERIPH]);
#endif

  uint32_t base = i2s_base();

  // Nyalakan clock gating uDMA untuk I2S (sama seperti i2s_open di driver).
  plp_udma_cg_set(plp_udma_cg_get() | (1 << ARCHI_UDMA_I2S_ID(0)));

  // Ring awal = diam (putaran pertama TX mengeluarkan nol).
  for (int i = 0; i < RING_WORDS; i++) ring[i] = 0;

  // Mode I2S biasa, bukan PDM.
  udma_i2s_i2s_pdm_setup_set(base, UDMA_I2S_I2S_PDM_SETUP_PDM_EN(0));

  // RX (slave): 32 bit/slot, 1 word, MSB first, hanya SD0 (sama dengan driver).
  udma_i2s_i2s_slv_setup_set(base,
    UDMA_I2S_I2S_SLV_SETUP_SLAVE_WORDS(0) |
    UDMA_I2S_I2S_SLV_SETUP_SLAVE_BITS(31) |
    UDMA_I2S_I2S_SLV_SETUP_SLAVE_LSB(0)   |
    UDMA_I2S_I2S_SLV_SETUP_SLAVE_2CH(0)   |
    UDMA_I2S_I2S_SLV_SETUP_SLAVE_EN(1));

  // TX (master): format sama (sama dengan i2s_loopback).
  udma_i2s_i2s_mst_setup_set(base,
    UDMA_I2S_I2S_MST_SETUP_MASTER_WORDS(0) |
    UDMA_I2S_I2S_MST_SETUP_MASTER_BITS(31) |
    UDMA_I2S_I2S_MST_SETUP_MASTER_LSB(0)   |
    UDMA_I2S_I2S_MST_SETUP_MASTER_EN(1));

  // uDMA RX dan TX continuous di ring yang sama. Diisi sebelum clock nyala.
  plp_udma_enqueue(RX_CH(base), RING_ADDR, RING_BYTES, CFG_RING);
  plp_udma_enqueue(TX_CH(base), RING_ADDR, RING_BYTES, CFG_RING);

  // Nyalakan clock: slave + master, keduanya clkgen1 (NUM = 1).
  udma_i2s_i2s_clkcfg_setup_set(base,
    UDMA_I2S_I2S_CLKCFG_SETUP_SLAVE_CLK_DIV(I2S_HW_DIV) |
    UDMA_I2S_I2S_CLKCFG_SETUP_SLAVE_CLK_EN(1)           |
    UDMA_I2S_I2S_CLKCFG_SETUP_MASTER_CLK_EN(1)          |
    UDMA_I2S_I2S_CLKCFG_SETUP_SLAVE_NUM(1)              |
    UDMA_I2S_I2S_CLKCFG_SETUP_MASTER_NUM(1));
  printf("Echo jalan. CLKCFG=0x%08x, ring @0x%08x %d word (~%d us latency)\n",
         (unsigned int)udma_i2s_i2s_clkcfg_setup_get(base), RING_ADDR, RING_WORDS,
         RING_WORDS / 2 * 1000000 / 44100);

#if __PLATFORM__ == ARCHI_PLATFORM_FPGA
  // FPGA: jalan selamanya, laporan tiap ~1 detik.
  for (int n = 0; ; n++)
  {
    wait_us(1000000);
    report(base, n);
  }
#else
  // Simulasi RTL: 3 laporan, masing-masing setelah ~1 putaran ring, lalu stop.
  for (int n = 0; n < 3; n++)
  {
    wait_us(RING_WORDS / 2 * 1000000 / 44100);
    report(base, n);
  }
  udma_i2s_i2s_clkcfg_setup_set(base, UDMA_I2S_I2S_CLKCFG_SETUP_SLAVE_NUM(1));
  printf("Echo selesai (simulasi)\n");
  return 0;
#endif
}

void pe_start(){}
