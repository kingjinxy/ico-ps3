!!ARBfp1.0
# One pixel of a model: as gs.fp, but the texture is read and smoothed by the RSX itself, from the size (mipmap) the PS2 would choose.
# texcoord 0: place in the texture in texels; w: distance, from which the PS2 chooses: log2(w) + K; 1: colour, times w; 2: 1/width, 1/height, K, 0
# 4: 255, 0.5, 1/255, 1/128; 5: 1/128, a little, texture has alpha, its alpha if not; 6: blend factor = alpha * x + y (1 is 1); 255, 1/16
# Two registers: the RSX gets slower with each. No MUL reads a texcoord: cgcomp then turns off its correction for the distance.
TEMP R0, R1;
RCP R0.x, fragment.texcoord[0].w;
MOV R1, fragment.texcoord[1];
MUL R1, R1, R0.x;
MAD R1, R1, fragment.texcoord[6].z, fragment.texcoord[6].w;
FLR R1, R1;
MOV R0, fragment.texcoord[0];
MAD R0.xy, R0, fragment.texcoord[2], fragment.texcoord[2].w;
LG2 R0.w, R0.w;
ADD R0.w, R0.w, fragment.texcoord[2].z;
TXL R0, R0, texture[0], 2D;
MAD R0, R0, fragment.texcoord[4].x, fragment.texcoord[4].y;
FLR R0, R0;
MAD R0.w, R0.w, fragment.texcoord[5].z, fragment.texcoord[5].w;
MUL R0, R0, R1;
MAD R0, R0, fragment.texcoord[5].x, fragment.texcoord[5].y;
FLR R0, R0;
MIN R0, R0, fragment.texcoord[4].x;
MAD R1.x, R0.w, fragment.texcoord[6].x, fragment.texcoord[6].y;
MAD R0.xyz, R0, R1.x, fragment.texcoord[5].y;
FLR R0.xyz, R0;
MOV R1, fragment.texcoord[4];
MUL R0.xyz, R0, R1.z;
MUL R0.w, R0.w, R1.w;
MOV result.color, R0;
END
