#!/bin/bash
# Run a test program on a PS3 (HEN and webMAN running, console on the XMB) and fetch its results file.
# usage: PS3_HOST=<address> tools/ps3run.sh DISC_FOLDER RESULT_PATH OUT [SECONDS]
#   DISC_FOLDER  holds PS3_DISC.SFB and PS3_GAME/; uploaded to /dev_hdd0/GAMES/<its name>
#   RESULT_PATH  the file the program writes, such as /dev_hdd0/tmp/ico_results.txt; the old one is deleted first
#   SECONDS      how long to wait, 960 if not given; EVERY=N: fetches the file each N seconds, not 10, as a large one costs the console time
# The program must exit by itself and end its results with a line starting with DONE, STOPPED or NO MEMORY.
# Leave a minute between runs: sooner launches have hung. Never restarts or shuts down the console.
[ $# -ge 3 ] && [ -n "$PS3_HOST" ] && [ -f "$1/PS3_GAME/USRDIR/EBOOT.BIN" ] || { sed -n '2,8p' "$0"; exit 1; }
dir=${1%/}; name=$(basename "$dir"); F=ftp://$PS3_HOST; R=$2; out=$3; max=${4:-960}
xmb() { curl -s -m 10 "http://$PS3_HOST/cpursx.ps3" | grep -aq "(XMB)"; }
xmb || { echo "not on the XMB, not launching"; exit 1; }
while read -r f; do
    curl -sf -m 120 --ftp-create-dirs -T "$dir/$f" "$F/dev_hdd0/GAMES/$name/$f" </dev/null &&
        curl -sf -m 120 "$F/dev_hdd0/GAMES/$name/$f" </dev/null | cmp - "$dir/$f" || { echo "upload of $f failed"; exit 1; }
done < <(cd "$dir" && find . -type f -printf '%P\n')
echo "uploaded and verified"
curl -s -m 15 -o /dev/null -Q "DELE $R" "$F/"
curl -sf -m 15 -o /dev/null "$F$R" && { echo "could not delete the old $R"; exit 1; }
rm -f "$out.part"
curl -s -m 30 -o /dev/null "http://$PS3_HOST/play.ps3/dev_hdd0/GAMES/$name"
t0=$SECONDS; res=1
while [ $((SECONDS - t0)) -lt "$max" ]; do
    sleep "${EVERY:-10}"
    curl -sf -m 20 "$F$R" -o "$out.part" && tail -n 1 "$out.part" | grep -aqE "^(DONE|STOPPED|NO MEMORY)" &&
        { mv "$out.part" "$out"; echo "finished after about $((SECONDS - t0)) s: $out"; res=0; break; }
done
[ $res = 0 ] || echo "no finished results after $max s (anything partial is in $out.part)"
for _ in 1 2 3 4 5 6; do xmb && { echo "back on the XMB"; exit $res; }; sleep 10; done
echo "NOT on the XMB"; exit 1
