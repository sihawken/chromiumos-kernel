/*
* Copyright (C) 2018 BayHub Tech Inc.
*
* This program is free software; you can redistribute it and/or
* modify it under the terms of the GNU General Public License as
* published by the Free Software Foundation; either version 2 of
* the License, or (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
*/

/*
*
*	Module Name: hostven.c
*
*	Abstract:
*
*		Include host vendor defined operations.
*
*/

#include "../include/basic.h"
#include "hostreg.h"
#include "../include/hostapi.h"
#include "../include/debug.h"
#include "../include/hostvenapi.h"

void host_enable_clock(sd_host_t * host, bool on);
void host_internal_clk_setup(sd_host_t * host, bool on);
void host_init_clock(sd_host_t * host, u32 value);

/* PCI 16bit access */
u16  pci_readw(sd_host_t * host, u16 offset)
{
    u32 i = 0;
    u32 tmp[3] = { 0 };
    u16 reg_val = 0;

    if((host->chip_type == CHIP_SDS0) ||
            (host->chip_type == CHIP_SDS1) ||
            (host->chip_type == CHIP_FUJIN2) ||
            (host->chip_type == CHIP_SEABIRD) ||
            (host->chip_type == CHIP_SEAEAGLE))
    {
        /* Enable mapping */

        /* Check function conflict */
        if((host->chip_type == CHIP_SDS0) ||
                (host->chip_type == CHIP_FUJIN2) ||
                (host->chip_type == CHIP_SEABIRD) ||
                (host->chip_type == CHIP_SEAEAGLE))
        {
            i = 0;
            ven_writel(host, VEN_PCIRMappingEn, 0x40000000);
            while((ven_readl(host, VEN_PCIRMappingEn) & 0x40000000) == 0)
            {
                if(i == 5)
                    goto RD_DIS_MAPPING;

                os_mdelay(1);
                i++;
                ven_writel(host, VEN_PCIRMappingEn, 0x40000000);
            }
        }
        else if(host->chip_type == CHIP_SDS1)
        {
            i = 0;

            ven_writel(host, VEN_PCIRMappingEn, 0x20000000);
            while((ven_readl(host, VEN_PCIRMappingEn) & 0x20000000) == 0)
            {
                if(i == 5)
                    goto RD_DIS_MAPPING;

                os_mdelay(1);
                i++;
                ven_writel(host, VEN_PCIRMappingEn, 0x20000000);
            }
        }

        /*  Check last operation is complete */
        i = 0;
        while(ven_readl(host, VEN_PCIRMappingCtl) & 0xc0000000)
        {
            if(i == 5)
                goto RD_DIS_MAPPING;

            os_mdelay(1);
            i += 1;
        }

        /* Set register address due to hardware constraint */

        tmp[0] |= 0x40000000;
        tmp[0] |= offset & 0xfffc;
        ven_writel(host, VEN_PCIRMappingCtl, tmp[0]);

        /* Check read is complete */
        i = 0;
        while(ven_readl(host, VEN_PCIRMappingCtl) & 0x40000000)
        {
            if(i == 5)
                goto RD_DIS_MAPPING;

            os_mdelay(1);
            i += 1;
        }

        /* Get PCIR value */
        tmp[1] = ven_readl(host, VEN_PCIRMappingVal);

        if(offset & 0x2)
        {
            tmp[1] >>= 16;
        }

RD_DIS_MAPPING:
        /* Disable mapping */
        ven_writel(host, VEN_PCIRMappingEn, 0x80000000);

        DbgInfo(MODULE_VEN_HOST, FEATURE_PCIREG_TRACER, NOT_TO_RAM, "%s offset=%x Value:%x\n", __FUNCTION__, offset, (u16)tmp[1]);
        return (u16)tmp[1];
    }
    else if(host->chip_type == CHIP_SEAEAGLE2)
    {
        reg_val = ven_readw(host, offset);
        DbgInfo(MODULE_VEN_HOST, FEATURE_PCIREG_TRACER, NOT_TO_RAM, "%s offset=%x Value:%x\n", __FUNCTION__, offset, reg_val);
        return reg_val;
    }
    DbgInfo(MODULE_VEN_HOST, FEATURE_PCIREG_TRACER, NOT_TO_RAM, "%s offset=%x Value:%x\n", __FUNCTION__, offset, (u16)tmp[0]);
    return (u16)tmp[0];
}

void  pci_writew(sd_host_t * host, u16 offset, u16 value)
{
    u32 tmp = 0;
    u32 i = 0;

    DbgInfo(MODULE_VEN_HOST, FEATURE_PCIREG_TRACEW, NOT_TO_RAM, "%s, Addr:%x, Value: %x\n", __FUNCTION__, offset, value);

    if((host->chip_type == CHIP_SDS0) ||
            (host->chip_type == CHIP_SDS1) ||
            (host->chip_type == CHIP_FUJIN2) ||
            (host->chip_type == CHIP_SEABIRD) ||
            (host->chip_type == CHIP_SEAEAGLE))
    {
        /* Enable mapping */

        /* Check function conflict */
        if((host->chip_type == CHIP_SDS0) ||
                (host->chip_type == CHIP_FUJIN2) ||
                (host->chip_type == CHIP_SEABIRD) ||
                (host->chip_type == CHIP_SEAEAGLE))
        {
            i = 0;
            ven_writel(host, VEN_PCIRMappingEn, 0x40000000);
            while((ven_readl(host, VEN_PCIRMappingEn) & 0x40000000) == 0)
            {
                if(i == 5)
                    goto WR_DIS_MAPPING;

                os_mdelay(1);
                i++;
                ven_writel(host, VEN_PCIRMappingEn, 0x40000000);
            }
        }
        else if(host->chip_type == CHIP_SDS1)
        {
            i = 0;
            ven_writel(host, VEN_PCIRMappingEn, 0x20000000);

            while((ven_readl(host, VEN_PCIRMappingEn) & 0x20000000) == 0)
            {
                if(i == 5)
                    goto WR_DIS_MAPPING;

                os_mdelay(1);
                i++;
                ven_writel(host, VEN_PCIRMappingEn, 0x20000000);
            }
        }

        /* Enable MEM access */
        ven_writel(host, VEN_PCIRMappingVal, 0x80000000);
        ven_writel(host, VEN_PCIRMappingCtl, 0x800000D0);

        /* Check last operation is complete */
        i = 0;
        while(ven_readl(host, VEN_PCIRMappingCtl) & 0xc0000000)
        {
            if(i == 5)
                goto WR_DIS_MAPPING;

            os_mdelay(1);
            i += 1;
        }

        /* Set write value */
        if(offset & 0x2)
        {
            u32 val32 = value;
            val32 <<= 16;
            offset = offset & 0xfffc;
            ven_writel(host, VEN_PCIRMappingVal, val32);
            /* Set register address */
            tmp |= 0x80030000;
            tmp |= offset;
        }
        else
        {
            ven_writel(host, VEN_PCIRMappingVal, value);
            /* Set register address */
            tmp |= 0x800c0000;
            tmp |= offset;
        }
        ven_writel(host, VEN_PCIRMappingCtl, tmp);

        /* Check write is complete */
        i = 0;
        while(ven_readl(host, VEN_PCIRMappingCtl) & 0x80000000)
        {
            if(i == 5)
                 goto WR_DIS_MAPPING;

            os_mdelay(1);
            i += 1;
        }

WR_DIS_MAPPING:
        /* Disable MEM access */
        ven_writel(host, VEN_PCIRMappingVal, 0x80000001);
        ven_writel(host, VEN_PCIRMappingCtl, 0x800000D0);

        /* Check last operation is complete */
        i = 0;
        while(ven_readl(host, VEN_PCIRMappingCtl) & 0xc0000000)
        {
            if(i == 5)
                break;
      
            os_mdelay(1);
            i += 1;
        }

        /* Disable function conflict */

        /* Disable mapping */
        ven_writel(host, VEN_PCIRMappingEn, 0x80000000);
    }
    else if(host->chip_type == CHIP_SEAEAGLE2)
    {
        ven_writew(host, offset, value);
    }
}

void  pci_orw(sd_host_t * host, u16 offset, u16 value)
{
    u16 reg_val = 0;
    reg_val = pci_readw(host, offset);
    reg_val |= value;
    pci_writew(host, offset, reg_val);
}

void  pci_andw(sd_host_t * host, u16 offset, u16 value)
{
    u16 reg_val = 0;

    reg_val = pci_readw(host, offset);
    reg_val &= value;
    pci_writew(host, offset, reg_val);
}

/* PCI 32bit access */
u32  pci_readl(sd_host_t * host, u16 offset)
{
    u32 i = 0;
    u32 tmp[3] = {0};
    u32 reg_val = 0;

    if((host->chip_type == CHIP_SDS0) ||
            (host->chip_type == CHIP_SDS1) ||
            (host->chip_type == CHIP_FUJIN2) ||
            (host->chip_type == CHIP_SEABIRD) ||
            (host->chip_type == CHIP_SEAEAGLE))
    {
        /* Enable mapping */
		 
        /* Check function conflict */
        if((host->chip_type == CHIP_SDS0) ||
                (host->chip_type == CHIP_FUJIN2) ||
                (host->chip_type == CHIP_SEABIRD) ||
                (host->chip_type == CHIP_SEAEAGLE))
        {
            i = 0;
            ven_writel(host, VEN_PCIRMappingEn, 0x40000000);
            while((ven_readl(host, VEN_PCIRMappingEn) & 0x40000000) == 0)
            {
                if(i == 5)
                    goto RD_DIS_MAPPING;

                os_mdelay(1);
                i++;
                ven_writel(host, VEN_PCIRMappingEn, 0x40000000);
            }
        }
        else if(host->chip_type == CHIP_SDS1)
        {
            i = 0;

            ven_writel(host, VEN_PCIRMappingEn, 0x20000000);
            while((ven_readl(host, VEN_PCIRMappingEn) & 0x20000000) == 0)
            {
                if(i == 5)              
                    goto RD_DIS_MAPPING;

                os_mdelay(1);
                i++;
                ven_writel(host, VEN_PCIRMappingEn, 0x20000000);
            }
        }

        /* Check last operation is complete */
        i = 0;
        while(ven_readl(host, VEN_PCIRMappingCtl) & 0xc0000000)
        {
            if(i == 5)
                goto RD_DIS_MAPPING;

            os_mdelay(1);
            i += 1;
        }

        /* Set register address */
        tmp[0] |= 0x40000000;
        tmp[0] |= offset;
        ven_writel(host, VEN_PCIRMappingCtl, tmp[0]);

        /* Check read is complete */
        i = 0;
        while(ven_readl(host, VEN_PCIRMappingCtl) & 0x40000000)
        {
            if(i == 5)
                goto RD_DIS_MAPPING;

            os_mdelay(1);
            i += 1;
        }

        /* Get PCIR value */
        tmp[1] = ven_readl(host, VEN_PCIRMappingVal);

RD_DIS_MAPPING:
        /* Disable mapping */
        ven_writel(host, VEN_PCIRMappingEn, 0x80000000);

        DbgInfo(MODULE_VEN_HOST, FEATURE_PCIREG_TRACER, NOT_TO_RAM, "%s offset=%x Value:%x\n", __FUNCTION__, offset, tmp[1]);
        return tmp[1];
    }
    else if(host->chip_type == CHIP_SEAEAGLE2)
    {
        reg_val = ven_readl(host, offset);
        DbgInfo(MODULE_VEN_HOST, FEATURE_PCIREG_TRACER, NOT_TO_RAM, "%s offset=%x Value:%x\n", __FUNCTION__, offset, reg_val);
        return reg_val;
    }

    DbgInfo(MODULE_VEN_HOST, FEATURE_PCIREG_TRACER, NOT_TO_RAM, "%s offset=%x Value:%x\n", __FUNCTION__, offset, tmp[0]);
    return tmp[0];
}

void  pci_writel(sd_host_t * host, u16 offset, u32 value)
{
    u32 tmp = 0;
    u32 i = 0;

    DbgInfo(MODULE_VEN_HOST, FEATURE_PCIREG_TRACEW, NOT_TO_RAM, "%s, Addr:%x, Value:%x\n", __FUNCTION__, offset, value);
    if((host->chip_type == CHIP_SDS0) ||
            (host->chip_type == CHIP_SDS1) ||
            (host->chip_type == CHIP_FUJIN2) ||
            (host->chip_type == CHIP_SEABIRD) ||
            (host->chip_type == CHIP_SEAEAGLE))
    {
        /* Enable mapping */

        /* Check function conflict */
        if((host->chip_type == CHIP_SDS0) ||
                (host->chip_type == CHIP_FUJIN2) ||
                (host->chip_type == CHIP_SEABIRD) ||
                (host->chip_type == CHIP_SEAEAGLE))
        {
            i = 0;
            ven_writel(host, VEN_PCIRMappingEn, 0x40000000);
            while((ven_readl(host, VEN_PCIRMappingEn) & 0x40000000) == 0)
            {
                if(i == 5)
                    goto WR_DIS_MAPPING;

                os_mdelay(1);
                i++;
                ven_writel(host, VEN_PCIRMappingEn, 0x40000000);
            }
        }
        else if(host->chip_type == CHIP_SDS1)
        {
            i = 0;
            ven_writel(host, VEN_PCIRMappingEn, 0x20000000);

            while((ven_readl(host, VEN_PCIRMappingEn) & 0x20000000) == 0)
            {
                if(i == 5)
                    goto WR_DIS_MAPPING;

                os_mdelay(1);
                i++;
                ven_writel(host, VEN_PCIRMappingEn, 0x20000000);
            }
        }

        /* Enable MEM access */
        ven_writel(host, VEN_PCIRMappingVal, 0x80000000);
        ven_writel(host, VEN_PCIRMappingCtl, 0x800000D0);

        /* Check last operation is complete */
        i = 0;
        while(ven_readl(host, VEN_PCIRMappingCtl) & 0xc0000000)
        {
            if(i == 5)
                goto WR_DIS_MAPPING;

            os_mdelay(1);
            i += 1;
        }

        /* Set write value */
        ven_writel(host, VEN_PCIRMappingVal, value);
        /* Set register address */
        tmp |= 0x80000000;
        tmp |= offset;
        ven_writel(host, VEN_PCIRMappingCtl, tmp);

        /* Check write is complete */
        i = 0;
        while(ven_readl(host, VEN_PCIRMappingCtl) & 0x80000000)
        {
            if(i == 5)
                goto WR_DIS_MAPPING;

            os_mdelay(1);
            i += 1;
        }

WR_DIS_MAPPING:
        /* Disable MEM access */
        ven_writel(host, VEN_PCIRMappingVal, 0x80000001);
        ven_writel(host, VEN_PCIRMappingCtl, 0x800000D0);

        /* Check last operation is complete */
        i = 0;
        while(ven_readl(host, VEN_PCIRMappingCtl) & 0xc0000000)
        {
            if(i == 5)
                break;

            os_mdelay(1);
            i += 1;
        }

        /* Disable function conflict */

        /* Disable mapping */
        ven_writel(host, VEN_PCIRMappingEn, 0x80000000);
    }
    else if(host->chip_type == CHIP_SEAEAGLE2)
    {
        ven_writel(host, offset, value);
    }
}

void  pci_orl(sd_host_t * host, u16 offset, u32 value)
{
    u32 reg_val = 0;
    reg_val = pci_readl(host, offset);
    reg_val |= value;
    pci_writel(host, offset, reg_val);
}

void  pci_andl(sd_host_t * host, u16 offset, u32 value)
{
    u32 reg_val = 0;

    reg_val = pci_readl(host, offset);
    reg_val &= value;
    pci_writel(host, offset, reg_val);
}

void hostven_update_dmdn(sd_host_t * host, u32 dmdn)
{
    u32 regval;

    DbgInfo(MODULE_VEN_HOST, FEATURE_CARD_INIT, NOT_TO_RAM, "Enter %s, dmdn = %x\n", __FUNCTION__, dmdn);
    if((host->chip_type  == CHIP_SDS0) ||
            (host->chip_type == CHIP_FUJIN2) ||
            (host->chip_type  == CHIP_SEABIRD) ||
            (host->chip_type == CHIP_SEAEAGLE) ||
            (host->chip_type == CHIP_SEAEAGLE2))
    {
        /* 0x304[28:16] */
        regval = pci_readl(host, 0x304);
        regval &= 0x0000ffff;
        regval |= (dmdn << 16);
        pci_writel(host, 0x304, regval);
    }
    else if(host->chip_type  == CHIP_SDS1)
    {
        /* 0x384[28:16] */
        regval = pci_readl(host, 0x384);
        regval &= 0x0000ffff;
        regval |= (dmdn << 16);
        pci_writel(host, 0x384, regval);
    }

    DbgInfo(MODULE_VEN_HOST, FEATURE_CARD_INIT, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

static bool dma_need_host_infinite_support(u32 dma_mode)
{
    if((CFG_TRANS_MODE_ADMA2 == dma_mode)  			||
            (CFG_TRANS_MODE_ADMA2_SDMA_LIKE == dma_mode) 	||
            (CFG_TRANS_MODE_ADMA_MIX_SDMA_LIKE == dma_mode) ||
            (CFG_TRANS_MODE_ADMA_MIX == dma_mode))
        return TRUE;
    else
        return FALSE;
}

void hostven_transfer_init(sd_host_t * host, bool enable)
{
    DbgInfo(MODULE_VEN_HOST, FEATURE_RW_TRACE, NOT_TO_RAM, "Enter %s, enable = %x\n", __FUNCTION__, enable);

    /* If not ADMA2 infinite transfer return */
    if(FALSE == dma_need_host_infinite_support(host->cfg->host_item.transfer_mode_item.dma_mode_setting.dma_mode))
        return;
    if(enable)   /* when don't use inf while inifinte is enable */
    {
        sdhci_or32(host, SDHCI_DRIVER_CTRL_REG, SDHCI_DRIVER_CTRL_ADMA2_ENABLE_INF);
    }
    else
    {
        sdhci_and32(host, SDHCI_DRIVER_CTRL_REG, ~(SDHCI_DRIVER_CTRL_ADMA2_ENABLE_INF));
    }

    DbgInfo(MODULE_VEN_HOST, FEATURE_RW_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

static void hostven_bios_cfg(sd_host_t * host)
{
    bht_dev_ext_t * pdx = host->pdx;
    /* Stop the soft L0 request for d3silence sub mode 2 because
    * the sub mode 2 will open the soft L0 request at the card removal handle
	*/
    if(pdx->pm_state.d3_silc_en && pdx->pm_state.d3_silc_submode2_en)
        pci_andl(host, 0x3e4, ~(1 << 23));
}

/*
*
* Fuction Name: hostven_ltr_issue
*
* Abstract:
*
*		The issue fix for Seabird PM issue 15#. The issue is the hardware LTR state machine issue.
*
* Input:
*
*		host [in]: A pointer to the host structure.
*
* Return value:
*
*		none
*
*/

static void hostven_ltr_issue(sd_host_t * host)
{
    u32 reg_val = 0;

    DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE | FEATURE_DRIVER_INIT , NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if((host->chip_type == CHIP_FUJIN2) ||
            (host->chip_type == CHIP_SEABIRD))
    {
        reg_val = pci_readl(host, 0xa8);
        if(reg_val&(1 << 10))
        {
            pci_writel(host, 0xa8, (reg_val & (~(1 << 10))));
            pci_writel(host, 0xa8, (reg_val | (1 << 10)));
        }
    }
    DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE | FEATURE_DRIVER_INIT , NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

/*
*
* Fuction Name: hostven_ms_sd30_dis
*
* Abstract:
*
*		Disable the SD 3.0 function
*
* Input:
*
*		host [in]: A pointer to the host structure.
*
* Return value:
*
*		none
*
* Notes:
*
*                         Add SD 3.0 enable bit:
*                         pcr 0x3E4[22] : SD driver disable.
*                         0-- enable; 1-- disable. Default 0.
*                         Pcr3e4[22] : SD driver disable.
*                         0: enable;
*                         1: disable.
*                         Default 0.
*
*                         Add sd3.0 enable
*                         Pcr f8[31]:
*                         0: sd2.0;
*                         1: sd3.0.
*                         Default 0.                  
*
*                         Set pcr 3e4[22]=1'b1
*                         Use BHT driver, base clock is set by pcr 304 and base frequency capability is set by pcr328[15:8];
*
*
*/

static void hostven_ms_sd30_dis(sd_host_t * host)
{
    DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE | FEATURE_DRIVER_INIT , NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if((host->chip_type == CHIP_SEABIRD) ||
            (host->chip_type == CHIP_SEAEAGLE) ||
            (host->chip_type == CHIP_SEAEAGLE2))
    {
        pci_orl(host, 0x3e4, 1 << 22);
    }
    DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE | FEATURE_DRIVER_INIT , NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

void hostven_ocb_cfg(sd_host_t * host)
{
    cfg_ocb_ctrl_t * ocb_ctrl = &(host->cfg->host_item.ocb_ctrl);

    /* if software to set the power off and clear the OCB status, need to disable hw power off function */
    if(ocb_ctrl->sw_pwroff_en)
    {
        pci_andl(host, 0xd0, 0x7fffffff);
        pci_andl(host, 0xd4, ~0x10);
    }
    else
    {
        pci_andl(host, 0xd0, 0x7fffffff);
        pci_orl(host, 0xd4, 0x10);
    }

    if(
        (host->chip_type == CHIP_FUJIN2) ||
        (host->chip_type == CHIP_SEABIRD)
    )
    {
        /* host 0x1c0 [22][5] */
        sdhci_or32(host, SDHCI_DRIVER_CTRL_REG, (SDHCI_OCB_FET_INT_DENOUNCE | SDHCI_OCB_INT_MASK));
    }

    if(ocb_ctrl->int_check_en == 0)
    {
        /* clear 0x1c0 [5] */
        sdhci_and32(host, SDHCI_DRIVER_CTRL_REG, ~SDHCI_OCB_INT_MASK);
    }
}

/*
*
* Fuction Name: hostven_dll_watchdog_timer
*
* Abstract:
*
*		Set the DLL watch dog timer register value.
*
* Input:
*
*		host [in]: A pointer to the host structure.
*
* Output:
*
*		None
*
* Return value:
*
*		none
*
*/

static void hostven_dll_watchdog_timer(sd_host_t * host)
{

    DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE | FEATURE_DRIVER_INIT , NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    if(host->chip_type == CHIP_FUJIN2)
    {
        sdhci_writew(host, 0x1c8, 0x1280);
    }
    DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE | FEATURE_DRIVER_INIT , NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

static void hostven_socket_pow_en(sd_host_t * host)
{
    u32 reg_val = 0;

    DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE | FEATURE_DRIVER_INIT , NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    if((host->chip_type == CHIP_SDS0) ||
            (host->chip_type == CHIP_SDS1) ||
            (host->chip_type == CHIP_FUJIN2))
    {
        reg_val = pci_readl(host, 0xec);
        reg_val |= 0x3;
        pci_writel(host, 0xec, reg_val);
    }

    DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE | FEATURE_DRIVER_INIT , NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

static bool  hostven_pcr_need_direct_access(u16 addr)
{
    if(addr < 0x100)
    {
        switch(addr & 0xfffc)
        {
        case 0x64:
        case 0x68:
        case 0x74:
        case 0x78:
        case 0x7c:
        case 0xd0:
        case 0xd4:
        case 0xd8:
        case 0xdc:
        case 0xe0:
        case 0xe8:
        case 0xec:
        case 0xf0:
        case 0xf4:
        case 0xfc:
            return FALSE;
        default:
            return TRUE;
        }
    }
    else if(addr <= 0x3f4 && addr >= 0x300)
    {
        return FALSE;
    }
    else
        return TRUE;
}

static void hostven_load_pcr_cfg(sd_host_t * host)
{
    cfg_item_t * cfg = host->cfg;
    u32 i = 0;
    cfg_pcr_t * pcr = 0;

    for(i = 0; i < MAX_PCR_SETTING_SIZE; i++)
    {
        u16 val = 0;

        pcr = &cfg->pcr_item.pcr_tb[i];
        if(0 == pcr->valid_flg)
        {
            continue;
        }
        switch(pcr->type)
        {
        case 0:
            val =  pcr->mask;
            PrintMsg("PCR Setting: Addr=0x%04X, Mask=0x%04X, Val==0x%04X \n", pcr->addr, pcr->mask, pcr->val);
            if(TRUE == hostven_pcr_need_direct_access(pcr->addr))
            {
                u32 reg_val = 0;
                u32 mask = pcr->mask;
                u32 val32 = pcr->val;
                reg_val = pci_readl(host, pcr->addr & 0xfffc);
                if(pcr->addr & 2)
                {
                    mask <<= 16;
                    val32 <<= 16;
                }
                reg_val &= ~ mask;
                reg_val |= (val32 & mask);
                pci_cfgio_writel(host, pcr->addr & 0xfffc, reg_val);
            }
            else
            {
                pci_andw(host, pcr->addr, ~val);
                val = (pcr->val & pcr->mask);
                pci_orw(host, pcr->addr, val);
            }
            break;
        case 1:
            val =  pcr->mask;
            PrintMsg("MEM Setting: Addr=0x%04X, Mask=0x%04X, Val==0x%04X \n", pcr->addr, pcr->mask, pcr->val);
            sdhci_and16(host, pcr->addr, ~val);
            val = (pcr->val & pcr->mask);
            sdhci_or16(host, pcr->addr, val);
            break;
        default:
            ;
        }
    }
}

void hostven_set_tuning_phase(sd_host_t * host, u32 input_n1, u32 output_n1,  bool off)
{
    u32	val32;
    bht_dev_ext_t * pdx = host->pdx;
    cfg_output_tuning_item_t * cfg = &pdx->cfg->feature_item.output_tuning_item;
	
    if((cfg->enable == 0) || (cfg->enable_dll_divider == 0))
        return;

    DbgInfo(MODULE_VEN_HOST, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(off == TRUE)
    {
        pci_andl(host, 0x354, 0xFE0EFFFF);
        val32 = 1;
        pci_andl(host, 0x354, (~(val32 << 25)));
        pci_andl(host, 0x354, (~(val32 << 26)));
        sdhci_and32(host, 0x1b0, (~(val32 << 28)));
        sdhci_and32(host, 0x1b0,  0xC0FFFFFF);
    }
    else
    {
        host_enable_clock(host,  FALSE);

        pci_orl(host, 0x354, (1 << 25));

        /* choose output tuning */
        pci_andl(host, 0x354, 0xFE0EFFFF);
        pci_orl(host, 0x354, (output_n1 << 20));
        pci_orl(host, 0x354, (1 << 16));

        /* choose input tuning */
        val32 = (sdhci_readl(host , 0x1b0) & 0xC0FFFFFF);
        val32 |= (1 << 28);
        val32 |= ((input_n1 % 16) << 24);
        val32 |= (input_n1 >> 4) << 29;
        sdhci_writel(host, 0x1b0, val32);
        pci_orl(host, 0x354, (1 << 26));
        host_enable_clock(host,  TRUE);
    }
    DbgInfo(MODULE_VEN_HOST, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

bool hostven_dll_input_tuning_init(sd_host_t * host)
{
    u8 i;
    cfg_max_freq_item_t  * freq = &(host->cfg->host_item.max_freq_item);

    DbgInfo(MODULE_VEN_HOST, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    host_enable_clock(host,  FALSE);

    host_internal_clk_setup(host,  FALSE);

    host_init_clock(host,  host->cfg->dmdn_tbl[freq->fddr50MInputTuning.start]);

    host_internal_clk_setup(host,  TRUE);
    host_enable_clock(host,  TRUE);

    i = 0;
    while(!((sdhci_readl(host, 0x1cc) & 0x4000) && (sdhci_readl(host, 0x1cc) & 0x800)))
    {
        if(i > 50)
            return FALSE;
        os_mdelay(1);
        i++;
    }

    host_enable_clock(host,  FALSE);
    host_internal_clk_setup(host,  FALSE);
    pci_orl(host, 0x354, 0x6010000);
    sdhci_or32(host, 0x1b0, 0x10000000);
    host_internal_clk_setup(host,  TRUE);

    i = 0;
    while(!((sdhci_readl(host, 0x1cc) & 0x4000)))
    {
        if(i > 50)
            return FALSE;
        os_mdelay(1);
        i++;
    }

    if(host->chip_type == CHIP_SEAEAGLE2)
        host_enable_clock(host,  TRUE);

    sdhci_or32(host, 0x1cc, (1 << 17));
    sdhci_or32(host, 0x1cc, (1 << 16));

    i = 0;
    while(!((sdhci_readl(host, 0x1cc) & 0x800)))
    {
        if(i > 50)
            return FALSE;
        os_mdelay(1);
        i++;
    }

    sdhci_and32(host, 0x1cc, 0xFFFCFFFF);

    i = 0;
    while(!((sdhci_readl(host, 0x1cc) & 0x4000) && (sdhci_readl(host, 0x1cc) & 0x800)))
    {
        if(i > 50)
            return FALSE;
        os_mdelay(1);
        i++;
    }

    if(host->chip_type == CHIP_SEAEAGLE)
        host_enable_clock(host,  TRUE);

    DbgInfo(MODULE_VEN_HOST, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return TRUE;
}

static void hostven_output_tuning_init(sd_host_t * host)
{

    DbgInfo(MODULE_VEN_HOST, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    host->output_tuning.auto_flag = FALSE;
}

static void hostven_sw_write_protect_init(sd_host_t * host)
{
    byte ret = FALSE;

    DbgInfo(MODULE_VEN_HOST, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    if(host->cfg->feature_item.sw_write_protect.enable)
    {
        if(host->cfg->feature_item.sw_write_protect.value)
        {
            ret = TRUE;
        }
        goto exit;
    }
    /* vendor ctl */
    switch(host->chip_type)
    {
    case CHIP_FUJIN2:
    case CHIP_SEABIRD:
    case CHIP_SEAEAGLE2:
        if((1 << 29) & pci_readl(host, 0x3e4))
        {
            ret = TRUE;
        }
        else
        {
            ret = FALSE;
        }

        break;
    case CHIP_SEAEAGLE:
        if((1 << 31) & pci_readl(host, 0x3f4))
        {
            ret = TRUE;
        }
        else
        {
            ret = FALSE;
        }
        break;
    default:
        ret = FALSE;
    }
exit:
    host->ven_cap.sw_write_protect = ret;
    DbgInfo(MODULE_VEN_HOST, FEATURE_DRIVER_INIT, NOT_TO_RAM,  "%s ret=%x\n", __FUNCTION__, ret);
}

void hostven_set_output_tuning_phase(sd_host_t * host, u32 value, bool off)
{
    DbgInfo(MODULE_VEN_HOST, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Enter %s, Value:%x, Off:%x\n", __FUNCTION__, value, off);
    if(off == TRUE)
    {
        pci_andl(host, 0x354, 0xFF0EFFFF);
    }
    else
    {
        pci_andl(host, 0x354, 0xFF0EFFFF);
        pci_orl(host, 0x354, ((value << 20) | BIT16));
    }
    DbgInfo(MODULE_VEN_HOST, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

bool hostven_fix_output_tuning(sd_host_t * host, byte sd_access_mode)
{
    bht_dev_ext_t * pdx = host->pdx;
    cfg_output_tuning_item_t * cfg = &pdx->cfg->feature_item.output_tuning_item;

    DbgInfo(MODULE_VEN_HOST, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Enter %s, Access mode:%x\n", __FUNCTION__, sd_access_mode);

    host->output_tuning.auto_flag = FALSE;
    if(cfg->enable == 0)
        goto exit;

    if(host->output_tuning.auto_phase_flag == TRUE)
    {
        host_set_output_tuning_phase(host, host->output_tuning.auto_phase);
        goto exit;
    }

    if(cfg->auto_or_fixed == 1)
        goto exit;

    /* check whether need do output tuning or not:
    * featre.output_tuning enable or not
    * only SD_CARD
	*/

    if(cfg->enable_emmc_hs400 == 1)
    {
        host->output_tuning.auto_flag = TRUE;
        host_set_output_tuning_phase(host, cfg->fixed_value_emmc_hs400);
    }

    if(sd_access_mode == SD_FNC_AM_SDR104)
    {
        if(cfg->enable_sdr104 == 1)
        {
            host->output_tuning.auto_flag =  TRUE;
            host_set_output_tuning_phase(host, cfg->fixed_value_sdr104);
        }
    }
    else
    {
        if(sd_access_mode == SD_FNC_AM_SDR50)
        {
            if(cfg->enable_sdr50 == 1)
            {
                host->output_tuning.auto_flag = TRUE;
                host_set_output_tuning_phase(host, cfg->fixed_value_sdr50);
            }
        }
        else
        {
            if(sd_access_mode == SD_FNC_AM_DDR50)
            {
                if(cfg->enable_ddr50 == 1)
                {
                    host->output_tuning.auto_flag = TRUE;
                    host_set_output_tuning_phase(host,  cfg->fixed_value_ddr50);
                }
            }
            else
            {
                if(sd_access_mode == SD_FNC_AM_HS)
                {
                    if(cfg->enable_sd2 == 1)
                    {
                        host->output_tuning.auto_flag = TRUE;
                        host_set_output_tuning_phase(host,  cfg->fixed_value_sd2);
                    }
                }
            }
        }
    }

exit:
    DbgInfo(MODULE_VEN_HOST, FEATURE_ERROR_RECOVER, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
    return  host->output_tuning.auto_flag;
}

/*
	init host feature
*/
void host_vendor_feature_init(sd_host_t * host)
{
    bht_dev_ext_t * pdx;
    DbgInfo(MODULE_VEN_HOST, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);

    pdx = host->pdx;
    os_memset(&host->feature, 0, sizeof(host->feature));

    hostven_bios_cfg(host);
    hostven_load_pcr_cfg(host);
    hostven_ltr_issue(host);
    hostven_ms_sd30_dis(host);

    hostven_dll_watchdog_timer(host);
    hostven_socket_pow_en(host);
    hostven_output_tuning_init(host);
    hostven_sw_write_protect_init(host);
    switch(host->chip_type)
    {
    case CHIP_SEABIRD:
        pci_orl(host, 0xd4, BIT6);

        if(host->dump_mode == FALSE)  /* can't use timer for dump mode */
            host->feature.hw_led_fix = 1;
        break;
    case CHIP_SEAEAGLE:
        if(host->dump_mode == FALSE)  /* can't use timer for dump mode */
            host->feature.hw_led_fix = 1;
        pci_andl(host, 0x3E0, ~BIT6);	/* Failsafe disable */
        /* add for fail safe delay */
        os_mdelay(3 + pdx->cfg->driver_item.delay_for_failsafe_s3resume);
        break;
    case CHIP_SEAEAGLE2:
        host->feature.hw_pll_enable = 1;
        host->feature.hw_resp_chk = 1;
        host->feature.hw_autocmd = 1;
        host->feature.hw_41_supp = 1;
        pci_andl(host, 0x3E0, ~BIT6);

        break;
    case CHIP_FUJIN2:
        /* Default Enable fujin2 led */
        pci_andl(host, 0xdc, ~BIT13);
        pci_orl(host, 0xd4, BIT6);
        break;
    default:
        break;
    }
    DbgInfo(MODULE_VEN_HOST, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

bool hostven_chk_card_present(sd_host_t * host)
{
    u32 reg_val = 0;
    reg_val = sdhci_readl(host, SDHCI_PRESENT_STATE);
    if((reg_val & SDHCI_CARD_PRESENT_QUIRK) && (reg_val != REGL_INVALID_VAL))
        return TRUE;
    else
        return FALSE;
}

/*
*
* Fuction Name: check_chip_type
*
* Abstract:
*
*		Acquire the chip type according to the vendor ID and the device ID.
*
* Input:
*
*		pdev_ext [in]: Points to the device extention.
*       ConfigInfo [in]:  configuration information for a host bus adapter (HBA).
*
* Return value:
*
*		If the driver found the chip type, it will return TRUE. Or it will return FALSE.
*
*/

bool hostven_chip_type_check(sd_host_t * host)
{

    bool b_find = FALSE;

    DbgInfo(MODULE_VEN_HOST, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    host->sub_version = (u16)((pci_readl(host, 0xdc) >> 24) & 0xff);

    if((host->vendor_id == 0x1217) && (host->device_id == 0x8420))
    {
        host->chip_type = CHIP_SDS0;
        b_find = TRUE;
        goto AssignFlag;
    }
    if((host->vendor_id == 0x1217) && (host->device_id == 0x8421))
    {
        host->chip_type = CHIP_SDS1;
        b_find = TRUE;
        goto AssignFlag;
    }
	
    if((host->vendor_id == 0x1217) && (host->device_id == 0x8520))
    {
        if(0x12 == host->sub_version || 0x11 == host->sub_version)
        {
            host->chip_type = CHIP_SEAEAGLE;
            b_find = TRUE;
            goto AssignFlag;
        }
        else
        {
            host->chip_type = CHIP_FUJIN2;
            b_find = TRUE;
            goto AssignFlag;
        }
    }

    if((host->vendor_id == 0x1217) && (host->device_id == 0x8621))
    {
        host->chip_type = CHIP_SEABIRD;
        b_find = TRUE;
        goto AssignFlag;
    }

    if((host->vendor_id == 0x1217) && (host->device_id == 0x8620))
    {
        if(0x1 == host->sub_version)
        {
            host->chip_type = CHIP_FUJIN2;
            b_find = TRUE;
            goto AssignFlag;
        }
        else
        {
            host->chip_type = CHIP_SEABIRD;
            b_find = TRUE;
            goto AssignFlag;
        }
    }

    if(((host->vendor_id == 0x1217) && (host->device_id == 0x8720))
            || ((host->vendor_id == 0x1217) && (host->device_id == 0x8721))
            || ((host->vendor_id == 0x1217) && (host->device_id == 0x8722))
            || ((host->vendor_id == 0x1217) && (host->device_id == 0x8723)))
    {
        host->chip_type = CHIP_SEAEAGLE2;
        b_find = TRUE;
        goto AssignFlag;
    }
    DbgErr("venid=0x%04X devid=0x%04X\n", host->vendor_id, host->device_id);

AssignFlag:

    if(b_find == TRUE)
    {

    }
    else
    {
        DbgErr(" Chip not found!ven_id = 0x%08x, device_id = 0x%08x\n", host->vendor_id, host->device_id);
        DbgInfo(MODULE_VEN_HOST, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Exit %s, Find:%x\n", __FUNCTION__, FALSE);
        return FALSE;
    }

    DbgInfo(MODULE_VEN_HOST, FEATURE_DRIVER_INIT, NOT_TO_RAM, "Exit %s, Find:%x\n", __FUNCTION__, TRUE);
    return TRUE;
}

/*
*
* Fuction Name: hostven_rtd3_check
*
* Abstract:
*
*		Check the runtime D3 enable or not.
*
* Input:
*
*		host [in]: Points to the host structure.
*
* Return value:
*
*		If RTD3 is enabled the value is TRUE. Or it is FALSE.
*
*/

bool hostven_rtd3_check(sd_host_t * host)
{
    bool rtd3_en = FALSE;
    cfg_psd_mode_t rtd3_setting = host->cfg->feature_item.psd_mode;

    DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    if((host->chip_type == CHIP_FUJIN2)
            || (host->chip_type == CHIP_SEABIRD)
            || (host->chip_type == CHIP_SEAEAGLE)
            || (host->chip_type == CHIP_SEAEAGLE2))
    {
        if(rtd3_setting.rtd3_ctrl_mode)
        {
            if(rtd3_setting.enable_rtd3)
            {
                rtd3_en = TRUE;
                pci_andl(host, 0x3e0, ~(1 << 29));

                if(host->chip_type == CHIP_FUJIN2)
                {
                    if(!(pci_readl(host, 0x3e0) & (1 << 29)))
                    {
                        /* external enable polarity control pin */
                        if((host->cfg->issue_fix_item.polarity_ctrl.polarity_ctrl_pin) == 0)
                            pci_andl(host, 0xd8, ~(1 << 9));
                        else
                            pci_orl(host, 0xd8, 1 << 9);
                        /* 1.2v main LDO power control source selection */
                        pci_andl(host, 0x3e0, ~(1 << 30));
                        /* AOSC off support */
                        pci_orl(host, 0x3f0, 1 << 31);
                    }
                }
            }
            else
            {
                rtd3_en = FALSE;
                pci_orl(host, 0x3e0, 1 << 29);
                if(host->chip_type == CHIP_FUJIN2)
                {
                    pci_andl(host, 0xd8, ~(1 << 9));
                    /* 1.2v main LDO power control source selection */
                    pci_orl(host, 0x3e0, (1 << 30));
                    /* AOSC off support */
                    pci_andl(host, 0x3f0, ~(1 << 31));
                }
            }
        }
        else
        {
            if(pci_readl(host, 0x3e0) & 1 << 29)
            {
                rtd3_en = FALSE;
            }
            else
            {
                rtd3_en = TRUE;
            }
        }
    }

    DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE, NOT_TO_RAM, "Exit %s, RTD3 enable:%x\n", __FUNCTION__, rtd3_en);
    return rtd3_en;
}

/*
*
* Fuction Name: hostven_d3_mode_sel
*
* Abstract:
*
*		Select the D3 work mode. D3 work mode: start-up mode(2'b11), RTD3 cold with external FET (2'b00),
*		RTD3 cold with internal FET (2'b01), D3 silence (2'b10).
*
* Input:
*
*		host [in]: Points to the host structure.
*       d3_submode [out]: the d3 silence sub mode.
*
* Return value:
*
*		The D3 work mode value.
*
*/

u32 hostven_d3_mode_sel(sd_host_t * host, u32 *d3_submode)
{
    u32 d3_mode = 0;
    cfg_psd_mode_t rtd3_setting = host->cfg->feature_item.psd_mode;

    DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    if(host->chip_type == CHIP_SEAEAGLE2)
    {
        if(rtd3_setting.rtd3_ctrl_mode)
        {
            d3_mode = rtd3_setting.d3_work_mode_sel;
            pci_andl(host, 0x3f0, ~(3 << 28));
            pci_orl(host, 0x3f0, (d3_mode & 3) << 28);
            pci_andl(host, 0x3f0, ~(1 << 26));
            pci_orl(host, 0x3f0, (rtd3_setting.d3silence_submode_sel << 26));
            *d3_submode = rtd3_setting.d3silence_submode_sel;
        }
        else
        {
            d3_mode = (pci_readl(host, 0x3f0) >> 28) & 3;
            *d3_submode = (pci_readl(host, 0x3f0) >> 26) & 1;
        }
    }

    DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE, NOT_TO_RAM, "Exit %s, D3 mode:%x\n", __FUNCTION__, d3_mode);
    return d3_mode;
}

/*
*
* Fuction Name: hostven_pm_mode_cfg
*
* Abstract:
*
*		host vendor pm mode configure feature
*
* Input:
*
*		host [in]: Points to the host structure.
*		pm_state_t * pm [in/out]: update pm state config.
*
* Return value:
*
*		none
*
*/

void hostven_pm_mode_cfg(sd_host_t * host, pm_state_t * pm)
{
    switch(host->chip_type)
    {
    case  CHIP_SEAEAGLE2:
    {
#define D3_SILENCE_WORK_MODE	2
#define D3_SILENCE_SUB_MODE2_EN	1
        u32 d3_silc_sub = 0;
        pm->d3_silc_en = D3_SILENCE_WORK_MODE == hostven_d3_mode_sel(host, &d3_silc_sub) ? TRUE : FALSE;
        pm->d3_silc_submode2_en = D3_SILENCE_SUB_MODE2_EN == d3_silc_sub ? TRUE : FALSE;
        if(pm->d3_silc_en && pm->d3_silc_submode2_en)
            pm->rtd3_en = FALSE;
    }
    break;
    case CHIP_SEABIRD:
    {
        u32 sub_chip_id;
        sub_chip_id = ((host->device_id & 0x1) << 2) + ((pci_readl(host, 0x3e4) & 0xC0000000) >> 30);

        switch(sub_chip_id)
        {
        case 0x5:
            host->ven_cap.pm.rtd3_hot = 1;
            host->ven_cap.pm.rtd3_cold = 0;
            host->ven_cap.pm.d3_silence = 1;
            host->ven_cap.pm.l1_substate = 1;
            host->ven_cap.pm.ltr = 1;
            break;
        case 0x3:
            host->ven_cap.pm.rtd3_hot = 0;
            host->ven_cap.pm.rtd3_cold = 0;
            host->ven_cap.pm.d3_silence = 1;
            host->ven_cap.pm.l1_substate = 0;
            host->ven_cap.pm.ltr = 0;
            break;
        case 0x2:
            host->ven_cap.pm.rtd3_hot = 0;
            host->ven_cap.pm.rtd3_cold = 0;
            host->ven_cap.pm.d3_silence = 0;
            host->ven_cap.pm.l1_substate = 0;
            host->ven_cap.pm.ltr = 0;
            break;
        case 0x000:
        case 0x001:
        case 0x4:
        case 0x6:
        case 0x7:
        default:
            host->ven_cap.pm.rtd3_hot = 1;
            host->ven_cap.pm.rtd3_cold = 1;
            host->ven_cap.pm.d3_silence = 1;
            host->ven_cap.pm.l1_substate = 1;
            host->ven_cap.pm.ltr = 1;
        }
        DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE, NOT_TO_RAM, "subchipid is %x pm(%xh)\n", sub_chip_id, host->ven_cap.pm);
    }

    {
        cfg_d3silence_t d3silence_cfg = host->cfg->host_item.d3_silence;
        if(d3silence_cfg.hw_sw_control_sel)
        {
            if(d3silence_cfg.sw_en)
                pm->d3_silc_en = TRUE;
            else
                pm->d3_silc_en = FALSE;
        }
        else
        {
            if(d3silence_cfg.new_flow_en)
            {
                /* update d3 silence */
                pm->d3_silc_en = FALSE;
                if(BIT25 & pci_readl(host, 0x3e4) && host->ven_cap.pm.d3_silence)
                {
                    pm->d3_silc_en = TRUE;
                }
                /* update rtd3 */
                pm->rtd3_en = FALSE;
                if(BIT26 & pci_readl(host, 0x3e4))
                {
                    if(host->ven_cap.pm.rtd3_hot || host->ven_cap.pm.rtd3_cold)
                        pm->rtd3_en = TRUE;
                }
            }
        }
        DbgInfo(MODULE_MAIN_PM, FEATURE_PM_TRACE, 0, "%s SB d3 silence:%xh\n", __FUNCTION__, pm->d3_silc_en);
    }
    break;
    default:
        ;
    }
}

/*
*
* Fuction Name: hostven_main_power_ctrl
*
* Abstract:
*
*      Set the main power control for D3 silence sub mode 2.*
*      D3Silence submode2 main power control source:
*      1'b0: Main power will be kept on.
*      1'b1: Main power control derives from D3Silence logic according to entry and exit conditions. Driver configures this bit when SeaEagle2 is idle and can be auto-power-off.
*      Default value is 1'b0.
*
* Input:
*
*		host [in]: Points to the host structure.
*		is_keep_on [in]: The main power is kept on or not.
*
* Return value:
*
*		The D3 work mode value.
*
*/

void hostven_main_power_ctrl(sd_host_t * host, bool is_keep_on)
{
    bht_dev_ext_t*	pdev_ext = (bht_dev_ext_t*)host->pdx;
    DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE, NOT_TO_RAM, "Enter %s is_keep_on:%xh\n", __FUNCTION__, is_keep_on);

    switch(host->chip_type)
    {
    case CHIP_SEAEAGLE2:
    {
        if(pdev_ext->pm_state.d3_silc_en && pdev_ext->pm_state.d3_silc_submode2_en)
        {
            if(is_keep_on)
                pci_andl(host, 0x3f0, ~(1 << 25));
            else
            {
                /* open the soft L0 request */
                pci_orl(host, 0x3e4, 1 << 23);
                /* Power off the chip */
                pci_andl(host, 0x3f0, ~(1 << 25));
                pci_orl(host, 0x3f0, 1 << 25);
            }
        }
    }
    break;
    case CHIP_SEABIRD:
    {
#define SB_D3SILENCE_PCR_CTX_SIZE 6
        static u16 sb_d3silence_pcr_ctx_tb[SB_D3SILENCE_PCR_CTX_SIZE] = { 0x3c, 0x04, 0x88, 0x90, 0xa8, 0x48 };
        if(pdev_ext->pm_state.d3_silc_en)
        {
            if(is_keep_on)
            {
                pci_orl(host, 0x3e4, 0x40000);
                pci_orl(host, 0x3e0, 0x80000000);
                pci_orl(host, 0x3e0, 0x40000000);
                pci_orl(host, 0xD8, 0x240);
                /* restore PCR */
                if(pdev_ext->cfg->host_item.d3_silence.pcr_ctx_en)
                {
                    u32 pcr_tb[SB_D3SILENCE_PCR_CTX_SIZE];
                    u32 i = 0;
                    if(TRUE == os_pcr_pesistent_restore(sb_d3silence_pcr_ctx_tb,
                                                        pcr_tb,
                                                        SB_D3SILENCE_PCR_CTX_SIZE))
                    {
                        for(i = 0; i < SB_D3SILENCE_PCR_CTX_SIZE; i++)
                        {
                            DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE, NOT_TO_RAM,
                                    "restore pcr:%xh val:%xh\n", sb_d3silence_pcr_ctx_tb[i], pcr_tb[i]);
                            pci_writel(host, sb_d3silence_pcr_ctx_tb[i], pcr_tb[i]);
                        }
                    }
                }
            }
            else
            {
                /* save pcr */
                if(pdev_ext->cfg->host_item.d3_silence.pcr_ctx_en)
                {
                    u32 pcr_tb[SB_D3SILENCE_PCR_CTX_SIZE];
                    u32 i = 0;
                    for(i = 0; i < SB_D3SILENCE_PCR_CTX_SIZE; i++)
                    {
                        pcr_tb[i] = pci_readl(host, sb_d3silence_pcr_ctx_tb[i]);
                        DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE, NOT_TO_RAM,
                                "save pcr:%xh val:%xh\n", sb_d3silence_pcr_ctx_tb[i], pcr_tb[i]);
                    }
                    os_pcr_pesistent_save(sb_d3silence_pcr_ctx_tb,
                                          pcr_tb,
                                          SB_D3SILENCE_PCR_CTX_SIZE);
                }
                /* power off chip */
                pci_orl(host, 0x3e4, 0x40000);
                pci_orl(host, 0x3e0, 0x80000000);
                pci_andl(host, 0xD8, (~0x240));
                pci_andl(host, 0x3e0, (~0x40000000));
            }
        }
    }
    break;
    default:
        ;
    }
    DbgInfo(MODULE_VEN_HOST, FEATURE_PM_TRACE, NOT_TO_RAM, "Exit %s\n", __FUNCTION__);
}

/*
*
* Fuction Name: hostven_d3_mode_sel_se2
*
* Abstract:
*
*	Select the D3 work mode. D3 work mode: start-up mode(2'b11), RTD3 cold with external FET (2'b00),
*   RTD3 cold with internal FET (2'b01), D3 silence (2'b10).
*
* Input:
*
*		host [in]: Points to the host structure.
*
* Return value:
*
*		The D3 work mode value.
*
*/

bool hostven_hs400_host_chk(sd_host_t * host)
{
    u32 hs400_sel_mode = 0;
    bool ted_ip_en = FALSE;

    DbgInfo(MODULE_VEN_HOST, FEATURE_CARD_INIT, NOT_TO_RAM, "Enter %s\n", __FUNCTION__);
    hs400_sel_mode = pci_readl(host, 0x320);
    if(hs400_sel_mode & (1 << 5))
    {
        ted_ip_en = TRUE;
    }

    DbgInfo(MODULE_VEN_HOST, FEATURE_CARD_INIT, NOT_TO_RAM, "Exit %s,TED IP enable:%x\n", __FUNCTION__, ted_ip_en);
    return ted_ip_en;
}

void hostven_hw_timer_start(sd_host_t * host, u32 time_ms)
{
    DbgInfo(MODULE_VEN_HOST, FEATURE_TIMER_TRACE, NOT_TO_RAM, "Timer: %s time_ms=%d\n", __FUNCTION__, time_ms);
    time_ms *= 2000;
    pci_orl(host, 0x3f0, (3 << 30));
    ven_or32(host, 0x518, BIT7);

    pci_andl(host, 0x414, 0xfc000000);
    pci_orl(host, 0x414, time_ms);
    pci_orl(host, 0x414, BIT26);
    pci_orl(host, 0x520, BIT7);
}

void hostven_hw_timer_stop(sd_host_t * host)
{
    DbgInfo(MODULE_VEN_HOST, FEATURE_TIMER_TRACE, NOT_TO_RAM, "Timer: %s\n", __FUNCTION__);
    pci_andl(host, 0x414, ~(BIT26));
    ven_and32(host, 0x518, ~(BIT7));
    pci_andl(host, 0x3f0, ~(3 << 30));
    pci_andl(host, 0x520, ~(BIT7));
}

void hostven_set_pml0_requrest(sd_host_t * host, bool enable)
{
    DbgInfo(MODULE_VEN_HOST, FEATURE_TIMER_TRACE, NOT_TO_RAM, "%s %xh\n", __FUNCTION__, enable);
    if(CHIP_SEAEAGLE == host->chip_type)
    {
        if(TRUE == enable)
        {
            pci_andl(host, 0x3e0, ~(BIT19));
        }
        else
        {
            pci_orl(host, 0x3e0, (BIT19));
        }
    }
}

