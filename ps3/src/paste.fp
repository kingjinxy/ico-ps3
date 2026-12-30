!!ARBfp1.0
# A layer over the whole picture at larger sizes than the PS2's: the texture as the RSX smooths it, which then blends it by a constant.
# texcoord 0: place in the texture in texels; 4.y: 0.5; 6: times; 5.x: taken off, as the PS2 rounds the blend down and the RSX to nearest
# The texture is read by texels, not 0 to 1: a factor of 1/height is not exact enough on the console, the lowest lines were read about a third too low.
TEMP R0, R1;
MOV R0, fragment.texcoord[0];
ADD R0.xy, R0, fragment.texcoord[4].y;
TEX R0, R0, texture[0], 2D;
MOV R1, fragment.texcoord[6];
MUL R0, R0, R1;
MOV R1, fragment.texcoord[5];
ADD R0.xyz, R0, -R1.x;
MOV result.color, R0;
END
