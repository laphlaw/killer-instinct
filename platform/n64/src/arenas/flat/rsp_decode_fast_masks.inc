    .endr


    .align 4
FlatDirectMasks:
    .rept 8
    .half 0x800
    .endr
    .rept 8
    .half 0xf000
    .endr
    .rept 8
    .half 0x780
    .endr
    .rept 8
    .half 0x2
    .endr
    .rept 8
    .half 0x3c
    .endr
    .rept 8
    .half 0xf7bc
    .endr
    .rept 8
    .half 0x1
    .endr


    .align 4
FlatFastMasks:
    .rept 8
    .half 0x842
    .endr
    .rept 8
    .half 0xf7bc
    .endr
    .rept 8
    .half 0x1
