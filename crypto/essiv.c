// SPDX-License-Identifier: GPL-2.0
/*
 * Linux v5.10 crypto/essiv.c, skcipher path adapted for the 4.19 API.
 * Copyright (c) 2019 Linaro, Ltd. <ard.biesheuvel@linaro.org>
 * Copyright 2018 Google LLC
 *
 * Only the CBC-AES / SHA-256 combination requested by fscrypt and
 * blk-crypto is supported. No dm-crypt authenc or AEAD interface.
 */
#include <crypto/aes.h>
#include <crypto/hash.h>
#include <crypto/internal/skcipher.h>
#include <crypto/sha.h>
#include <linux/module.h>
#include <linux/slab.h>

struct essiv_tfm_ctx {
	struct crypto_skcipher *child;
	struct crypto_cipher *essiv_cipher;
	struct crypto_shash *hash;
	struct shash_desc *desc;
};

static int essiv_skcipher_setkey(struct crypto_skcipher *tfm,
				 const u8 *key, unsigned int keylen)
{
	struct essiv_tfm_ctx *ctx = crypto_skcipher_ctx(tfm);
	struct shash_desc *desc = ctx->desc;
	u8 salt[SHA256_DIGEST_SIZE];
	int err;

	crypto_skcipher_clear_flags(ctx->child, CRYPTO_TFM_REQ_MASK);
	crypto_skcipher_set_flags(ctx->child, crypto_skcipher_get_flags(tfm) &
				  CRYPTO_TFM_REQ_MASK);
	err = crypto_skcipher_setkey(ctx->child, key, keylen);
	if (err)
		return err;

	desc->tfm = ctx->hash;
	desc->flags = 0;
	err = crypto_shash_digest(desc, key, keylen, salt);
	shash_desc_zero(desc);
	if (!err)
		err = crypto_cipher_setkey(ctx->essiv_cipher, salt, sizeof(salt));
	memzero_explicit(salt, sizeof(salt));
	return err;
}

static void essiv_skcipher_done(struct crypto_async_request *areq, int err)
{
	struct skcipher_request *req = areq->data;

	skcipher_request_complete(req, err);
}

static int essiv_skcipher_crypt(struct skcipher_request *req, bool enc)
{
	struct crypto_skcipher *tfm = crypto_skcipher_reqtfm(req);
	const struct essiv_tfm_ctx *tctx = crypto_skcipher_ctx(tfm);
	struct skcipher_request *subreq = skcipher_request_ctx(req);

	crypto_cipher_encrypt_one(tctx->essiv_cipher, req->iv, req->iv);

	skcipher_request_set_tfm(subreq, tctx->child);
	skcipher_request_set_crypt(subreq, req->src, req->dst, req->cryptlen,
				   req->iv);
	skcipher_request_set_callback(subreq, skcipher_request_flags(req),
				      essiv_skcipher_done, req);

	return enc ? crypto_skcipher_encrypt(subreq) :
		     crypto_skcipher_decrypt(subreq);
}

static int essiv_skcipher_encrypt(struct skcipher_request *req)
{
	return essiv_skcipher_crypt(req, true);
}

static int essiv_skcipher_decrypt(struct skcipher_request *req)
{
	return essiv_skcipher_crypt(req, false);
}

static int essiv_init_tfm(struct crypto_skcipher *tfm)
{
	struct skcipher_instance *inst = skcipher_alg_instance(tfm);
	struct essiv_tfm_ctx *ctx = crypto_skcipher_ctx(tfm);
	int err;

	ctx->child = crypto_spawn_skcipher(skcipher_instance_ctx(inst));
	if (IS_ERR(ctx->child))
		return PTR_ERR(ctx->child);
	ctx->essiv_cipher = crypto_alloc_cipher("aes", 0, 0);
	if (IS_ERR(ctx->essiv_cipher)) {
		err = PTR_ERR(ctx->essiv_cipher);
		goto free_child;
	}
	ctx->hash = crypto_alloc_shash("sha256", 0, 0);
	if (IS_ERR(ctx->hash)) {
		err = PTR_ERR(ctx->hash);
		goto free_cipher;
	}
	if (crypto_shash_digestsize(ctx->hash) != SHA256_DIGEST_SIZE ||
	    crypto_cipher_blocksize(ctx->essiv_cipher) != AES_BLOCK_SIZE) {
		err = -EINVAL;
		goto free_hash;
	}
	/* Allocate once at setup. setkey is serialized by the caller. */
	ctx->desc = kmalloc(sizeof(*ctx->desc) + crypto_shash_descsize(ctx->hash),
			    GFP_KERNEL);
	if (!ctx->desc) {
		err = -ENOMEM;
		goto free_hash;
	}
	crypto_skcipher_set_reqsize(tfm, sizeof(struct skcipher_request) +
				    crypto_skcipher_reqsize(ctx->child));
	return 0;

free_hash:
	crypto_free_shash(ctx->hash);
free_cipher:
	crypto_free_cipher(ctx->essiv_cipher);
free_child:
	crypto_free_skcipher(ctx->child);
	return err;
}

static void essiv_exit_tfm(struct crypto_skcipher *tfm)
{
	struct essiv_tfm_ctx *ctx = crypto_skcipher_ctx(tfm);

	kzfree(ctx->desc);
	crypto_free_shash(ctx->hash);
	crypto_free_cipher(ctx->essiv_cipher);
	crypto_free_skcipher(ctx->child);
}

static void essiv_free(struct skcipher_instance *inst)
{
	crypto_drop_skcipher(skcipher_instance_ctx(inst));
	kfree(inst);
}

static int essiv_create(struct crypto_template *tmpl, struct rtattr **tb)
{
	struct crypto_skcipher_spawn *spawn;
	struct skcipher_instance *inst;
	struct crypto_attr_type *algt;
	struct skcipher_alg *alg;
	const char *cipher, *hash;
	int err;

	algt = crypto_get_attr_type(tb);
	if (IS_ERR(algt))
		return PTR_ERR(algt);
	if ((algt->type ^ CRYPTO_ALG_TYPE_SKCIPHER) & algt->mask)
		return -EINVAL;

	cipher = crypto_attr_alg_name(tb[1]);
	if (IS_ERR(cipher))
		return PTR_ERR(cipher);
	hash = crypto_attr_alg_name(tb[2]);
	if (IS_ERR(hash))
		return PTR_ERR(hash);
	if (strcmp(cipher, "cbc(aes)") || strcmp(hash, "sha256") || tb[3])
		return -EINVAL;

	inst = kzalloc(sizeof(*inst) + sizeof(*spawn), GFP_KERNEL);
	if (!inst)
		return -ENOMEM;
	spawn = skcipher_instance_ctx(inst);
	crypto_set_skcipher_spawn(spawn, skcipher_crypto_instance(inst));
	err = crypto_grab_skcipher(spawn, cipher, 0,
				   crypto_requires_sync(algt->type, algt->mask));
	if (err) {
		kfree(inst);
		return err;
	}
	alg = crypto_spawn_skcipher_alg(spawn);
	err = -EINVAL;
	if (alg->base.cra_blocksize != AES_BLOCK_SIZE ||
	    crypto_skcipher_alg_ivsize(alg) != AES_BLOCK_SIZE)
		goto drop;

	strscpy(inst->alg.base.cra_name, "essiv(cbc(aes),sha256)",
		CRYPTO_MAX_ALG_NAME);
	err = -ENAMETOOLONG;
	if (snprintf(inst->alg.base.cra_driver_name, CRYPTO_MAX_ALG_NAME,
		     "essiv(%s,sha256)", alg->base.cra_driver_name) >=
	    CRYPTO_MAX_ALG_NAME)
		goto drop;
	inst->alg.base.cra_flags = alg->base.cra_flags & CRYPTO_ALG_ASYNC;
	inst->alg.base.cra_priority = alg->base.cra_priority;
	inst->alg.base.cra_blocksize = AES_BLOCK_SIZE;
	inst->alg.base.cra_alignmask = alg->base.cra_alignmask;
	inst->alg.base.cra_ctxsize = sizeof(struct essiv_tfm_ctx);
	inst->alg.ivsize = AES_BLOCK_SIZE;
	inst->alg.chunksize = crypto_skcipher_alg_chunksize(alg);
	inst->alg.min_keysize = crypto_skcipher_alg_min_keysize(alg);
	inst->alg.max_keysize = crypto_skcipher_alg_max_keysize(alg);
	inst->alg.init = essiv_init_tfm;
	inst->alg.exit = essiv_exit_tfm;
	inst->alg.setkey = essiv_skcipher_setkey;
	inst->alg.encrypt = essiv_skcipher_encrypt;
	inst->alg.decrypt = essiv_skcipher_decrypt;
	inst->free = essiv_free;

	err = skcipher_register_instance(tmpl, inst);
	if (!err)
		return 0;
drop:
	essiv_free(inst);
	return err;
}

static struct crypto_template essiv_tmpl = {
	.name = "essiv",
	.create = essiv_create,
	.module = THIS_MODULE,
};

static int __init essiv_init(void)
{
	return crypto_register_template(&essiv_tmpl);
}

static void __exit essiv_exit(void)
{
	crypto_unregister_template(&essiv_tmpl);
}

module_init(essiv_init);
module_exit(essiv_exit);
MODULE_LICENSE("GPL");
MODULE_ALIAS_CRYPTO("essiv");
MODULE_DESCRIPTION("ESSIV for fscrypt AES-CBC with SHA-256");
