#!/bin/zsh
# ./build.sh [vx_render|fet_fit]: builds build/CompReference/<tool> against the working tree (the whole processor), reusing the
# VoxalistValidation target's flags and JUCE objects (build that target first).
set -e
T=${1:-vx_render}
ROOT=${0:A:h:h:h}
B=$ROOT/build
D=$B/CMakeFiles/VoxalistValidation.dir
OUT=$B/CompReference
mkdir -p $OUT
DEFS=$(grep '^CXX_DEFINES' $D/flags.make | sed 's/^CXX_DEFINES = //')
INCS=$(grep '^CXX_INCLUDES' $D/flags.make | sed 's/^CXX_INCLUDES = //')
sed 's/^[^ ]* //' $D/link.txt | tr ' ' '\n' | grep '\.o"\?$' | grep -v VoxalistValidation.cpp.o | tr -d '"' | sed "s|^|$B/|" > $OUT/objs.rsp
eval c++ -O2 -std=gnu++17 -arch arm64 $DEFS $INCS -c ${0:A:h}/$T.cpp -o $OUT/$T.o -w
c++ -O2 -arch arm64 -flto $OUT/$T.o @$OUT/objs.rsp $B/Voxalist_artefacts/Release/libVoxalist_SharedCode.a $B/libVoxalistData.a \
    -framework CoreAudioKit -framework DiscRecording -framework WebKit -weak_framework Metal -weak_framework MetalKit \
    -framework QuartzCore -framework CoreAudio -framework CoreMIDI -framework AudioToolbox -framework Accelerate \
    -framework Cocoa -framework Foundation -framework IOKit -framework Security -o $OUT/$T 2>&1 | grep -v warning || true
echo "built $OUT/$T"
