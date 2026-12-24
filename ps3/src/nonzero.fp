!!ARBfp1.0
# Copies a texture; alpha becomes 1 where any colour is not zero, else 0 (TEXA's AEM, for a texture without alpha of its own).
# texcoord 0: place; 2: 255, 0.5, 1/65536, 1/256
TEMP R0, R1, R4;
MOV R4, fragment.texcoord[2];
TEX R0, fragment.texcoord[0], texture[0], 2D;
MAX R1.x, R0.x, R0.y;
MAX R1.x, R1.x, R0.z;
SGE R0.w, R1.x, R4.w;
MOV result.color, R0;
END
