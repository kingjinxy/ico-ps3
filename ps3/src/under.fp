!!ARBfp1.0
# Like nonzero.fp, for a picture that holds how much was taken off 0 (the dark spheres, see runsOver() in gs.c): on the PS2 it runs on from 255, so 256 less that, where not 0.
# texcoord 0: place; 2: 255, 0.5, 1/65536, 1/256
TEMP R0, R1, R2, R3, R4;
MOV R4, fragment.texcoord[2];
TEX R0, fragment.texcoord[0], texture[0], 2D;
MAX R3.x, R0.x, R0.y;
MAX R3.x, R3.x, R0.z;
SGE R1, R0, R4.w;
RCP R2.x, R4.x;
MAD R1, R1, R2.x, R1;
ADD R0, R1, -R0;
SGE R0.w, R3.x, R4.w;
MOV result.color, R0;
END
