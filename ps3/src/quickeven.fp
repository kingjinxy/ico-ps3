!!ARBfp1.0
# quick.fp for a texture whose sizes are not equally bright, see even() in gs.c: its colours are texture 1, from the distance * texcoord 2.x + 2.y
# texcoord 0: place in the texture, 0 to 1; w: distance; 1: colour / 128, times w; 2: -, -, K; 4: taken off, 0; 5: -, -, texture's alpha, or its alpha if it has none
# No MUL reads a texcoord, see mesh.fp.
TEMP R0, R1;
MOV R0, fragment.texcoord[0];
LG2 R0.w, R0.w;
ADD R0.w, R0.w, fragment.texcoord[2].z;
MAD R1, R0.w, fragment.texcoord[2].x, fragment.texcoord[2].y;
TEX R1, R1, texture[1], 2D;
TXL R0, R0, texture[0], 2D;
MUL R0.xyz, R0, R1;
MAD R0.w, R0.w, fragment.texcoord[5].z, fragment.texcoord[5].w;
RCP R1.x, fragment.texcoord[0].w;
MUL R0, R0, R1.x;
MOV R1, fragment.texcoord[1];
MAD R0, R0, R1, fragment.texcoord[4];
MOV result.color, R0;
END
