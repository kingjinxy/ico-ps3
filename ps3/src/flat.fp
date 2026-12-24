!!ARBfp1.0
# gs.fp without a texture
TEMP R0, R1, R2, R3, R4, R5;
MOV R4, fragment.texcoord[2];
MOV R5, fragment.texcoord[4];
MOV R5.z, R4.w;
MOV R0, fragment.texcoord[0];
RCP R0.x, R0.w;
MOV R3, fragment.texcoord[1];
MUL R3, R3, R0.x;
MOV R0, fragment.texcoord[6];
MAD R3, R3, R5.x, R0.w;
FLR R3, R3;
MAD R1.x, R3.w, R0.x, R0.y;
MUL R1.x, R1.x, R5.w;
MAD R0.xyz, R3, R1.x, R5.z;
FLR R0, R0;
MOV R1, fragment.texcoord[4];
MUL R0.xyz, R0, R1.z;
MUL R0.w, R3.w, R5.w;
MOV result.color, R0;
END
