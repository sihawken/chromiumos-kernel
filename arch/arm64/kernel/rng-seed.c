#include <linux/init.h>
#include <linux/libfdt.h>
#include <linux/mm_types.h>
#include <linux/random.h>

#include <asm/fixmap.h>
#include <asm/mmu.h>

extern void *__init __fixmap_remap_fdt(phys_addr_t dt_phys, int *size,
				       pgprot_t prot);

u64 __init rng_seed_init(u64 dt_phys)
{
	void *fdt;
	int node, size, i;
	fdt64_t *prop;
	u64 rng_seed[8];

	early_fixmap_init();
	fdt = __fixmap_remap_fdt(dt_phys, &size, PAGE_KERNEL);
	if (!fdt)
		return 0;

	node = fdt_path_offset(fdt, "/chosen");
	if (node < 0)
		return 0;

	prop = fdt_getprop_w(fdt, node, "rng-seed", &size);
	if (!prop || size != sizeof(u64) * 8)
		return 0;
	for (i = 0; i < 8; i++) {
		rng_seed[i] = fdt64_to_cpu(*(prop + i));
		*(prop + i) = 0;
	}
	add_device_randomness(rng_seed, size);
	return 0;
}
