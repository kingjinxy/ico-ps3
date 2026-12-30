!!ARBfp1.0
# One pixel of a model as mesh.fp makes it, for pictures larger than the PS2's: without its steps of rounding down, but half a step less, and blended by the RSX.
# texcoord 0: place in the texture, 0 to 1; w: distance; 1: colour / 128, times w; 2: -, -, K; 4: taken off, 0; 5: -, -, texture's alpha, or its alpha if it has none
# No MUL reads a texcoord, see mesh.fp.
TEMP R0, R1;
MOV R0, fragment.texcoord[0];
LG2 R0.w, R0.w;
ADD R0.w, R0.w, fragment.texcoord[2].z;
TXL R0, R0, texture[0], 2D;
MAD R0.w, R0.w, fragment.texcoord[5].z, fragment.texcoord[5].w;
RCP R1.x, fragment.texcoord[0].w;
MUL R0, R0, R1.x;
MOV R1, fragment.texcoord[1];
MAD R0, R0, R1, fragment.texcoord[4];
MOV result.color, R0;
END
