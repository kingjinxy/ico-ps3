#!/bin/sh
# Sends the PS3's webMAN one command, or shows the PS3's state without one:
#   tools/webman.sh [/popup.ps3?hello]
# Address: PS3_HOST, or once per clone: git config ps3.host ADDRESS. Deleting files is refused.
host=${PS3_HOST:-$(git config ps3.host)}
[ -n "$host" ] || { echo "no PS3 address: git config ps3.host ADDRESS"; exit 2; }
case ${1-} in
"") page=$(curl -s -m 8 "http://$host/cpursx.ps3" | tr -d '\0' | sed 's/<[^>]*>/ /g')
    if [ -n "$page" ]; then echo "webMAN answers"; echo "$page" | grep -aiE 'XMB|HEN|CPU|firmware' | cut -c1-300 | head -8
    elif ping -c1 -W2 "$host" >/dev/null; then echo "the PS3 answers, webMAN doesn't"; exit 1
    else echo "the PS3 doesn't answer"; exit 1; fi ;;
*[Dd][Ee][Ll][Ee][Tt][Ee]*) echo "refused: deletes files"; exit 2 ;;
/*) curl -s -m 30 "http://$host$1" | tr -d '\0' | sed 's/<[^>]*>/ /g' | cut -c1-300 | head -20 ;;
*) echo "usage: tools/webman.sh [/COMMAND]"; exit 2 ;;
esac
