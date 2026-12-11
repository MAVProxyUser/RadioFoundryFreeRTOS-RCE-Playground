/*
*********************************************************************************************************
*   rf.c -- FD6818 RF transceiver bring-up for the DM-32 testbed: tune the synthesizer + read RSSI, so
*   the exploit testbed is a REAL receiver (Stage 1 of real DMR RX). Ported 1:1 from the working Open25
*   driver (drivers/rf/fd6818/fd6818.c + drivers/rf/rfbus/rfbus.c + boards/dm32/radio_dm32.c).
*
*   The FD6818 is a single-chip VHF/UHF transceiver with an INTERNAL synthesizer -- no divider math, the
*   RX frequency is written directly in 10 Hz units. It is driven over a bit-banged 3-wire bus off the
*   SoC GPIO (CS=0x18, CLK=0x07, DATA=0x08). The FD6818 has its own reference; it does NOT depend on the
*   HR-C7000 (that is only needed for DMR decode + audio, Stage 2). RSSI/noise are read from the FD6818
*   directly (regs 0x67/0x65), so Stage 1 needs only this driver.  HW build only.
*********************************************************************************************************
*/
#ifdef HW
#include <os.h>

#define REG32(a)   (*(volatile CPU_INT32U *)(CPU_ADDR)(a))

/* ---- GPIO (pin index 0-95; bank A 0x14020000 / B 0x14100000 / C 0x14110000; DR@+0, DDR@+4, EXT@+0x50) */
static CPU_INT32U g_bank(CPU_INT32U pin){ return (pin<32u)?0x14020000u:((pin<64u)?0x14100000u:0x14110000u); }
static CPU_INT32U g_bit (CPU_INT32U pin){ return 1u<<(pin&31u); }
static void p_write(CPU_INT32U pin,int hi){ CPU_INT32U b=g_bank(pin),m=g_bit(pin); if(hi){REG32(b)|=m;}else{REG32(b)&=~m;} }
static void p_out  (CPU_INT32U pin,int hi){ p_write(pin,hi); REG32(g_bank(pin)+0x04u)|=g_bit(pin); }
static void p_in   (CPU_INT32U pin){ REG32(g_bank(pin)+0x04u)&=~g_bit(pin); }               /* DDR=0 input */
static int  p_read (CPU_INT32U pin){ return (REG32(g_bank(pin)+0x50u)&g_bit(pin))!=0; }      /* EXT levels  */

#define PIN_FD_CLK   0x07u
#define PIN_FD_DATA  0x08u
#define PIN_FD_CS    0x18u
#define PIN_VHF_LNA  0x22u
#define PIN_UHF_LNA  0x24u
#define UHF_FROM_HZ  280000000u

/* ---- timing. The 3-wire bus uses ~1us half-bit; the chip samples on the CLK rising edge and tolerates a
 * slower clock, so these busy loops need only be "at least ~1us" on the 168 MHz CPU. */
static void d_us(CPU_INT32U us){ volatile CPU_INT32U i; while(us--){ for(i=0;i<60u;i++){ } } }
static void d_ms(CPU_INT32U ms){ while(ms--){ d_us(1000u); } }

/* ---- 3-wire frame: write = 24 bits (addr&0x7F)<<16 | val; read = 8 addr bits (|0x80), release, 16 in.
 * MSB-first; data set while CLK low, chip samples on CLK rising. (rfbus.c write_3w/read_3w) */
static void send_bits(CPU_INT32U v,int n){
    int i;
    for(i=n-1;i>=0;i--){
        p_write(PIN_FD_CLK,0); p_out(PIN_FD_DATA, ((v>>i)&1u)!=0u); d_us(1u);
        p_write(PIN_FD_CLK,1); d_us(1u);
    }
}
static void rf_write(CPU_INT08U reg, CPU_INT16U val){
    p_write(PIN_FD_CS,0);
    send_bits(((CPU_INT32U)(reg&0x7Fu)<<16) | val, 24);
    p_write(PIN_FD_CLK,0); p_write(PIN_FD_CS,1);
}
static CPU_INT16U rf_read(CPU_INT08U reg){
    CPU_INT16U v=0u; int i;
    p_write(PIN_FD_CS,0);
    send_bits((CPU_INT32U)((reg&0x7Fu)|0x80u), 8);
    p_write(PIN_FD_CLK,0); p_in(PIN_FD_DATA); d_us(2u);
    for(i=0;i<16;i++){
        p_write(PIN_FD_CLK,0); d_us(1u);
        p_write(PIN_FD_CLK,1); v=(CPU_INT16U)((v<<1)|(p_read(PIN_FD_DATA)?1u:0u)); d_us(1u);
    }
    p_write(PIN_FD_CLK,0); p_write(PIN_FD_CS,1);
    return v;
}

/* ---- FD6818 register tables (verbatim from fd6818.c fd6818_variant_default) ---- */
typedef struct { CPU_INT08U reg; CPU_INT16U val; } regval_t;

static const regval_t init_table[] = {
    {0x00,0x8000},{0x00,0x0000},{0x37,0x1D0F},{0x13,0x03BE},{0x12,0x037B},{0x11,0x027B},
    {0x10,0x007A},{0x14,0x0019},{0x49,0x2A38},{0x7B,0x8420},{0x48,0x33EF},{0x1F,0x5454},
    {0x25,0xC1BA},{0x77,0x88EF},{0x3E,0xA037},{0x13,0x037E},{0x7D,0xE35E},{0x33,0xFE00},
    {0x34,0x0009},{0x33,0xFC00},{0x34,0x0019},{0x10,0x007A},{0x11,0x027B},{0x12,0x037B},
    {0x13,0x03BE},{0x14,0x0019},{0x1F,0x5454},{0x30,0xBFF1},{0x37,0x1D1F},{0x3E,0xA037},{0x47,0x0100},{0x48,0xBBBF},
    {0x49,0x2A38},{0x4E,0x4708},{0x4F,0x302F},{0x52,0x028F},{0x7B,0x8420},
    {0x09,0x006F},{0x09,0x106B},{0x09,0x2067},{0x09,0x3062},{0x09,0x4050},{0x09,0x5047},
    {0x09,0x603A},{0x09,0x702C},{0x09,0x8041},{0x09,0x9037},{0x09,0xA025},{0x09,0xB017},
    {0x09,0xC0E4},{0x09,0xD0CB},{0x09,0xE0B5},{0x09,0xF09F},
};
static const regval_t post_init_table[] = {
    {0x47,0x0000},{0x13,0x037E},{0x47,0x6042},{0x7E,0x302E},{0x2B,0xC000},{0x43,0x3028},
    {0x78,0x6968},{0x30,0x0000},{0x38,0xBA00},{0x39,0x00DB},{0x32,0x0244},{0x07,0x0470},
    {0x07,0x21CE},{0x51,0x0000},{0x3F,0x0000},{0x37,0x1F0F},{0x30,0x0000},{0x30,0xBFF1},
    {0x47,0x6042},{0x48,0xBBBF},
};
static const regval_t fm_table[] = {
    {0x30,0x0000},{0x13,0x037E},{0x47,0x0140},{0x7E,0x302E},{0x2B,0xC000},{0x43,0x3028},
    {0x07,0x0470},{0x07,0x21CE},{0x51,0x0000},{0x3F,0x0000},{0x37,0x1F0F},{0x30,0x0000},
    {0x30,0xBFF1},{0x47,0x0140},{0x48,0xBBBF},
};
static const regval_t dmr_table[] = {
    {0x47,0x0000},{0x30,0x0000},{0x30,0x0000},{0x13,0x037E},{0x47,0x0140},{0x48,0xBBBF},
    {0x7E,0xB03F},{0x2B,0x0700},{0x43,0x4048},{0x78,0x6968},{0x30,0x0000},{0x32,0x0244},
    {0x37,0x1F1F},{0x30,0x0000},{0x30,0xBFF1},{0x47,0x0140},{0x3F,0x0000},{0x47,0x0140},
};
/* band select: first row whose threshold the 10 Hz freq reaches; {from, r1A, r40} */
static const struct { CPU_INT32U from; CPU_INT16U r1a, r40; } bands[] = {
    {73999999u,0x1F80,0x3AF0},{36999999u,0x2F50,0x39F0},{26000000u,0x9F30,0x385C},
    {18499999u,0x3F48,0x38F0},{12399999u,0xAF28,0x375C},{ 9299999u,0x4F44,0x37F0},
    { 6199999u,0xBF24,0x365C},{ 4699999u,0x5F42,0x36F0},{ 3099999u,0xCF22,0x355C},
    { 2399999u,0x6F41,0x35F0},{ 1599999u,0xDF21,0x345C},
};
static int band_words(CPU_INT32U f10, CPU_INT16U *r1a, CPU_INT16U *r40){
    CPU_INT32U i;
    for(i=0u;i<sizeof(bands)/sizeof(bands[0]);i++){
        if(f10>=bands[i].from){ *r1a=bands[i].r1a; *r40=bands[i].r40; return 1; }
    }
    return 0;
}
static void wr_table(const regval_t *t, CPU_INT32U n){ CPU_INT32U i; for(i=0u;i<n;i++){ rf_write(t[i].reg,t[i].val); } }

#define FD_STATE  0x30u
#define FD_BW     0x43u
#define FD_CSS    0x0Cu
#define FD_NOISE  0x65u
#define FD_RSSI   0x67u
#define ST_IDLE   0x0000u
#define ST_RX     0xBFF1u
#define BW_FM_12K5 0x4008u
#define BW_DMR     0x4048u
#define CSS_LOCK  0x0200u

/* ---- live status (peekable over dbglink, and shown on the LCD) ---- */
CPU_INT32U  g_rf_freq_cur;       /* Hz currently tuned                       */
CPU_INT32U  g_rf_freq_req = 146520000u;  /* Hz requested (poke to retune)     */
CPU_INT32U  g_rf_lock;           /* 1 = synthesizer locked (0x0C bit9)        */
CPU_INT32U  g_rf_r67;            /* raw RSSI reg                              */
CPU_INT32U  g_rf_r65;            /* raw noise reg                            */
CPU_INT32U  g_rf_rssi_raw;       /* (0x67 & 0x1FF) >> 1  (1 dB steps)         */
 CPU_INT32S g_rf_rssi_dbm;       /* raw - 160                                */
CPU_INT32U  g_rf_noise;          /* (0x65 & 0xFF) + 25                       */
CPU_INT32U  g_rf_dmr;            /* 0 = FM bandwidth, 1 = DMR bandwidth       */
CPU_INT32U  g_rf_bw_req = 0x3028u;   /* FM bandwidth reg 0x43: 0x3028=25k, 0x4008=12.5k (poke to change) */
CPU_INT32U  g_rf_bw_cur;         /* last bandwidth applied                    */

void  Rf_Init (void)
{
    /* bus idle: CS high (deselected), CLK low; DATA becomes output in send_bits */
    p_out(PIN_FD_CS, 1);
    p_out(PIN_FD_CLK, 0);
    p_out(PIN_FD_DATA, 0);
    /* fd6818_init: soft reset, 10 ms, init table (after the reset entry), post-init */
    rf_write(init_table[0].reg, init_table[0].val);     /* 0x00 <- 0x8000 */
    d_ms(10u);
    wr_table(init_table+1, (sizeof(init_table)/sizeof(init_table[0]))-1u);
    wr_table(post_init_table, sizeof(post_init_table)/sizeof(post_init_table[0]));
    /* enter FM */
    wr_table(fm_table, sizeof(fm_table)/sizeof(fm_table[0]));
}

void  Rf_SetModeDmr (void)   /* FD6818 into DMR: routes its output to the HR-C7000 baseband */
{
    wr_table(dmr_table, sizeof(dmr_table)/sizeof(dmr_table[0]));
}

void  Rf_Tune (CPU_INT32U hz, int dmr)
{
    CPU_INT32U f = (hz + 5u) / 10u;
    CPU_INT16U r1a, r40;
    int uhf = (hz >= UHF_FROM_HZ);

    /* LNA for the band */
    p_write(PIN_UHF_LNA, uhf);
    p_write(PIN_VHF_LNA, !uhf);
    /* set_freq: idle, band words, freq lo/hi */
    rf_write(FD_STATE, ST_IDLE);
    if (band_words(f, &r1a, &r40)) {
        if (r1a != 0u) { rf_write(0x1Au, r1a); }
        rf_write(0x40u, r40);
    }
    rf_write(0x38u, (CPU_INT16U)(f & 0xFFFFu));
    rf_write(0x39u, (CPU_INT16U)(f >> 16));
    /* bandwidth + RX */
    rf_write(FD_BW, dmr ? BW_DMR : (CPU_INT16U)g_rf_bw_req);
    rf_write(FD_STATE, ST_RX);
    g_rf_freq_cur = hz;
    g_rf_bw_cur = g_rf_bw_req;
    g_rf_dmr = (CPU_INT32U)(dmr != 0);
}

/* read lock + RSSI + noise into the globals; retune if g_rf_freq_req changed. Call from the UI loop. */
void  Rf_Poll (void)
{
    CPU_INT16U r;
    if (g_rf_freq_req != g_rf_freq_cur || g_rf_bw_req != g_rf_bw_cur) {
        Rf_Tune(g_rf_freq_req, (int)g_rf_dmr);
    }
    r = rf_read(FD_CSS);  g_rf_lock = (r & CSS_LOCK) ? 1u : 0u;
    r = rf_read(FD_RSSI); g_rf_r67 = r; g_rf_rssi_raw = (r & 0x1FFu) >> 1; g_rf_rssi_dbm = (CPU_INT32S)g_rf_rssi_raw - 160;
    r = rf_read(FD_NOISE); g_rf_r65 = r; g_rf_noise = (r & 0xFFu) + 25u;
}

/* synthesizer lock poll after a tune: FD6818_LOCK_READS (3) set reads in a row, 1 ms apart */
int  Rf_WaitLock (CPU_INT32U timeout_ms)
{
    CPU_INT32U ms; int run = 0;
    for (ms = 0u; ; ms++) {
        if (rf_read(FD_CSS) & CSS_LOCK) { if (++run >= 3) { return 1; } }
        else { run = 0; if (ms >= timeout_ms) { return 0; } }
        d_ms(1u);
    }
}
#endif /* HW */
