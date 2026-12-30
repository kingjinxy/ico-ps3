!!ARBfp1.0
# A layer over the whole picture at larger sizes than the PS2's: the texture as the RSX smooths it, which then blends it by a constant.
# texcoord 0: place in the texture in texels; 4: 255 (alpha 128 on the PS2), 0.5
# The texture is read by texels, not 0 to 1: a factor of 1/height is not exact enough on the console, the lowest lines were read about a third too low.
TEMP R0;
MOV R0, fragment.texcoord[0];
ADD R0.xy, R0, fragment.texcoord[4].y;
TEX R0, R0, texture[0], 2D;
MOV R0.w, fragment.texcoord[4].x;
MOV result.color, R0;
END
