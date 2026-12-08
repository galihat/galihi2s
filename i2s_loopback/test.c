/*
 * Langkah 2 - loopback I2S lewat core + uDMA (simulasi RTL).
 *
 *   1. RX : ambil NB_ELEM word dari ADC (model ADC di tb_pulp.sv) ke buff,
 *           pakai driver i2s.c yang sama dengan Langkah 0/1.
 *   2. TX : kirim isi buff yang sama lewat I2S master (TX) ke DAC
 *           (model DAC di tb_pulp.sv, pad_sdio_data0..3). Driver i2s.c belum
 *           punya TX, jadi bagian ini tulis register langsung (bare-metal).
 *
 * TX memakai clkgen1 + ws_gen_1 yang sama dengan RX (sel_master_num = 1),
 * jadi SCK/WS DAC = SCK/WS ADC, dan MCLK keduanya = clock periferal.
 * Hasil diperiksa oleh model DAC di testbench (ringkasan "[DAC]").
 */

#include "pulp.h"

#define ELEM_SIZE 4
#define NB_ELEM 16
#define BUFF_SIZE (NB_ELEM*ELEM_SIZE)

// Sama dengan Langkah 1: MCLK = 512 x 44.1 kHz, hw_div = 3
//   -> SCK = MCLK/8 = 2.8224 MHz, LRCK = MCLK/512 = 44.1 kHz.
#define PERIPH_FREQ_HZ 22579200
#define I2S_HW_DIV     3

// Data model ADC di tb_pulp.sv (simulasi): 24 bit rata kiri dalam slot 32 bit.
#define RX_EXP_L 0x00012300u
#define RX_EXP_R 0x000ABC00u

// Ada di kernel/freq-domains.c, tapi tidak dideklarasikan di header runtime.
extern int pos_freq_set_and_get(pi_freq_domain_e domain, unsigned int freq, unsigned int *out_freq);

static uint8_t buff[BUFF_SIZE];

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

int main()
{
  printf("Entering main controller (i2s loopback)\n");

#if __PLATFORM__ != ARCHI_PLATFORM_FPGA
  unsigned int fll_freq = 0;
  pos_freq_set_and_get(PI_FREQ_DOMAIN_PERIPH, PERIPH_FREQ_HZ, &fll_freq);
  printf("Periph freq: diminta %d Hz, FLL %d Hz\n", PERIPH_FREQ_HZ, (int)fll_freq);
#endif

  // ---------------- 1. RX (driver, sama seperti alfi/example/i2s) ----------------
  i2s_conf_t i2s_conf;
  i2s_conf_init(&i2s_conf);
  i2s_conf.pdm = 0;
  i2s_conf.frequency = 44100;
  i2s_conf.dual = 0;     // hanya SD0
  i2s_conf.width = 32;   // slot 32 bit = 24 bit data + 8 bit padding
  i2s_conf.id = 0;

  i2s_t *i2s = i2s_open(&i2s_conf);
  if (i2s == NULL) return -1;

  i2s_capture(i2s, buff, BUFF_SIZE);
  i2s_start(i2s);
  i2s_wait(i2s);
  i2s_stop(i2s);

  printf("RX selesai:\n");
  for (int i=0; i<NB_ELEM; i++)
    printf("RX %d: 0x%08x\n", i, ((uint32_t *)buff)[i]);

  int errors = 0;
#if __PLATFORM__ != ARCHI_PLATFORM_FPGA
  // Simulasi RTL: data model ADC di tb_pulp.sv sudah diketahui, jadi buffer RX
  // dicek otomatis. buff[0] harus kanal kiri (RX mulai di WS turun), lalu L/R
  // bergantian. Jumlah error dikembalikan oleh main() -> "Received status core"
  // di testbench (bukan 0 = GAGAL). Di FPGA (audio asli) cek ini tidak dipakai.
  for (int i=0; i<NB_ELEM; i++)
  {
    uint32_t exp = (i % 2 == 0) ? RX_EXP_L : RX_EXP_R;
    uint32_t got = ((uint32_t *)buff)[i];
    if (got != exp)
    {
      printf("RX ERROR %d: 0x%08x, harap 0x%08x\n", i, got, exp);
      errors++;
    }
  }
  printf("Cek buffer RX: %d error\n", errors);
#endif

  // ---------------- 2. TX (bare-metal) ----------------
  uint32_t base = i2s_base();

  // MST_SETUP hanya bisa ditulis saat master_clk_en = 0 (sudah 0 sesudah i2s_stop).
  // Format sama dengan RX: 32 bit/slot, 1 word, MSB first, 2ch = 0.
  udma_i2s_i2s_mst_setup_set(base,
    UDMA_I2S_I2S_MST_SETUP_MASTER_WORDS(0)  |
    UDMA_I2S_I2S_MST_SETUP_MASTER_BITS(31)  |
    UDMA_I2S_I2S_MST_SETUP_MASTER_LSB(0)    |
    UDMA_I2S_I2S_MST_SETUP_MASTER_EN(1));

  // Channel TX uDMA: sumber = buff (data hasil RX), 32 bit per transfer.
  // Diisi sebelum clock nyala, supaya FIFO TX sudah berisi saat SCK mulai.
  plp_udma_enqueue(base + UDMA_CHANNEL_TX_OFFSET, (unsigned int)buff, BUFF_SIZE,
                   UDMA_CHANNEL_CFG_EN | UDMA_CHANNEL_CFG_SIZE_32);

  // Nyalakan clock: master dan slave sama-sama pakai clkgen1 (NUM = 1).
  // Slave clock juga harus nyala karena ws_gen_1 di-enable oleh slave_clk_en.
  udma_i2s_i2s_clkcfg_setup_set(base,
    UDMA_I2S_I2S_CLKCFG_SETUP_SLAVE_CLK_DIV(I2S_HW_DIV) |
    UDMA_I2S_I2S_CLKCFG_SETUP_SLAVE_CLK_EN(1)           |
    UDMA_I2S_I2S_CLKCFG_SETUP_MASTER_CLK_EN(1)          |
    UDMA_I2S_I2S_CLKCFG_SETUP_SLAVE_NUM(1)              |
    UDMA_I2S_I2S_CLKCFG_SETUP_MASTER_NUM(1));
  printf("TX mulai, CLKCFG = 0x%08x\n", udma_i2s_i2s_clkcfg_setup_get(base));

  // uDMA selesai = semua word sudah DIAMBIL dari L2, belum tentu sudah keluar di pin.
  while (plp_udma_busy(base + UDMA_CHANNEL_TX_OFFSET));

  // Sisa word di FIFO (io_tx_fifo 2 + dc_fifo 4 + register TX 2) = maks ~4 frame.
  // 1 frame = 64 SCK = ~22.7 us -> tunggu ~10 frame.
  wait_us(250);

  // Matikan clock (master + slave).
  udma_i2s_i2s_clkcfg_setup_set(base, UDMA_I2S_I2S_CLKCFG_SETUP_SLAVE_NUM(1));
  i2s_close(i2s);

  printf("TX selesai (%d word dikirim)\n", NB_ELEM);

#if __PLATFORM__ == ARCHI_PLATFORM_FPGA
  for (volatile int d = 0; d < 2000000; d++);
#endif

  return errors;
}

void pe_start(){}
