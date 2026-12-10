/**
  * @file system_stm32f4xx.c
  * @author MCD Application Team
  * @brief STM32F4 系统启动与内核时钟计算。
  *
  * Copyright (c) 2017 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  */

/** @addtogroup CMSIS
  * @{
  */

/** @addtogroup stm32f4xx_system
  * @{
  */  
  
/** @addtogroup STM32F4xx_System_Private_Includes
  * @{
  */

#include "stm32f4xx.h"

#if !defined  (HSE_VALUE) 
  #define HSE_VALUE    ((uint32_t)25000000) /* 外部高速时钟的默认频率，单位为 Hz。 */
#endif /* HSE_VALUE */

#if !defined  (HSI_VALUE)
  #define HSI_VALUE    ((uint32_t)16000000) /* 内部高速时钟频率，单位为 Hz。 */
#endif /* HSI_VALUE */

/**
  * @}
  */

/** @addtogroup STM32F4xx_System_Private_Defines
  * @{
  */

/* 若用外部 SRAM 或 SDRAM 存放程序数据，启用对应宏，以便在启动阶段初始化控制器。 */
#if defined(STM32F405xx) || defined(STM32F415xx) || defined(STM32F407xx) || defined(STM32F417xx)\
 || defined(STM32F427xx) || defined(STM32F437xx) || defined(STM32F429xx) || defined(STM32F439xx)\
 || defined(STM32F469xx) || defined(STM32F479xx) || defined(STM32F412Zx) || defined(STM32F412Vx)
/* #define DATA_IN_ExtSRAM */
#endif /* STM32F40xxx || STM32F41xxx || STM32F42xxx || STM32F43xxx || STM32F469xx || STM32F479xx ||\
          STM32F412Zx || STM32F412Vx */
 
#if defined(STM32F427xx) || defined(STM32F437xx) || defined(STM32F429xx) || defined(STM32F439xx)\
 || defined(STM32F446xx) || defined(STM32F469xx) || defined(STM32F479xx)
/* #define DATA_IN_ExtSDRAM */
#endif /* STM32F427xx || STM32F437xx || STM32F429xx || STM32F439xx || STM32F446xx || STM32F469xx ||\
          STM32F479xx */

/* 向量表默认使用启动地址映射。启用重定位时，基址和偏移必须与链接脚本一致，且均按 0x200 字节对齐。 */
/* #define USER_VECT_TAB_ADDRESS */

#if defined(USER_VECT_TAB_ADDRESS)
/* 定义 VECT_TAB_SRAM 可将向量表放在 SRAM，默认放在 Flash。 */
/* #define VECT_TAB_SRAM */
#if defined(VECT_TAB_SRAM)
#define VECT_TAB_BASE_ADDRESS   SRAM_BASE
#else
#define VECT_TAB_BASE_ADDRESS   FLASH_BASE
#endif /* VECT_TAB_SRAM */
#if !defined(VECT_TAB_OFFSET)
#define VECT_TAB_OFFSET         0x00000000U
#endif /* VECT_TAB_OFFSET */
#endif /* USER_VECT_TAB_ADDRESS */

/**
  * @}
  */

/** @addtogroup STM32F4xx_System_Private_Variables
  * @{
  */
  /* HAL_RCC_ClockConfig 会更新 HCLK 的记录值。直接修改时钟寄存器后，须调用 SystemCoreClockUpdate 刷新该值。 */
uint32_t SystemCoreClock = 16000000;
const uint8_t AHBPrescTable[16] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 6, 7, 8, 9};
const uint8_t APBPrescTable[8]  = {0, 0, 0, 0, 1, 2, 3, 4};
/**
  * @}
  */

/** @addtogroup STM32F4xx_System_Private_FunctionPrototypes
  * @{
  */

#if defined (DATA_IN_ExtSRAM) || defined (DATA_IN_ExtSDRAM)
  static void SystemInit_ExtMemCtl(void); 
#endif /* DATA_IN_ExtSRAM || DATA_IN_ExtSDRAM */

/**
  * @}
  */

/** @addtogroup STM32F4xx_System_Private_Functions
  * @{
  */

/* 复位处理程序在初始化 C 运行环境前调用此函数，按配置启用浮点单元、外部存储器及向量表重定位。 */
void SystemInit(void)
{
  #if (__FPU_PRESENT == 1) && (__FPU_USED == 1)
    SCB->CPACR |= ((3UL << 10*2)|(3UL << 11*2));  /* 允许访问浮点协处理器 CP10 和 CP11。 */
  #endif

#if defined (DATA_IN_ExtSRAM) || defined (DATA_IN_ExtSDRAM)
  SystemInit_ExtMemCtl(); 
#endif /* DATA_IN_ExtSRAM || DATA_IN_ExtSDRAM */

#if defined(USER_VECT_TAB_ADDRESS)
  SCB->VTOR = VECT_TAB_BASE_ADDRESS | VECT_TAB_OFFSET;
#endif /* USER_VECT_TAB_ADDRESS */
}

/* 根据 RCC 时钟源、PLL 参数和 AHB 分频值计算 HCLK。HSE_VALUE 应与板上晶振频率一致。
 * HSI 的实际频率随电压和温度变化，整数分频计算也可能产生截断误差。
 */
void SystemCoreClockUpdate(void)
{
  uint32_t tmp, pllvco, pllp, pllsource, pllm;
  
  tmp = RCC->CFGR & RCC_CFGR_SWS;

  switch (tmp)
  {
    case 0x00:  /* 内部高速时钟 HSI */
      SystemCoreClock = HSI_VALUE;
      break;
    case 0x04:  /* 外部高速时钟 HSE */
      SystemCoreClock = HSE_VALUE;
      break;
    case 0x08:  /* 锁相环 PLL */

      /* 先将 PLL 输入频率除以 M，再乘以 N，最后除以 P 得到 SYSCLK。 */
      pllsource = (RCC->PLLCFGR & RCC_PLLCFGR_PLLSRC) >> 22;
      pllm = RCC->PLLCFGR & RCC_PLLCFGR_PLLM;
      
      if (pllsource != 0)
      {
        pllvco = (HSE_VALUE / pllm) * ((RCC->PLLCFGR & RCC_PLLCFGR_PLLN) >> 6);
      }
      else
      {
        pllvco = (HSI_VALUE / pllm) * ((RCC->PLLCFGR & RCC_PLLCFGR_PLLN) >> 6);
      }

      pllp = (((RCC->PLLCFGR & RCC_PLLCFGR_PLLP) >>16) + 1 ) *2;
      SystemCoreClock = pllvco/pllp;
      break;
    default:
      SystemCoreClock = HSI_VALUE;
      break;
  }
  /* AHBPrescTable 保存分频对应的右移位数。 */
  tmp = AHBPrescTable[((RCC->CFGR & RCC_CFGR_HPRE) >> 4)];
  SystemCoreClock >>= tmp;
}

#if defined (DATA_IN_ExtSRAM) && defined (DATA_IN_ExtSDRAM)
#if defined(STM32F427xx) || defined(STM32F437xx) || defined(STM32F429xx) || defined(STM32F439xx)\
 || defined(STM32F469xx) || defined(STM32F479xx)
/* SystemInit 在进入 main 前初始化外部存储器，以供程序数据、堆或栈使用。 */
void SystemInit_ExtMemCtl(void)
{
  __IO uint32_t tmp = 0x00;

  register uint32_t tmpreg = 0, timeout = 0xFFFF;
  register __IO uint32_t index;

  /* 打开 GPIOD 至 GPIOI 的外设时钟。 */
  RCC->AHB1ENR |= 0x000001F8;

  /* 读回使能寄存器，给外设时钟留出生效时间。 */
  tmp = READ_BIT(RCC->AHB1ENR, RCC_AHB1ENR_GPIOCEN);
  
  /* GPIOD 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 100 MHz，无上下拉。 */
  GPIOD->AFR[0]  = 0x00CCC0CC;
  GPIOD->AFR[1]  = 0xCCCCCCCC;
  GPIOD->MODER   = 0xAAAA0A8A;
  GPIOD->OSPEEDR = 0xFFFF0FCF;
  GPIOD->OTYPER  = 0x00000000;
  GPIOD->PUPDR   = 0x00000000;

  /* GPIOE 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 100 MHz，无上下拉。 */
  GPIOE->AFR[0]  = 0xC00CC0CC;
  GPIOE->AFR[1]  = 0xCCCCCCCC;
  GPIOE->MODER   = 0xAAAA828A;
  GPIOE->OSPEEDR = 0xFFFFC3CF;
  GPIOE->OTYPER  = 0x00000000;
  GPIOE->PUPDR   = 0x00000000;
  
  /* GPIOF 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 50 MHz，无上下拉。 */
  GPIOF->AFR[0]  = 0xCCCCCCCC;
  GPIOF->AFR[1]  = 0xCCCCCCCC;
  GPIOF->MODER   = 0xAA800AAA;
  GPIOF->OSPEEDR = 0xAA800AAA;
  GPIOF->OTYPER  = 0x00000000;
  GPIOF->PUPDR   = 0x00000000;

  /* GPIOG 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 50 MHz，无上下拉。 */
  GPIOG->AFR[0]  = 0xCCCCCCCC;
  GPIOG->AFR[1]  = 0xCCCCCCCC;
  GPIOG->MODER   = 0xAAAAAAAA;
  GPIOG->OSPEEDR = 0xAAAAAAAA;
  GPIOG->OTYPER  = 0x00000000;
  GPIOG->PUPDR   = 0x00000000;
  
  /* GPIOH 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 50 MHz，无上下拉。 */
  GPIOH->AFR[0]  = 0x00C0CC00;
  GPIOH->AFR[1]  = 0xCCCCCCCC;
  GPIOH->MODER   = 0xAAAA08A0;
  GPIOH->OSPEEDR = 0xAAAA08A0;
  GPIOH->OTYPER  = 0x00000000;
  GPIOH->PUPDR   = 0x00000000;
  
  /* GPIOI 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 50 MHz，无上下拉。 */
  GPIOI->AFR[0]  = 0xCCCCCCCC;
  GPIOI->AFR[1]  = 0x00000CC0;
  GPIOI->MODER   = 0x0028AAAA;
  GPIOI->OSPEEDR = 0x0028AAAA;
  GPIOI->OTYPER  = 0x00000000;
  GPIOI->PUPDR   = 0x00000000;
  
  /* 使能 FMC 时钟。 */
  RCC->AHB3ENR |= 0x00000001;
  /* 读回使能寄存器，给外设时钟留出生效时间。 */
  tmp = READ_BIT(RCC->AHB3ENR, RCC_AHB3ENR_FMCEN);

  FMC_Bank5_6->SDCR[0] = 0x000019E4;
  FMC_Bank5_6->SDTR[0] = 0x01115351;      
  
  /* 向 SDRAM 发送时钟使能命令。 */
  FMC_Bank5_6->SDCMR = 0x00000011; 
  tmpreg = FMC_Bank5_6->SDSR & 0x00000020; 
  while((tmpreg != 0) && (timeout-- > 0))
  {
    tmpreg = FMC_Bank5_6->SDSR & 0x00000020; 
  }

  /* 等待 SDRAM 时钟稳定。 */
  for (index = 0; index<1000; index++);
  
  /* 对所有 SDRAM 存储体执行预充电（PALL）。 */
  FMC_Bank5_6->SDCMR = 0x00000012;           
  tmpreg = FMC_Bank5_6->SDSR & 0x00000020;
  timeout = 0xFFFF;
  while((tmpreg != 0) && (timeout-- > 0))
  {
    tmpreg = FMC_Bank5_6->SDSR & 0x00000020; 
  }
  
  /* 发送自动刷新命令。 */
  FMC_Bank5_6->SDCMR = 0x00000073;
  tmpreg = FMC_Bank5_6->SDSR & 0x00000020;
  timeout = 0xFFFF;
  while((tmpreg != 0) && (timeout-- > 0))
  {
    tmpreg = FMC_Bank5_6->SDSR & 0x00000020; 
  }
 
  /* 将工作模式写入 SDRAM 模式寄存器。 */
  FMC_Bank5_6->SDCMR = 0x00046014;
  tmpreg = FMC_Bank5_6->SDSR & 0x00000020;
  timeout = 0xFFFF;
  while((tmpreg != 0) && (timeout-- > 0))
  {
    tmpreg = FMC_Bank5_6->SDSR & 0x00000020; 
  } 
  
  /* 设置 SDRAM 刷新周期的计数值。 */
  tmpreg = FMC_Bank5_6->SDRTR;
  FMC_Bank5_6->SDRTR = (tmpreg | (0x0000027C<<1));
  
  /* 解除 SDRAM 写保护。 */
  tmpreg = FMC_Bank5_6->SDCR[0]; 
  FMC_Bank5_6->SDCR[0] = (tmpreg & 0xFFFFFDFF);

#if defined(STM32F427xx) || defined(STM32F437xx) || defined(STM32F429xx) || defined(STM32F439xx)
  /* 设置 Bank1 的第二区用于外部 SRAM，并启用该区。 */
  FMC_Bank1->BTCR[2]  = 0x00001011;
  FMC_Bank1->BTCR[3]  = 0x00000201;
  FMC_Bank1E->BWTR[2] = 0x0fffffff;
#endif /* STM32F427xx || STM32F437xx || STM32F429xx || STM32F439xx */ 
#if defined(STM32F469xx) || defined(STM32F479xx)
  /* 设置 Bank1 的第二区用于外部 SRAM，并启用该区。 */
  FMC_Bank1->BTCR[2]  = 0x00001091;
  FMC_Bank1->BTCR[3]  = 0x00110212;
  FMC_Bank1E->BWTR[2] = 0x0fffffff;
#endif /* STM32F469xx || STM32F479xx */

  (void)(tmp); 
}
#endif /* STM32F427xx || STM32F437xx || STM32F429xx || STM32F439xx || STM32F469xx || STM32F479xx */
#elif defined (DATA_IN_ExtSRAM) || defined (DATA_IN_ExtSDRAM)
/* SystemInit 在进入 main 前初始化选定的外部 SRAM 或 SDRAM。 */
void SystemInit_ExtMemCtl(void)
{
  __IO uint32_t tmp = 0x00;
#if defined(STM32F427xx) || defined(STM32F437xx) || defined(STM32F429xx) || defined(STM32F439xx)\
 || defined(STM32F446xx) || defined(STM32F469xx) || defined(STM32F479xx)
#if defined (DATA_IN_ExtSDRAM)
  register uint32_t tmpreg = 0, timeout = 0xFFFF;
  register __IO uint32_t index;

#if defined(STM32F446xx)
  /* 打开 GPIOA 和 GPIOC 至 GPIOG 的外设时钟。 */
  RCC->AHB1ENR |= 0x0000007D;
#else
  /* 打开 GPIOD 至 GPIOI 的外设时钟。 */
  RCC->AHB1ENR |= 0x000001F8;
#endif /* STM32F446xx */  
  /* 读回使能寄存器，给外设时钟留出生效时间。 */
  tmp = READ_BIT(RCC->AHB1ENR, RCC_AHB1ENR_GPIOCEN);
  
#if defined(STM32F446xx)
  /* GPIOA 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 50 MHz，无上下拉。 */
  GPIOA->AFR[0]  |= 0xC0000000;
  GPIOA->AFR[1]  |= 0x00000000;
  GPIOA->MODER   |= 0x00008000;
  GPIOA->OSPEEDR |= 0x00008000;
  GPIOA->OTYPER  |= 0x00000000;
  GPIOA->PUPDR   |= 0x00000000;

  /* GPIOC 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 50 MHz，无上下拉。 */
  GPIOC->AFR[0]  |= 0x00CC0000;
  GPIOC->AFR[1]  |= 0x00000000;
  GPIOC->MODER   |= 0x00000A00;
  GPIOC->OSPEEDR |= 0x00000A00;
  GPIOC->OTYPER  |= 0x00000000;
  GPIOC->PUPDR   |= 0x00000000;
#endif /* STM32F446xx */

  /* GPIOD 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 50 MHz，无上下拉。 */
  GPIOD->AFR[0]  = 0x000000CC;
  GPIOD->AFR[1]  = 0xCC000CCC;
  GPIOD->MODER   = 0xA02A000A;
  GPIOD->OSPEEDR = 0xA02A000A;
  GPIOD->OTYPER  = 0x00000000;
  GPIOD->PUPDR   = 0x00000000;

  /* GPIOE 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 50 MHz，无上下拉。 */
  GPIOE->AFR[0]  = 0xC00000CC;
  GPIOE->AFR[1]  = 0xCCCCCCCC;
  GPIOE->MODER   = 0xAAAA800A;
  GPIOE->OSPEEDR = 0xAAAA800A;
  GPIOE->OTYPER  = 0x00000000;
  GPIOE->PUPDR   = 0x00000000;

  /* GPIOF 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 50 MHz，无上下拉。 */
  GPIOF->AFR[0]  = 0xCCCCCCCC;
  GPIOF->AFR[1]  = 0xCCCCCCCC;
  GPIOF->MODER   = 0xAA800AAA;
  GPIOF->OSPEEDR = 0xAA800AAA;
  GPIOF->OTYPER  = 0x00000000;
  GPIOF->PUPDR   = 0x00000000;

  /* GPIOG 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 50 MHz，无上下拉。 */
  GPIOG->AFR[0]  = 0xCCCCCCCC;
  GPIOG->AFR[1]  = 0xCCCCCCCC;
  GPIOG->MODER   = 0xAAAAAAAA;
  GPIOG->OSPEEDR = 0xAAAAAAAA;
  GPIOG->OTYPER  = 0x00000000;
  GPIOG->PUPDR   = 0x00000000;

#if defined(STM32F427xx) || defined(STM32F437xx) || defined(STM32F429xx) || defined(STM32F439xx)\
 || defined(STM32F469xx) || defined(STM32F479xx)  
  /* GPIOH 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 50 MHz，无上下拉。 */
  GPIOH->AFR[0]  = 0x00C0CC00;
  GPIOH->AFR[1]  = 0xCCCCCCCC;
  GPIOH->MODER   = 0xAAAA08A0;
  GPIOH->OSPEEDR = 0xAAAA08A0;
  GPIOH->OTYPER  = 0x00000000;
  GPIOH->PUPDR   = 0x00000000;
  
  /* GPIOI 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 50 MHz，无上下拉。 */
  GPIOI->AFR[0]  = 0xCCCCCCCC;
  GPIOI->AFR[1]  = 0x00000CC0;
  GPIOI->MODER   = 0x0028AAAA;
  GPIOI->OSPEEDR = 0x0028AAAA;
  GPIOI->OTYPER  = 0x00000000;
  GPIOI->PUPDR   = 0x00000000;
#endif /* STM32F427xx || STM32F437xx || STM32F429xx || STM32F439xx || STM32F469xx || STM32F479xx */
  
  /* 使能 FMC 时钟。 */
  RCC->AHB3ENR |= 0x00000001;
  /* 读回使能寄存器，给外设时钟留出生效时间。 */
  tmp = READ_BIT(RCC->AHB3ENR, RCC_AHB3ENR_FMCEN);

  /* 配置 SDRAM 的存储体和访问时序。 */
#if defined(STM32F446xx)
  FMC_Bank5_6->SDCR[0] = 0x00001954;
#else  
  FMC_Bank5_6->SDCR[0] = 0x000019E4;
#endif /* STM32F446xx */
  FMC_Bank5_6->SDTR[0] = 0x01115351;      
  
  /* 向 SDRAM 发送时钟使能命令。 */
  FMC_Bank5_6->SDCMR = 0x00000011; 
  tmpreg = FMC_Bank5_6->SDSR & 0x00000020; 
  while((tmpreg != 0) && (timeout-- > 0))
  {
    tmpreg = FMC_Bank5_6->SDSR & 0x00000020; 
  }

  /* 等待 SDRAM 时钟稳定。 */
  for (index = 0; index<1000; index++);
  
  /* 对所有 SDRAM 存储体执行预充电（PALL）。 */
  FMC_Bank5_6->SDCMR = 0x00000012;           
  tmpreg = FMC_Bank5_6->SDSR & 0x00000020;
  timeout = 0xFFFF;
  while((tmpreg != 0) && (timeout-- > 0))
  {
    tmpreg = FMC_Bank5_6->SDSR & 0x00000020; 
  }
  
  /* 发送自动刷新命令。 */
#if defined(STM32F446xx)
  FMC_Bank5_6->SDCMR = 0x000000F3;
#else  
  FMC_Bank5_6->SDCMR = 0x00000073;
#endif /* STM32F446xx */
  tmpreg = FMC_Bank5_6->SDSR & 0x00000020;
  timeout = 0xFFFF;
  while((tmpreg != 0) && (timeout-- > 0))
  {
    tmpreg = FMC_Bank5_6->SDSR & 0x00000020; 
  }
 
  /* 将工作模式写入 SDRAM 模式寄存器。 */
#if defined(STM32F446xx)
  FMC_Bank5_6->SDCMR = 0x00044014;
#else  
  FMC_Bank5_6->SDCMR = 0x00046014;
#endif /* STM32F446xx */
  tmpreg = FMC_Bank5_6->SDSR & 0x00000020;
  timeout = 0xFFFF;
  while((tmpreg != 0) && (timeout-- > 0))
  {
    tmpreg = FMC_Bank5_6->SDSR & 0x00000020; 
  } 
  
  /* 设置 SDRAM 刷新周期的计数值。 */
  tmpreg = FMC_Bank5_6->SDRTR;
#if defined(STM32F446xx)
  FMC_Bank5_6->SDRTR = (tmpreg | (0x0000050C<<1));
#else    
  FMC_Bank5_6->SDRTR = (tmpreg | (0x0000027C<<1));
#endif /* STM32F446xx */
  
  /* 解除 SDRAM 写保护。 */
  tmpreg = FMC_Bank5_6->SDCR[0]; 
  FMC_Bank5_6->SDCR[0] = (tmpreg & 0xFFFFFDFF);
#endif /* DATA_IN_ExtSDRAM */
#endif /* STM32F427xx || STM32F437xx || STM32F429xx || STM32F439xx || STM32F446xx || STM32F469xx || STM32F479xx */

#if defined(STM32F405xx) || defined(STM32F415xx) || defined(STM32F407xx) || defined(STM32F417xx)\
 || defined(STM32F427xx) || defined(STM32F437xx) || defined(STM32F429xx) || defined(STM32F439xx)\
 || defined(STM32F469xx) || defined(STM32F479xx) || defined(STM32F412Zx) || defined(STM32F412Vx)

#if defined(DATA_IN_ExtSRAM)
   /* 打开 GPIOD 至 GPIOG 的外设时钟。 */
  RCC->AHB1ENR   |= 0x00000078;
  /* 读回使能寄存器，给外设时钟留出生效时间。 */
  tmp = READ_BIT(RCC->AHB1ENR, RCC_AHB1ENR_GPIODEN);
  
  /* GPIOD 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 100 MHz，无上下拉。 */
  GPIOD->AFR[0]  = 0x00CCC0CC;
  GPIOD->AFR[1]  = 0xCCCCCCCC;
  GPIOD->MODER   = 0xAAAA0A8A;
  GPIOD->OSPEEDR = 0xFFFF0FCF;
  GPIOD->OTYPER  = 0x00000000;
  GPIOD->PUPDR   = 0x00000000;

  /* GPIOE 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 100 MHz，无上下拉。 */
  GPIOE->AFR[0]  = 0xC00CC0CC;
  GPIOE->AFR[1]  = 0xCCCCCCCC;
  GPIOE->MODER   = 0xAAAA828A;
  GPIOE->OSPEEDR = 0xFFFFC3CF;
  GPIOE->OTYPER  = 0x00000000;
  GPIOE->PUPDR   = 0x00000000;

  /* GPIOF 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 100 MHz，无上下拉。 */
  GPIOF->AFR[0]  = 0x00CCCCCC;
  GPIOF->AFR[1]  = 0xCCCC0000;
  GPIOF->MODER   = 0xAA000AAA;
  GPIOF->OSPEEDR = 0xFF000FFF;
  GPIOF->OTYPER  = 0x00000000;
  GPIOF->PUPDR   = 0x00000000;

  /* GPIOG 的存储器总线引脚使用 AF12 推挽复用模式，速度档位为 100 MHz，无上下拉。 */
  GPIOG->AFR[0]  = 0x00CCCCCC;
  GPIOG->AFR[1]  = 0x000000C0;
  GPIOG->MODER   = 0x00085AAA;
  GPIOG->OSPEEDR = 0x000CAFFF;
  GPIOG->OTYPER  = 0x00000000;
  GPIOG->PUPDR   = 0x00000000;
  
  /* 使能外部存储器控制器时钟。 */
  RCC->AHB3ENR         |= 0x00000001;

#if defined(STM32F427xx) || defined(STM32F437xx) || defined(STM32F429xx) || defined(STM32F439xx)
  /* 读回使能寄存器，给外设时钟留出生效时间。 */
  tmp = READ_BIT(RCC->AHB3ENR, RCC_AHB3ENR_FMCEN);
  /* 设置 Bank1 的第二区用于外部 SRAM，并启用该区。 */
  FMC_Bank1->BTCR[2]  = 0x00001011;
  FMC_Bank1->BTCR[3]  = 0x00000201;
  FMC_Bank1E->BWTR[2] = 0x0fffffff;
#endif /* STM32F427xx || STM32F437xx || STM32F429xx || STM32F439xx */ 
#if defined(STM32F469xx) || defined(STM32F479xx)
  /* 读回使能寄存器，给外设时钟留出生效时间。 */
  tmp = READ_BIT(RCC->AHB3ENR, RCC_AHB3ENR_FMCEN);
  /* 设置 Bank1 的第二区用于外部 SRAM，并启用该区。 */
  FMC_Bank1->BTCR[2]  = 0x00001091;
  FMC_Bank1->BTCR[3]  = 0x00110212;
  FMC_Bank1E->BWTR[2] = 0x0fffffff;
#endif /* STM32F469xx || STM32F479xx */
#if defined(STM32F405xx) || defined(STM32F415xx) || defined(STM32F407xx)|| defined(STM32F417xx)\
   || defined(STM32F412Zx) || defined(STM32F412Vx)
  /* 读回使能寄存器，给外设时钟留出生效时间。 */
  tmp = READ_BIT(RCC->AHB3ENR, RCC_AHB3ENR_FSMCEN);
  /* 设置 Bank1 的第二区用于外部 SRAM，并启用该区。 */
  FSMC_Bank1->BTCR[2]  = 0x00001011;
  FSMC_Bank1->BTCR[3]  = 0x00000201;
  FSMC_Bank1E->BWTR[2] = 0x0FFFFFFF;
#endif /* STM32F405xx || STM32F415xx || STM32F407xx || STM32F417xx || STM32F412Zx || STM32F412Vx */

#endif /* DATA_IN_ExtSRAM */
#endif /* STM32F405xx || STM32F415xx || STM32F407xx || STM32F417xx || STM32F427xx || STM32F437xx ||\
          STM32F429xx || STM32F439xx || STM32F469xx || STM32F479xx || STM32F412Zx || STM32F412Vx  */ 
  (void)(tmp); 
}
#endif /* DATA_IN_ExtSRAM && DATA_IN_ExtSDRAM */
/**
  * @}
  */

/**
  * @}
  */

/**
  * @}
  */
