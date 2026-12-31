// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2019 MediaTek Inc.
 */

#include <linux/iopoll.h>
#include "mtk_sd.h"

static int msdc_complete_mqr_crypto(struct mmc_host *host)
{
	struct msdc_host *ll_host = mmc_priv(host);

	if (!ll_host->base)
		return -ENODEV;

	/* only for non-cqe, cqe needs nothing */
	if ((readl(ll_host->base + MSDC_AES_SWST)
			& MSDC_AES_BYPASS) == 0)
		/* disable AES path by set bypass bit */
		MSDC_SET_BIT32(ll_host->base + MSDC_AES_SWST, MSDC_AES_BYPASS);

	return 0;
}

/* non-cqe only set IV here */
static int set_crypto(struct msdc_host *host,
		u64 data_unit_num, int ddir)
{
	u32 aes_mode_current = 0;
	u32 ctr[4] = {0};
	u32 start, status;
	int i, err;

	aes_mode_current = MSDC_AES_MODE_1 &
		readl(host->base + MSDC_AES_CFG_GP1);

	switch (aes_mode_current) {
	case MSDC_CRYPTO_ALG_AES_XTS:
	{
		ctr[0] = data_unit_num & 0xffffffff;
		if ((data_unit_num >> 32) & 0xffffffff)
			ctr[1] = (data_unit_num >> 32) & 0xffffffff;
		break;
	}
	default:
		return -EINVAL;
	}

	/* 1. set IV */
	writel(ctr[0], host->base + MSDC_AES_CTR0_GP1);
	writel(ctr[1], host->base + MSDC_AES_CTR1_GP1);
	writel(ctr[2], host->base + MSDC_AES_CTR2_GP1);
	writel(ctr[3], host->base + MSDC_AES_CTR3_GP1);

	/* 2. enable AES path */
	MSDC_CLR_BIT32(host->base + MSDC_AES_SWST, MSDC_AES_BYPASS);

	/* The SWCQ worker can sleep if the switch does not finish promptly. */
	start = ddir == WRITE ? MSDC_AES_SWITCH_START_ENC :
				MSDC_AES_SWITCH_START_DEC;
	MSDC_SET_BIT32(host->base + MSDC_AES_SWST, start);
	for (i = 0; i < 8; i++) {
		if (!(readl(host->base + MSDC_AES_SWST) & start))
			return 0;
		cpu_relax();
	}

	err = readl_poll_timeout(host->base + MSDC_AES_SWST, status,
				 !(status & start), 50, 3 * USEC_PER_SEC);
	if (err)
		pr_err_ratelimited("msdc%d: AES switch timed out\n", host->id);
	return err;
}

/* only non-cqe uses this to set key */
static int msdc_crypto_program_key(struct mmc_host *host,
			u32 *key, u32 *tkey, u32 config)
{
	struct msdc_host *ll_host = mmc_priv(host);
	int i;
	int iv[4] = {0};

	if (!ll_host || !ll_host->base)
		return -ENODEV;

	/* disable AES path firstly if need for safety */
	msdc_complete_mqr_crypto(host);

	if (unlikely(!key || !tkey))
		return -EINVAL;

	/* switch crypto engine to MSDC */

	/* write AES config */
	MSDC_WRITE32(ll_host->base + MSDC_AES_CFG_GP1, 0);
	MSDC_SET_BIT32(ll_host->base + MSDC_AES_CFG_GP1, config);

	/* Ignore reserved bits, but require the requested XTS geometry. */
	if ((readl(ll_host->base + MSDC_AES_CFG_GP1) ^ config) &
	    (EMMC52_AES_MODE_1 | EMMC52_AES_KEY_SIZE_1 |
	     EMMC52_AES_DATA_UINT_SIZE_1))
		return -EIO;

	/* IV */
	for (i = 0; i < 4; i++)
		writel(iv[i], ll_host->base + (MSDC_AES_IV0_GP1 + i * 4));

	/* KEY */
	for (i = 0; i < 8; i++)
		writel(key[i], ll_host->base + (MSDC_AES_KEY_GP1 + i * 4));
	/* TKEY */
	for (i = 0; i < 8; i++)
		writel(tkey[i], ll_host->base + (MSDC_AES_TKEY_GP1 + i * 4));

	return 0;
}

/* set crypto information */
static int msdc_prepare_mqr_crypto(struct mmc_host *host,
		u64 data_unit_num, int ddir, int tag, int slot)
{
	u32 data_unit_size;
	u32 aes_config;
	struct msdc_host *ll_host = mmc_priv(host);
	u32 aes_key[8] = {0}, aes_tkey[8] = {0};
	int err;

	if (slot < 0 || slot >= host->crypto_capabilities.config_count ||
	    !host->crypto_cfgs || !host->crypto_cap_array)
		return -EINVAL;
	if (!(host->crypto_cfgs[slot].config_enable &
	      MMC_CRYPTO_CONFIGURATION_ENABLE))
		return -ENOKEY;

	data_unit_size = host->crypto_cfgs[slot].data_unit_size * 512;
	if (data_unit_size != 512 && data_unit_size != 4096)
		return -EDOM;

	/* There is only one cap in sw-cqhci */
	aes_config = (data_unit_size) << 16 |
		host->crypto_cap_array[0].key_size << 8 |
		host->crypto_cap_array[0].algorithm_id << 0;

	memcpy(aes_key,
	&(host->crypto_cfgs[slot].crypto_key[0]),
	MMC_CRYPTO_KEY_MAX_SIZE/2);
	memcpy(aes_tkey,
	&(host->crypto_cfgs[slot].crypto_key[MMC_CRYPTO_KEY_MAX_SIZE/2]),
	MMC_CRYPTO_KEY_MAX_SIZE/2);
	/*
	 * The software slot is pinned by the bio. Retry a failed register
	 * readback once, before starting the AES switch or any data DMA.
	 * Never retry an in-flight switch or evict a referenced slot.
	 */
	err = msdc_crypto_program_key(host, aes_key, aes_tkey, aes_config);
	if (err == -EIO) {
		err = msdc_crypto_program_key(host, aes_key, aes_tkey, aes_config);
		if (err)
			pr_err_ratelimited("msdc%d: AES configuration readback failed\n",
					   ll_host->id);
	}
	memzero_explicit(aes_key, sizeof(aes_key));
	memzero_explicit(aes_tkey, sizeof(aes_tkey));
	if (err)
		return err;

	/* switch crypto engine to MSDC */
	return set_crypto(ll_host, data_unit_num, ddir);
}

static void msdc_init_crypto(struct mmc_host *host)
{
	if (host->caps2 & (MMC_CAP2_CQE | MMC_CAP2_CQE_DCMD)) {
		WARN_ON(1);
	} else {
		host->crypto_capabilities.config_count = 32;
		/* in non-CQHCI, support only one */
		host->crypto_capabilities.num_crypto_cap = 1;
	}
}

static int msdc_get_crypto_capabilities(struct mmc_host *host)
{
	u8 cap_idx;

	/* CQE shouldn't go here */
	WARN_ON(host->caps2 & (MMC_CAP2_CQE | MMC_CAP2_CQE_DCMD));

	/*
	 * non-cqe has only one algorithm
	 * algorithm_id : AES-XTS (04)
	 * sdus_mask: support 512 & 4096 (09)
	 * key_size: 256bits (02)
	 * reserved: 0x5A (meaningless)
	 * please noted that we used 0x5A to distinguish non-cqe and cqe
	 */
	cap_idx = 0;
	host->crypto_cap_array[cap_idx].reg_val =
		cpu_to_le32(0x5A020904);

	return 0;
}

static const struct mmc_crypto_variant_ops crypto_var_ops = {
	.host_init_crypto = msdc_init_crypto,
	.get_crypto_capabilities = msdc_get_crypto_capabilities,
	.prepare_mqr_crypto = msdc_prepare_mqr_crypto,
	.host_program_key = msdc_crypto_program_key,
	.complete_mqr_crypto = msdc_complete_mqr_crypto,
	/* set_crypto() writes CTR0 and CTR1 without a CQHCI descriptor. */
	.supports_64bit_dun = true,
};

void msdc_crypto_init_vops(struct mmc_host *host)
{
	host->crypto_vops = &crypto_var_ops;
}
