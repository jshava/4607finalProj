#!/bin/bash

PROJECT_DIR="$(cd -- "$(dirname -- "$0")" && pwd)"
cd "$PROJECT_DIR" || exit 1

python3 attitude_trainer/ground_station.py --wifi
exit_code=$?

if [ "$exit_code" -ne 0 ]; then
    printf "\nWi-Fi ground station stopped with an error. Press Enter to close this window."
    read -r
fi

exit "$exit_code"
