#!/bin/sh
# WeatherIcons.h のアイコン一覧を PC で描いて preview.png に出す (実機なしで見た目を確認する用)
# 使い方: sh tools/iconsim/build.sh
set -e
cd "$(dirname "$0")"
OUT=$(mktemp -d)
g++ -std=c++17 -I../.. -o "$OUT/sim" sim.cpp
(cd "$OUT" && ./sim)
if command -v magick >/dev/null; then magick "$OUT/out.ppm" -scale 200% preview.png
else python3 -c "import sys;from PIL import Image;i=Image.open(sys.argv[1]);i.resize((i.width*2,i.height*2),0).save('preview.png')" "$OUT/out.ppm"; fi
rm -rf "$OUT"
echo "wrote $(pwd)/preview.png"
