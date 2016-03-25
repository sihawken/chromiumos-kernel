#ifndef __SOC_MEDIATEK_MTKSIP_H
#define __SOC_MEDIATEK_MTKSIP_H

#define MTK_SIP_CHANGE_DRAM_SPEED_REG 0x82000405

#ifdef CONFIG_MTK_SIP
int mtk_sip_simple_call(unsigned long func_id,
			unsigned long a1,
			unsigned long a2,
			unsigned long a3);
#else
static inline int mtk_sip_simple_call(unsigned long func_id,
				      unsigned long a1,
				      unsigned long a2,
				      unsigned long a3)
{       return -EOPNOTSUPP; }
#endif

#endif /*__SOC_MEDIATEK_MTKSIP_H*/
