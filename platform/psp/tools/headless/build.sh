#!/bin/bash
# build.sh <repo> <out binary> <extra flags...>   (native g++)
R=$1; O=$2; shift 2
SRC=$(ls $R/source/*.cpp | grep -v '/main.cpp\|hostCommonFunctions')
g++ -std=gnu++17 -fpermissive -w -g -DMINIZ_NO_TIME "$@" -I$R/source -I$R/test -I$R/libs/z8lua -I$R/libs/lodepng -I$R/libs/simpleini -I$R/libs/miniz \
  -x c++ $R/libs/z8lua/*.c -x none $SRC $R/test/stubhost.cpp $R/libs/lodepng/lodepng.cpp -x c++ $R/libs/miniz/miniz.c $R/libs/simpleini/ConvertUTF.c -x none \
  $R/platform/psp/tools/headless/headless.cpp -o $O
