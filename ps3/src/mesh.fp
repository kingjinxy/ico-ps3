!!ARBfp1.0
# One pixel of a model: as gs.fp, but the texture is read and smoothed by the RSX itself, from the size (mipmap) the PS2 would choose.
# texcoord 0: place in the texture in texels; w: distance, from which the PS2 chooses: log2(w) + K
# 1, 4, 5, 6 as in gs.fp; 2: 1/width, 1/height, K, a little
TEMP R0, R1, R3, R4, R5, R6, R7, R8;
MOV R5, fragment.texcoord[5];
MOV R6, fragment.texcoord[6];
MOV R7, fragment.texcoord[4];
MOV R8, fragment.texcoord[2];
MOV R4, fragment.texcoord[0];
MUL R0.xy, R4, R8;
LG2 R1.x, R4.w;
ADD R0.w, R1.x, R8.z;
TXL R3, R0, texture[0], 2D;
MAD R3, R3, R7.x, R7.y;
FLR R3, R3;
MAD R3.w, R3.w, R5.z, R5.w;
RCP R4.x, R4.w;
MOV R1, fragment.texcoord[1];
MUL R1, R1, R4.x;
MAD R1, R1, R7.x, R6.w;
FLR R1, R1;
MUL R3, R3, R1;
MAD R3, R3, R7.w, R8.w;
FLR R3, R3;
MIN R3, R3, R7.x;
MAD R1.x, R3.w, R6.x, R6.y;
MUL R1.x, R1.x, R7.w;
MAD R0.xyz, R3, R1.x, R8.w;
FLR R0, R0;
MUL R0.xyz, R0, R7.z;
MUL R0.w, R3.w, R7.w;
MOV result.color, R0;
END
