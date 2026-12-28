#!/bin/sh
# needs mingw-w64 (32-bit)
CC=i686-w64-mingw32; G=../gfx; F=${1:-effects.cpp}
$CC-gcc -O2 -Wall -c bhdmod.c -o /tmp/bhdmod.o && $CC-g++ -std=c++17 -O2 -fno-exceptions -c $G/layer.cpp -o /tmp/layer.o && $CC-g++ -std=c++17 -O2 -fno-exceptions -c $G/$F -o /tmp/fx.o && $CC-g++ -std=c++17 -O2 -fno-exceptions -c $G/plants.cpp -o /tmp/pl.o && $CC-g++ -shared -static -s -Wl,--enable-stdcall-fixup -o d3d8.dll /tmp/bhdmod.o /tmp/layer.o /tmp/fx.o /tmp/pl.o d3d8.def -lwinmm -lgdi32
