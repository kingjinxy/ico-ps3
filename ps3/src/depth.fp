!!ARBfp1.0
# The depth as it is in memory, drawn smaller: each pixel the nearest one's. Its lowest byte, read as blue, is the stencil, here 0.
# texcoord 0: place
TEMP R0;
TEX R0, fragment.texcoord[0], texture[0], 2D;
MOV R0.z, 0.0;
MOV result.color, R0;
END
