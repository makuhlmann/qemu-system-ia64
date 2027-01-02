/* IA-64 TCG helper ABI adapters for floating-point execution. */

#include "qemu/osdep.h"
#include "cpu.h"
#include "exec/helper-proto.h"
#include "arch/fp.h"
#include "fpreg.h"

void helper_fpswa_dispatch(CPUIA64State *arg0)
{
    ia64_fp_fpswa_dispatch(arg0, GETPC());
}

void helper_fadd(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                 uint32_t arg3, uint32_t arg4)
{
    ia64_fp_fadd(arg0, arg1, arg2, arg3, arg4);
}

void helper_fsub(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                 uint32_t arg3, uint32_t arg4)
{
    ia64_fp_fsub(arg0, arg1, arg2, arg3, arg4);
}

void helper_fmpy(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                 uint32_t arg3, uint32_t arg4)
{
    ia64_fp_fmpy(arg0, arg1, arg2, arg3, arg4);
}

void helper_fma4(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                 uint32_t arg3, uint32_t arg4, uint32_t arg5)
{
    ia64_fp_fma4(arg0, arg1, arg2, arg3, arg4, arg5);
}

void helper_fcmp(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                 uint32_t arg3, uint32_t arg4, uint32_t arg5,
                 uint32_t arg6)
{
    ia64_fp_fcmp(arg0, arg1, arg2, arg3, arg4, arg5, arg6);
}

void helper_fmin(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                 uint32_t arg3, uint32_t arg4)
{
    ia64_fp_fmin(arg0, arg1, arg2, arg3, arg4);
}

void helper_fmax(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                 uint32_t arg3, uint32_t arg4)
{
    ia64_fp_fmax(arg0, arg1, arg2, arg3, arg4);
}

void helper_famin(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                  uint32_t arg3, uint32_t arg4)
{
    ia64_fp_famin(arg0, arg1, arg2, arg3, arg4);
}

void helper_famax(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                  uint32_t arg3, uint32_t arg4)
{
    ia64_fp_famax(arg0, arg1, arg2, arg3, arg4);
}

void helper_frcpa(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                  uint32_t arg3, uint32_t arg4, uint32_t arg5)
{
    ia64_fp_frcpa(arg0, arg1, arg2, arg3, arg4, arg5);
}

void helper_fprcpa(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                   uint32_t arg3, uint32_t arg4, uint32_t arg5)
{
    ia64_fp_fprcpa(arg0, arg1, arg2, arg3, arg4, arg5);
}

void helper_fswap(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                  uint32_t arg3, uint32_t arg4)
{
    ia64_fp_fswap(arg0, arg1, arg2, arg3, arg4);
}

void helper_fmix(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                 uint32_t arg3, uint32_t arg4)
{
    ia64_fp_fmix(arg0, arg1, arg2, arg3, arg4);
}

void helper_fsxt(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                 uint32_t arg3, uint32_t arg4)
{
    ia64_fp_fsxt(arg0, arg1, arg2, arg3, arg4);
}

void helper_fpmerge(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                    uint32_t arg3, uint32_t arg4)
{
    ia64_fp_fpmerge(arg0, arg1, arg2, arg3, arg4);
}

void helper_fpminmax(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                     uint32_t arg3, uint32_t arg4, uint32_t arg5,
                     uint32_t arg6)
{
    ia64_fp_fpminmax(arg0, arg1, arg2, arg3, arg4, arg5, arg6);
}

void helper_fpcmp(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                  uint32_t arg3, uint32_t arg4, uint32_t arg5)
{
    ia64_fp_fpcmp(arg0, arg1, arg2, arg3, arg4, arg5);
}

void helper_fpcvt(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                  uint32_t arg3, uint32_t arg4, uint32_t arg5)
{
    ia64_fp_fpcvt(arg0, arg1, arg2, arg3, arg4, arg5);
}

void helper_fpma(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                 uint32_t arg3, uint32_t arg4, uint32_t arg5,
                 uint32_t arg6)
{
    ia64_fp_fpma(arg0, arg1, arg2, arg3, arg4, arg5, arg6);
}

void helper_fsetc(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                  uint32_t arg3)
{
    ia64_fp_fsetc(arg0, arg1, arg2, arg3);
}

void helper_fclrf(CPUIA64State *arg0, uint32_t arg1)
{
    ia64_fp_fclrf(arg0, arg1);
}

uint64_t helper_fchkf(CPUIA64State *arg0, uint32_t arg1)
{
    return ia64_fp_fchkf(arg0, arg1);
}

void helper_fms(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                uint32_t arg3, uint32_t arg4, uint32_t arg5)
{
    ia64_fp_fms(arg0, arg1, arg2, arg3, arg4, arg5);
}

void helper_fnma4(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                  uint32_t arg3, uint32_t arg4, uint32_t arg5)
{
    ia64_fp_fnma4(arg0, arg1, arg2, arg3, arg4, arg5);
}

void helper_fnorm(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                  uint32_t arg3, uint32_t arg4)
{
    ia64_fp_fnorm(arg0, arg1, arg2, arg3, arg4);
}

void helper_fcvt_fx(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                    uint32_t arg3, uint32_t arg4, uint32_t arg5)
{
    ia64_fp_fcvt_fx(arg0, arg1, arg2, arg3, arg4, arg5);
}

void helper_fprsqrta(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                     uint32_t arg3, uint32_t arg4)
{
    ia64_fp_fprsqrta(arg0, arg1, arg2, arg3, arg4);
}

void helper_frsqrta(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                    uint32_t arg3, uint32_t arg4)
{
    ia64_fp_frsqrta(arg0, arg1, arg2, arg3, arg4);
}

void helper_fpack(CPUIA64State *arg0, uint32_t arg1, uint32_t arg2,
                  uint32_t arg3)
{
    ia64_fp_fpack(arg0, arg1, arg2, arg3);
}

void helper_ldfe(CPUIA64State *arg0, uint32_t arg1, uint64_t arg2)
{
    ia64_fp_ldfe(arg0, arg1, arg2, GETPC());
}

void helper_stfe(CPUIA64State *arg0, uint64_t arg1, uint32_t arg2)
{
    ia64_fp_stfe(arg0, arg1, arg2, GETPC());
}

static Int128 ia64_fr_int128(IA64FRValue value)
{
    return int128_make128(value.sig, value.se);
}

Int128 helper_fr_from_binary32(uint64_t value)
{
    return ia64_fr_int128(ia64_fr_from_binary32(value));
}

Int128 helper_fr_from_binary64(uint64_t value)
{
    return ia64_fr_int128(ia64_fr_from_binary64(value));
}

uint64_t helper_fr_to_binary32(uint64_t sig, uint64_t se)
{
    return ia64_fr_to_binary32(sig, se);
}

uint64_t helper_fr_to_binary64(uint64_t sig, uint64_t se)
{
    return ia64_fr_to_binary64(sig, se);
}

Int128 helper_fcvt_xf(uint64_t value)
{
    return ia64_fr_int128(ia64_fp_fcvt_xf(value));
}

uint64_t helper_fclass(uint64_t sig, uint64_t se, uint32_t fclass9)
{
    return ia64_fp_fclass(sig, se, fclass9);
}
