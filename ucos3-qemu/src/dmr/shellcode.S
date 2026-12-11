/*
*********************************************************************************************************
*   shellcode.S -- a tiny position-independent CK803 (C-SKY v2, ABIv2) payload used to DEMONSTRATE the
*   no-NX property of the stock DM-32 (nommu -> all RAM executable, empirically confirmed by AppExecProbe).
*
*   It is NOT linked into the control flow. The harness COPIES these bytes into a data buffer (via bug#2's
*   arbitrary-write primitive) and then points the deferred-callback fn-ptr at that buffer, so the drain
*   task EXECUTES code that was delivered purely as data. That is the full arbitrary-code-execution chain
*   the stock's lc_shellcode.py performs (plant at a scratch RAM address + overwrite a fn-ptr).
*
*   Contract: called as fn(arg) -> arg is in r0. Payload writes the magic 0x5C to *(u32*)arg and returns,
*   so the C side can confirm "my injected code ran" by reading the mark word. Returning (rts) keeps the
*   demo non-fatal so later demos still run.
*
*   Assembling the payload here (rather than hardcoding bytes in C) guarantees the opcodes are exactly
*   what the toolchain emits for this CPU -- no hand-encoded-byte guesswork.
*********************************************************************************************************
*/
    .text
    .align  2
    .globl  sc_blob
    .globl  sc_blob_end
    .type   sc_blob, @function
sc_blob:
    movi    r1, 0x5C            /* magic marker                                                        */
    st.w    r1, (r0, 0)         /* *(u32 *)arg = 0x5C   (arg arrives in r0)                            */
    rts                         /* return to the drain caller -> non-fatal                             */
sc_blob_end:
    .size   sc_blob, sc_blob_end - sc_blob
