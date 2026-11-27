#!/bin/bash
# tests/run_tests.sh — automatic tests:  make test
# Each test sends commands to ocsh through stdin and compares the output.
OCSH="$(cd "$(dirname "$0")/.." && pwd)/ocsh"
TMP=$(mktemp -d); cd "$TMP" || exit 1
pass=0; fail=0

check() {   # check "name" "commands" "expected output"
    local got
    got=$(printf '%b\n' "$2" | HOME="$TMP" "$OCSH" 2>&1)
    if [ "$got" == "$3" ]; then pass=$((pass+1)); echo "  ok    $1"
    else fail=$((fail+1)); echo "  FAIL  $1"; echo "        expected: $3"; echo "        got:      $got"; fi
}

echo "ocsh tests"
check "osinfo"            "osinfo"                                 "Systèmes d'Exploitation -- UIR/ESIN"
check "say + redirect >"  "say hello > f.txt\nshow f.txt"          "hello"
check "append >>"         "say a > g\nsay b >> g\nshow g"          "$(printf 'a\nb')"
check "input <"           "say x > h\nwc -l < h"                   "1"
check "pipe ->"           "say hello > f.txt\nshow f.txt -> wc -l" "1"
check "3-stage pipe"      "say a b c -> tr a-z A-Z -> rev"         "C B A"
check "go / path"         "newdir d\ngo d\npath"                   "$TMP/d"
check "alias newfile/list" "newdir e\nnewfile e/x\nlist e"         "x"
check "command not found" "nocmd_xyz\nsay \$?"     "$(printf 'ocsh: nocmd_xyz: command not found\n127')"
check "\$? after false"   "false ; say \$?"                        "1"
check "variables"         "N=Imane\nsay \"Hi \$N\" '\$N' \${N}!"   "Hi Imane \$N Imane!"
check "export to child"   "export C=Rabat\nsh -c 'echo \$C'"       "Rabat"
check "not exported"      "L=1\nsh -c 'echo [\$L]'"                "[]"
check "\$(...) and \`\`"  "say \$(echo in) \`echo bq\`"            "in bq"
check "pipe | refused"    "say a | wc"                             "ocsh: use '->' for pipes, not '|'"
check "quit code"         "quit 4\nsay never"                      ""
got=$(printf 'sleep 0 &\nsay $!\n' | "$OCSH"); bgpid=$(echo "$got" | sed -n 1p | cut -d" " -f2)
[ "$(echo "$got" | sed -n 2p)" == "$bgpid" ] && { pass=$((pass+1)); echo "  ok    background & and \$!"; } || { fail=$((fail+1)); echo "  FAIL  background: $got"; }
printf 'for i in 1 2; do\n say $i\ndone\nif false; then\n say no\nelse\n say yes\nfi\n' > s.ocsh
got=$("$OCSH" s.ocsh); [ "$got" == "$(printf '1\n2\nyes')" ] && { pass=$((pass+1)); echo "  ok    script mode"; } || { fail=$((fail+1)); echo "  FAIL  script mode: $got"; }

echo "$pass passed, $fail failed"
rm -rf "$TMP"
[ $fail -eq 0 ]
