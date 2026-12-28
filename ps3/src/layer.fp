!!ARBfp1.0
# One pixel of a model as mesh.fp makes it, where all corners have one colour, no light changes it and the texture has one alpha: all but the texture is known before.
# texcoord 0: place in the texture in texels; w: distance; 2: 1/width, 1/height, K, 0; 3: colour / 128, a little; 4: 255, 0.5, 1/255; 6: blend factor, a little, -, alpha to be stored
# No MUL reads a texcoord, see mesh.fp.
TEMP R0, R1;
MOV R0, fragment.texcoord[0];
MAD R0.xy, R0, fragment.texcoord[2], fragment.texcoord[2].w;
LG2 R0.w, R0.w;
ADD R0.w, R0.w, fragment.texcoord[2].z;
TXL R0, R0, texture[0], 2D;
MAD R0.xyz, R0, fragment.texcoord[4].x, fragment.texcoord[4].y;
FLR R0.xyz, R0;
MAD R0.xyz, R0, fragment.texcoord[3], fragment.texcoord[3].w;
FLR R0.xyz, R0;
MIN R0.xyz, R0, fragment.texcoord[4].x;
MAD R0.xyz, R0, fragment.texcoord[6].x, fragment.texcoord[6].y;
FLR R0.xyz, R0;
MOV R1, fragment.texcoord[4];
MUL R0.xyz, R0, R1.z;
MOV R0.w, fragment.texcoord[6].w;
MOV result.color, R0;
END
