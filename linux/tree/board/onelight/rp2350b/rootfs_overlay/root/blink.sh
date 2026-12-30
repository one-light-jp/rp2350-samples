#!/bin/sh
# 赤い LED (GP7) を 5 回点滅させる
LED=/sys/class/leds/red/brightness
n=0
while [ $n -lt 5 ]; do
	echo 1 > $LED; sleep 1
	echo 0 > $LED; sleep 1
	n=$((n + 1))
done
