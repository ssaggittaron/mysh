#!/usr/bin/env bash

MYSH="$(realpath "${1:-./mysh}")"
PASS=0
FAIL=0
TMPDIR=$(mktemp -d)

check() {
    local name="$1"
    local cmd="$2"
    local exp_out="$3"
    local exp_rc="$4"

    local out
    out=$(cd "$TMPDIR" && "$MYSH" -c "$cmd" 2>/dev/null)
    local rc=$?

    if [ "$out" = "$exp_out" ] && [ "$rc" -eq "$exp_rc" ]; then
        echo "OK: $name"
        PASS=$((PASS + 1))
    else
        echo "FAIL: $name (rc=$rc expected=$exp_rc, out='$out' expected='$exp_out')"
        FAIL=$((FAIL + 1))
    fi
}

check "echo basic" 'echo hello world' 'hello world' 0
check "echo -n" 'echo -n hi; echo there' 'hithere' 0
check "quotes and escapes" 'echo '\''a  b'\'' "a\tb" a"b c"d' 'a  b a\tb ab cd' 0
check "empty quotes" 'printf "[%s]\n" "" ok' $'[]\n[ok]' 0
check "comments" 'echo hi # ignored' 'hi' 0
check "hash in word" 'echo a#b' 'a#b' 0

check "redir out and in" 'echo test > a.txt; cat < a.txt' 'test' 0
check "redir append" 'echo 1 > b.txt; echo 2 >> b.txt; cat b.txt' $'1\n2' 0
check "redir before cmd" '> c.txt echo first; cat c.txt' 'first' 0
check "redir &>" 'sh -c "echo out; echo err >&2" &> d.txt; sort d.txt' $'err\nout' 0
check "redir error" 'cat < no_such_file_123' '' 1

check "pipeline" 'printf "b\na\n" | sort | tr a-z A-Z' $'A\nB' 0
check "pipeline |&" 'sh -c "echo out; echo err >&2" |& sort' $'err\nout' 0
check "pipeline |& after redir" 'sh -c "echo out; echo err >&2" > e.txt |& cat; sort e.txt' $'err\nout' 0
check "pipeline exit code" 'true | false' '' 1

check "and-or &&" 'true && echo yes' 'yes' 0
check "and-or ||" 'false || echo fallback' 'fallback' 0
check "subshell" '(cd /tmp; pwd) > s.txt; cat s.txt' '/tmp' 0
check "subshell exit" '(exit 15)' '' 15

check "umask" 'umask 0077; umask' '0077' 0
check "exec cmd" 'exec echo done; echo skip' 'done' 0
check "cmd not found" 'no_such_cmd_xyz' '' 127
check "dir not exec" '/tmp' '' 126
check "syntax error" 'echo "unclosed' '' 2
check "bg and wait" '(exit 7) & wait %1' '' 7
check "bg kill" 'sleep 10 & kill -TERM %1; wait %1' '' 143

rm -rf "$TMPDIR"
echo "Passed: $PASS, Failed: $FAIL"
exit "$FAIL"
