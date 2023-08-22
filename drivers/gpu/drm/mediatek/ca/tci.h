/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __TCI_H__
#define __TCI_H__
typedef u32 tci_command_id_t;
typedef u32 tci_response_id_t;
typedef u32 tci_return_code_t;
typedef u32 tee_va_type;

#define RET_COMPARE_PASS 0
#define RET_COMPARE_FAIL 1
#define RET_NEW_DEVICE 2
#define RET_STORED_DEVICE 3

#define AN_LEN 8
#define AKSV_LEN 5
#define BKSV_LEN 5
#define CERT_LEN 522
#define EKM_LEN 16
#define M_LEN 16
#define ENC_KM_LEN 128
#define RXX_LEN 8
#define CAPS_LEN 3
#define RN_LEN 8
#define RIV_LEN 8

#define TYPE_HDCP_PARAM_AN 10
#define TYPE_HDCP_PARAM_RST_1 11
#define TYPE_HDCP_PARAM_RST_2 12
#define TYPE_HDCP_ENABLE_ENCRYPT 13
#define TYPE_HDCP_DISABLE_ENCRYPT 14

//for test
#define TYPE_HDCP13_KEY 20
#define TYPE_HDCP22_KEY 21
struct cryptokeys_t {
	u8 type;
	u32 len;
	tee_va_type key;
};

/**
 * TCI command header.
 */
struct tci_command_header_t {
	tci_command_id_t command_id;
};

/**
 * TCI response header.
 */
struct tci_response_header_t {
	tci_response_id_t response_id;
	tci_return_code_t return_code;
};

struct cmd_HDCP_init_for_verion_t {
	u32 version;
	bool need_load_key;
};

struct cmd_HDCP_write_val_t {
	u8 type;
	u8 len;
	tee_va_type val;
};

struct cmd_HDCP_calculate_lm_t {
	u8 bksv[BKSV_LEN];
};

struct cmd_HDCP_get_aksv_t {
	u8 aksv[AKSV_LEN];
};

struct cmd_HDCP_sha1_t {
	u32 message_len;
	tee_va_type message_addr;
};

struct cmd_HDCP_AKE_certificate_t {
	u8 certification[CERT_LEN];
	bool stored;
	u8 m[M_LEN];
	u8 ekm[EKM_LEN];
};

struct cmd_HDCP_AKE_paring_t {
	u8 ekm[EKM_LEN];
};

struct cmd_HDCP_enc_km_t {
	u8 enc_km[ENC_KM_LEN];
};

struct cmd_HDCP_AKE_H_prime_t {
	u8 rtx[RXX_LEN];
	u8 rrx[RXX_LEN];
	u8 rx_caps[CAPS_LEN];
	u8 tx_caps[CAPS_LEN];
	u32 rx_H_len;
	tee_va_type rxH;
};

struct cmd_HDCP_LC_L_prime_t {
	u8 rn[RN_LEN];
	u32 rx_L_len;
	tee_va_type rxL;
};

struct cmd_HDCP_SKE_eks_t {
	u8 riv[RIV_LEN];
	u32 eks_len;
	tee_va_type eks;
};

struct cmd_HDCP_compare_t {
	u32 rx_val_len;
	tee_va_type rx_val;
	u32 param_len;
	tee_va_type param;
	u32 out_len;
	tee_va_type out;
};

union tci_cmd_body_t {
	/* init with special HDCP version */
	struct cmd_HDCP_init_for_verion_t cmd_HDCP_init_for_verion;
	/* write uint32 data to hw */
	struct cmd_HDCP_write_val_t cmd_HDCP_write_val;
	/* get aksv */
	struct cmd_HDCP_get_aksv_t cmd_HDCP_get_aksv;
	/* calculate r0 */
	struct cmd_HDCP_calculate_lm_t cmd_HDCP_calculate_lm;
	/* generate signature for certificate*/
	struct cmd_HDCP_AKE_certificate_t cmd_HDCP_AKE_certificate;
	/* to store ekm*/
	struct cmd_HDCP_AKE_paring_t cmd_HDCP_AKE_paring;
	/* encrypt km for V2.2 */
	struct cmd_HDCP_enc_km_t cmd_HDCP_enc_km;
	/* compute H prime */
	struct cmd_HDCP_AKE_H_prime_t cmd_HDCP_AKE_H_prime;
	/* compute L prime */
	struct cmd_HDCP_LC_L_prime_t cmd_HDCP_LC_L_prime;
	/* compute eks */
	struct cmd_HDCP_SKE_eks_t cmd_HDCP_SKE_eks;
	/* compare */
	struct cmd_HDCP_compare_t cmd_HDCP_compare;
	/* for test only */
	struct cryptokeys_t cryptokeys;
} __packed;

struct cmd_HDCP_t {
	/* request tci header */
	struct tci_command_header_t command_header;
	/* response tci header */
	struct tci_response_header_t response_header;
	u32 dr_handle;
	union tci_cmd_body_t cmd_body;
};

/**
 * TCI message data.
 * It's union structure
 */
union tci_message_t {
	/* request tci include header and other parameters */
	struct cmd_HDCP_t cmd_HDCP;
};

/**
 * Overall TCI structure.
 */
struct tci_t {
	union tci_message_t message; /**< TCI message */
};

static const u64 TCI_LENGTH = sizeof(struct tci_t);

#endif //__TCI_H__
