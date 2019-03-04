/*
 * Copyright (C) 2004 IBM Corporation
 * Authors:
 * Leendert van Doorn <leendert@watson.ibm.com>
 * Dave Safford <safford@watson.ibm.com>
 * Reiner Sailer <sailer@watson.ibm.com>
 * Kylene Hall <kjhall@us.ibm.com>
 *
 * Copyright (C) 2013 Obsidian Research Corp
 * Jason Gunthorpe <jgunthorpe@obsidianresearch.com>
 *
 * sysfs filesystem inspection interface to the TPM
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation, version 2 of the
 * License.
 *
 */
#include <linux/device.h>
#include "tpm.h"

struct tpm_readpubek_out {
	u8 algorithm[4];
	u8 encscheme[2];
	u8 sigscheme[2];
	__be32 paramsize;
	u8 parameters[12];
	__be32 keysize;
	u8 modulus[256];
	u8 checksum[20];
} __packed;

#define READ_PUBEK_RESULT_MIN_BODY_SIZE (28 + 256)
#define TPM_ORD_READPUBEK 124

static ssize_t pubek_show(struct device *dev, struct device_attribute *attr,
			  char *buf)
{
	struct tpm_buf tpm_buf;
	struct tpm_readpubek_out *out;
	ssize_t rc;
	int i;
	char *str = buf;
	struct tpm_chip *chip = to_tpm_chip(dev);
	char anti_replay[20];

	memset(&anti_replay, 0, sizeof(anti_replay));

	rc = tpm_try_get_ops(chip);
	if (rc)
		return rc;

	rc = tpm_buf_init(&tpm_buf, TPM_TAG_RQU_COMMAND, TPM_ORD_READPUBEK);
	if (rc)
		goto put_ops;

	tpm_buf_append(&tpm_buf, anti_replay, sizeof(anti_replay));

	rc = tpm_transmit_cmd(chip, NULL, tpm_buf.data, PAGE_SIZE,
			      READ_PUBEK_RESULT_MIN_BODY_SIZE, 0,
			      "attempting to read the PUBEK");
	if (rc) {
		rc = 0;
		goto buf_destroy;
	}

	out = (struct tpm_readpubek_out *)&tpm_buf.data[10];
	str +=
	    sprintf(str,
		    "Algorithm: %02X %02X %02X %02X\n"
		    "Encscheme: %02X %02X\n"
		    "Sigscheme: %02X %02X\n"
		    "Parameters: %02X %02X %02X %02X "
		    "%02X %02X %02X %02X "
		    "%02X %02X %02X %02X\n"
		    "Modulus length: %d\n"
		    "Modulus:\n",
		    out->algorithm[0], out->algorithm[1], out->algorithm[2],
		    out->algorithm[3],
		    out->encscheme[0], out->encscheme[1],
		    out->sigscheme[0], out->sigscheme[1],
		    out->parameters[0], out->parameters[1],
		    out->parameters[2], out->parameters[3],
		    out->parameters[4], out->parameters[5],
		    out->parameters[6], out->parameters[7],
		    out->parameters[8], out->parameters[9],
		    out->parameters[10], out->parameters[11],
		    be32_to_cpu(out->keysize));

	for (i = 0; i < 256; i++) {
		str += sprintf(str, "%02X ", out->modulus[i]);
		if ((i + 1) % 16 == 0)
			str += sprintf(str, "\n");
	}

	rc = str - buf;
buf_destroy:
	tpm_buf_destroy(&tpm_buf);
put_ops:
	tpm_put_ops(chip);
	return rc;
}
static DEVICE_ATTR_RO(pubek);

/**
 * tpm2_pcr_read_range() - read PCR values in the range
 * @chip:	TPM chip to use.
 * PCR digests not parsed
 *
 * Return: Same as with tpm_transmit_cmd.
 */
static int tpm2_pcr_read_range(struct tpm_buf *buf,
				struct tpm_chip *chip, u16 cipher,
				u32 spcr_idx, u32 epcr_idx)
{
	int rc;
	u32 count, i;
	u8 pcr_select[TPM2_PCR_SELECT_MIN] = {0};

	if ((spcr_idx >= TPM2_PLATFORM_PCR) ||
		(epcr_idx >= TPM2_PLATFORM_PCR) ||
		(epcr_idx < spcr_idx))
		return -EINVAL;
	count = epcr_idx - spcr_idx + 1;

	/* TPM2 implementation limit PCR Read to 8 digest */
	if (count > 8)
		return -EINVAL;
	tpm_buf_reset(buf, TPM2_ST_NO_SESSIONS, TPM2_CC_PCR_READ);

	for (i = spcr_idx; i <= epcr_idx; i++)
		pcr_select[i >> 3] |= 1 << (i & 0x7);

	tpm_buf_append_u32(buf, 1);
	tpm_buf_append_u16(buf, cipher);
	tpm_buf_append_u8(buf, TPM2_PCR_SELECT_MIN);
	tpm_buf_append(buf, (const unsigned char *)pcr_select,
						sizeof(pcr_select));

	rc = tpm_transmit_cmd(chip, NULL, buf->data, PAGE_SIZE, 0, 0,
							"attempting to read range of pcr values");
	return rc;
}

struct tpm2_hash_name {
	const u16 crypto_id;
	const char *name;
};

static const struct tpm2_hash_name tpm2_hash_names[] = {
	{TPM2_ALG_SHA1, "SHA1"},
	{TPM2_ALG_SHA256, "SHA256"},
	{TPM2_ALG_SHA384, "SHA384"},
	{TPM2_ALG_SHA512, "SHA512"},
	{TPM2_ALG_SM3_256, "SM3-256"},
	{TPM2_ALG_KEYEDHASH, "KEYEDHASH"},
};

static const char *tpm_hash_name(u16 id)
{
	u32 i;

	for (i = 0; i < ARRAY_SIZE(tpm2_hash_names); i++)
		if (tpm2_hash_names[i].crypto_id == id)
			return tpm2_hash_names[i].name;
	return "Unknown";
}

struct tpms_pcr_selection {
	__be16 hash;
	u8 sizeofSelect;
	u8 pcr_select[TPM2_PCR_SELECT_MIN];
} __packed;

struct tpml_pcr_selection {
	__be32 count;
	struct tpms_pcr_selection pcrSelections[];
} __packed;

struct tpm2_get_cap_out {
	u8 more_data;
	__be32 subcap_id;
	struct tpml_pcr_selection pcr_selection;
} __packed;

struct tpm2_pcr_digest {
	__be16	digest_size;
	u8	digest[];
} __packed;

struct tpm2_pcr_read_out {
	__be32	update_cnt;
	__be32	pcr_selects_cnt;
	__be16	hash_alg;
	u8	pcr_select_size;
	u8	pcr_select[TPM2_PCR_SELECT_MIN];
	__be32	digests_cnt;
	struct tpm2_pcr_digest digest[];
} __packed;

static void tpm2_print_pcr_digests(struct tpm2_pcr_read_out *pcr, char **s)
{
	u32 i;
	u16 j, digest_size;
	struct tpm2_pcr_digest *digest;

	digest = &pcr->digest[0];
	for (i = 0; i < pcr->pcr_select_size*8; i++) {
		if (pcr->pcr_select[i >> 3] & (1 << (i & 0x7)))	{
			*s += sprintf(*s, "PCR-%02d: ", i);
			digest_size = be16_to_cpu(digest->digest_size);
			for (j = 0; j < digest_size; j++)
				*s += sprintf(*s, "%02X ", digest->digest[j]);
			*s += sprintf(*s, "\n");
			digest = (struct tpm2_pcr_digest *) ((u8 *)digest +
				sizeof(digest->digest_size) + digest_size);
		}
	}
}

/**
 * tpm2_pcr_read_print() - read and print PCR values from current bank
 * @chip:	TPM chip to use.
 * @s:	buffer to store the resulting hash.
 *
 * Return: Same as with tpm_transmit_cmd.
 */
static int tpm2_pcr_read_print(struct tpm_chip *chip, char **s)
{
	int rc;
	struct tpm_buf cap_buf, buf;
	struct tpm2_get_cap_out *cap_out;
	struct tpml_pcr_selection *tpml;
	struct tpms_pcr_selection *tpms;
	u32 i,  bank_count, sindex;
	u16 cipher;
	u8 k;

	/* enumerate available PCRs and banks */
	rc = tpm_buf_init(&cap_buf, TPM2_ST_NO_SESSIONS,
					 TPM2_CC_GET_CAPABILITY);
	if (rc)
		return rc;
	tpm_buf_append_u32(&cap_buf, TPM2_CAP_PCRS);
	tpm_buf_append_u32(&cap_buf, 0);
	tpm_buf_append_u32(&cap_buf, 1);

	rc = tpm_transmit_cmd(chip, NULL, cap_buf.data, PAGE_SIZE, 9, 0,
						"get tpm2 pcr allocation");
	if (rc)
		goto out;

	cap_out = (struct tpm2_get_cap_out *) &cap_buf.data[TPM_HEADER_SIZE];

	/* check for valid response type */
	if (be32_to_cpu(cap_out->subcap_id) != TPM2_CAP_PCRS) {
		dev_err(&chip->dev,
				"%s: incorrect capabilities response cap=%d\n",
				__func__, be32_to_cpu(cap_out->subcap_id));
			goto out;
	}
	tpml = &cap_out->pcr_selection;
	bank_count = be32_to_cpu(tpml->count);
	if (bank_count <= chip->pcr_bank) {
		dev_err(&chip->dev,
				"%s: incorrect PCR bank %d selected when %d available\n",
				__func__, chip->pcr_bank, bank_count);
				goto out;
	}
/*    *s += sprintf(*s, "PCR banks: %d\n", bank_count); */
	tpm_buf_init(&buf, TPM2_ST_NO_SESSIONS, TPM2_CC_PCR_READ);
	tpms = &tpml->pcrSelections[0];
	for (i = 0; i < chip->pcr_bank; i++) {
		tpms = (struct tpms_pcr_selection *)(((u8 *)tpms)
			+ sizeof(tpms->hash)
			+ sizeof(tpms->sizeofSelect)
			+ tpms->sizeofSelect);
	}
	cipher = be16_to_cpu(tpms->hash);
	*s += sprintf(*s, "PCR bank: %d - %s\n",
					chip->pcr_bank, tpm_hash_name(cipher));

	k = tpms->sizeofSelect;
	sindex = 0;
	while (k) {
		if (tpms->pcr_select[tpms->sizeofSelect - k]) {
			rc = tpm2_pcr_read_range(&buf, chip,
						cipher, sindex, sindex + 7);
			if (rc)
				goto outr;
			tpm2_print_pcr_digests((struct tpm2_pcr_read_out *)
						&buf.data[TPM_HEADER_SIZE], s);
		}
		sindex += 8;
		k--;
	}

outr:
	tpm_buf_destroy(&buf);
out:
	tpm_buf_destroy(&cap_buf);
	return rc;
}

static ssize_t pcrs_show(struct device *dev, struct device_attribute *attr,
			 char *buf)
{
	cap_t cap;
	u8 digest[TPM_DIGEST_SIZE];
	ssize_t rc;
	int i, j, num_pcrs;
	char *str = buf;
	struct tpm_chip *chip = to_tpm_chip(dev);

	rc = tpm_try_get_ops(chip);
	if (rc)
		return rc;

	if (chip->flags & TPM_CHIP_FLAG_TPM2) {
		rc = tpm2_pcr_read_print(chip, &str);
		if (rc)
			return rc;
		rc = str - buf;
	} else {
		/* TPM 1.2 version  */
		rc = tpm_getcap(chip, TPM_CAP_PROP_PCR, &cap,
			"attempting to determine the number of PCRS",
			sizeof(cap.num_pcrs));
	if (rc) {
		rc = 0;
		goto put_ops;
	}

	num_pcrs = be32_to_cpu(cap.num_pcrs);
	for (i = 0; i < num_pcrs; i++) {
		rc = tpm_pcr_read_dev(chip, i, digest);
		if (rc)
			break;
		str += sprintf(str, "PCR-%02d: ", i);
		for (j = 0; j < TPM_DIGEST_SIZE; j++)
			str += sprintf(str, "%02X ", digest[j]);
		str += sprintf(str, "\n");
	}
	rc = str - buf;
	}
put_ops:
	tpm_put_ops(chip);
	return rc;
}
static DEVICE_ATTR_RO(pcrs);

static ssize_t enabled_show(struct device *dev, struct device_attribute *attr,
		     char *buf)
{
	struct tpm_chip *chip = to_tpm_chip(dev);
	cap_t cap;
	ssize_t rc;

	rc = tpm_try_get_ops(chip);
	if (rc)
		return rc;

	rc = tpm_getcap(chip, TPM_CAP_FLAG_PERM, &cap,
			"attempting to determine the permanent enabled state",
			sizeof(cap.perm_flags));
	if (rc) {
		rc = 0;
		goto put_ops;
	}

	rc = sprintf(buf, "%d\n", !cap.perm_flags.disable);
put_ops:
	tpm_put_ops(chip);
	return rc;
}
static DEVICE_ATTR_RO(enabled);

static ssize_t active_show(struct device *dev, struct device_attribute *attr,
		    char *buf)
{
	struct tpm_chip *chip = to_tpm_chip(dev);
	cap_t cap;
	ssize_t rc;

	rc = tpm_try_get_ops(chip);
	if (rc)
		return rc;

	rc = tpm_getcap(chip, TPM_CAP_FLAG_PERM, &cap,
			"attempting to determine the permanent active state",
			sizeof(cap.perm_flags));
	if (rc) {
		rc = 0;
		goto put_ops;
	}

	rc = sprintf(buf, "%d\n", !cap.perm_flags.deactivated);
put_ops:
	tpm_put_ops(chip);
	return rc;
}
static DEVICE_ATTR_RO(active);

static ssize_t owned_show(struct device *dev, struct device_attribute *attr,
			  char *buf)
{
	struct tpm_chip *chip = to_tpm_chip(dev);
	cap_t cap;
	ssize_t rc;

	rc = tpm_try_get_ops(chip);
	if (rc)
		return rc;

	rc = tpm_getcap(chip, TPM_CAP_PROP_OWNER, &cap,
			"attempting to determine the owner state",
			sizeof(cap.owned));
	if (rc) {
		rc = 0;
		goto put_ops;
	}

	rc = sprintf(buf, "%d\n", cap.owned);
put_ops:
	tpm_put_ops(chip);
	return rc;
}
static DEVICE_ATTR_RO(owned);

static ssize_t temp_deactivated_show(struct device *dev,
				     struct device_attribute *attr, char *buf)
{
	struct tpm_chip *chip = to_tpm_chip(dev);
	cap_t cap;
	ssize_t rc;

	rc = tpm_try_get_ops(chip);
	if (rc)
		return rc;

	rc = tpm_getcap(chip, TPM_CAP_FLAG_VOL, &cap,
			"attempting to determine the temporary state",
			sizeof(cap.stclear_flags));
	if (rc) {
		rc = 0;
		goto put_ops;
	}

	rc = sprintf(buf, "%d\n", cap.stclear_flags.deactivated);
put_ops:
	tpm_put_ops(chip);
	return rc;
}
static DEVICE_ATTR_RO(temp_deactivated);

static ssize_t caps_show(struct device *dev, struct device_attribute *attr,
			 char *buf)
{
	struct tpm_chip *chip = to_tpm_chip(dev);
	cap_t cap;
	ssize_t rc;
	char *str = buf;

	rc = tpm_try_get_ops(chip);
	if (rc)
		return rc;

	rc = tpm_getcap(chip, TPM_CAP_PROP_MANUFACTURER, &cap,
			"attempting to determine the manufacturer",
			sizeof(cap.manufacturer_id));
	if (rc) {
		rc = 0;
		goto put_ops;
	}

	str += sprintf(str, "Manufacturer: 0x%x\n",
		       be32_to_cpu(cap.manufacturer_id));

	/* Try to get a TPM version 1.2 TPM_CAP_VERSION_INFO */
	rc = tpm_getcap(chip, TPM_CAP_VERSION_1_2, &cap,
			"attempting to determine the 1.2 version",
			sizeof(cap.tpm_version_1_2));
	if (!rc) {
		str += sprintf(str,
			       "TCG version: %d.%d\nFirmware version: %d.%d\n",
			       cap.tpm_version_1_2.Major,
			       cap.tpm_version_1_2.Minor,
			       cap.tpm_version_1_2.revMajor,
			       cap.tpm_version_1_2.revMinor);
	} else {
		/* Otherwise just use TPM_STRUCT_VER */
		rc = tpm_getcap(chip, TPM_CAP_VERSION_1_1, &cap,
				"attempting to determine the 1.1 version",
				sizeof(cap.tpm_version));
		if (rc) {
			rc = 0;
			goto put_ops;
		}
		str += sprintf(str,
			       "TCG version: %d.%d\nFirmware version: %d.%d\n",
			       cap.tpm_version.Major,
			       cap.tpm_version.Minor,
			       cap.tpm_version.revMajor,
			       cap.tpm_version.revMinor);
	}

	rc = str - buf;
put_ops:
	tpm_put_ops(chip);
	return rc;
}
static DEVICE_ATTR_RO(caps);

static ssize_t cancel_store(struct device *dev, struct device_attribute *attr,
			    const char *buf, size_t count)
{
	struct tpm_chip *chip = to_tpm_chip(dev);
	ssize_t rc;

	if (chip == NULL)
		return 0;

	rc = tpm_try_get_ops(chip);
	if (rc)
		return rc;

	chip->ops->cancel(chip);
	tpm_put_ops(chip);
	return count;
}
static DEVICE_ATTR_WO(cancel);

static ssize_t durations_show(struct device *dev, struct device_attribute *attr,
			      char *buf)
{
	struct tpm_chip *chip = to_tpm_chip(dev);

	if (chip->duration[TPM_LONG] == 0)
		return 0;

	return sprintf(buf, "%d %d %d [%s]\n",
		       jiffies_to_usecs(chip->duration[TPM_SHORT]),
		       jiffies_to_usecs(chip->duration[TPM_MEDIUM]),
		       jiffies_to_usecs(chip->duration[TPM_LONG]),
		       chip->duration_adjusted
		       ? "adjusted" : "original");
}
static DEVICE_ATTR_RO(durations);

static ssize_t timeouts_show(struct device *dev, struct device_attribute *attr,
			     char *buf)
{
	struct tpm_chip *chip = to_tpm_chip(dev);

	return sprintf(buf, "%d %d %d %d [%s]\n",
		       jiffies_to_usecs(chip->timeout_a),
		       jiffies_to_usecs(chip->timeout_b),
		       jiffies_to_usecs(chip->timeout_c),
		       jiffies_to_usecs(chip->timeout_d),
		       chip->timeout_adjusted
		       ? "adjusted" : "original");
}
static DEVICE_ATTR_RO(timeouts);



static ssize_t pcr_bank_store(struct device *dev, struct device_attribute *attr,
			    const char *buf, size_t count)
{
	struct tpm_chip *chip = to_tpm_chip(dev);
	int i;
	ssize_t rc;

	if (chip == NULL)
		return 0;

	rc = tpm_try_get_ops(chip);
	if (rc)
		return rc;
	kstrtoint(buf, 10, &i);
	if ((i < 0) || (i >= ARRAY_SIZE(chip->active_banks)) ||
		(chip->active_banks[i] == TPM2_ALG_ERROR)) {
		dev_err(&chip->dev,
				"%s: incorrect bank set=%d\n", __func__, i);
	} else
		chip->pcr_bank = i;

	tpm_put_ops(chip);
	return count;
}

static ssize_t pcr_bank_show(struct device *dev, struct device_attribute *attr,
			     char *buf)
{
	struct tpm_chip *chip = to_tpm_chip(dev);

	return sprintf(buf, "%d\n", chip->pcr_bank);
}
static DEVICE_ATTR_RW(pcr_bank);


static struct attribute *tpm1_dev_attrs[] = {
	&dev_attr_pubek.attr,
	&dev_attr_pcrs.attr,
	&dev_attr_enabled.attr,
	&dev_attr_active.attr,
	&dev_attr_owned.attr,
	&dev_attr_temp_deactivated.attr,
	&dev_attr_caps.attr,
	&dev_attr_cancel.attr,
	&dev_attr_durations.attr,
	&dev_attr_timeouts.attr,
	NULL,
};

static const struct attribute_group tpm1_dev_group = {
	.attrs = tpm1_dev_attrs,
};

struct tpm2_prop_flag_dev_attribute {
	struct device_attribute attr;
	u32 property_id;
	u32 flag_mask;
};

struct tpm2_prop_u32_dev_attribute {
	struct device_attribute attr;
	u32 property_id;
};

static ssize_t tpm2_prop_flag_show(struct device *dev,
				   struct device_attribute *attr,
				   char *buf)
{
	struct tpm2_prop_flag_dev_attribute *pa =
		container_of(attr, struct tpm2_prop_flag_dev_attribute, attr);
	struct tpm_chip *chip = to_tpm_chip(dev);
	u32 flags;
	ssize_t rc;

	rc = tpm_try_get_ops(chip);
	if (rc)
		return rc;

	rc = tpm2_get_tpm_pt(chip, pa->property_id, &flags, "reading property");
	if (rc) {
		rc = 0;
		goto error;
	}

	rc = sprintf(buf, "%d\n", !!(flags & pa->flag_mask));
error:
	tpm_put_ops(chip);
	return rc;
}

static ssize_t tpm2_prop_u32_show(struct device *dev,
				  struct device_attribute *attr,
				  char *buf)
{
	struct tpm2_prop_u32_dev_attribute *pa =
		container_of(attr, struct tpm2_prop_u32_dev_attribute, attr);
	struct tpm_chip *chip = to_tpm_chip(dev);
	u32 value;
	ssize_t rc;

	rc = tpm_try_get_ops(chip);
	if (rc)
		return rc;

	rc = tpm2_get_tpm_pt(chip, pa->property_id, &value, "reading property");
	if (rc) {
		rc = 0;
		goto error;
	}

	rc = sprintf(buf, "%u\n", value);
error:
	tpm_put_ops(chip);
	return rc;
}

#define TPM2_PROP_FLAG_ATTR(_name, _property_id, _flag_mask)           \
	struct tpm2_prop_flag_dev_attribute attr_tpm2_prop_##_name = { \
		__ATTR(_name, S_IRUGO, tpm2_prop_flag_show, NULL),     \
		_property_id, _flag_mask                               \
	}

#define TPM2_PROP_U32_ATTR(_name, _property_id)                        \
	struct tpm2_prop_u32_dev_attribute attr_tpm2_prop_##_name = {  \
		__ATTR(_name, S_IRUGO, tpm2_prop_u32_show, NULL),      \
		_property_id                                           \
	}

TPM2_PROP_FLAG_ATTR(owner_auth_set,
		    TPM2_PT_PERMANENT, TPM2_ATTR_OWNER_AUTH_SET);
TPM2_PROP_FLAG_ATTR(endorsement_auth_set,
		    TPM2_PT_PERMANENT, TPM2_ATTR_ENDORSEMENT_AUTH_SET);
TPM2_PROP_FLAG_ATTR(lockout_auth_set,
		    TPM2_PT_PERMANENT, TPM2_ATTR_LOCKOUT_AUTH_SET);
TPM2_PROP_FLAG_ATTR(disable_clear,
		    TPM2_PT_PERMANENT, TPM2_ATTR_DISABLE_CLEAR);
TPM2_PROP_FLAG_ATTR(in_lockout,
		    TPM2_PT_PERMANENT, TPM2_ATTR_IN_LOCKOUT);
TPM2_PROP_FLAG_ATTR(tpm_generated_eps,
		    TPM2_PT_PERMANENT, TPM2_ATTR_TPM_GENERATED_EPS);

TPM2_PROP_FLAG_ATTR(ph_enable,
		    TPM2_PT_STARTUP_CLEAR, TPM2_ATTR_PH_ENABLE);
TPM2_PROP_FLAG_ATTR(sh_enable,
		    TPM2_PT_STARTUP_CLEAR, TPM2_ATTR_SH_ENABLE);
TPM2_PROP_FLAG_ATTR(eh_enable,
		    TPM2_PT_STARTUP_CLEAR, TPM2_ATTR_EH_ENABLE);
TPM2_PROP_FLAG_ATTR(ph_enable_nv,
		    TPM2_PT_STARTUP_CLEAR, TPM2_ATTR_PH_ENABLE_NV);
TPM2_PROP_FLAG_ATTR(orderly,
		    TPM2_PT_STARTUP_CLEAR, TPM2_ATTR_ORDERLY);

/* Aliases for userland scripts in TPM2 case */
TPM2_PROP_FLAG_ATTR(enabled,
		    TPM2_PT_STARTUP_CLEAR, TPM2_ATTR_SH_ENABLE);
TPM2_PROP_FLAG_ATTR(owned,
		    TPM2_PT_PERMANENT, TPM2_ATTR_OWNER_AUTH_SET);

TPM2_PROP_U32_ATTR(lockout_counter, TPM2_PT_LOCKOUT_COUNTER);
TPM2_PROP_U32_ATTR(max_auth_fail, TPM2_PT_MAX_AUTH_FAIL);
TPM2_PROP_U32_ATTR(lockout_interval, TPM2_PT_LOCKOUT_INTERVAL);
TPM2_PROP_U32_ATTR(lockout_recovery, TPM2_PT_LOCKOUT_RECOVERY);

#define ATTR_FOR_TPM2_PROP(_name) (&attr_tpm2_prop_##_name.attr.attr)
static struct attribute *tpm2_dev_attrs[] = {
	ATTR_FOR_TPM2_PROP(owner_auth_set),
	ATTR_FOR_TPM2_PROP(endorsement_auth_set),
	&dev_attr_pcrs.attr,
	ATTR_FOR_TPM2_PROP(lockout_auth_set),
	ATTR_FOR_TPM2_PROP(disable_clear),
	ATTR_FOR_TPM2_PROP(in_lockout),
	ATTR_FOR_TPM2_PROP(tpm_generated_eps),
	ATTR_FOR_TPM2_PROP(ph_enable),
	ATTR_FOR_TPM2_PROP(sh_enable),
	ATTR_FOR_TPM2_PROP(eh_enable),
	ATTR_FOR_TPM2_PROP(ph_enable_nv),
	ATTR_FOR_TPM2_PROP(orderly),
	ATTR_FOR_TPM2_PROP(enabled),
	ATTR_FOR_TPM2_PROP(owned),
	ATTR_FOR_TPM2_PROP(lockout_counter),
	ATTR_FOR_TPM2_PROP(max_auth_fail),
	ATTR_FOR_TPM2_PROP(lockout_interval),
	ATTR_FOR_TPM2_PROP(lockout_recovery),
	&dev_attr_durations.attr,
	&dev_attr_timeouts.attr,
	&dev_attr_pcr_bank.attr,
	NULL,
};

static const struct attribute_group tpm2_dev_group = {
	.attrs = tpm2_dev_attrs,
};

void tpm_sysfs_add_device(struct tpm_chip *chip)
{
	WARN_ON(chip->groups_cnt != 0);
	chip->groups[chip->groups_cnt++] =
		(chip->flags & TPM_CHIP_FLAG_TPM2) ?
		&tpm2_dev_group : &tpm1_dev_group;
}
