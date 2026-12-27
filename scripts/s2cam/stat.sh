#!/bin/bash
# stat.sh NAME [MINUTES] : hook counters (6 s of log) with a verdict; with MINUTES repeats every minute and summarises at the end.
# Needs the module. Logs: out/cap_NAME*.bin and .txt, summary out/stat_NAME.txt.
. "$(dirname "$0")/common.sh"; N=${1:?name}; M=${2:-0}; O=$P6/out; mkdir -p "$O"; F=()
for i in $(seq 0 $M); do
  s=$(date +%s); n=$N; [ $M -gt 0 ] && n=${N}_$i
  bash "$P6/log.sh" $n 6000 NOTHING > /dev/null; [ -f "$O/cap_$n.txt" ] || die "log not captured"; F+=("$O/cap_$n.txt")
  [ $M -gt 0 ] && date +%T && python3 -I "$P6/stat.py" "$O/cap_$n.txt"
  [ $i -lt $M ] && { d=$((60 - $(date +%s) + s)); [ $d -gt 0 ] && sleep $d; }
done
python3 -I "$P6/stat.py" "${F[@]}" | tee "$O/stat_$N.txt"; r=${PIPESTATUS[0]}
adb_ shell "grep -E '^(S|B|P|ERR|WARN) ' $T/s2bulk.log | tail -n 3"; exit $r
