        MCDEFN
ROT     LOADN N
ROT     LDA #N
        MCEND
LIB     START 0
        EXTDEF SETE
SETE    LOADN 7
        RSUB
        END
