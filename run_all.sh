#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")"

jobs=${1:-jobs.txt}
logs=${2:-logs}
mkdir -p -- "$logs"
exec 2>"$logs/errors.log"
make >"$logs/build.log"
chmod +x run_all.sh niit-os

input=$(mktemp)
pid=''
cleanup() {
    if [[ -n "$pid" ]]; then
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    fi
    rm -f -- "$input"
}
trap cleanup EXIT

run_module() {
    printf '%s\n' "$@" 0 >"$input"
    ./niit-os "$jobs" <"$input"
}

run_module 3 3 >"$logs/cpu.log"
run_module 4 >"$logs/threads.log"
run_module 5 >"$logs/deadlock.log"
run_module 6 >"$logs/memory.log"
run_module 1 >"$logs/disk.log"

grep '^Average Waiting Time:' "$logs/cpu.log" |
    sort -k4,4n |
    awk -F ' \\| ' '{ split($1, fields, " "); print fields[4] " | " $2 }' >"$logs/summary.txt"

./niit-os --hold >"$logs/background.log" &
pid=$!
for attempt in {1..100}; do
    if [[ -s "$logs/background.log" ]]; then break; fi
    kill -0 "$pid"
    sleep 0.01
done
test -s "$logs/background.log"
printf 'Started simulator with PID %s\n' "$pid" >"$logs/automation.log"
COLUMNS=120 LINES=40 ps -o pid,ppid,stat,comm -p "$pid" </dev/null >>"$logs/automation.log"
kill -TERM "$pid"
status=0
wait "$pid" 2>/dev/null || status=$?
pid=''
printf 'Simulator exit status: %s (128 + SIGTERM)\n' "$status" >>"$logs/automation.log"
printf 'Waiting-time rows: %s\n' "$(wc -l <"$logs/summary.txt")" >>"$logs/automation.log"
test "$status" -eq 143

chmod 640 "$logs"/*.log "$logs/summary.txt"
ls -l "$logs"/*.log "$logs/summary.txt" >>"$logs/automation.log"
cat "$logs/automation.log"
