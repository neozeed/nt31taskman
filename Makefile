# Nmake macros for building Windows 32-Bit apps
# The C run-time starts the program here (NTPERF_USE_CRT): the GNU builds (README) have
# their own entry point. nmake NODEBUG=1 builds without debug information.

!include <ntwin32.mak>

all: taskman.exe

OBJS= NTPERF3X.obj nt3x.obj

# NT 3.1's link32 takes resources as an object from cvtres; the link of later SDKs
# (NT 3.5, NT 4.0, PINT 3.5) takes the .res, and their cvtres macro is a REM
!IF "$(cvtres)" == "cvtres"
RES= taskman.rbj
!ELSE
RES= taskman.res
!ENDIF

NTPERF3X.obj: NTPERF3X.C backend.h process.h numbers.h counters.h process-ui.inc apps-ui.inc run-ui.inc tasklist-ui.inc
    $(cc) $(cflags) $(cvars) $(cdebug) -DNTPERF_USE_CRT NTPERF3X.C

nt3x.obj: nt3x.c backend.h process.h process-nt3x.h native-query.inc
    $(cc) $(cflags) $(cvars) $(cdebug) -DNTPERF_USE_CRT nt3x.c

TEST_COU.obj: TEST_COU.C
    $(cc) $(cflags) $(cvars) TEST_COU.C

TEST_PRO.obj: TEST_PRO.C
    $(cc) $(cflags) $(cvars) TEST_PRO.c

taskman.res: taskman.rc taskman.ico
    $(rc) -r taskman.rc

taskman.rbj: taskman.res
    $(cvtres) -$(CPU) taskman.res -o taskman.rbj

taskman.exe: $(OBJS) $(RES)
    $(link) $(ldebug) $(guiflags) -out:taskman.exe $(OBJS) $(RES) $(guilibs) advapi32.lib

testc.exe: TEST_COU.obj
    $(link) $(conflags) -out:testc.exe TEST_COU.obj $(conlibs)

testp.exe: TEST_PRO.obj
    $(link) $(conflags) -out:testc.exe TEST_PRO.obj $(conlibs)

clean:
    -del *.obj
    -del taskman.res
    -del taskman.rbj
    -del taskman.exe
    -del testc.exe
