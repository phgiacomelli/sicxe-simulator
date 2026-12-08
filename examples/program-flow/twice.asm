        MCDEFN
DEST    TWOVAL N
        MCDEFN
MARK    LOADN V
MARK    LDA #V
        MCEND
DEST    LOADN N
        MCEND
LIB     START 0x400
        EXTDEF TWICE
TWICE   TWOVAL 7
        ADDR A,A
        RSUB
        END
