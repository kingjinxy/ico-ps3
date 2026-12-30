!!ARBfp1.0
# quicklayer.fp for a texture whose sizes are not equally bright, see even() in gs.c: its colours are texture 1, from the distance * texcoord 2.x + 2.y
# texcoord 0: place in the texture, 0 to 1; w: distance; 2: -, -, K; 3: colour / 128 times the blend factor, taken off; 6: the most a colour can be, -, -, alpha to be stored
TEMP R0, R1;
MOV R0, fragment.texcoord[0];
LG2 R0.w, R0.w;
ADD R0.w, R0.w, fragment.texcoord[2].z;
MAD R1, R0.w, fragment.texcoord[2].x, fragment.texcoord[2].y;
TEX R1, R1, texture[1], 2D;
TXL R0, R0, texture[0], 2D;
MUL R0.xyz, R0, R1;
MAD R0.xyz, R0, fragment.texcoord[3], fragment.texcoord[3].w;
MIN R0.xyz, R0, fragment.texcoord[6].x;
MOV R0.w, fragment.texcoord[6].w;
MOV result.color, R0;
END
