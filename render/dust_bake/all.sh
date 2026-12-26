#!/bin/zsh
# Makes render/dust_pictures.bin anew: builds the two tools, lets the small fluid simulation run three times (some minutes) and packs what comes out.
# Needs about 200 MB in a folder of its own for the time being: all.sh FOLDER
set -e
here=${0:A:h}; out=${1:?all.sh FOLDER}; mkdir -p $out; cp $here/bake.metal $out/; cd $out
clang -O2 -fobjc-arc -framework Metal -framework Foundation $here/bake.m -o bake
clang -O2 -I$here/.. $here/pack.c -o pack
for seed in 2 5; do ./bake puff $seed 36 128 puff$seed.raw n=144 at=0.45 wide=0.13 dense=0.5 spin=16 stir=5 up=2.2 thin=0.5 dt=0.014 steps=3; done
./bake flame 3 80 128 flame3.raw n=128 steps=5 first=180 wide=0.25 spin=10 stir=4.5 cool=2.3 glow=0.035 burns=2.2 lift=8
# The order in which dust.c expects them.
./pack $here/../dust_pictures.bin flame flame3.raw 80 128 puff puff2.raw 36 128 puff puff5.raw 36 128
rm -f *.raw
