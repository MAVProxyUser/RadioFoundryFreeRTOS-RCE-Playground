/*
*********************************************************************************************************
*                                             uC/CPU  --  C-SKY (CK803S) port
*
*                   SPDX-License-Identifier: APACHE-2.0  (derived from Silicon Labs uC/CPU)
*
* C-SKY ABIv2, CK803S, little-endian, 32-bit.  Stack grows HI->LO, SP = r14, LR = r15.
* Critical sections use the STATUS_LOCAL method: CPU_SR_Save reads PSR (cr0) and clears IE;
* CPU_SR_Restore writes PSR back (see src/port/cpu_a.S).
*********************************************************************************************************
*/

#ifndef  CPU_MODULE_PRESENT
#define  CPU_MODULE_PRESENT

#include  <cpu_def.h>
#include  <cpu_cfg.h>

#ifdef __cplusplus
extern  "C" {
#endif

typedef            void        CPU_VOID;
typedef            char        CPU_CHAR;
typedef  unsigned  char        CPU_BOOLEAN;
typedef  unsigned  char        CPU_INT08U;
typedef    signed  char        CPU_INT08S;
typedef  unsigned  short       CPU_INT16U;
typedef    signed  short       CPU_INT16S;
typedef  unsigned  int         CPU_INT32U;
typedef    signed  int         CPU_INT32S;
typedef  unsigned  long long   CPU_INT64U;
typedef    signed  long long   CPU_INT64S;
typedef            float       CPU_FP32;
typedef            double      CPU_FP64;

typedef  volatile  CPU_INT08U  CPU_REG08;
typedef  volatile  CPU_INT16U  CPU_REG16;
typedef  volatile  CPU_INT32U  CPU_REG32;
typedef  volatile  CPU_INT64U  CPU_REG64;

typedef            void      (*CPU_FNCT_VOID)(void);
typedef            void      (*CPU_FNCT_PTR )(void *p_obj);

#define  CPU_CFG_ADDR_SIZE              CPU_WORD_SIZE_32
#define  CPU_CFG_DATA_SIZE              CPU_WORD_SIZE_32
#define  CPU_CFG_DATA_SIZE_MAX          CPU_WORD_SIZE_64
#define  CPU_CFG_ENDIAN_TYPE            CPU_ENDIAN_TYPE_LITTLE   /* CK803S is little-endian.            */

#if     (CPU_CFG_ADDR_SIZE == CPU_WORD_SIZE_64)
typedef  CPU_INT64U  CPU_ADDR;
#elif   (CPU_CFG_ADDR_SIZE == CPU_WORD_SIZE_32)
typedef  CPU_INT32U  CPU_ADDR;
#elif   (CPU_CFG_ADDR_SIZE == CPU_WORD_SIZE_16)
typedef  CPU_INT16U  CPU_ADDR;
#else
typedef  CPU_INT08U  CPU_ADDR;
#endif

#if     (CPU_CFG_DATA_SIZE == CPU_WORD_SIZE_64)
typedef  CPU_INT64U  CPU_DATA;
#elif   (CPU_CFG_DATA_SIZE == CPU_WORD_SIZE_32)
typedef  CPU_INT32U  CPU_DATA;
#elif   (CPU_CFG_DATA_SIZE == CPU_WORD_SIZE_16)
typedef  CPU_INT16U  CPU_DATA;
#else
typedef  CPU_INT08U  CPU_DATA;
#endif

typedef  CPU_DATA    CPU_ALIGN;
typedef  CPU_ADDR    CPU_SIZE_T;

#define  CPU_CFG_STK_GROWTH       CPU_STK_GROWTH_HI_TO_LO        /* C-SKY stack grows high->low.        */
#define  CPU_CFG_STK_ALIGN_BYTES  (sizeof(CPU_ALIGN))

typedef  CPU_INT32U               CPU_STK;
typedef  CPU_ADDR                 CPU_STK_SIZE;

#define  CPU_CFG_CRITICAL_METHOD    CPU_CRITICAL_METHOD_STATUS_LOCAL
typedef  CPU_INT32U                 CPU_SR;                      /* Holds a saved PSR (cr0).            */

#if     (CPU_CFG_CRITICAL_METHOD == CPU_CRITICAL_METHOD_STATUS_LOCAL)
#define  CPU_SR_ALLOC()             CPU_SR  cpu_sr = (CPU_SR)0
#else
#define  CPU_SR_ALLOC()
#endif

#if     (CPU_CFG_CRITICAL_METHOD == CPU_CRITICAL_METHOD_STATUS_LOCAL)
#define  CPU_INT_DIS()         do { cpu_sr = CPU_SR_Save(); } while (0)
#define  CPU_INT_EN()          do { CPU_SR_Restore(cpu_sr); } while (0)
#endif

#ifdef   CPU_CFG_INT_DIS_MEAS_EN
#define  CPU_CRITICAL_ENTER()  do { CPU_INT_DIS();         \
                                    CPU_IntDisMeasStart(); }  while (0)
#define  CPU_CRITICAL_EXIT()   do { CPU_IntDisMeasStop();  \
                                    CPU_INT_EN();          }  while (0)
#else
#define  CPU_CRITICAL_ENTER()  do { CPU_INT_DIS(); } while (0)
#define  CPU_CRITICAL_EXIT()   do { CPU_INT_EN();  } while (0)
#endif

#define  CPU_MB()
#define  CPU_RMB()
#define  CPU_WMB()

                                                                /* CntLeadZeros: use the uC-CPU C version (cpu_core.c).*/
#if 0
#define  CPU_CFG_LEAD_ZEROS_ASM_PRESENT
#endif
#if 0
#define  CPU_CFG_TRAIL_ZEROS_ASM_PRESENT
#endif

void    CPU_IntDis    (void);
void    CPU_IntEn     (void);
CPU_SR  CPU_SR_Save   (void);
void    CPU_SR_Restore(CPU_SR  cpu_sr);

#ifdef __cplusplus
}
#endif

#endif                                                          /* End of CPU module include.           */
