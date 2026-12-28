!!ARBfp1.0
TEMP R0, R1, R2, R3;
MOV R3, fragment.texcoord[1];
TEX R1, fragment.texcoord[0], texture[1], 2D;
TEX R2, fragment.texcoord[0], texture[2], 2D;
TEX R0, fragment.texcoord[0], texture[0], 2D;
MUL R0, R0, R3.w;
ADD R0, R0, fragment.texcoord[3];
MAD R0, R1, R3, R0;
MAD R0, R2, fragment.texcoord[2], R0;
MOV result.color, R0;
END
