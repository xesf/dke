#!/bin/sh
# bundle.sh - puts the Info.plist and the icons into <folder>/DKE.app.
#
#   platforms/ios/bundle.sh <folder> <version> <icon.png>
#
# The icon is the Android one (432 x 432, its middle 320 used).

set -eu
app=$1/DKE.app
version=$2
icon=$3
here=$(dirname "$0")

sed "s/@VERSION@/$version/" "$here/Info.plist" > "$app/Info.plist"

make_icon() {
    sips -c 320 320 "$icon" --out "$app/$1.png" > /dev/null
    sips -z "$2" "$2" "$app/$1.png" > /dev/null
}
make_icon "Icon60@2x" 120
make_icon "Icon60@3x" 180
make_icon "Icon76@2x~ipad" 152
make_icon "Icon83.5@2x~ipad" 167
