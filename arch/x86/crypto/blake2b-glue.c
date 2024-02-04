// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * BLAKE2b digest algorithm, SIMD accelerated
 *
 * Copyright 2023 Google LLC
 */

#include <crypto/internal/blake2b.h>
#include <crypto/internal/hash.h>

#include <linux/module.h>
#include <linux/sizes.h>


#define BLAKE2B_UPDATE_ARCH(arch, arch_func) \
static int crypto_blake2b_update_##arch(struct shash_desc *desc, \
				      const u8 *in, unsigned int inlen) \
{ \
	return crypto_blake2b_update(desc, in, inlen, arch_func); \
}

#define BLAKE2B_FINAL_ARCH(arch, arch_func) \
static int crypto_blake2b_final_##arch(struct shash_desc *desc, u8 *out) \
{ \
	return crypto_blake2b_final(desc, out, arch_func); \
}

#define BLAKE2B_ARCH(arch, arch_func) \
BLAKE2B_UPDATE_ARCH(arch, arch_func) \
BLAKE2B_FINAL_ARCH(arch, arch_func)

#define BLAKE2B_ALG(name, arch, digest_size, priority)			\
	{								\
		.base.cra_name		= name,				\
		.base.cra_driver_name	= name "-" #arch,		\
		.base.cra_priority	= priority,			\
		.base.cra_flags		= CRYPTO_ALG_OPTIONAL_KEY,	\
		.base.cra_blocksize	= BLAKE2B_BLOCK_SIZE,		\
		.base.cra_ctxsize	= sizeof(struct blake2b_tfm_ctx), \
		.base.cra_module	= THIS_MODULE,			\
		.digestsize		= digest_size,			\
		.setkey			= crypto_blake2b_setkey,	\
		.init			= crypto_blake2b_init,		\
		.update			= crypto_blake2b_update_##arch,	\
		.final			= crypto_blake2b_final_##arch,	\
		.descsize		= sizeof(struct blake2b_state),	\
	}

#define BLAKE2B_ALG_FAMILY(arch, priority) \
	BLAKE2B_ALG("blake2b-160", arch, BLAKE2B_160_HASH_SIZE, priority), \
	BLAKE2B_ALG("blake2b-256", arch, BLAKE2B_256_HASH_SIZE, priority), \
	BLAKE2B_ALG("blake2b-384", arch, BLAKE2B_384_HASH_SIZE, priority), \
	BLAKE2B_ALG("blake2b-512", arch, BLAKE2B_512_HASH_SIZE, priority)

#define BLAKE2B_ALIAS_FAMILY(arch) \
MODULE_ALIAS_CRYPTO("blake2b-160-"#arch); \
MODULE_ALIAS_CRYPTO("blake2b-256-"#arch); \
MODULE_ALIAS_CRYPTO("blake2b-384-"#arch); \
MODULE_ALIAS_CRYPTO("blake2b-512-"#arch);


asmlinkage void blake2b_compress_avx2(struct blake2b_state *state,
		const u8 *block, size_t nblocks, u32 inc);
void __blake2b_compress_avx2(struct blake2b_state *state,
		const u8 *block, size_t nblocks, u32 inc) {
	printk("BEFORE A: %llx %llx %llx %llx", state->h[0], state->h[1], state->h[2], state->h[3]);
	printk("BEFORE B: %llx %llx %llx %llx", state->h[4], state->h[5], state->h[6], state->h[7]);
	printk("BEFORE C: %llu %llu %llx %llx", state->t[0], state->t[1], state->f[0], state->f[1]);
	blake2b_compress_avx2(state, block, nblocks, inc);
	printk("AFTER A: %llx %llx %llx %llx", state->h[0], state->h[1], state->h[2], state->h[3]);
	printk("AFTER B: %llx %llx %llx %llx", state->h[4], state->h[5], state->h[6], state->h[7]);
	printk("AFTER C: %llu %llu %llx %llx", state->t[0], state->t[1], state->f[0], state->f[1]);

}
BLAKE2B_ARCH(avx2, __blake2b_compress_avx2);

static struct shash_alg blake2b_algs[] = {
	BLAKE2B_ALG_FAMILY(avx2, 200),
};

static int __init blake2b_mod_init(void)
{
	return crypto_register_shashes(blake2b_algs,
				       ARRAY_SIZE(blake2b_algs));
}

static void __exit blake2b_mod_exit(void)
{
	crypto_unregister_shashes(blake2b_algs,
				  ARRAY_SIZE(blake2b_algs));
}

module_init(blake2b_mod_init);
module_exit(blake2b_mod_exit);

MODULE_DESCRIPTION("BLAKE2b digest algorithm, SIMD accelerated");
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Eric Biggers <dlunev@google.com>");

MODULE_ALIAS_CRYPTO("blake2b-160");
MODULE_ALIAS_CRYPTO("blake2b-256");
MODULE_ALIAS_CRYPTO("blake2b-384");
MODULE_ALIAS_CRYPTO("blake2b-512");
BLAKE2B_ALIAS_FAMILY(avx2);
