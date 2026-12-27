!!ARBfp1.0
# The picture that Shadow.c counts in, from the stencil: each count is 4, over 255 it starts again. Alpha as in nonzero.fp.
# The stencil is the lowest byte of the depth, read here as blue.
# texcoord 0: place; 2: 255, 0.5, 1/65536, 1/256; 3.w: 1/64
TEMP R0, R1, R2, R4, R5;
MOV R4, fragment.texcoord[2];
MOV R5, fragment.texcoord[3];
TEX R0, fragment.texcoord[0], texture[0], 2D;
MAD R1.x, R0.z, R4.x, R4.y;
FLR R1.x, R1.x;
MUL R1.x, R1.x, R5.w;
FRC R1.x, R1.x;
RCP R2.x, R4.x;
MAD R1.x, R1.x, R2.x, R1.x;
MOV R0, R1.x;
SGE R0.w, R1.x, R4.w;
MOV result.color, R0;
END
