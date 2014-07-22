/*****************************************************************************
	File:
		reg.cpp
	Decription:
		register operation
	Author:
		Jian Huan
		2010-12-8 16:40:04
 *****************************************************************************/
#include <linux/slab.h>

#include "reg.h"
#include "include/vpu_type.h"
#include "vpu_global.h"

/*rkregister::rkregister()
{
	inst->regBase = 0;
}

rkregister::~rkregister()
{
	inst->regBase = 0;
}*/

/*HW _config as follows */
static RK_U32 reg_mask[33] = { 0x00000000,
	0x00000001, 0x00000003, 0x00000007, 0x0000000F,
	0x0000001F, 0x0000003F, 0x0000007F, 0x000000FF,
	0x000001FF, 0x000003FF, 0x000007FF, 0x00000FFF,
	0x00001FFF, 0x00003FFF, 0x00007FFF, 0x0000FFFF,
	0x0001FFFF, 0x0003FFFF, 0x0007FFFF, 0x000FFFFF,
	0x001FFFFF, 0x003FFFFF, 0x007FFFFF, 0x00FFFFFF,
	0x01FFFFFF, 0x03FFFFFF, 0x07FFFFFF, 0x0FFFFFFF,
	0x1FFFFFFF, 0x3FFFFFFF, 0x7FFFFFFF, 0xFFFFFFFF
};

/* { SWREG, BITS, POSITION } */
RK_U32 hw_dec_reg_spec[HWIF_LAST_REG + 1][3] = {
	/* include script-generated part */
#include "6731table.h"
	/* HWIF_DEC_IRQ_STAT */ {1, 7, 12},
	/* HWIF_PP_IRQ_STAT */ {60, 2, 12},
	/* dummy entry */ {0, 0, 0}
};

/*****************************************************************************
	Func:
		WriteReg
	Description:
		write hw register
	Notice:
		@index is the register index number, but not the address
		in register-mapped memory
		e.g. write the data to register5, index is equal to 5.
	Author:
		Jian Huan
		2010-12-8 17:00:30
 *****************************************************************************/
static void _write_reg(struct rkregister *inst, RK_U32 index, RK_U32 val)
{
	wr(VDPU_BASE + index * 4, val);
}

/*****************************************************************************
	Func:
		FlushRegs
	Description:
		write all register-mapped memory to
		HW registers except register0, register1.
	Author:
		Jian Huan
		2010-12-8 17:00:30
 *****************************************************************************/
static void _flush_regs(struct rkregister *inst)
{
	int i;

	for (i = 2; i < DEC_X170_REGISTERS; i++)
		wr(VDPU_BASE + i * 4, inst->reg_base[i]);
}

/*****************************************************************************
	Func:
		DumpRegs
	Description:
		read all HW registers to register-mapped memory
		except register 0 , register 1
	Author:
		Jian Huan
		2010-12-8 17:00:30
 *****************************************************************************/
static void _dump_regs(struct rkregister *inst)
{
	int i;

	for (i = 2; i < DEC_X170_REGISTERS; i++)
		inst->reg_base[i] = rd(VDPU_BASE + i * 4);
}

/*****************************************************************************
	Func:
		SetRegisterFile
	Description:
		config register-mapped memory (not hw register)
	Author:
		Jian Huan
		2010-12-8 16:57:35
 *****************************************************************************/
static void _set_register_file(struct rkregister *inst, RK_U32 id, RK_U32 value)
{
	RK_U32 tmp;

	tmp = inst->reg_base[hw_dec_reg_spec[id][0]];
	tmp &= ~(reg_mask[hw_dec_reg_spec[id][1]] << hw_dec_reg_spec[id][2]);
	tmp |=
	    (value & reg_mask[hw_dec_reg_spec[id][1]]) <<
	    hw_dec_reg_spec[id][2];
	inst->reg_base[hw_dec_reg_spec[id][0]] = tmp;
}

/*****************************************************************************
	Func:
		GetRegisterFile
	Description:
		read register-mapped memory (not hw register)
	Author:
		Jian Huan
		2010-12-8 16:57:35
 *****************************************************************************/
static RK_U32 _get_register_file(struct rkregister *inst, RK_U32 id)
{
	RK_U32 tmp;

	tmp = inst->reg_base[hw_dec_reg_spec[id][0]];
	tmp = tmp >> hw_dec_reg_spec[id][2];
	tmp &= reg_mask[hw_dec_reg_spec[id][1]];
	return tmp;
}

/*****************************************************************************
	Func:
		HwStart
	Description:
		setup hw register
	Author:
		Jian Huan
		2010-11-19 15:15:58
 *****************************************************************************/
static RK_S32 _hw_start(struct rkregister *inst)
{
	/*disable HW*/
	_write_reg(inst, 1, 0);

	/*write memroy to register files*/
	_flush_regs(inst);

	/*enable HW*/
	_write_reg(inst, 1, 1);

	return VPU_OK;
}

/*****************************************************************************
	Func:
		HwFinish
	Description:
		waiting for HW finish working!
	Author:
		Jian Huan
		2010-11-19 15:42:54
 *****************************************************************************/
static RK_S32 _hw_finish(struct rkregister *inst)
{
	int reg_data;

	reg_data = rd(VDPU_BASE + 1 * 4);

	/*wait decoder IRQ and interrupt status bit*/
	while ((reg_data & 0xffff00) != 0x1100)
		reg_data = rd(VDPU_BASE + 1 * 4);
	return VPU_OK;
}

static void _set_register_map_addr(struct rkregister *inst,
	RK_U32 *reg_mem_addr)
{
	inst->reg_base = reg_mem_addr;
}

static struct rkregister_ops reg_ops = {
	._set_register_map_addr = _set_register_map_addr,
	._write_reg = _write_reg,
	._flush_regs = _flush_regs,
	._dump_regs = _dump_regs,
	._set_register_file = _set_register_file,
	._get_register_file = _get_register_file,
	._hw_start = _hw_start,
	._hw_finish = _hw_finish,
};

struct rkregister *create_rkregister_inst(void)
{
	struct rkregister *inst =
	    kzalloc(sizeof(struct rkregister), GFP_KERNEL);
	if (inst == NULL) {
		VPU_DRV_ERR("allocate failed\n");
		return NULL;
	}

	inst->ops = &reg_ops;

	return inst;
}

void release_rkregister_inst(struct rkregister *inst)
{
	kfree(inst);
}
