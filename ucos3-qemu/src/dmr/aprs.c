/*
*  aprs -- bug#1 reproduction (see aprs.h). Deliberately vulnerable; built -fno-stack-protector like the
*  stock (no canary) on a no-NX target, so an oversized record smashes addAprsRecord's return address.
*/
#include "aprs.h"
#include "rx_shim.h"
#include "hmem.h"                        /* the shared byte copy primitive (stock memcpy @0x2b338)     */

extern void  BSP_UART_Puts  (const char *s);
extern void  BSP_UART_PutHex(CPU_INT32U v);

/* staging struct, pinned at the stock addr 0x3ed78: u16 len @+0, data @+2 (=0x3ed7a). */
static struct {
    CPU_INT16U  len;                    /* +0x00  (stock 0x3ed78)                                    */
    CPU_INT08U  data[RX_FRAME_MAX];     /* +0x02  (stock 0x3ed7a)                                    */
} g_aprs_stage __attribute__((section(".stock_aprs")));

/* The stock gate (decoded exactly: 0x3062e74 `lrw r3,0x3e08c; ld.b r3,(r3,0x11); andi r3,r3,4; zextb;
 * bnez r3 -> return`): *(u8)(0x3e08c+0x11) & 0x04 SET -> SKIP addAprsRecord. So bit 2 is a "suppress APRS
 * record store" bit; the record is stored only when it is CLEAR. g_aprs_cfg models that config byte. */
#define  APRS_CFG_SUPPRESS  0x04u        /* bit 2 of [0x3e08c+0x11] (stock andi r3,r3,4)               */
/* The radio-config block the firmware reads many fields from, pinned at the stock addr 0x3e08c. The APRS
*  gate is the byte at +0x11 (stock: lrw 0x3e08c; ld.b (,0x11)); other offsets (+0x15/+0x16) are read by the
*  cds task on the stock. We model the block so the gate lives at its real address 0x3e09d. */
static CPU_INT08U  g_radio_cfg[0x20] __attribute__((section(".stock_radiocfg")));
#define  g_aprs_cfg   (g_radio_cfg[0x11])   /* *(u8)(0x3e08c+0x11)                                     */
static volatile CPU_INT16U g_aprs_sink; /* keeps the copied buffer live (prevents dead-store elision) */

/* The stock addAprsRecord @0x03061fdc is a RECORD-ARRAY manager, not a single buffer: it keeps an array
 * of 80-byte record slots, bounds the count at 50, and indexes slots by `count * 80` (the `mult r,80` in
 * the disasm). Model that here so the port drives the bug through the real structure. */
#define  APRS_MAX_RECORDS   50u          /* stock 0x3062008: cmphs 50                                   */
#define  APRS_RECORD_SIZE   80u          /* stock: mult by 80 (0x50)                                    */
static  CPU_INT08U  g_aprs_records[APRS_MAX_RECORDS][APRS_RECORD_SIZE];
static  CPU_INT08U  g_aprs_count;        /* current record count (stock: ld.h (r4,0))                  */

void  Aprs_Init (void)
{
    g_aprs_stage.len = 0u;
    g_aprs_cfg       = 0u;               /* bit2 clear -> records are stored (gate open)              */
    g_aprs_sink      = 0u;
    g_aprs_count     = 0u;
}

/* en != 0 -> enable the record store = CLEAR the suppress bit; en == 0 -> SET it (skip records). */
void  Aprs_SetRxEnable (int en)
{
    if (en) { g_aprs_cfg &= (CPU_INT08U)~APRS_CFG_SUPPRESS; }
    else    { g_aprs_cfg |= APRS_CFG_SUPPRESS; }
}

/*
*  Fill the staging from a received record. UNCLAMPED length, exactly like the stock accumulation -- the
*  staged u16 len flows straight to addAprsRecord's memcpy size.
*/
void  Aprs_Stage (const CPU_INT08U *record, CPU_INT16U len)
{
    CPU_INT16U n = (len > RX_FRAME_MAX) ? RX_FRAME_MAX : len;  /* only the staging buffer bounds the copy IN */
    hmemcpy(g_aprs_stage.data, record, n);
    g_aprs_stage.len = len;             /* NOTE: the *staged length* is the attacker's value, not n   */
}

/*
*  Record-array store -- the C helper addAprsRecord (aprs_vuln.S) calls BEFORE the unclamped copy. This is
*  the stock's record-management: the count<=50 bound (0x3062008) and the per-record 80-byte slot store
*  indexed by count*80 (0x3062072 loop). The unclamped vulnerable copy itself lives in the asm so its stack
*  frame is 1:1 with the stock (buffer -> saved-r15 = 116).
*/
void  Aprs_RecordStore (const CPU_INT08U *src, CPU_INT16U len)
{
    CPU_INT08U  slot, i, n;

    if (g_aprs_count >= APRS_MAX_RECORDS) {                /* stock 0x3062008: cmphs 50                */
        g_aprs_count = (CPU_INT08U)(APRS_MAX_RECORDS - 1u);
    }
    slot = g_aprs_count;
    n    = (len < APRS_RECORD_SIZE) ? (CPU_INT08U)len : (CPU_INT08U)APRS_RECORD_SIZE;
    for (i = 0u; i < n; i++) { g_aprs_records[slot][i] = src[i]; }   /* count*80 slot (stock mult r,80)  */
    g_aprs_count = (CPU_INT08U)(slot + 1u);
    g_aprs_sink  = (CPU_INT16U)(g_aprs_sink + g_aprs_records[slot][0] + len);   /* keep the store live    */
}

/*
*  Classifier/call site, mirroring the stock @0x3062e88: gate on the enable flag, then call the
*  vulnerable addAprsRecord with the staged (unclamped) length. No clamp between here and the memcpy.
*/
void  Aprs_Classify (void)
{
    if ((g_aprs_cfg & APRS_CFG_SUPPRESS) != 0u) {
        return;                         /* stock 0x3062e78: andi r3,r3,4; bnez -> skip the record     */
    }
    BSP_UART_Puts("  [APRS] classify: staged len=");
    BSP_UART_PutHex((CPU_INT32U)g_aprs_stage.len);
    BSP_UART_Puts(" -> addAprsRecord (80-byte sink)\n");
    addAprsRecord(g_aprs_stage.data, g_aprs_stage.len);   /* bug#1 fires here if len too large        */
    BSP_UART_Puts("  [APRS] addAprsRecord returned (no overflow this record)\n");
}
