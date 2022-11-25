// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/types.h>
#include <linux/string.h>
#include <linux/slab.h>
#include "tlcDpHdcp.h"

#define LOG_TAG "DP_HDCP_CA"

#define AN_LEN 8
#define AKSV_LEN 5
#define DEFAULT_WRITE_VAL_LEN 1
#define DEFAULT_WRITE_VAL 0

//key id used in keyinstall
#define HDCP_1X_TX_ID 2
#define HDCP_2X_TX_ID 3
#define TZCMD_DRMKEY_LOAD_HDCPKEY 12

/*
 * TA_FTPM_UUID: 99975014-3c7c-54ea-8487-a80d215ea92c
 *
 * Randomly generated, and must correspond to the GUID on the TA side.
 * Defined here in the reference implementation:
 * https://github.com/microsoft/ms-tpm-20-ref/blob/master/Samples/ARM32-FirmwareTPM/optee_ta/fTPM/include/fTPM.h#L42
 */
static const uuid_t dp_ta_uuid =
	UUID_INIT(0x99975014, 0x3c7c, 0x54ea,
		  0x84, 0x87, 0xa8, 0x0d, 0x21, 0x5e, 0xa9, 0x2c);

static bool g_init;
static struct dp_tee_private *g_dp_tee_priv;

/**
 * dp_tee_op_send() - send dp commands through the TEE shared memory.
 * @chip:	the tpm_chip description as specified in driver/char/tpm/tpm.h
 * @buf:	the buffer to send.
 * @len:	the number of bytes to send.
 *
 * Return:
 *	In case of success, returns 0.
 *	On failure, -errno
 */
static int dp_tee_op_send(struct dp_tee_private *dp_tee_priv, u8 *buf, size_t len, uint32_t cmd_id)
{
	int rc;
	u8 *temp_buf;
	struct tee_ioctl_invoke_arg transceive_args;
	struct tee_param command_params[4];
	struct tee_shm *shm = dp_tee_priv->shm;

	if (len > MAX_COMMAND_SIZE) {
		TLCERR("%s: len=%zd exceeds MAX_COMMAND_SIZE supported by dp TA\n",
			__func__, len);
		return -EIO;
	}

	memset(&transceive_args, 0, sizeof(transceive_args));
	memset(command_params, 0, sizeof(command_params));
	dp_tee_priv->resp_len = 0;

	/* Invoke FTPM_OPTEE_TA_SUBMIT_COMMAND function of dp TA */
	transceive_args = (struct tee_ioctl_invoke_arg) {
		.func = cmd_id,
		.session = dp_tee_priv->session,
		.num_params = 4,
	};

	/* Fill FTPM_OPTEE_TA_SUBMIT_COMMAND parameters */
	command_params[0] = (struct tee_param) {
		.attr = TEE_IOCTL_PARAM_ATTR_TYPE_MEMREF_INPUT,
		.u.memref = {
			.shm = shm,
			.size = len,
			.shm_offs = 0,
		},
	};

	temp_buf = tee_shm_get_va(shm, 0);
	if (IS_ERR(temp_buf)) {
		TLCERR("%s: tee_shm_get_va failed for transmit\n",
			__func__);
		return PTR_ERR(temp_buf);
	}
	memset(temp_buf, 0, (MAX_COMMAND_SIZE + MAX_RESPONSE_SIZE));
	memcpy(temp_buf, buf, len);

	command_params[1] = (struct tee_param) {
		.attr = TEE_IOCTL_PARAM_ATTR_TYPE_MEMREF_INOUT,
		.u.memref = {
			.shm = shm,
			.size = MAX_RESPONSE_SIZE,
			.shm_offs = MAX_COMMAND_SIZE,
		},
	};

	rc = tee_client_invoke_func(dp_tee_priv->ctx, &transceive_args,
				    command_params);
	if ((rc < 0) || (transceive_args.ret != 0)) {
		TLCERR("%s: SUBMIT_COMMAND invoke error: 0x%x\n",
			__func__, transceive_args.ret);
		return (rc < 0) ? rc : transceive_args.ret;
	}

	temp_buf = tee_shm_get_va(shm, command_params[1].u.memref.shm_offs);
	if (IS_ERR(temp_buf)) {
		TLCERR("%s: tee_shm_get_va failed for receive\n",
			__func__);
		return PTR_ERR(temp_buf);
	}

	/* sanity checks look good, cache the response */
	memcpy(dp_tee_priv->resp_buf, temp_buf, TCI_LENGTH);
	dp_tee_priv->resp_len = TCI_LENGTH;

	return 0;
}

/*
 * Check whether this driver supports the dp TA in the TEE instance
 * represented by the params (ver/data) to this function.
 */
static int dp_tee_match(struct tee_ioctl_version_data *ver, const void *data)
{
	/*
	 * Currently this driver only support GP Complaint OPTEE based dp TA
	 */
	if ((ver->impl_id == TEE_IMPL_ID_OPTEE) &&
		(ver->gen_caps & TEE_GEN_CAP_GP))
		return 1;
	else
		return 0;
}

int tee_addDevice(uint32_t version)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = NULL;
	struct tee_ioctl_open_session_arg sess_arg;
	struct tci_t *tci;
	bool needLoadKey = true;

	if (g_init)
		tee_removeDevice();

	dp_tee_priv = kzalloc(sizeof(*dp_tee_priv), GFP_KERNEL);
	if (!dp_tee_priv) {
		kfree(dp_tee_priv);
		TLCERR("%s: tee_alloc_memory failed\n", __func__);
		return -ENOMEM;
	}
	g_dp_tee_priv = dp_tee_priv;

	/* Open context with TEE driver */
	dp_tee_priv->ctx = tee_client_open_context(NULL, dp_tee_match, NULL,
						NULL);
	if (IS_ERR(dp_tee_priv->ctx)) {
		if (PTR_ERR(dp_tee_priv->ctx) == -ENOENT) {
			kfree(dp_tee_priv);
			return -EPROBE_DEFER;
		}
		kfree(dp_tee_priv);
		TLCERR("%s: tee_client_open_context failed\n", __func__);
		return PTR_ERR(dp_tee_priv->ctx);
	}

	/* Open a session with dp TA */
	memset(&sess_arg, 0, sizeof(sess_arg));
	export_uuid(sess_arg.uuid, &dp_ta_uuid);
	sess_arg.clnt_login = TEE_IOCTL_LOGIN_PUBLIC;
	sess_arg.num_params = 0;

	rc = tee_client_open_session(dp_tee_priv->ctx, &sess_arg, NULL);
	if ((rc < 0) || (sess_arg.ret != 0)) {
		kfree(dp_tee_priv);
		TLCERR("%s: tee_client_open_session failed, err=%x\n",
			__func__, sess_arg.ret);
		rc = -EINVAL;
		goto out_tee_session;
	}
	dp_tee_priv->session = sess_arg.session;

	/* Allocate dynamic shared memory with dp TA */
	dp_tee_priv->shm = tee_shm_alloc_kernel_buf(dp_tee_priv->ctx,
					 	MAX_COMMAND_SIZE +
					 	MAX_RESPONSE_SIZE);
	if (IS_ERR(dp_tee_priv->shm)) {
		kfree(dp_tee_priv);
		TLCERR("%s: tee_shm_alloc_kernel_buf failed\n", __func__);
		rc = -ENOMEM;
		goto out_shm_alloc;
	}
	TLCINFO("Register 8k share memory successfully, (%p)",
		dp_tee_priv->shm->kaddr);

	// Copy parameter for add new device
	tci = (struct tci_t *)dp_tee_priv->shm->kaddr;
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_DEVICE_ADDED;
	tci->message.cmdHDCP.cmdBody.cmdHDCPInitForVerion.version = version;
	tci->message.cmdHDCP.cmdBody.cmdHDCPInitForVerion.needLoadKey =
		needLoadKey;
	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH, CMD_DEVICE_ADDED);
	if (rc != 0) {
		TLCERR("%s tee_op_send failed, error=%x\n", rc);
		tee_removeDevice();
		return rc;
	}

	g_init = true;

	return rc;

out_shm_alloc:
	tee_client_close_session(dp_tee_priv->ctx, dp_tee_priv->session);
out_tee_session:
	tee_client_close_context(dp_tee_priv->ctx);
	
	return rc;
}

void tee_removeDevice(void)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;

	if (!g_init)
		return;

	g_init = false;
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_DEVICE_REMOVE;
	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH, CMD_DEVICE_REMOVE);
	if (rc != 0)
		TLCERR("%s tee_op_send failed, error=%x\n", rc);

	/* Free the shared memory pool */
	tee_shm_free(dp_tee_priv->shm);

	/* close the existing session with fTPM TA*/
	tee_client_close_session(dp_tee_priv->ctx, dp_tee_priv->session);

	/* close the context with TEE driver */
	tee_client_close_context(dp_tee_priv->ctx);

	/* free the memory */
	kfree(dp_tee_priv);
}

int tee_clearParing(void)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_DEVICE_CLEAN;
	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH, CMD_DEVICE_CLEAN);
	if (rc != 0) {
		TLCERR("%s tee_op_send failed, error=%x\n", rc);
		return rc;
	}

	return rc;
}

int tee_hdcp1x_setTxAn(uint8_t *an_code)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;
	uint8_t *share_buffer = (uint8_t *)dp_tee_priv->shm->kaddr;
	uint8_t an_len = 8;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_WRITE_VAL;
	tci->message.cmdHDCP.cmdBody.cmdHDCPWriteVal.len = an_len;
	tci->message.cmdHDCP.cmdBody.cmdHDCPWriteVal.type = TYPE_HDCP_PARAM_AN;
	memcpy(share_buffer + TCI_LENGTH, an_code, an_len);
	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH + an_len, CMD_WRITE_VAL);
	if (rc != 0) {
		TLCERR("%s tee_op_send failed, error=%x\n", rc);
		return rc;
	}

	return rc;
}

int tee_hdcp_enableEncrypt(bool bEnable, uint8_t version)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;
	uint8_t *share_buffer = (uint8_t *)dp_tee_priv->shm->kaddr;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_ENABLE_ENCRYPT;
	if (bEnable)
		tci->message.cmdHDCP.cmdBody.cmdHDCPWriteVal.type
			= TYPE_HDCP_ENABLE_ENCRYPT;
	else
		tci->message.cmdHDCP.cmdBody.cmdHDCPWriteVal.type
			= TYPE_HDCP_DISABLE_ENCRYPT;

	//set HDCP version supportted by device
	tci->message.cmdHDCP.cmdBody.cmdHDCPWriteVal.len = 1;
	memset(share_buffer + TCI_LENGTH, version, 1);

	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH + 1, CMD_ENABLE_ENCRYPT);
	if (rc != 0) {
		TLCERR("%s tee_op_send failed, error=%x\n", rc);
		return rc;
	}

	return rc;
}

int tee_hdcp1x_softRst(void)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;
	uint8_t *share_buffer = (uint8_t *)dp_tee_priv->shm->kaddr;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_WRITE_VAL;
	tci->message.cmdHDCP.cmdBody.cmdHDCPWriteVal.type
		= TYPE_HDCP_PARAM_RST_1;
	//No need input. Set default value 0 for check
	tci->message.cmdHDCP.cmdBody.cmdHDCPWriteVal.len =
		DEFAULT_WRITE_VAL_LEN;
	memset(share_buffer + TCI_LENGTH, DEFAULT_WRITE_VAL,
		DEFAULT_WRITE_VAL_LEN);

	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH + DEFAULT_WRITE_VAL_LEN, CMD_WRITE_VAL);
	if (rc != 0) {
		TLCERR("%s tee_op_send failed, error=%x\n", rc);
		return rc;
	}

	return rc;
}

int tee_hdcp2_softRst(void)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;
	uint8_t *share_buffer = (uint8_t *)dp_tee_priv->shm->kaddr;

	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_WRITE_VAL;
	tci->message.cmdHDCP.cmdBody.cmdHDCPWriteVal.type
		= TYPE_HDCP_PARAM_RST_2;
	//No need input. Set default value 0 for check
	tci->message.cmdHDCP.cmdBody.cmdHDCPWriteVal.len =
		DEFAULT_WRITE_VAL_LEN;
	memset(share_buffer + TCI_LENGTH, DEFAULT_WRITE_VAL,
		DEFAULT_WRITE_VAL_LEN);

	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH + DEFAULT_WRITE_VAL_LEN, CMD_WRITE_VAL);
	if (rc != 0) {
		TLCERR("%s tee_op_send failed, error=%x\n", rc);
		return rc;
	}

	return rc;
}

/** V1.X **/
int tee_getAksv(uint8_t *Aksv)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_GET_AKSV;

	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH, CMD_GET_AKSV);
	if (rc != 0) {
		TLCERR("%s tee_op_send failed, error=%x\n", rc);
		return rc;
	}

	tci = (struct tci_t *)dp_tee_priv->resp_buf;
	memcpy(Aksv, tci->message.cmdHDCP.cmdBody.cmdHDCPGetAksv.aksv,
		AKSV_LEN);

	return rc;
}
int tee_calculateLm(uint8_t *Bksv)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_CALCULATE_LM;
	memcpy(tci->message.cmdHDCP.cmdBody.cmdHDCPCalculateLm.bksv, Bksv,
		BKSV_LEN);

	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH, CMD_CALCULATE_LM);
	if (rc != 0) {
		TLCERR("%s tee_op_send failed, error=%x\n", rc);
		return rc;
	}

	return rc;
}

int tee_compareR0(uint8_t *r0, uint32_t len)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;
	uint8_t *share_buffer = (uint8_t *)dp_tee_priv->shm->kaddr;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_COMPARE_R0;
	tci->message.cmdHDCP.cmdBody.cmdHDCPCompare.rx_val_len = len;
	memcpy(share_buffer + TCI_LENGTH, r0, len);

	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH + len, CMD_COMPARE_R0);
	if (rc != 0) {
		TLCERR("%s tee_op_send failed, error=%x\n", rc);
		return rc;
	}

	return rc;
}

int tee_hdcp1x_ComputeCompareV(uint8_t *cryptoParam, uint32_t paramLen,
	uint8_t *rxV)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;
	uint8_t *share_buffer = (uint8_t *)dp_tee_priv->shm->kaddr;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_COMPARE_V1;
	tci->message.cmdHDCP.cmdBody.cmdHDCPCompare.rx_val_len = 20;
	tci->message.cmdHDCP.cmdBody.cmdHDCPCompare.param_len = paramLen;
	memcpy(share_buffer + TCI_LENGTH, rxV, 20);
	memcpy(share_buffer + TCI_LENGTH + 20, cryptoParam, paramLen);

	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH + paramLen + 20, CMD_COMPARE_V1);
	if (rc != 0) {
		TLCERR("%s tee_op_send failed, error=%x\n", rc);
		return rc;
	}

	return rc;
}

/**** V2.X****/
int tee_akeCertificate(uint8_t *certificate, bool *bStored, uint8_t *out_m,
	uint8_t *out_ekm)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_AKE_CERTIFICATE;
	memcpy(tci->message.cmdHDCP.cmdBody.cmdHDCPAKECertificate.certification,
		certificate, CERT_LEN);

	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH, CMD_AKE_CERTIFICATE);
	if (rc != 0) {
		TLCERR("%s tee_op_send failed, error=%x\n", rc);
		return rc;
	}

	TLCINFO("verify signature: result %d", rc);
	tci = (struct tci_t *)dp_tee_priv->resp_buf;
	*bStored = tci->message.cmdHDCP.cmdBody.cmdHDCPAKECertificate.bStored;
	memcpy(out_m, tci->message.cmdHDCP.cmdBody.cmdHDCPAKECertificate.m,
		M_LEN);
	memcpy(out_ekm, tci->message.cmdHDCP.cmdBody.cmdHDCPAKECertificate.ekm,
		EKM_LEN);

	return rc;
}

int tee_encRsaesOaep(uint8_t *ekm)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_ENC_KM;

	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH, CMD_ENC_KM);
	if (rc != 0) {
		TLCERR("%s tee_op_send failed, error=%x\n", rc);
		return rc;
	}

	tci = (struct tci_t *)dp_tee_priv->resp_buf;
	memcpy(ekm, tci->message.cmdHDCP.cmdBody.cmdHDCPEncKm.encKm,
		ENC_KM_LEN);

	return rc;
}

int tee_akeHPrime(uint8_t *rtx, uint8_t *rrx, uint8_t *rxCaps, uint8_t *txCaps,
	 uint8_t *rxH, uint32_t rxH_len)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;
	uint8_t *share_buffer = (uint8_t *)dp_tee_priv->shm->kaddr;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_AKE_H_PRIME;
	tci->message.cmdHDCP.cmdBody.cmdHDCPAKEHPrime.rxH_len = rxH_len;

	memcpy(tci->message.cmdHDCP.cmdBody.cmdHDCPAKEHPrime.rtx, rtx, RXX_LEN);
	memcpy(tci->message.cmdHDCP.cmdBody.cmdHDCPAKEHPrime.rrx, rrx, RXX_LEN);
	memcpy(tci->message.cmdHDCP.cmdBody.cmdHDCPAKEHPrime.rxCaps, rxCaps,
		CAPS_LEN);
	memcpy(tci->message.cmdHDCP.cmdBody.cmdHDCPAKEHPrime.txCaps, txCaps,
		CAPS_LEN);
	memcpy(share_buffer + TCI_LENGTH, rxH, rxH_len);

	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH + rxH_len, CMD_AKE_H_PRIME);
	if (rc != 0) {
		TLCERR("%s tee_op_send failed, error=%x\n", rc);
		return rc;
	}

	tci = (struct tci_t *)dp_tee_priv->resp_buf;
	return tci->message.cmdHDCP.responseHeader.returnCode;
}

int tee_akeParing(uint8_t *rx_ekm)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_AKE_PARING;
	memcpy(tci->message.cmdHDCP.cmdBody.cmdHDCPAKEParing.ekm, rx_ekm,
		EKM_LEN);

	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH, CMD_AKE_PARING);
	if (rc != 0)
		TLCERR("%s tee_op_send failed, error=%x\n", rc);

	return rc;
}

int tee_lcLPrime(uint8_t *rn, uint8_t *rxL, uint32_t len)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;
	uint8_t *share_buffer = (uint8_t *)dp_tee_priv->shm->kaddr;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_LC_L_PRIME;
	memcpy(tci->message.cmdHDCP.cmdBody.cmdHDCPLcLPrime.rn, rn, RN_LEN);
	tci->message.cmdHDCP.cmdBody.cmdHDCPLcLPrime.rxL_len = len;
	memcpy(share_buffer + TCI_LENGTH, rxL, len);

	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH + len, CMD_LC_L_PRIME);
	if (rc != 0) {
		TLCERR("%s tee_op_send failed, error=%x\n", rc);
		return rc;
	}

	tci = (struct tci_t *)dp_tee_priv->resp_buf;
	return tci->message.cmdHDCP.responseHeader.returnCode;
}

int tee_skeEncKs(uint8_t *riv, uint8_t *eks)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;
	uint8_t *share_buffer = (uint8_t *)dp_tee_priv->shm->kaddr;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_SKE_CAL_EKS;
	memcpy(tci->message.cmdHDCP.cmdBody.cmdHDCPSKEEks.riv, riv, RIV_LEN);

	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH + 16, CMD_SKE_CAL_EKS);
	if (rc != 0)
		TLCERR("%s tee_op_send failed, error=%x\n", rc);

	share_buffer = (uint8_t *)dp_tee_priv->resp_buf;
	memcpy(eks, share_buffer + TCI_LENGTH, 16);

	return rc;
}

int tee_hdcp2_ComputeCompareV(uint8_t *cryptoParam, uint32_t paramLen,
	uint8_t *rxV, uint8_t *txV)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;
	uint8_t *share_buffer = (uint8_t *)dp_tee_priv->shm->kaddr;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_COMPARE_V2;
	tci->message.cmdHDCP.cmdBody.cmdHDCPCompare.rx_val_len = 16;
	tci->message.cmdHDCP.cmdBody.cmdHDCPCompare.param_len = paramLen;
	memcpy(share_buffer + TCI_LENGTH, rxV, 16);
	memcpy(share_buffer + TCI_LENGTH + 16, cryptoParam, paramLen);

	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH + paramLen + 16, CMD_COMPARE_V2);
	if (rc != 0) {
		TLCERR("%s tee_op_send failed, error=%x\n", rc);
		return rc;
	}

	share_buffer = (uint8_t *)dp_tee_priv->resp_buf;
	memcpy(txV, share_buffer + TCI_LENGTH, 16);

	return rc;
}

int tee_hdcp2_ComputeCompareM(uint8_t *cryptoParam, uint32_t paramLen,
	uint8_t *rxM)
{
	int rc;
	struct dp_tee_private *dp_tee_priv = g_dp_tee_priv;
	struct tci_t *tci = (struct tci_t *)dp_tee_priv->shm->kaddr;
	uint8_t *share_buffer = (uint8_t *)dp_tee_priv->shm->kaddr;

	// Copy parameters
	memset(tci, 0, TCI_LENGTH);
	tci->message.cmdHDCP.commandHeader.commandId = CMD_COMPARE_M;
	tci->message.cmdHDCP.cmdBody.cmdHDCPCompare.rx_val_len = 32;
	tci->message.cmdHDCP.cmdBody.cmdHDCPCompare.param_len = paramLen;
	memcpy(share_buffer + TCI_LENGTH, rxM, 32);
	memcpy(share_buffer + TCI_LENGTH + 32, cryptoParam, paramLen);

	rc = dp_tee_op_send(dp_tee_priv, (u8 *)tci, TCI_LENGTH + paramLen + 32, CMD_COMPARE_M);
	if (rc != 0)
		TLCERR("%s tee_op_send failed, error=%x\n", rc);

	return rc;
}

