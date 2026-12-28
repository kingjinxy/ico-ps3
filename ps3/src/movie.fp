!!ARBfp1.0
# One half picture of a movie made whole, and to RGB. Lines it has are kept; the others by the algorithm of bwdif (Thomas Mundt's "Bob Weaver", after
# yadif and the BBC's Weston filter, PH-2071), written anew. Textures: this picture, the one before, the one after, the two half pictures around this
# one (they have the missing lines), U, V. Numbers: see movieField(). R4, R5: those two at lines 0, 2, -2, 4; R9: at -4. R6, R7, R8: this one at -1, 1,
# -3, 3; the one before and after at -1, 1.
TEMP R0, R1, R2, R3, R4, R5, R6, R7, R8, R9, R10, R11, R12, R13, R14;
MOV R0, fragment.texcoord[4];
MOV R1, fragment.texcoord[5];
MOV R13, fragment.texcoord[2];
MOV R14, fragment.texcoord[3];
MOV R2, fragment.texcoord[0];
TEX R3, R2, texture[0], 2D;
TEX R4.x, R2, texture[3], 2D;
TEX R5.x, R2, texture[4], 2D;
ADD R2.y, R2, R1.w;
TEX R6.y, R2, texture[0], 2D;
TEX R7.y, R2, texture[1], 2D;
TEX R8.y, R2, texture[2], 2D;
ADD R2.y, R2, R1.w;
TEX R4.y, R2, texture[3], 2D;
TEX R5.y, R2, texture[4], 2D;
ADD R2.y, R2, R1.w;
TEX R6.w, R2, texture[0], 2D;
ADD R2.y, R2, R1.w;
TEX R4.w, R2, texture[3], 2D;
TEX R5.w, R2, texture[4], 2D;
MOV R2, fragment.texcoord[0];
ADD R2.y, R2, -R1.w;
TEX R6.x, R2, texture[0], 2D;
TEX R7.x, R2, texture[1], 2D;
TEX R8.x, R2, texture[2], 2D;
ADD R2.y, R2, -R1.w;
TEX R4.z, R2, texture[3], 2D;
TEX R5.z, R2, texture[4], 2D;
ADD R2.y, R2, -R1.w;
TEX R6.z, R2, texture[0], 2D;
ADD R2.y, R2, -R1.w;
TEX R9.x, R2, texture[3], 2D;
TEX R9.y, R2, texture[4], 2D;
# how much changes in time: R7.x; not at all: R7.y
ADD R11, R4, -R5;
MAX R11, R11, -R11;
ADD R7, R7, -R6;
MAX R7, R7, -R7;
ADD R7.x, R7.x, R7.y;
ADD R8, R8, -R6;
MAX R8, R8, -R8;
ADD R8.x, R8.x, R8.y;
MAX R7.x, R7.x, R8.x;
MAX R7.x, R7.x, R11.x;
MUL R7.x, R7.x, R0.w;
SGE R7.y, -R7.x, R7.x;
# R5.x: the mean of both; more change is allowed where the lines around differ from it
ADD R4, R4, R5;
MUL R5, R4, R0.w;
ADD R8.x, R5.z, -R6.x;
ADD R8.y, R5.y, -R6.y;
ADD R8.z, R5.x, -R6.x;
ADD R8.w, R5.x, -R6.y;
MIN R10.x, R8.x, R8.y;
MAX R10.x, R10.x, R8.z;
MAX R10.x, R10.x, R8.w;
MAX R10.y, R8.x, R8.y;
MIN R10.y, R10.y, R8.z;
MIN R10.y, R10.y, R8.w;
MAX R7.x, R7.x, R10.y;
MAX R7.x, R7.x, -R10.x;
MAD R7.x, -R7.x, R7.y, R7.x;
ADD R7.x, R7.x, R0.z;
# from the lines above and below: R10.x; also from the other two: R10.y, where above and below differ more than those two
ADD R12.x, R6.x, R6.y;
ADD R12.y, R6.z, R6.w;
ADD R12.z, R12.x, -R12.y;
MUL R12.x, R12.x, R0.w;
MAD R10.x, R12.z, R13.w, R12.x;
MAD R10.y, R12.z, R14.w, R12.x;
MAD R10.y, R4.x, R1.x, R10.y;
ADD R12.y, R4.y, R4.z;
MAD R10.y, -R12.y, R1.y, R10.y;
ADD R12.y, R9.x, R9.y;
ADD R12.y, R12.y, R4.w;
MAD R10.y, R12.y, R1.z, R10.y;
ADD R12.x, R6.x, -R6.y;
MAX R12.x, R12.x, -R12.x;
ADD R11.x, R11.x, R0.z;
SLT R12.x, R11.x, R12.x;
ADD R10.y, R10.y, -R10.x;
MAD R10.x, R10.y, R12.x, R10.x;
ADD R12.x, R5.x, R7.x;
MIN R10.x, R10.x, R12.x;
ADD R12.x, R5.x, -R7.x;
MAX R10.x, R10.x, R12.x;
# a line it has, or a missing one?
MOV R2, fragment.texcoord[0];
FRC R2.z, R2.z;
SGE R2.z, R2.z, R0.w;
ADD R10.x, R10.x, -R3.x;
MAD R3.x, R10.x, R2.z, R3.x;
# to RGB
TEX R4, fragment.texcoord[4], texture[5], 2D;
TEX R5, fragment.texcoord[4], texture[6], 2D;
MOV R6, fragment.texcoord[1];
MUL R0, R3.x, R6.w;
ADD R0, R0, R14;
MAD R0, R4, R6, R0;
MAD R0, R5, R13, R0;
MOV result.color, R0;
END
