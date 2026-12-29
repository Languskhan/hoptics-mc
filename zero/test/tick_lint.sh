#!/bin/sh
# Tick stamps stored as "now | 1" (never 0, so 0 can mean "not yet") are one tick ahead of now half the time, and a
# tick counter wraps: an unsigned "now - stamp < N", "stamp + N < now" or "now > stamp" then goes the wrong way. Every
# arithmetic or ordering use of such a stamp must be the signed difference, (int32_t)(now - stamp). This fails on any
# that isn't, in the Zero and in the firmware (hoptics/). Allowed: setting it, testing it for 0 (!s, s && ..., s == 0).
# TICK_LINT_FILES (a list of files) replaces the files checked: the test of this script itself.
set -eu
R=$(cd "$(dirname "$0")/../.." && pwd)
FILES=${TICK_LINT_FILES:-$(find "$R/zero" "$R/hoptics" -path "$R/zero/build-*" -prune -o \( -name '*.cpp' -o -name '*.h' \) -print)}
bad=0
for f in $FILES; do
  # the file's stamps: "name = <expression> | 1;" (1, 1u or 1U; any spacing; a member's name counts as the name).
  # Checked in the file that sets them (the same name elsewhere can be a plain time)
  VARS=$(grep -oE '\b[A-Za-z_][A-Za-z0-9_]*[[:space:]]*=[[:space:]]*[A-Za-z_][A-Za-z0-9_().>-]*[[:space:]]*\|[[:space:]]*1[uU]?[[:space:]]*;' "$f" |
    sed -E 's/^([A-Za-z_][A-Za-z0-9_]*).*/\1/' | sort -u)
  for v in $VARS; do
    # every line that names it, with comments gone, a.b / a->b reduced to b, and the allowed forms taken out: the
    # signed difference (nothing that joins two tests inside it) and an assignment (up to its ";"). What still has
    # +, -, < or > next to the name is an unsigned use
    hits=$(grep -nwE "$v" "$f" | sed -E \
      -e 's#//.*##' \
      -e "s/[A-Za-z_][A-Za-z0-9_]*(\\.|->)($v)\\b/\\2/g" \
      -e "s/\\(int32_t\\)[[:space:]]*\\([^;&|?]*-[[:space:]]*${v}[[:space:]]*\\)//g" \
      -e "s/\\b${v}[[:space:]]*=[^=;]*;?//g" |
      grep -E "\\b${v}[[:space:]]*([-+<>])|([-+<>])[[:space:]]*$v\\b" || true)
    if [ -n "$hits" ]; then echo "unsigned use of the tick stamp $v in ${f#"$R"/}:"; echo "$hits"; bad=1; fi
  done
done
[ "$bad" = 0 ] && echo "tick stamps: ok"
exit "$bad"
