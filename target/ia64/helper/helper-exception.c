/* IA-64 TCG helper ABI adapters for exception return. */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "cpu.h"
#include "exec/helper-proto.h"
#include "arch/arch.h"
#include "idle.h"

void helper_raise_exception(CPUIA64State *env, uint32_t exception,
                            uint64_t fault_ip, uint64_t fault_imm,
                            uint32_t fault_slot)
{
    ia64_raise_exception(env, exception, fault_ip, fault_imm, fault_slot);
}

/* Info: the slot in bits 0-7, the opcode in 8-23, an Ia64IllegalCause above. */
void helper_raise_illegal(CPUIA64State *env, uint64_t fault_ip,
                          uint64_t raw, uint32_t info)
{
    static const char *const cause[] = {
        "illegal", "not at an instruction group start",
        "not at an instruction group end", "not in slot 2",
        "invalid FP register pair", "reserved register",
    };
    static unsigned logs;
    uint32_t why = info >> 24;

    if (qatomic_fetch_inc(&logs) < 128) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "ia64 Illegal Operation fault ip=0x%016" PRIx64
                      " slot=%u opcode=%u raw=0x%010" PRIx64 ": %s\n",
                      fault_ip, info & 0xff, (info >> 8) & 0xffff, raw,
                      why < ARRAY_SIZE(cause) ? cause[why] : cause[0]);
    }
    ia64_raise_exception(env, IA64_EXCP_ILLEGAL, fault_ip, raw, info & 0xff);
}

void helper_ia32_unsupported(CPUIA64State *env)
{
    ia64_ia32_unsupported(env);
}

void helper_raise_unaligned(CPUIA64State *env, uint64_t addr,
                            uint64_t isr_access, uint64_t fault_info)
{
    ia64_raise_unaligned(env, addr, isr_access, fault_info);
}

void helper_check_instruction_debug(CPUIA64State *env, uint64_t fault_info)
{
    ia64_check_instruction_debug(env, fault_info & ~3ULL, fault_info & 3);
}

void helper_check_data_debug(CPUIA64State *env, uint64_t addr,
                             uint32_t datum, uint32_t len,
                             uint64_t isr_access, uint64_t fault_info)
{
    ia64_mmu_check_data_debug(env, addr, datum, len, isr_access,
                              fault_info & ~3ULL, fault_info & 3);
}

void helper_raise_nat_consumption(CPUIA64State *env, uint64_t isr_access,
                                  uint64_t fault_info)
{
    ia64_raise_nat_consumption(env, isr_access, fault_info);
}

void helper_rfi(CPUIA64State *env, uint64_t fault_ip, uint32_t fault_slot)
{
    ia64_rfi(env, fault_ip, fault_slot);
    ia64_idle_rfi(env);
}

void helper_completion_trap_arm(CPUIA64State *env, uint64_t iipa,
                                uint32_t slot)
{
    ia64_completion_trap_arm(env, iipa, slot, IA64_ISR_CODE_SS);
}

void helper_completion_trap_taken(CPUIA64State *env, uint64_t iipa,
                                  uint32_t slot)
{
    ia64_completion_trap_note(env, iipa, slot,
                              (env->psr & IA64_PSR_TB) ? IA64_ISR_CODE_TB : 0,
                              true);
}
