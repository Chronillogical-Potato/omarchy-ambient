#!/bin/bash
# Draws what the signs of Tokyo say into words.png and exits.png, next to this file.
#
# They are images so that the scene needs no Japanese font, nor the memory to read one.
# Needs ImageMagick 7 and Noto Sans CJK (SIL Open Font License).
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
font=/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc

# Sixteen words, read from top to bottom. The shops along the road use 6, 9 and 15, of four letters.
words=(東京 渋谷 新宿 銀座 秋葉原 六本木 未来都市 電脳街 ラーメン カラオケ 居酒屋 寿司 喫茶店 ホテル 夜桜 中華料理)
draw=()
for i in "${!words[@]}"; do
  word=${words[i]} many=${#words[i]} step=$((384 / ${#words[i]}))
  ((step > 120)) && step=120
  for ((j = 0; j < many; ++j)); do
    letter=${word:j:1} turn=
    # A long vowel is a stroke down the line when it is written down.
    [[ $letter == ー ]] && turn=90x90
    x=$((i % 8 * 96 + 48 - 384)) y=$((i / 8 * 384 + 192 + (2 * j - many + 1) * step / 2 - 384))
    printf -v at '%+d%+d' "$x" "$y"
    draw+=(-pointsize $((step * 92 / 100 > 86 ? 86 : step * 92 / 100)) -annotate "$turn$at" "$letter")
  done
done
magick -size 768x768 xc:black -font "$font" -fill white -gravity center "${draw[@]}" -colorspace gray -depth 8 -strip -define png:color-type=0 words.png

# The ways off the expressway: where to, the same in Latin letters, how far, the arrow.
exits=('渋谷|Shibuya|2 km|↑' '銀座|Ginza|800 m|↗' '新宿|Shinjuku|4 km|↑' '湾岸線|Wangan Line|6 km|↗')
draw=()
for i in "${!exits[@]}"; do
  IFS='|' read -r name latin far arrow <<<"${exits[i]}"
  x=$((i % 2 * 384)) y=$((i / 2 * 192))
  draw+=(-gravity West -pointsize 80 -annotate "+$((x + 26))$(printf '%+d' $((y + 66 - 192)))" "$name"
    -pointsize 30 -annotate "+$((x + 28))$(printf '%+d' $((y + 150 - 192)))" "$latin"
    -gravity East -pointsize 36 -annotate "+$((768 - x - 356))$(printf '%+d' $((y + 148 - 192)))" "$far"
    -pointsize 72 -annotate "+$((768 - x - 360))$(printf '%+d' $((y + 64 - 192)))" "$arrow")
done
magick -size 768x384 xc:black -font "$font" -fill white "${draw[@]}" -colorspace gray -depth 8 -strip -define png:color-type=0 exits.png
