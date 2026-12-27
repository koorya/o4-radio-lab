#!/bin/bash
# run.sh NAME : reset, staging of images, AP start with the hook, tuning to R5, extension module log
A="adb -s 123456789ABCDEF"; N=$1; W=$(cd "$(dirname "$0")/.." && pwd); O=$W/out; mkdir -p "$O"
exec > >(tee $O/run_$N.txt) 2>&1
(cd $W/../s2door && python3 -I doordrv.py raw reset >/dev/null); sleep 1
cd $W/../s2hook/live
python3 -I install_hook.py fresh routes hook ap stage_all > $O/stage_$N.txt 2>&1 || { echo STAGE FAIL; tail -5 $O/stage_$N.txt; exit 1; }
echo "Verify OK: $(grep -c 'Verify OK' $O/stage_$N.txt)"
python3 -I install_hook.py armtrig > $O/armtrig_$N.txt 2>&1; grep -ao 'O4HOOK.*' $O/armtrig_$N.txt | head -3
sleep 8.5; echo "$(date +%T) radio: $($A shell cat /sys/bus/usb/devices/2-1/idProduct)"
(timeout 40 "$W/../tools/o4freq" R5 2>&1 | tail -3); echo "$(date +%T) tuned"
$W/scripts/cap.sh $N
