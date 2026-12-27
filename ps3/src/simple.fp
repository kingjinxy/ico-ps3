!!ARBfp1.0
# To measure only (ROOMS in tests/console.sh): mesh.fp without rounding to the PS2's whole numbers.
TEMP R0, R1, R3, R4, R6;
MOV R3, fragment.texcoord[2];
MOV R4, fragment.texcoord[0];
MUL R0.xy, R4, R3;
LG2 R1.x, R4.w;
ADD R0.w, R1.x, R3.z;
TXL R3, R0, texture[0], 2D;
RCP R4.x, R4.w;
MOV R1, fragment.texcoord[1];
MUL R1, R1, R4.x;
MUL R3, R3, R1;
ADD R3, R3, R3;
MOV R6, fragment.texcoord[6];
MAD R1.x, R3.w, R6.x, R6.y;
MUL R0.xyz, R3, R1.x;
MOV R0.w, R3.w;
MOV result.color, R0;
END
