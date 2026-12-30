!!ARBfp1.0
# A larger picture made as small as the PS2's half one: four smoothed reads around the place, as far apart as the PS2's two pixels weigh (3/4 and 1/4).
# texcoord 0: place in the texture in texels; 3: 0.25, taken off; 4.y: 0.5; 5: across, down, -across, -down
TEMP R0, R1, R2, R3;
MOV R0, fragment.texcoord[0];
ADD R0.xy, R0, fragment.texcoord[4].y;
MOV R1, fragment.texcoord[5];
ADD R2.xy, R0, R1;
TEX R2, R2, texture[0], 2D;
ADD R3.xy, R0, R1.zwzw;
TEX R3, R3, texture[0], 2D;
ADD R2, R2, R3;
ADD R3.xy, R0, R1.xwxw;
TEX R3, R3, texture[0], 2D;
ADD R2, R2, R3;
ADD R3.xy, R0, R1.zyzy;
TEX R3, R3, texture[0], 2D;
ADD R2, R2, R3;
MOV R1, fragment.texcoord[3];
MAD R2, R2, R1.x, -R1.y;
MOV result.color, R2;
END
