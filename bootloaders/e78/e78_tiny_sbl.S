.section .text,"axv"
.globl _start
_start:
# The ROM loads the stub at 0x40013000 in VLE mode.
#
# The build supplies BOOKE_STUB_SIZE. The bridge precedes the 48 KiB kernel region.

# 0. Service the core watchdog and initialize the destination and frame counter
e_lis    r25, 0xC000         # Clear TSR[ENW | WIS], as in KernelMPC5566 startup
mtspr    336, r25
se_li    r0, 0
e_lis    r3, 0x4001
e_add16i r3, r3, 0x4000 - BOOKE_STUB_SIZE
se_mr    r2, r3
e_li     r4, 0x1800 + BOOKE_STUB_SIZE / 8
se_mtctr r4

# 1. Configure SIU_PCR
e_lis    r31, 0xC3F9

e_li     r5, 0x060C
e_sth    r5, 0x00E6(r31)     # CNTX_A

e_li     r5, 0x0500
e_sth    r5, 0x00E8(r31)     # CNRX_A

e_li     r4, 0x0A04
e_sth    r4, 0x0104(r31)     # PCR98: SCK_D
e_sth    r4, 0x0114(r31)     # PCR106: PCS_D0

se_addi  r4, 0x10
e_sth    r4, 0x0108(r31)     # PCR100: SOUT_D

e_li     r4, 0x0914
e_sth    r4, 0x0106(r31)     # PCR99: SIN_D

# 2. Initialize DSPI_D
e_lis    r27, 0xFFF9
e_or2i   r27, 0xC000

e_lis    r6, 0x8001          # Shared SPI command
e_lis    r7, 0x0001          # Shared CONT=0 SPI command for words 3 and 6
se_stw   r6, 0(r27)          # MCR

e_lis    r4, 0x786A
e_or2i   r4, 0x2340
se_stw   r4, 0x0C(r27)       # CTAR0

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

# 4. Main loop
loop:
    # Alternate the kernel's watchdog words in three-word PCS0 transactions.
    se_mr       r5, r6
    e_or2i      r5, 0x542C
    se_bl        pushr
    se_mr       r5, r6
    e_or2i      r5, 0x6A2C
    se_bl        pushr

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
    se_lwz      r4, 0x2C(r27)       # Read DSPI_SR into r4
    e_rlwinm    r4, r4, 20, 28, 31  # Extract TXCTR from r4 (bits 16..19 -> 0..4)
    se_cmpi     r4, 0               # Check if TX FIFO is completely empty (0 entries)
    se_bne      pushr               # Spin while TXCTR > 0
    se_stw      r5, 0x34(r27)       # Push Word 1
    se_stw      r6, 0x34(r27)       # Push Word 2
    se_stw      r7, 0x34(r27)       # Push Word 3 (deasserts PCS if CONT=0)
    se_blr

.balign 8, 0
