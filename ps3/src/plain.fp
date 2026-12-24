!!ARBfp1.0
# Copies a texture.
TEMP R0;
TEX R0, fragment.texcoord[0], texture[0], 2D;
MOV result.color, R0;
END
