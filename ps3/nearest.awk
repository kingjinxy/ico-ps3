# Switches the PPU to rounding to nearest for the operations the PS2 rounds that way: divisions, and double precision (done in
# software there). frsp after fcfid is an int turned into a float, which the PS2 truncates. Input: GCC's assembly.
# With exact=1 (Sony's math library) also: the PS2 adds and subtracts floats after cutting the smaller one off below the larger
# one's last bit but one, so 1 - tiny is 1. In double precision, with f10 to f13, which the compiler must leave alone (Makefile).
# A sum of two negative zeros gets the wrong sign.
function first(s) { sub(/,.*/, "", s); return s }
/^\t(fdivs?|fadd|fsub|fmul) / || (/^\tfrsp / && !fromInt[substr($2, index($2, ",") + 1)]) {
    print "\tmtfsfi 7,0"; print; print "\tmtfsfi 7,1"; fromInt[first($2)] = 0; next
}
exact && /^\tf(add|sub)s / {
    split($2, r, ","); b = r[3]
    if ($1 == "fsubs") { print "\tfneg 11," b; b = 11 }
    print "\tfabs 10," r[2] "\n\tfabs 12," b "\n\tfsub 12,10,12\n\tfsel 10,12," r[2] "," b "\n\tfsel 11,12," b "," r[2] # larger, smaller
    print "\tlfd 13,.Lexact@toc(2)\n\tfabs 12,10\n\tfmul 12,12,13\n\tfabs 13,11\n\tfadd 13,12,13\n\tfsub 13,13,12" # cut off
    print "\tfneg 12,13\n\tfsel 13,11,13,12\n\tfadd 13,10,13\n\tfrsp " r[1] ",13"
    fromInt[r[1]] = 0; next
}
/^\t(lfd|lfs|f[a-z]+) / { fromInt[first($2)] = ($1 == "fcfid") }
{ print }
END { if (exact) print "\t.section \".toc\",\"aw\"\n.Lexact:\n\t.quad 0x41B0000000000000" } # 2 to the 28th
