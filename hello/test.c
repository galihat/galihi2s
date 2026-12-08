/*
 * Copyright (C) 2018 ETH Zurich and University of Bologna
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
 *

#include <stdio.h>

int main()
{
  printf("Hello !\n");

  return 0;
}
*/

#include <pulp.h>
#include <stdio.h>
#include <implem/delay.h>

int main() {
    while (1)
    {
    printf("Hello !\r\n");
    pos_delay_busy_ms(1000);
    }   
    return 0;
}

void pe_start(void)
{
}

