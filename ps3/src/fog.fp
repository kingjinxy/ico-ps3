!!ARBfp1.0
# The fog's colour for each pixel, from its depth (ZFog.c): bits 16 to 23 of the PS2's depth pick one of 256 colours. Nearer pixels, with
# more bits, are left out by the depth test when the result is drawn.
# The RSX keeps depth as a number of 8 bits of exponent (read here as alpha) and 16 bits of mantissa (red, green); see DEEPEST in gs.c.
# texcoord 0: place; 2: 255, 0.5, 1/65536, 1/256; 3: -110, a little over 1, 0.5/256
TEMP R0, R1, R2, R3, R4, R5;
MOV R4, fragment.texcoord[2];
MOV R5, fragment.texcoord[3];
MOV R0, fragment.texcoord[0];
TEX R1, R0, texture[0], 2D;
MAD R1, R1, R4.x, R4.y;
FLR R1, R1;
MAD R2.x, R1.x, R4.w, R5.y;
MAD R2.x, R1.y, R4.z, R2.x;
ADD R3.x, R1.w, R5.x;
EX2 R3.x, R3.x;
MUL R2.x, R2.x, R3.x;
FLR R2.x, R2.x;
MAD R2.x, R2.x, R4.w, R5.z;
MOV R2.y, R4.y;
TEX R0, R2, texture[1], 2D;
MOV result.color, R0;
END
