#define CHV3_BACKEND_CALL(_backend, _name, ...) \
	((_backend) && (_backend)->cbs && (_backend)->cbs->_name \
		? (_backend)->cbs->_name((_backend)->data, __VA_ARGS__) \
		: -ENOENT)

struct chv3_backend_cbs {
	int (*get_edid_blocks)(void *data, int *blocks, int index);
	int (*get_edid)(void *data, u8 *edid, int start_block, int *blocks, int index);
	int (*set_edid)(void *data, u8 *edid, int blocks, int index);
	int (*set_stream)(void *data, int val);
};

struct chv3_backend {
	struct chv3_backend_cbs *cbs;
	void *data;
};

int chv3_register_backend(const char *name, struct chv3_backend *backend);

struct chv3_backend *chv3_find_backend(const char *name);
