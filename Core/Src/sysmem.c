/**
 * @file sysmem.c
 * @author STM32CubeMX
 * @brief 为 C 库提供裸机堆空间。
 *
 * Copyright (c) 2025 STMicroelectronics.
 * All rights reserved.
 *
 * This software is licensed under terms that can be found in the LICENSE file
 * in the root directory of this software component.
 * If no LICENSE file comes with this software, it is provided AS-IS.
 */

#include <errno.h>
#include <stdint.h>
#include <stddef.h>

static uint8_t *__sbrk_heap_end = NULL;

/* 堆从链接脚本的 _end 开始向高地址增长，malloc 等函数通过 _sbrk 调整堆顶。
 * _estack 下方预留 _Min_Stack_Size 字节给主栈。主栈实际用量若超过预留值，须增大该值。
 */
void *_sbrk(ptrdiff_t incr)
{
  extern uint8_t _end;
  extern uint8_t _estack;
  extern uint32_t _Min_Stack_Size;
  const uint32_t stack_limit = (uint32_t)&_estack - (uint32_t)&_Min_Stack_Size;
  const uint8_t *max_heap = (uint8_t *)stack_limit;
  uint8_t *prev_heap_end;

  if (NULL == __sbrk_heap_end)
  {
    __sbrk_heap_end = &_end;
  }

  /* 堆顶超过主栈预留区的下界时，报告内存不足。 */
  if (__sbrk_heap_end + incr > max_heap)
  {
    errno = ENOMEM;
    return (void *)-1;
  }

  prev_heap_end = __sbrk_heap_end;
  __sbrk_heap_end += incr;

  return (void *)prev_heap_end;
}

#if defined(__PICOLIBC__)
  /* Picolibc 以 sbrk 为入口，通过强别名复用 _sbrk。 */
  __strong_reference(_sbrk, sbrk);
#endif
