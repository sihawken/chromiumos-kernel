#ifndef _RK3288_DEBUG_H_
#define _RK3288_DEBUG_H_
#ifdef DUMP_VPU_REGS
struct rk3288_vpu_ctx;
void dumpSps(struct rk3288_vpu_ctx *ctx);
void dumpPps(struct rk3288_vpu_ctx *ctx);
void compare_regs(u32 *regs, u32 *v_regs, int num);
#else
#define dumpSps(parm)
#define dumpPps(parm)
#define compare_regs(a,b,c)
#endif
#endif /* _RK3288_DEBUG_H_ */
