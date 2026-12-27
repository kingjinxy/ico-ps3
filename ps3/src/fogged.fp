!!ARBfp1.0
# The fog over the picture in one pass: the same as fog.fp into a picture of its own, then sharpexact.fp for (fog - picture) * fog's alpha + picture.
# Textures: 0 the depth, 1 the picture's copy, 2 the 256 colours. texcoord 2: 0.5, -0.5, 1/256, a little over 1; 3: 255, 0.5, -110, 1/65536;
# 4: 1/256, 0.5/256, 0.5; 5: 1/128, 1/256, 1/255; 7: place on the screen, -1 to 1
TEMP R0, R1, R2;
MOV R1, fragment.texcoord[2];
MAD R0.xy, fragment.texcoord[7], R1, R1.x;
TEX R1, R0, texture[0], 2D;
TEX R0, R0, texture[1], 2D;
MAD R1, R1, fragment.texcoord[3].x, fragment.texcoord[3].y;
FLR R1, R1;
MAD R2.x, R1.x, fragment.texcoord[2].z, fragment.texcoord[2].w;
MAD R2.x, R1.y, fragment.texcoord[3].w, R2.x;
ADD R1.w, R1.w, fragment.texcoord[3].z;
EX2 R1.w, R1.w;
MUL R2.x, R2.x, R1.w;
FLR R2.x, R2.x;
MAD R2.x, R2.x, fragment.texcoord[4].x, fragment.texcoord[4].y;
MOV R2.y, fragment.texcoord[4].z;
TEX R1, R2, texture[2], 2D;
MAD R1, R1, fragment.texcoord[3].x, fragment.texcoord[3].y;
FLR R1, R1;
MAD R0, R0, fragment.texcoord[3].x, fragment.texcoord[3].y;
FLR R0, R0;
ADD R2, R1, -R0;
MUL R2, R2, R1.w;
MAD R2, R2, fragment.texcoord[5].x, fragment.texcoord[5].y;
FLR R2, R2;
ADD R0, R0, R2;
MOV R2, fragment.texcoord[5];
MUL R0.xyz, R0, R2.z;
MUL R0.w, R1.w, R2.x;
MOV result.color, R0;
END
