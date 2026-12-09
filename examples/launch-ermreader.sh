#!/bin/sh
# Example launcher for a handheld or desktop installation.
set -eu

if [ "$#" -ne 1 ]; then
    printf "Usage: %s <PDF file>\n" "$0" >&2
    exit 2
fi

# Set ERMREADER_DISPLAY_ROTATION to 180 for an upside-down panel.
display_rotation="${ERMREADER_DISPLAY_ROTATION:-0}"
exec "${ERMREADER_BIN:-ermreader}" "-display-rotation=$display_rotation" "$1"
