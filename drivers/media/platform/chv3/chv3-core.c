#include <linux/string.h>

#include "chv3-core.h"

#define CHV3_MAX_BACKENDS 16

struct chv3_named_backend {
	char *name;
	struct chv3_backend backend;
};

static struct chv3_named_backend chv3_backends[CHV3_MAX_BACKENDS];
static int chv3_backend_cnt = 0;

/* TODO: mutex */

int chv3_register_backend(const char *name, struct chv3_backend *backend)
{
	if (chv3_backend_cnt < CHV3_MAX_BACKENDS) {
		chv3_backends[chv3_backend_cnt].name = name;
		chv3_backends[chv3_backend_cnt].backend = *backend;
		chv3_backend_cnt++;
	}

	return 0;
}

struct chv3_backend *chv3_find_backend(const char *name)
{
	int i;

	for (i = 0; i < chv3_backend_cnt; i++)
		if (!strcmp(name, chv3_backends[i].name))
			return &chv3_backends[i].backend;
	return NULL;
}
