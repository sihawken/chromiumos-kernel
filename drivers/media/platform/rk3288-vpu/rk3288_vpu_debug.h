#ifndef _RK3288_DEBUG_H_
#define _RK3288_DEBUG_H_

struct rk3288_vpu_ctx;
void dumpSps(struct rk3288_vpu_ctx *ctx);
void dumpPps(struct rk3288_vpu_ctx *ctx);
void compare_regs(u32 *regs, u32 *v_regs, int num);

#endif /* _RK3288_DEBUG_H_ */
