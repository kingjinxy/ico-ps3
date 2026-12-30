!!ARBfp1.0
# quicklayer.fp for a model that is only added to the picture: a pixel that adds nothing gets alpha 0, which the alpha test leaves out, see draw() in gs.c
# texcoord 0: place in the texture, 0 to 1; w: distance; 2: the least that adds something, -, K; 3: colour / 128 times the blend factor, taken off; 6: the most a colour can be, -, -, alpha to be stored
TEMP R0, R1;
MOV R0, fragment.texcoord[0];
LG2 R0.w, R0.w;
ADD R0.w, R0.w, fragment.texcoord[2].z;
TXL R0, R0, texture[0], 2D;
MAD R0.xyz, R0, fragment.texcoord[3], fragment.texcoord[3].w;
MIN R0.xyz, R0, fragment.texcoord[6].x;
MAX R1.x, R0.x, R0.y;
MAX R1.x, R1.x, R0.z;
SGE R1.x, R1.x, fragment.texcoord[2].x;
MOV R0.w, fragment.texcoord[6].w;
MUL R0.w, R0.w, R1.x;
MOV result.color, R0;
END
