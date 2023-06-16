#include <linux/kernel.h>

struct msg_transaction {
	u8 buf[256];
	int len;
	int written;
	u8 rad[16];
	int link_count_total;
};

struct dpcd_mem {
	u8 caps[0x10];        /* 00000 - 0000f */
	u8 mstm_cap;          /* 00021         */
	u8 guid[0x10];        /* 00030 - 0003f */
	u8 link_conf[0x3];    /* 00100 - 00102 */
	u8 mstm_ctrl;         /* 00111         */
	u8 vc_alloc[0x3];     /* 001c0 - 001c2 */
	u8 sink_count;        /* 00200         */
	u8 irq_vector;        /* 00201         */
	u8 lane_align_status; /* 00204         */
	u8 vc_table_status;   /* 0x2c0         */
	u8 vc_table[0x40];    /* 002c1 - 002ff */
	u8 sink_spec[0xc];    /* 00400 - 0040b */
	u8 down_req[0x30];    /* 01000 - 01030 */
	u8 down_rep[0x30];    /* 01400 - 01430 */
};

struct sink {
	u8 *edid;
	int blocks;
	int offset;
	int segment;
};

/*
#define PORT_NONE   0x0
#define PORT_NC     0x2
#define PORT_RX     0x4
#define PORT_BRANCH 0x6
#define PORT_SINK   0x8

#define PORT_DIR_UP   0x0
#define PORT_DIR_DOWN 0x1

struct port {
	int type;
	int dir;
	union {
		struct sink *sink;
		struct branch *branch;
	}
};

struct branch {
	struct port ports[16];
};
*/

struct chv3_dp {
	struct device *dev;
	void __iomem *iobase;
	void __iomem *iobase_irq;

	struct sink sinks[4];
	u8 vc_id[4];
	int sink_count;
	int has_mst;
	int total_pbn;
	int sum_pbn;

	/* dpcd */
	struct dpcd_mem dpcd;

	/* msg transaction */
	struct msg_transaction mt_req[2];
	struct msg_transaction mt_rep[2];
	bool mt_seq_no;
};

#define AUX_ACK 0x0
#define AUX_I2C_NACK 0x4

struct aux_msg {
	u8 cmd;
	u32 addr;
	u8 len;
	u8 data[16];
};

enum {
	AUX_MSG_REQUEST,
	AUX_MSG_RESPONSE,
};

/* chv3-aux.c */
void chv3_aux_handle_request(struct chv3_dp *dp, struct aux_msg *req,
			     struct aux_msg *res);
int chv3_aux_read_request(struct chv3_dp *dp, struct aux_msg *req);
void chv3_aux_write_response(struct chv3_dp *dp, struct aux_msg *res);

/* chv3-dpcd.c */
void chv3_dpcd_init(struct chv3_dp *dp);
void chv3_dpcd_access(struct chv3_dp *dp, struct aux_msg *req,
		      struct aux_msg *res);


/* chv3-dprx.c */
void chv3_dprx_set_hpd(struct chv3_dp *dp, int val);
int chv3_dprx_get_hpd(struct chv3_dp *dp);
void chv3_dprx_pulse_hpd(struct chv3_dp *dp);
void chv3_dprx_set_link_rate(struct chv3_dp *dp, int val);
void chv3_dprx_set_lane_count(struct chv3_dp *dp, int val);
void chv3_dprx_set_training_pattern(struct chv3_dp *dp, int val);
void chv3_dprx_set_scrambler(struct chv3_dp *dp, int val);
int chv3_dprx_get_cr_lock(struct chv3_dp *dp);
int chv3_dprx_get_sym_lock(struct chv3_dp *dp);
int chv3_dprx_get_interlane_align(struct chv3_dp *dp);
int chv3_dprx_get_sink_status(struct chv3_dp *dp);
int chv3_dprx_get_rx_busy(struct chv3_dp *dp);
void chv3_dprx_set_mst(struct chv3_dp *dp, int val);
void chv3_dprx_clear_vc_payload_table(struct chv3_dp *dp);
void chv3_dprx_set_vc_payload_table(struct chv3_dp *dp, u8 *table, u8 *id);
int chv3_dprx_get_act(struct chv3_dp *dp);
void chv3_dprx_clear_act(struct chv3_dp *dp);
int chv3_dprx_read_aux(struct chv3_dp *dp, u8 *data);
void chv3_dprx_write_aux(struct chv3_dp *dp, u8 *data, int length);
void chv3_dprx_init(struct chv3_dp *dp);

/* chv3-edid.c */
extern u8 default_edid[256];
extern u8 default_edid_blocks;

/* chv3-i2c.c */
int chv3_i2c_read(struct sink *sink, u8 addr, u8 *buf, int len);
int chv3_i2c_write(struct sink *sink, u8 addr, u8 *buf, int len);

/* chv3-mt.c */
void chv3_mt_execute(struct chv3_dp *dp, struct msg_transaction *req,
		     struct msg_transaction *rep);

/* chv3-sbmsg.c */
void chv3_sbmsg_read(struct chv3_dp *dp, u8 *buf, int len);
void chv3_sbmsg_write(struct chv3_dp *dp, u8 *buf, int buf_len);
bool chv3_sbmsg_pending(struct chv3_dp *dp);
