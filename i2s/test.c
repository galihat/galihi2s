/*
 * Copyright (C) 2018 ETH Zurich and University of Bologna and
 * GreenWaves Technologies
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "pulp.h"

#define ELEM_SIZE 4
#define NB_ELEM 16
#define BUFF_SIZE (NB_ELEM*ELEM_SIZE)

// Langkah 1 (MCLK): clock periferal = MCLK = 512 x 44.1 kHz.
// Driver i2s.c: div = PERIPH_FREQ_HZ / (44100*64) = 8 -> hw_div = 3
//   -> SCK = MCLK/8 = 2.8224 MHz, LRCK = MCLK/512 = 44.1 kHz (rasio valid CS5343).
#define PERIPH_FREQ_HZ 22579200

// Ada di kernel/freq-domains.c, tapi tidak dideklarasikan di header runtime.
extern int pos_freq_set_and_get(pi_freq_domain_e domain, unsigned int freq, unsigned int *out_freq);

static uint8_t buff[BUFF_SIZE];

int main()
{
  printf("Entering main controller\n");

#if __PLATFORM__ != ARCHI_PLATFORM_FPGA
  // Simulasi RTL / ASIC: clock periferal dari FLL, atur ke 22.5792 MHz.
  // (Di FPGA frekuensinya tetap dari clk_wiz + ARCHI_FPGA_PER_FREQUENCY.)
  unsigned int fll_freq = 0;
  pos_freq_set_and_get(PI_FREQ_DOMAIN_PERIPH, PERIPH_FREQ_HZ, &fll_freq);
  printf("Periph freq: diminta %d Hz, FLL %d Hz\n", PERIPH_FREQ_HZ, (int)fll_freq);
#endif

  i2s_conf_t i2s_conf;
  i2s_conf_init(&i2s_conf);

  i2s_conf.pdm = 0;
  i2s_conf.frequency = 44100;
  i2s_conf.dual = 0;     // hanya SD0, L/R bergantian lewat WS (SD1 tidak dipakai)
  i2s_conf.width = 32;   // slot 32 bit = 24 bit data + 8 bit padding
  i2s_conf.id = 0;

  i2s_t *i2s = i2s_open(&i2s_conf);
  if (i2s == NULL) return -1;

  i2s_capture(i2s, buff, BUFF_SIZE);

  i2s_start(i2s);

  i2s_wait(i2s);

  i2s_stop(i2s);

  i2s_close(i2s);

  for (int i=0; i<NB_ELEM; i++)
  {
    uint32_t w = ((uint32_t *)buff)[i];          // [31:8] sampel, [7:0] padding
    printf("%d: 0x%08x  %d\n", i, w, ((int32_t)w) >> 8);
  }

#if __PLATFORM__ == ARCHI_PLATFORM_FPGA
  // FPGA: beri waktu UART (115200 baud) mengirim sisa printf ke PuTTY
  // sebelum main() selesai. ~2 juta iterasi @20 MHz = beberapa ratus ms.
  for (volatile int d = 0; d < 2000000; d++);
#endif

  return 0;
}

void pe_start(){}
