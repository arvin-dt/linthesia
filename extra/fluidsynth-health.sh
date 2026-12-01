#!/bin/sh
# Whether what "make service" does against late notes has worked
service=$1
pid=$(systemctl --user show -p MainPID --value "$service")
[ "${pid:-0}" != 0 ] || exit 0

value() { awk -v key="$1:" '$1 == key { print int($2 / 1024) }' "/proc/$pid/status"; }
echo
echo "Memory:     $(value VmRSS) MB, and $(value VmSwap) MB in swap"
if ps -L -o cls= -p "$pid" | grep -Eq 'RR|FF'; then echo "Real-time:  yes"; else echo "Real-time:  no"; fi
