#!/usr/bin/env bash
# Builds the web engine objects (litehtml + gumbo + libstdc++ pieces + runtime) into build/engine/*.o
# Incremental: only recompiles when the source is newer than the object.
set -e
cd "$(dirname "$0")/.."
OUT=build/engine; mkdir -p $OUT
LH=third_party/litehtml
CXXF="-std=c++17 -fno-exceptions -fno-rtti -fno-threadsafe-statics -O1 -msse2 -mfpmath=sse -mno-red-zone -mcmodel=small -fno-pie -fno-stack-protector -fno-common -I$LH/include -I$LH/include/litehtml -I$LH/src -I$LH/src/gumbo/src"
CF="-std=gnu11 -O1 -msse2 -mno-red-zone -mcmodel=small -fno-pie -fno-stack-protector -fno-common -I$LH/src/gumbo/src"
n=0
build(){ # src obj compiler flags
  if [ ! -f "$2" ] || [ "$1" -nt "$2" ] || [ -n "$FORCE" ]; then $3 $4 -c "$1" -o "$2"; n=$((n+1)); fi
}
for f in $(find $LH/src -name '*.cpp'); do o=$OUT/lh_$(echo ${f#$LH/src/} | tr '/' '_').o; build $f $o g++ "$CXXF"; done
for f in $(find $LH/src/gumbo -name '*.c'); do o=$OUT/gb_$(basename $f).o; build $f $o gcc "$CF"; done
for f in third_party/libstdcxx/*.cc; do o=$OUT/sx_$(basename $f).o; build $f $o g++ "$CXXF"; done
build kernel/rt/rt.cpp $OUT/rt.o g++ "$CXXF"
build kernel/rt/rt_cxx.cpp $OUT/rt_cxx.o g++ "$CXXF"
build kernel/rt/lh_engine.cpp $OUT/lh_engine.o g++ "$CXXF -Ikernel/rt"
echo "engine: $n objects built"
