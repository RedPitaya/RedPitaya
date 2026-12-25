#!/bin/bash

E3=$(profiles -v e3)
if [[ "$E3" == "1" ]]; then
    E3_DEVICE=$(e3_led_controller -d)
    if [[ "$E3_DEVICE" == "1" ]]; then
        for _ in 1 2 3; do
            e3_i2c_controller -wde PWR_DWN && exit 0
            sleep 0.2
        done
        logger -t poweroff.sh "The E3 module did not accept PWR_DWN, powering off without it"
    fi
fi
poweroff
