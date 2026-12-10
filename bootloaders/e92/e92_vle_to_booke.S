    .section .text,"axv"
    .balign 4
    .globl _start

_start:
    # =========================================================================
    # PHASE 1: VLE MODE (Executing at 0x4000_xxxx via BAM's default TLB)
    # =========================================================================

    # 1. Map Virtual 0x5000_0000 -> Physical 0x4000_0000 as Book E (VLE=0) in TLB1 Entry 15
    e_lis   r3, 0x100F              # MAS0: TLBSEL=1 (TLB1), ESEL=15
    mtspr   624, r3

    e_lis   r3, 0x8000              # MAS1: Valid=1, TID=0, TS=0, TSIZE=8 (256 KB)
    e_or2i  r3, 0x0400
    mtspr   625, r3

    e_lis   r3, 0x5000              # MAS2: EPN=0x5000_0000, VLE=0 (Book E), I=1, G=1
    e_or2i  r3, 0x000A
    mtspr   626, r3

    e_lis   r3, 0x4000              # MAS3: RPN=0x4000_0000, RWX permissions (0x3F)
    e_or2i  r3, 0x003F
    mtspr   627, r3

    tlbwe
    se_isync

    # 2. Calculate (PC + 0x1000_0000) and branch into the 0x5000_xxxx Book E alias
    e_bl    get_pc_vle
get_pc_vle:
    se_mflr r3                      # r3 = runtime address of get_pc_vle (0x4000_xxxx)
    e_add16i r3, r3, (booke_trampoline - get_pc_vle)
    e_lis   r4, 0x1000
    se_add  r3, r4                 # Add the 0x1000_0000 alias offset
    se_mtctr r3
    se_bctr                         # Jump to 0x5000_xxxx (switches core to Book E fetch)

    # =========================================================================
    # PHASE 2: BOOK E MODE (Executing at 0x5000_xxxx)
    # =========================================================================
    .balign 4
booke_trampoline:
    # Search TLB1 for BAM's 0x4000_0000 entry using tlbsx
    .long   0x38600000              # li      r3, 0
    .long   0x7C769BA6              # mtspr   630, r3         (MAS6 = 0: TS=0, PID0=0)
    .long   0x3C804000              # lis     r4, 0x4000      (r4 = 0x4000_0000)
    .long   0x7C002724              # tlbsx   0, r4           (Find matching TLB1 entry)
    .long   0x7C000764              # tlbre                   (Read entry into MAS0..MAS3)

    # Modify MAS1: Keep Valid=1, clear IPROT (bit 1)
    .long   0x7C719AA6              # mfspr   r3, 625         (r3 = MAS1)
    .long   0x3CA0BFFF              # lis     r5, 0xBFFF
    .long   0x60A5FFFF              # ori     r5, r5, 0xFFFF
    .long   0x7C632838              # and     r3, r3, r5      (Clear IPROT)
    .long   0x64638000              # oris    r3, r3, 0x8000  (Ensure Valid=1)
    .long   0x7C719BA6              # mtspr   625, r3         (Write MAS1)

    # Modify MAS2: Clear VLE bit (bit 26 = 0x0020) so 0x4000_0000 becomes Book E
    .long   0x7C729AA6              # mfspr   r3, 626         (r3 = MAS2)
    .long   0x3CA0FFFF              # lis     r5, 0xFFFF
    .long   0x60A5FFDF              # ori     r5, r5, 0xFFDF
    .long   0x7C632838              # and     r3, r3, r5      (Clear VLE=0)
    .long   0x7C729BA6              # mtspr   626, r3         (Write MAS2)

    # Commit updated TLB1 entry for 0x4000_0000
    .long   0x7C0004AC              # msync
    .long   0x7C0007A4              # tlbwe
    .long   0x4C00012C              # isync

    # Calculate (PC - 0x1000_0000) and branch back to 0x4000_xxxx (now Book E!)
    .long   0x48000005              # bl      get_pc_booke
get_pc_booke:
    .long   0x7C6802A6              # mflr    r3              (r3 = runtime address in 0x5000_xxxx)
    .long   0x38630000 + (booke_return - get_pc_booke) # addi r3,r3,return offset
    .long   0x3C63F000              # addis   r3, r3, -0x1000 (r3 = PC - 0x1000_0000 -> 0x4000_xxxx)
    .long   0x7C6903A6              # mtctr   r3
    .long   0x4E800420              # bctr                    (Jump back to 0x4000_xxxx)

    # =========================================================================
    # PHASE 3: BOOK E MODE (Back at 0x4000_xxxx)
    # =========================================================================
    .balign 4
booke_return:
    # Invalidate temporary 0x5000_0000 alias (TLB1 Entry 15)
    .long   0x3C60100F              # lis     r3, 0x100F      (MAS0: TLB1, Entry 15)
    .long   0x7C709BA6              # mtspr   624, r3
    .long   0x38600000              # li      r3, 0           (MAS1: Valid = 0)
    .long   0x7C719BA6              # mtspr   625, r3
    .long   0x7C0007A4              # tlbwe
    .long   0x4C00012C              # isync

    # =========================================================================
    # FALL THROUGH DIRECTLY INTO YOUR BOOK E APPLICATION BELOW
    # =========================================================================
    .long   0x60000000              # Book E nop for 8-byte alignment
app_entry:
