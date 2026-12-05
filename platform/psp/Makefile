# FAKE-08 for the PSP (pspdev toolchain: export PSPDEV, PATH=$PSPDEV/bin:$PATH; then make -C platform/psp)
TARGET = fake08
APP_VERSION ?= v0.0.2.20p1
GIT_VERSION ?= dev
ROOT = ../..

CORE_SRC = $(filter-out $(ROOT)/source/main.cpp,$(wildcard $(ROOT)/source/*.cpp))
LUA_SRC  = $(wildcard $(ROOT)/libs/z8lua/*.c)
LIB_SRC  = $(ROOT)/libs/lodepng/lodepng.cpp $(ROOT)/libs/miniz/miniz.c $(ROOT)/libs/simpleini/ConvertUTF.c
PSP_SRC  = $(wildcard source/*.cpp) $(wildcard source/*.c)

OBJS = $(patsubst %.cpp,%.o,$(patsubst %.c,%.o,$(CORE_SRC) $(LUA_SRC) $(LIB_SRC) $(PSP_SRC)))

INCDIR = $(ROOT)/source $(ROOT)/libs/z8lua $(ROOT)/libs/lodepng $(ROOT)/libs/simpleini $(ROOT)/libs/miniz
OPT ?= -O2 -g
WRAPV ?= -fwrapv -DZ8LUA_WRAPV
CFLAGS = $(OPT) -G0 -Wall -Wno-unused -Wno-sign-compare -DMINIZ_NO_TIME -D__PSP__ $(WRAPV) \
         -DVER_STR=\"$(APP_VERSION)\" -DPSP_GIT_VERSION=\"$(GIT_VERSION)\" -MMD -MP $(EXTRA_CFLAGS)
CXXFLAGS = $(CFLAGS) -std=gnu++17 -fpermissive
ASFLAGS = $(CFLAGS)

LIBDIR =
# Import-table fix (see PSP_PORT.md): pull these ThreadMan/Utils stubs in the FIRST link pass so each
# library's stubs stay contiguous for psp-fixup-imports. check-imports.py verifies the result.
# PSPURP card lock (pspurp_cardlock.c, shared with the HOME menu plugin): every Memory Stick write call of the program,
# libc's too, goes through its wrappers (lock per call, opens for writing refused below 1 MB free user memory)
LDFLAGS = -Wl,-u,sceKernelCreateLwMutex,-u,sceKernelDeleteLwMutex,-u,sceKernelLockLwMutex,-u,sceKernelUnlockLwMutex \
          -Wl,-u,sceKernelTryLockLwMutex,-u,sceKernelReferLwMutexStatusByID \
          -Wl,-u,sceKernelReferSemaStatus,-u,sceKernelReferThreadStatus,-u,sceKernelDeleteThread,-u,sceKernelExitThread \
          -Wl,-u,sceKernelDeleteMsgPipe,-u,sceKernelSendMsgPipe,-u,sceKernelTrySendMsgPipe \
          -Wl,-u,sceKernelReceiveMsgPipe,-u,sceKernelTryReceiveMsgPipe,-u,sceKernelReferMsgPipeStatus \
          -Wl,-u,sceKernelUtilsMt19937Init,-u,sceKernelUtilsMt19937UInt,-u,sceKernelLibcGettimeofday \
          -Wl,--wrap=exit,--wrap=abort \
          -Wl,--wrap=sceIoOpen,--wrap=sceIoClose,--wrap=sceIoWrite,--wrap=sceIoRemove,--wrap=sceIoRename,--wrap=sceIoMkdir,--wrap=sceIoRmdir
LIBS = -lstdc++ -lpspgu -lpspaudio -lpspctrl -lpspusb -lpsppower -lpsprtc -lm

EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = PSPURP PICO-8
PSP_EBOOT_ICON ?= ICON0.PNG
PSP_FW_VERSION = 500
BUILD_PRX = 0

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

# z8lua is C++ (fix32 numbers): compile every .c as C++ too
%.o: %.c
	$(CXX) $(CXXFLAGS) $(INCDIR:%=-I%) -x c++ -c $< -o $@

-include $(OBJS:.o=.d)

# the shared PSPURP card lock is plain C (unmangled __wrap_* / stub names), built with its card-write wrappers
source/pspurp_cardlock.o: source/pspurp_cardlock.c
	$(CC) $(CFLAGS) -DPCL_WRAP -c $< -o $@

# synth: float-only code where fast-math is safe (turns divisions by constants into multiplies)
$(ROOT)/source/Audio.o $(ROOT)/source/synth.o $(ROOT)/source/filter.o: CXXFLAGS += -ffast-math
