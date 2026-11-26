#!/bin/zsh
# Builds build/GateReference/gate_render against the working tree's NoiseGateModule.h, reusing the
# VoxalistValidation target's flags and JUCE objects (build that target first).
set -e
ROOT=${0:A:h:h:h}
B=$ROOT/build
D=$B/CMakeFiles/VoxalistValidation.dir
OUT=$B/GateReference
mkdir -p $OUT
DEFS=$(grep '^CXX_DEFINES' $D/flags.make | sed 's/^CXX_DEFINES = //')
INCS=$(grep '^CXX_INCLUDES' $D/flags.make | sed 's/^CXX_INCLUDES = //')
sed 's/^[^ ]* //' $D/link.txt | tr ' ' '\n' | grep '\.o"\?$' | grep -v VoxalistValidation.cpp.o | tr -d '"' | sed "s|^|$B/|" > $OUT/objs.rsp
eval c++ -O2 -std=gnu++17 -arch arm64 $DEFS $INCS -c ${0:A:h}/gate_render.cpp -o $OUT/gate_render.o -w
c++ -O2 -arch arm64 -flto $OUT/gate_render.o @$OUT/objs.rsp \
    -framework CoreAudioKit -framework DiscRecording -framework WebKit -weak_framework Metal -weak_framework MetalKit \
    -framework QuartzCore -framework CoreAudio -framework CoreMIDI -framework AudioToolbox -framework Accelerate \
    -framework Cocoa -framework Foundation -framework IOKit -framework Security -o $OUT/gate_render 2>&1 | grep -v warning || true
echo "built $OUT/gate_render"
