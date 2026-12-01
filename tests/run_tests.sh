#!/bin/sh
# Drives the shell program with scripted input and checks its output.
# usage: sh tests/run_tests.sh ./fs

FS=${1:-./fs}
IMG=$(mktemp)
trap 'rm -f "$IMG"' EXIT
pass=0
fail=0

# run <name> <expected-substring> <commands...>
run() {
    name=$1
    expect=$2
    shift 2
    out=$(printf '%s\n' "$@" | "$FS")
    if printf '%s\n' "$out" | grep -qF -- "$expect"; then
        pass=$((pass + 1))
    else
        fail=$((fail + 1))
        echo "FAIL: $name (expected: $expect)"
        printf '%s\n' "$out" | sed 's/^/    /' | cut -c1-120
    fi
}

run "create and list" "hello       0" "create hello" "dir"
run "duplicate name" "file already exists" "create a" "create a"
run "name too long" "invalid file name" "create abcdefghijkl"
run "open missing" "file not found" "open nope"
run "open twice" "file is already open" "create a" "open a" "open a"
run "destroy open file" "file is open" "create a" "open a" "destroy a"
run "bad index" "invalid open file index" "read 3 1"
run "write/read back" "5 bytes read: hello" \
    "create a" "open a" "write 0 5 hello" "lseek 0 0" "read 0 10"
run "length updated" "a           5" \
    "create a" "open a" "write 0 5 hello" "dir"
run "persist across close" "5 bytes read: hello" \
    "create a" "open a" "write 0 5 hello" "close 0" "open a" "read 0 10"
run "cross block read" "6 bytes read: abcabc" \
    "create a" "open a" "write 0 1300 abc" "lseek 0 510" "read 0 6"
run "overwrite in place" "6 bytes read: abxxxc" \
    "create a" "open a" "write 0 6 abcabc" "lseek 0 2" "write 0 3 x" \
    "lseek 0 0" "read 0 6"
run "read stops at eof" "1300 bytes read:" \
    "create a" "open a" "write 0 1300 abc" "lseek 0 0" "read 0 5000"
run "file size limit" "warning: only 1536 of 2000" \
    "create a" "open a" "write 0 2000 z"
run "lseek past end" "argument out of range" \
    "create a" "open a" "lseek 0 1"
run "recreate after destroy" "1536 bytes written" \
    "create a" "open a" "write 0 1536 q" "close 0" "destroy a" \
    "create b" "open b" "write 0 1536 q"
run "destroy removes entry" "2 file(s)" \
    "create a" "create b" "create c" "destroy a" "dir"
run "close invalidates index" "invalid open file index" \
    "create a" "open a" "close 0" "close 0"
run "directory spans blocks" "47 file(s)" \
    "$(i=1; while [ $i -le 47 ]; do echo "create f$i"; i=$((i + 1)); done)" "dir"
run "all descriptors used" "no free file descriptor" \
    "$(i=1; while [ $i -le 96 ]; do echo "create f$i"; i=$((i + 1)); done)"
run "directory holds 95 files" "95 file(s)" \
    "$(i=1; while [ $i -le 95 ]; do echo "create g$i"; echo "open g$i"; echo "write 0 1536 x"; echo "close 0"; i=$((i + 1)); done)" \
    "dir"
run "open table full" "open file table is full" \
    "$(i=1; while [ $i -le 17 ]; do echo "create h$i"; echo "open h$i"; i=$((i + 1)); done)"
run "save and load" "5 bytes read: hello" \
    "create a" "open a" "write 0 5 hello" "save $IMG" "format" "load $IMG" \
    "open a" "read 0 10"

echo "passed: $pass, failed: $fail"
[ "$fail" -eq 0 ]
