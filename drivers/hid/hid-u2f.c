/*
 * Copyright 2017 Google Inc.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation, version 2 of the
 * License.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

/*
 * U2FHID protocol emulation.
 */

#include <asm/unaligned.h>
#include <linux/device.h>
#include <linux/hid.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/u2f.h>
#include <linux/workqueue.h>

#define U2F_REPORT_SIZE 64

/* U2FHID report definition */
struct u2fhid_frame {
	uint32_t cid;
	union {
		uint8_t type;
		struct { /* INIT type */
			uint8_t cmd;
			uint8_t bcnth;
			uint8_t bcntl;
			uint8_t data[U2F_REPORT_SIZE - 7];
		} init;
		struct { /* CONT type */
			uint8_t seq;
			uint8_t data[U2F_REPORT_SIZE - 5];
		} cont;
	};
} __packed;

/* HID frame accessors */
#define TYPE_MASK  0x80
#define TYPE_INIT  0x80
#define TYPE_CONT  0x00

#define FRAME_TYPE(tsc) ((tsc) & TYPE_MASK)
#define FRAME_SEQ(tsc)  ((tsc) & ~TYPE_MASK)
#define FRAME_CMD(tsc)  ((tsc) & ~TYPE_MASK)

/* U2FHID Commands */
#define U2FHID_PING  1
#define U2FHID_MSG   3
#define U2FHID_LOCK  4
#define U2FHID_INIT  6
#define U2FHID_WINK  8
#define U2FHID_ERROR 0x3f

/* U2FHID error codes */
enum u2fhid_err {
	U2FHID_ERR_NONE = 0,
	U2FHID_ERR_INVALID_CMD = 1,
	U2FHID_ERR_INVALID_PAR = 2,
	U2FHID_ERR_INVALID_LEN = 3,
	U2FHID_ERR_INVALID_SEQ = 4,
	U2FHID_ERR_MSG_TIMEOUT = 5,
	U2FHID_ERR_CHANNEL_BUSY = 6,
	U2FHID_ERR_LOCK_REQUIRED = 10,
	U2FHID_ERR_INVALID_CID = 11,
	U2FHID_ERR_OTHER = 127,
};

/* INIT command parameters */
#define CID_BROADCAST  -1U
#define INIT_NONCE_SIZE  8

struct u2fhid_init_resp {
	uint8_t nonce[INIT_NONCE_SIZE];
	uint32_t cid;
	uint8_t versionInterface;
	uint8_t versionMajor;
	uint8_t versionMinor;
	uint8_t versionBuild;
	uint8_t capFlags;
} __packed;

#define U2FHID_IF_VERSION  2

#define CAPFLAG_WINK  0x01
#define CAPFLAG_LOCK  0x02

#define U2FHID_TIMEOUT msecs_to_jiffies(500)

/* Largest supported transaction */
#define MAX_BCNT (57 + 17 * 59)

/* Response to the APDU requesting the U2F protocol version */
#define SUPPORTED_U2F_VERSION "U2F_V2"

/* HID report descriptor for U2F */
static const u8 u2f_report_desc[] = {
	0x06, 0xD0, 0xF1, /* Usage Page (FIDO Alliance), FIDO_USAGE_PAGE */
	0x09, 0x01,       /* Usage (U2F HID Auth. Device) FIDO_USAGE_U2FHID */
	0xA1, 0x01,       /* Collection (Application), HID_APPLICATION */
	0x09, 0x20,       /*  Usage (Input Report Data), FIDO_USAGE_DATA_IN */
	0x15, 0x00,       /*  Logical Minimum (0) */
	0x26, 0xFF, 0x00, /*  Logical Maximum (255) */
	0x75, 0x08,       /*  Report Size (8) */
	0x95, 0x40,       /*  Report Count (64), HID_INPUT_REPORT_BYTES */
	0x81, 0x02,       /*  Input (Data, Var, Abs), Usage */
	0x09, 0x21,       /*  Usage (Output Report Data), FIDO_USAGE_DATA_OUT */
	0x15, 0x00,       /*  Logical Minimum (0) */
	0x26, 0xFF, 0x00, /*  Logical Maximum (255) */
	0x75, 0x08,       /*  Report Size (8) */
	0x95, 0x40,       /*  Report Count (64), HID_OUTPUT_REPORT_BYTES */
	0x91, 0x02,       /*  Output (Data, Var, Abs), Usage */
	0xC0              /* End Collection */
};

struct u2fhid {
	struct device *dev;
	void *drvdata;
	struct hid_device *hid;
	u2f_msg_fn u2f_msg;
	u32 free_cid;
	struct {
		u32 cid;
		u16 bcnt;
		u8 cmd;
		u8 seq;
		struct delayed_work timeout;
	} transaction; /* current transaction */
	u8 buffer[MAX_BCNT];
	int bufcnt;
	u32 locked_cid;
	struct delayed_work lock_timeout;
};

static int u2f_get_version(struct u2fhid *u2f)
{
	int rc;
	u8 apdu_buffer[8];

	memset(apdu_buffer, 0, sizeof(apdu_buffer));
	/*
	 * build the command U2F_VERSION:
	 * CLA INS P1  P2  Le
	 * 00  03  00  00  00
	 */
	apdu_buffer[1] = 0x03;

	rc = u2f->u2f_msg(u2f->drvdata,  sizeof(apdu_buffer), apdu_buffer, 5);
	if (rc < 0)
		return rc;

	apdu_buffer[sizeof(SUPPORTED_U2F_VERSION) - 1] = '\0';
	dev_dbg(u2f->dev, "U2F version: %s\n", apdu_buffer);

	if ((rc < sizeof(SUPPORTED_U2F_VERSION) - 1) ||
	    strncmp(apdu_buffer, SUPPORTED_U2F_VERSION, sizeof(apdu_buffer))) {
		dev_warn(u2f->dev, "Unsupported U2F version %s\n", apdu_buffer);
	}
	return apdu_buffer[5] - '0'; /* value of U2F_Vx */
}

static int u2fhid_parse(struct hid_device *hid)
{
	return hid_parse_report(hid, (__u8 *)u2f_report_desc,
				sizeof(u2f_report_desc));
}

static void u2fhid_clear_transaction(struct u2fhid *u2f)
{
	cancel_delayed_work(&u2f->transaction.timeout);
	u2f->transaction.cid = 0;
	u2f->transaction.cmd = 0;
	u2f->transaction.seq = 0;
	u2f->transaction.bcnt = 0;
	u2f->bufcnt = 0;
}

static void u2fhid_return_error(struct u2fhid *u2f, enum u2fhid_err errcode,
				u32 cid, int clear)
{
	struct u2fhid_frame frm;

	memset(&frm, 0, sizeof(frm));
	frm.cid = cid;
	frm.init.cmd = U2FHID_ERROR | TYPE_INIT;
	frm.init.bcnth = 0;
	frm.init.bcntl = 1;
	frm.init.data[0] = errcode;
	dev_dbg(u2f->dev, "ERROR/%x CID%x\n", errcode, cid);
	if (clear)
		u2fhid_clear_transaction(u2f);
	hid_input_report(u2f->hid, HID_INPUT_REPORT, (u8 *)&frm,
			 U2F_REPORT_SIZE, 1);
}

static void u2fhid_transaction_timeout(struct work_struct *work)
{
	struct u2fhid *u2f = container_of(work, struct u2fhid,
					  transaction.timeout.work);

	u2fhid_return_error(u2f, U2FHID_ERR_MSG_TIMEOUT,
			    u2f->transaction.cid, 1);
}

static void u2fhid_lock_timeout(struct work_struct *work)
{
	struct u2fhid *u2f = container_of(work, struct u2fhid,
					  lock_timeout.work);

	dev_warn(u2f->dev, "Cancelled lock CID%x\n", u2f->locked_cid);
	u2f->locked_cid = 0;
}

static void u2fhid_return_response(struct u2fhid *u2f, size_t size)
{
	struct u2fhid_frame frm;
	u8 seq = 0;
	u8 *ptr = u2f->buffer;
	size_t tlen;

	memset(&frm, 0, sizeof(frm));
	frm.cid = u2f->transaction.cid;
	frm.init.cmd = u2f->transaction.cmd | TYPE_INIT;
	frm.init.bcnth = size >> 8;
	frm.init.bcntl = size & 0xff;
	tlen = min(57UL, size);
	memcpy(frm.init.data, ptr, tlen);
	do {
		dev_dbg(u2f->dev, "TX RPT [%64phC]\n", &frm);
		hid_input_report(u2f->hid, HID_INPUT_REPORT, (u8 *)&frm,
				 U2F_REPORT_SIZE, 1);
		size -= tlen;
		ptr += tlen;
		frm.cont.seq = seq++;
		tlen = min(59UL, size);
		memcpy(frm.cont.data, ptr, tlen);
		if (tlen < 59UL)
			memset(frm.cont.data + tlen, 0, 59 - tlen);
	} while (size);
}

static int u2fhid_cmd_init(struct u2fhid *u2f, u32 cid, u16 bcnt, u8 *payload)
{
	struct u2fhid_frame frm;
	struct u2fhid_init_resp *resp = (void *)frm.init.data;

	if (bcnt != INIT_NONCE_SIZE)
		return U2FHID_ERR_INVALID_LEN;

	dev_dbg(u2f->dev, "INIT CID%u NONCE %*phC\n", cid, INIT_NONCE_SIZE,
		payload);
	/* INIT command is a special, use own buffer for transmission */
	memset(&frm, 0, sizeof(frm));
	frm.cid = cid;
	frm.init.cmd = U2FHID_INIT | TYPE_INIT;
	frm.init.bcnth = 0;
	frm.init.bcntl = sizeof(*resp);

	/* Keep the nonce in the first 8 bytes */
	if (cid == CID_BROADCAST) { /* Allocate CID */
		resp->cid = u2f->free_cid++;
		/* Roll-over if needed */
		if (u2f->free_cid == CID_BROADCAST)
			u2f->free_cid = 1;
	} else {
		resp->cid = cid;
	}
	memcpy(resp->nonce, payload, INIT_NONCE_SIZE);
	resp->versionInterface = U2FHID_IF_VERSION;
	resp->versionMajor = 0;
	resp->versionMinor = 0;
	resp->versionBuild = 0;
	resp->capFlags = CAPFLAG_LOCK | CAPFLAG_WINK/*TBD: not really*/;
	dev_dbg(u2f->dev, "TX RPT INIT [%64phC]\n", &frm);
	hid_input_report(u2f->hid, HID_INPUT_REPORT, (u8 *)&frm,
			 U2F_REPORT_SIZE, 1);
	return 0;
}

static int u2fhid_cmd_ping(struct u2fhid *u2f)
{
	dev_dbg(u2f->dev, "PING len %d\n", u2f->transaction.bcnt);

	/* poke U2F version to simulate latency */
	u2f_get_version(u2f);
	/* TODO this transmission should be dependent of the actual size */

	/* send back the same content */
	return u2f->transaction.bcnt;
}

static int u2fhid_cmd_lock(struct u2fhid *u2f)
{
	int duration = u2f->buffer[0];

	dev_dbg(u2f->dev, "LOCK %ds CID%x\n", duration, u2f->transaction.cid);

	if (duration > 10) {
		u2fhid_return_error(u2f, U2FHID_ERR_INVALID_PAR,
				    u2f->transaction.cid, 1);
		return -EINVAL;
	}

	if (!duration) {
		cancel_delayed_work_sync(&u2f->lock_timeout);
		u2f->locked_cid = 0;
	} else {
		u2f->locked_cid = u2f->transaction.cid;
		schedule_delayed_work(&u2f->lock_timeout, duration * HZ);
	}
	return 0;
}

static int u2fhid_cmd_wink(struct u2fhid *u2f)
{
	dev_info(u2f->dev, "WINK!\n");
	return 0;
}

static void u2fhid_execute_cmd(struct u2fhid *u2f)
{
	int rc;

	cancel_delayed_work_sync(&u2f->transaction.timeout);
	switch (u2f->transaction.cmd) {
	case U2FHID_MSG:
		rc = u2f->u2f_msg(u2f->drvdata, MAX_BCNT, u2f->buffer,
				  u2f->transaction.bcnt);
		break;
	case U2FHID_PING:
		rc = u2fhid_cmd_ping(u2f);
		break;
	case U2FHID_LOCK:
		rc = u2fhid_cmd_lock(u2f);
		break;
	case U2FHID_WINK:
		rc = u2fhid_cmd_wink(u2f);
		break;
	default:
		dev_dbg(u2f->dev, "Unknown command %02x\n",
			u2f->transaction.cmd);
		u2fhid_return_error(u2f, U2FHID_ERR_INVALID_CMD,
				    u2f->transaction.cid, 1);
		return;
	}

	if (rc >= 0)
		u2fhid_return_response(u2f, rc);

	/* we are done with this transaction */
	u2fhid_clear_transaction(u2f);
}

static int u2fhid_process_report(struct u2fhid *u2f, __u8 *buf, size_t count)
{
	int rc = U2FHID_ERR_NONE;
	u32 cid;
	u8 tcs; /* type and command or sequence number */
	u16 bcnt;
	u8 *payload;

	dev_dbg(u2f->dev, "RX RPT/%ld [%*phC]\n", count, (int)count, buf);
	if (count != U2F_REPORT_SIZE + 1) /* Invalid U2FHID report */
		return -EINVAL;

	/* skip the report ID */
	buf++;
	/* U2FHID frame parsing */
	cid = get_unaligned((u32 *)buf);
	tcs = buf[4];
	bcnt = ((uint16_t)buf[5] << 8) + buf[6];
	payload = (FRAME_TYPE(tcs) == TYPE_INIT) ? buf + 7 : buf + 5;

	/* Check frame validity */
	if (cid == 0) {
		dev_dbg(u2f->dev, "No frame should use channel 0\n");
		rc = U2FHID_ERR_INVALID_CID;
		goto out_err;
	}

	if (FRAME_TYPE(tcs) == TYPE_INIT && FRAME_CMD(tcs) == U2FHID_INIT) {
		if (cid == u2f->transaction.cid) {
			/* Abort an ongoing multi-packet transaction */
			dev_dbg(u2f->dev, "Transaction cancelled on CID%x\n",
				cid);
			u2fhid_clear_transaction(u2f);
		}
		/* special case: INIT should not interrupt other commands */
		rc = u2fhid_cmd_init(u2f, cid, bcnt, payload);
		goto out_err;
	}
	/* not an INIT command from here */

	if (FRAME_TYPE(tcs) == TYPE_INIT) { /* INIT frame type */
		if (cid == CID_BROADCAST)  {
			dev_dbg(u2f->dev, "INIT command not on broadcast CID %08x\n",
			cid);
			rc = U2FHID_ERR_INVALID_CID;
			goto out_err;
		}
		if (u2f->locked_cid && cid != u2f->locked_cid) {
			/* somebody else has the lock */
			dev_dbg(u2f->dev, "channel locked by CID%x\n",
				u2f->locked_cid);
			rc = U2FHID_ERR_CHANNEL_BUSY;
			goto out_err;
		}
		if (u2f->transaction.cid &&
		    (cid != u2f->transaction.cid)) {
			dev_dbg(u2f->dev, "channel used by CID%x\n",
				u2f->transaction.cid);
			rc = U2FHID_ERR_CHANNEL_BUSY;
			goto out_err;
		}
		if (u2f->transaction.cid) {
			dev_dbg(u2f->dev, "CONT frame expected\n");
			rc = U2FHID_ERR_INVALID_SEQ;
			goto out_err;
		}
		if (bcnt > MAX_BCNT) {
			dev_dbg(u2f->dev, "invalid len %u\n", bcnt);
			rc = U2FHID_ERR_INVALID_LEN;
			goto out_err;
		}

		schedule_delayed_work(&u2f->transaction.timeout,
				      U2FHID_TIMEOUT);
		/* record transaction parameters */
		u2f->transaction.cid = cid;
		u2f->transaction.bcnt = bcnt;
		u2f->transaction.cmd = FRAME_CMD(tcs);
		u2f->transaction.seq = 0;
		/* record the payload */
		memcpy(u2f->buffer, payload, 57);
		u2f->bufcnt = 57;
	} else { /* CONT Frame */
		if (u2f->transaction.cid == 0) {
			dev_dbg(u2f->dev, "invalid CONT\n");
			return count; /* just ignore */
		}
		if (u2f->transaction.seq != FRAME_SEQ(tcs)) {
			dev_dbg(u2f->dev, "invalid sequence %d != %d\n",
				FRAME_SEQ(tcs), u2f->transaction.seq);
			rc = U2FHID_ERR_INVALID_SEQ;
			goto out_err;
		}
		/* reload timeout */
		schedule_delayed_work(&u2f->transaction.timeout,
				      U2FHID_TIMEOUT);
		/* record the payload */
		memcpy(u2f->buffer + u2f->bufcnt, payload,
		       min(59, MAX_BCNT-u2f->bufcnt));
		u2f->transaction.seq++;
		u2f->bufcnt += 59;
	}
	/* Are we done with this transaction ? */
	if (u2f->bufcnt >= u2f->transaction.bcnt)
		u2fhid_execute_cmd(u2f);

out_err:
	if (rc)
		u2fhid_return_error(u2f, rc, cid, cid == u2f->transaction.cid);
	return U2F_REPORT_SIZE + 1; /* Transferred length */
}

static int u2fhid_output_report(struct hid_device *hid, __u8 *buf,
		size_t count)
{
	struct u2fhid *u2f = hid->driver_data;

	return u2fhid_process_report(u2f, buf, count);
}

static int u2fhid_raw_request(struct hid_device *hid, unsigned char reportnum,
			       __u8 *buf, size_t len, unsigned char rtype,
			       int reqtype)
{
	struct u2fhid *u2f = hid->driver_data;

	switch (reqtype) {
	case HID_REQ_SET_REPORT:
		if ((buf[0] != reportnum) || (rtype != HID_OUTPUT_REPORT))
			return -EINVAL;
		return u2fhid_process_report(u2f, buf, len);
	case HID_REQ_GET_REPORT:
	default:
		return -EIO;
	}

	return 0;
}

static int u2fhid_start(struct hid_device *hid)
{
	return 0;
}

static void u2fhid_stop(struct hid_device *hid)
{
}

static int u2fhid_open(struct hid_device *hid)
{
	struct u2fhid *u2f = hid->driver_data;

	dev_dbg(u2f->dev, "%s:\n", __func__);
	return 0;
}

static void u2fhid_close(struct hid_device *hid)
{
	struct u2fhid *u2f = hid->driver_data;

	dev_dbg(u2f->dev, "%s:\n", __func__);
	/* u2fhid_clear_transaction(u2f) from this client ? */
}

static struct hid_ll_driver u2fhid_ll_driver = {
	.parse = u2fhid_parse,
	.start = u2fhid_start,
	.stop = u2fhid_stop,
	.open = u2fhid_open,
	.close = u2fhid_close,
	.output_report = u2fhid_output_report,
	.raw_request = u2fhid_raw_request,
};

static int u2fhid_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct hid_device *hid;
	int ret;
	struct u2fhid *u2f;
	struct u2f_data *plat_data;

	dev_dbg(dev, "Adding U2FHID interface\n");

	plat_data = dev_get_platdata(dev);
	if (!plat_data)
		return -EINVAL;


	u2f = devm_kzalloc(dev, sizeof(struct u2fhid), GFP_KERNEL);
	if (!u2f)
		return -ENOMEM;
	u2f->dev = dev;
	u2f->drvdata = dev_get_drvdata(dev->parent);
	u2f->free_cid = 1;
	u2f->u2f_msg = plat_data->u2f_msg;
	INIT_DELAYED_WORK(&u2f->transaction.timeout,
			  u2fhid_transaction_timeout);
	INIT_DELAYED_WORK(&u2f->lock_timeout, u2fhid_lock_timeout);

	/* ask U2F version to check whether the feature really exists */
	if (u2f_get_version(u2f) < 0) {
		dev_info(dev, "Not working U2F backend, aborting.\n");
		return -ENODEV;
	}

	hid = hid_allocate_device();
	if (IS_ERR(hid)) {
		dev_warn(dev, "can't allocate HID device: %ld\n",
			 PTR_ERR(hid));
		return -ENOMEM;
	}

	u2f->hid = hid;
	hid->driver_data = u2f;
	hid->ll_driver = &u2fhid_ll_driver;
	hid->dev.parent = dev;
	hid->bus = BUS_VIRTUAL;
	hid->version = U2FHID_IF_VERSION;
	hid->vendor = le16_to_cpu(plat_data->vendor_id);
	hid->product = le16_to_cpu(plat_data->product_id);
	snprintf(hid->name, sizeof(hid->name), "U2F %04hX:%04hX",
		 hid->vendor, hid->product);
	strlcpy(hid->phys, dev_name(dev), sizeof(hid->phys));

	ret = hid_add_device(hid);
	if (ret) {
		dev_warn(dev, "can't add HID device: %d\n", ret);
		hid_destroy_device(hid);
	}
	dev_info(dev, "U2FHID Added.\n");

	return 0;
}

static struct platform_driver u2fhid_driver = {
	.driver = {
		.name = "u2f-hid",
	},
	.probe = u2fhid_probe,
};
module_platform_driver(u2fhid_driver);
