
#ifndef __RKISP_CFG_H_
#define __RKISP_CFG_H_

#include <linux/irq.h>

enum mipi_data_type {
	CSI2_DT_YUV420_8b	= 0x18,
	CSI2_DT_YUV420_10b	= 0x19,
	CSI2_DT_YUV422_8b	= 0x1E,
	CSI2_DT_YUV422_10b	= 0x1F,
	CSI2_DT_RGB565		= 0x22,
	CSI2_DT_RGB666		= 0x23,
	CSI2_DT_RGB888		= 0x24,
	CSI2_DT_RAW8		= 0x2A,
	CSI2_DT_RAW10		= 0x2B,
	CSI2_DT_RAW12		= 0x2C,
};

struct csi_config {
	void __iomem *base;
	int lanes;
	int vc;
	enum mipi_data_type data_type;
};

int rkisp_cfg_mipi_csi(struct csi_config *config);

struct isp_config {
	void __iomem *base;
	//TODO add configs
};

int rkisp_cfg_isp(struct isp_config *isp_conf);

struct mi_config {
	void __iomem	*base;
	u32		y_size;
	u32		cb_size;
	u32		cr_size;
	u32		width;
	u32		height;
	u32		llength;
	u32		write_fmt;
	u32		in_fmt; //TODO: this should be sp_in_fmt
	u32		out_fmt;//TODO: sp_out_fmt

	dma_addr_t	cur_buf_y;
	dma_addr_t	cur_buf_cb;
	dma_addr_t	cur_buf_cr;
};

int rkisp_cfg_mi_sp(struct mi_config *mi_conf);

struct dp_config {
	void __iomem 	*base;
	//TODO
};

int rkisp_cfg_path(struct dp_config *dp_conf);
int rkisp_mi_update_bufs(struct mi_config *mi_conf);
int rkisp_start(void __iomem *base);

void rkisp_cfg_clk(void __iomem *base);

irqreturn_t rkisp_irq_handler(int irqno, void *dev_id);

// TODO: quantization for JPEG?

#endif
