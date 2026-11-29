#pragma once
// Starts another EBOOT (e.g. the TUPRP launcher) the way RetroArch does: kernel_functions.prx ->
// sceKernelLoadExecVSHMs2 with key "game". Looks for the prx next to this EBOOT, then in the
// folder of the EBOOT being started, then ms0:/PSP/GAME/RetroArch. Falls back to user-mode sceKernelLoadExec. Only returns on failure.
int psp_exec_eboot(const char* eboot, const char* own_dir, char* err, int errlen);
