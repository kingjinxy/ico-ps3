!!ARBfp1.0
# Dust, the same as gs.fp for sprites that only add, with the texture's own colours: one read from a copy 16 times as large, which gs.fp has smoothed
# before (enlarged() in gs.c), as the PS2 smooths in steps of 1/16.
# texcoord 0: place in the texture in texels; 1: w: alpha / 255; 2: 16, 1/256, 1/1024, 0.5/1024; 3: 255, 128, 0.5, 1/128; 4: 255/128, 1/255
TEMP R0, R1;
MOV R1, fragment.texcoord[2];
MAD R0.xy, fragment.texcoord[0], R1.x, R1.y;
FLR R0.xy, R0;
MAD R0.xy, R0, R1.z, R1.w;
TEX R0, R0, texture[0], 2D;
MAD R0, R0, fragment.texcoord[3].xxxy, fragment.texcoord[3].z;
FLR R0, R0;
MOV R1.x, fragment.texcoord[1].w;
MUL R0.w, R0.w, R1.x;
MAD R0.w, R0.w, fragment.texcoord[4].x, R1.y;
FLR R0.w, R0.w;
MUL R0.w, R0.w, fragment.texcoord[3].w;
MAD R0.xyz, R0, R0.w, R1.y;
FLR R0.xyz, R0;
MUL R0.xyz, R0, fragment.texcoord[4].y;
MOV result.color, R0;
END
