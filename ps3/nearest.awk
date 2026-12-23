# Switches the PPU to rounding to nearest for the operations the PS2 rounds that way: divisions, and double precision (done in
# software there). frsp after fcfid is an int turned into a float, which the PS2 truncates. Input: GCC's assembly.
function first(s) { sub(/,.*/, "", s); return s }
/^\t(fdivs?|fadd|fsub|fmul) / || (/^\tfrsp / && !fromInt[substr($2, index($2, ",") + 1)]) {
    print "\tmtfsfi 7,0"; print; print "\tmtfsfi 7,1"; fromInt[first($2)] = 0; next
}
/^\t(lfd|lfs|f[a-z]+) / { fromInt[first($2)] = ($1 == "fcfid") }
{ print }
