!!ARBfp1.0
# One colour with one alpha over the whole picture: the same as flatexact.fp for (this - picture) * alpha + picture, without a test of the picture's alpha.
# texcoord 2: 0.5, -0.5, 1/256; 3: colour * alpha + 1/256; 1 - alpha; 4: 255, 0.5, 1/255; 5: the alpha to store; 7: place on the screen, -1 to 1
TEMP R0, R1;
MOV R1, fragment.texcoord[2];
MAD R0.xy, fragment.texcoord[7], R1, R1.x;
TEX R0, R0, texture[1], 2D;
MAD R0, R0, fragment.texcoord[4].x, fragment.texcoord[4].y;
FLR R0, R0;
MAD R0.xyz, R0, fragment.texcoord[3].w, fragment.texcoord[3];
FLR R0, R0;
MUL R0.xyz, R0, fragment.texcoord[4].z;
MOV R0.w, fragment.texcoord[5].x;
MOV result.color, R0;
END
