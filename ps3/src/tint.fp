!!ARBfp1.0
# The finished picture, larger than the PS2's, for the TV: each pixel times the room's tint. The PS2 also makes one line of two here, see shrink.fp.
# texcoord 5.w: taken off: half a step, as the PS2 rounds down and the RSX to nearest, and what gs.c owes
TEMP R0, R1;
TEX R0, fragment.texcoord[0], texture[0], 2D;
MOV R1, fragment.texcoord[5];
MAD R0.xyz, R0, R1, -R1.w;
MOV result.color, R0;
END
