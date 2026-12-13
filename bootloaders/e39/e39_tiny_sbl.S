.section .text,"axv"
.globl _start
_start:
# Entry assumptions from BAM:
# The ROM loads the stub at 0x40007000 in VLE mode.
# The build supplies BOOKE_STUB_SIZE. The bridge precedes the 44 KiB kernel region.

# 0. Initialize destination and frame counter
e_lis    r3, 0x4000
e_or2i   r3, 0x8000
e_add16i r3, r3, -BOOKE_STUB_SIZE
se_mr    r2, r3
e_li     r4, 0x1600 + BOOKE_STUB_SIZE / 8
se_mtctr r4

# 1. Configure SIU_PCR
e_lis    r31, 0xC3F9

e_li     r5, 0x060C
e_sth    r5, 0x00E6(r31)     # CNTX_A

e_li     r5, 0x0500
e_sth    r5, 0x00E8(r31)     # CNRX_A

e_li     r4, 0x0604
e_sth    r4, 0x00FA(r31)     # SCK_A
e_sth    r4, 0x00FE(r31)     # SOUT_A
e_sth    r4, 0x0102(r31)     # PCS_A1
e_li     r4, 0x0504
e_sth    r4, 0x00FC(r31)     # SIN_A

# 2. Initialize DSPI_A for active-low PCS1 and 500 kHz from the 24 MHz BAM clock.
e_lis    r27, 0xFFF9
e_lis    r4, 0x813F
e_or2i   r4, 0x0C01
se_stw   r4, 0(r27)          # MCR: master, idle-high PCS, clear FIFOs and halt
e_lis    r4, 0x7A65
e_or2i   r4, 0x1034
se_stw   r4, 0x0C(r27)       # CTAR0: 16 bits, SPI mode 1
se_li    r0, 0
se_stw   r0, 0x30(r27)       # RSER: poll only
e_lis    r4, 0x813F
se_stw   r4, 0(r27)          # Release HALT

e_lis    r5, 0x0002          # PCS1, CONT=0; send the zero-word device probe
se_bl    pushr
e_lis    r6, 0x0002
se_mr    r7, r6
se_btsti r5, 16              # POPR bit 15 selects the watchdog command pair
se_bne   watchdog_d600
e_or2i   r6, 0xD401
e_or2i   r7, 0xDC00
se_b     watchdog_ready
watchdog_d600:
e_or2i   r6, 0xDE01
e_or2i   r7, 0xD600
watchdog_ready:

# 3. Restore MB0. One request at a time: RX 0x011, TX echo 0x031.
e_lis    r29, 0xFFFC
se_stw   r0, 0(r29)          # Wake CAN, retain single-mailbox MAXMB=0
e_add16i r28, r29, 0x80
e_lis    r26, 0x0044         # RX ID 0x011 << 18
se_stw   r26, 4(r28)
se_li    r24, 1
se_stw   r24, 0x30(r29)
se_li    r4, 4
se_stb   r4, 0(r28)          # RX EMPTY; BAM leaves standard frame, DLC=8
e_lis    r25, 0xC000         # Core watchdog service value

# 4. Main loop
loop:
    # Feed the external watchdog in two separate PCS1 transactions.
    se_mr   r5, r6
    se_bl   pushr
    se_mr   r5, r7
    se_bl   pushr

wait:
    # Feed core watchdog
    mtspr    336, r25

    # Check MB0 receive flag
    se_lwz   r4, 0x30(r29)
    se_btsti r4, 31
    se_beq   wait

    # Lock MB0 and read payload
    se_lwz   r4, 0(r28)
    se_lwz   r30, 8(r28)
    se_lwz   r31, 12(r28)

    # Store payload and advance destination
    e_stmw   r30, 0(r3)     # aligned 64-bit write initializes RAM ECC
    se_addi  r3, 8

    # Convert locked RX mailbox to TX, retaining standard format and DLC=8.
    se_stw   r24, 0x30(r29)
    se_li    r4, 8
    se_stb   r4, 0(r28)      # TX INACTIVE
    se_lwz   r4, 8(r29)      # Release RX lock
    se_bseti r26, 8          # ID 0x011 -> 0x031 (bit 23)
    se_stw   r26, 4(r28)
    se_stw   r30, 8(r28)
    se_stw   r31, 12(r28)
    mbar 0                   # Complete RAM and mailbox writes before echo TX
    se_li    r4, 12
    se_stb   r4, 0(r28)      # TX DATA, retain DLC=8
echo_wait:
    mtspr    336, r25
    se_lwz   r4, 0x30(r29)
    se_btsti r4, 31
    se_beq   echo_wait
    se_stw   r24, 0x30(r29)
    se_bclri r26, 8          # Restore RX ID 0x011
    se_stw   r26, 4(r28)
    se_li    r4, 4
    se_stb   r4, 0(r28)      # RX EMPTY before host sends next frame

    # Decrement frame counter and repeat
    e_bdnz   loop

    # Every store was committed before echo; synchronize instruction fetch and jump.
    se_mtlr  r2
    se_isync
    se_blr                   # PC <- saved download start


pushr:
    e_lis    r4, 0x8000
    se_stw   r4, 0x2C(r27)   # Clear TCF
    se_stw   r5, 0x34(r27)   # PUSHR
transfer_wait:
    se_lwz   r4, 0x2C(r27)
    se_btsti r4, 0
    se_beq   transfer_wait
    se_lwz   r5, 0x38(r27)   # Drain POPR, return the probe result in r5
    se_blr

.balign 8, 0
