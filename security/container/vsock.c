// SPDX-License-Identifier: GPL-2.0
/*
 * Container Security Monitor module
 *
 * Copyright (c) 2018 Google, Inc
 */

#include "monitor.h"

#include <net/net_namespace.h>
#include <net/vsock_addr.h>
#include <linux/mempool.h>
#include <linux/socket.h>
#include <linux/workqueue.h>
#include <linux/jiffies.h>
#include <linux/mutex.h>
#include <linux/version.h>
#include <linux/kthread.h>

/*
 * virtio vsocket over which to send events to the host.
 * NULL if monitoring is disabled, or if the socket was disconnected and we're
 * trying to reconnect to the host.
 */
static struct socket *csm_vsocket;

/* Port to connect to the host on, over virtio-vsock */
static unsigned int csm_host_port = 4444;

/* reconnect work */
#define CSM_RECONNECT_FREQ msecs_to_jiffies(5000)
static void csm_reconnect(struct work_struct *work);
static DECLARE_DELAYED_WORK(csm_reconnect_work, csm_reconnect);

/* heartbeat work */
#define CSM_HEARTBEAT_FREQ msecs_to_jiffies(5000)
static void csm_heartbeat(struct work_struct *work);
static DECLARE_DELAYED_WORK(csm_heartbeat_work, csm_heartbeat);

/* size used for the config error message. */
#define CSM_ERROR_BUF_SIZE 40

/* Size of each event entry in the mempool */
static size_t event_pool_size = PAGE_SIZE;

/* Memory pool for fast memory access on event creation */
static mempool_t *event_pool;

/* Mutex to ensure sequential dumping of protos */
static DEFINE_MUTEX(protodump);

/* Local functions declaration. */
static int config_thread_fn(void *arg);

static int setup_config_thread(struct socket *sock)
{
	struct task_struct *task;

	/* Expect the lock to be held before this call. */
	BUG_ON(!rwsem_is_locked(&csm_rwsem_vsocket));

	task = kthread_run(config_thread_fn, NULL, "csm-config-thread");
	if (IS_ERR(task))
		return PTR_ERR(task);

	return 0;
}

static struct socket *csm_create_socket(void)
{
	int err;
	struct sockaddr_vm host_addr;
	struct socket *sock;

	err = sock_create_kern(&init_net, AF_VSOCK, SOCK_STREAM, 0,
			       &sock);
	if (err) {
		pr_devel("error creating AF_VSOCK socket: %d\n", err);
		return ERR_PTR(err);
	}

	vsock_addr_init(&host_addr, VMADDR_CID_HYPERVISOR, csm_host_port);

	err = kernel_connect(sock, (struct sockaddr *)&host_addr,
			     sizeof(host_addr), 0);
	if (err) {
		if (err != -ECONNRESET) {
			pr_devel("error connecting AF_VSOCK socket to host "
				 "port %u: %d\n", csm_host_port, err);
		}
		goto error_release;
	}

	return sock;

error_release:
	sock_release(sock);
	return ERR_PTR(err);
}

static void csm_destroy_socket(void)
{
	if (csm_vsocket) {
		sock_release(csm_vsocket);
		csm_vsocket = NULL;
	}
}

static void csm_resetconnection(void)
{
	down_write(&csm_rwsem_vsocket);
	if (csm_vsocket) {
		pr_warn("vsock state incorrect, disconnecting. "
			"Messages will be lost.\n");
		csm_destroy_socket();
		schedule_delayed_work(&csm_reconnect_work,
				      CSM_RECONNECT_FREQ);
	}
	up_write(&csm_rwsem_vsocket);
}

static void csm_sendmsg(int type, const void *buf, size_t len)
{
	struct msghdr msg = { };
	struct csm_msg_hdr hdr = {
		.msg_type = cpu_to_le32(type),
		.msg_length = cpu_to_le32(sizeof(hdr) + len),
	};
	struct kvec vecs[] = {
		{
			.iov_base = &hdr,
			.iov_len = sizeof(hdr),
		}, {
			.iov_base = (void *)buf,
			.iov_len = len,
		}
	};
	int res;
	bool disconnected = false;

	down_read(&csm_rwsem_vsocket);
	if (csm_vsocket) {
		res = kernel_sendmsg(csm_vsocket, &msg, vecs, ARRAY_SIZE(vecs),
				     le32_to_cpu(hdr.msg_length));
		if (res == -EPIPE) {
			disconnected = true;
		} else if (res < 0) {
			pr_warn_ratelimited("sendmsg error (msg_type=%d, "
					    "msg_length=%u): %d\n", type,
					    le32_to_cpu(hdr.msg_length), res);
		}
	}
	up_read(&csm_rwsem_vsocket);
}

/*
 * Allocate an event using the best available allocator.
 * The context argument is set for tracking the pool used.
 */
static void *event_alloc(size_t size, gfp_t gfp_mask, mempool_t **context)
{
	if (!context)
		return NULL;

	*context = NULL;

	if (size > event_pool_size)
		return kmalloc(size, gfp_mask);

	*context = event_pool;
	return mempool_alloc(event_pool, gfp_mask);
}

static void event_free(void *ptr, mempool_t *context)
{
	if (context)
		mempool_free(ptr, context);
	else
		kfree(ptr);
}

static int csm_sendproto(int type, gfp_t gfp_mask, const pb_field_t fields[],
			 const void *src_struct)
{
	int err = 0;
	char *msg;
	mempool_t *ctx;
	pb_ostream_t pos;
	size_t size;

	if (!pb_get_encoded_size(&size, fields, src_struct))
		return -EINVAL;

	msg = event_alloc(size, gfp_mask, &ctx);
	if (!msg)
		return -ENOMEM;

	pos = pb_ostream_from_buffer(msg, size);
	if (!pb_encode(&pos, fields, src_struct)) {
		err = -EINVAL;
		goto out_free;
	}

	/*
	 * Nanopb doesn't support dumping protobuf to string. Instead, hexdump
	 * the serialized buffer so test code can unmarshal it.
	 */
	if (IS_ENABLED(CONFIG_SECURITY_CONTAINER_MONITOR_DUMP_PROTOBUF)) {
		mutex_lock(&protodump);
		print_hex_dump(KERN_INFO, "crst-protobuf ", DUMP_PREFIX_OFFSET,
			       16, 1, msg, pos.bytes_written, true);
		mutex_unlock(&protodump);
	}

	csm_sendmsg(type, msg, pos.bytes_written);
out_free:
	event_free(msg, ctx);
	return err;
}

int csm_sendeventproto(gfp_t gfp_mask, const pb_field_t fields[],
		       const void *src_struct)
{
	/* Check with locks that CSM is enabled before sending events. */
	if (!is_csm_enabled())
		return -ENOTSUPP;

	return csm_sendproto(CSM_MSG_EVENT_PROTO, gfp_mask, fields, src_struct);
}

int csm_sendconfigrespproto(gfp_t gfp_mask, const pb_field_t fields[],
			    const void *src_struct)
{
	return csm_sendproto(CSM_MSG_CONFIG_RESPONSE_PROTO, gfp_mask, fields,
			     src_struct);
}

static void csm_reconnect(struct work_struct *work)
{
	int err;
	struct socket *sock;

	sock = csm_create_socket();
	if (IS_ERR(sock)) {
		pr_devel("unable to connect to host (port %u), will retry in "
			 "%u ms\n", csm_host_port,
			 jiffies_to_msecs(CSM_RECONNECT_FREQ));
		schedule_delayed_work(&csm_reconnect_work, CSM_RECONNECT_FREQ);
		return;
	}

	down_write(&csm_rwsem_vsocket);

	/* If a vsocket already exists, destroy it. */
	if (csm_vsocket) {
		sock_release(csm_vsocket);
		csm_vsocket = NULL;
	}

	err = setup_config_thread(sock);
	if (!err) {
		csm_vsocket = sock;
		sock = NULL; /* do not release on success */
		pr_info("successfully connected to host (port %u)\n",
			csm_host_port);
	} else {
		pr_err("failed to create configuration thread: %d\n",
		       err);
		sock_release(sock);
		schedule_delayed_work(&csm_reconnect_work, CSM_RECONNECT_FREQ);
	}

	up_write(&csm_rwsem_vsocket);
}

static void csm_heartbeat(struct work_struct *work)
{
	csm_sendmsg(CSM_MSG_TYPE_HEARTBEAT, NULL, 0);

	schedule_delayed_work(&csm_heartbeat_work, CSM_HEARTBEAT_FREQ);
}

static int config_send_response(int err)
{
	char buf[CSM_ERROR_BUF_SIZE] = {};
	schema_ConfigurationResponse resp =
		schema_ConfigurationResponse_init_zero;

	resp.error = schema_ConfigurationResponse_ErrorCode_NO_ERROR;
	resp.version = CSM_VERSION;
	resp.kernel_version = LINUX_VERSION_CODE;

	if (err) {
		resp.error = schema_ConfigurationResponse_ErrorCode_UNKNOWN;
		snprintf(buf, sizeof(buf) - 1, "error code: %d", err);
		resp.msg.funcs.encode = pb_encode_string_field;
		resp.msg.arg = buf;
	}

	return csm_sendconfigrespproto(GFP_KERNEL,
				       schema_ConfigurationResponse_fields,
				       &resp);
}

static int csm_recvmsg(void *buf, size_t len)
{
	int err;
	struct msghdr msg = {};
	struct kvec vecs;

	vecs.iov_base = buf;
	vecs.iov_len = len;

	down_read(&csm_rwsem_vsocket);
	if (csm_vsocket) {
		err = kernel_recvmsg(csm_vsocket, &msg, &vecs, 1, len,
				     MSG_WAITALL);
	} else {
		pr_err("csm_vsocket was unset while the config thread "
		       "was running\n");
		err = -ENOENT;
	}
	up_read(&csm_rwsem_vsocket);

	if (err < 0) {
		pr_err_ratelimited("kernel_recvmsg failed with %d\n",
				   err);
	} else if (err != len) {
		pr_err_ratelimited("kernel_recvmsg received unexpected length: "
				   " %d\n", err);
		err = -EPIPE;
	}

	return err;
}

/*
 * Thread listening for new configurations.
 * If something wrong happens while parsing the packet buffer that may
 * desynchronize the thread with the backend, the connection is reseted.
 */
static int config_thread_fn(void *unsued)
{
	void *buf;
	int err;
	struct csm_msg_hdr hdr = {};
	uint32_t msg_type, msg_length;

	/* One page should be enough for current configurations. */
	buf = (void *)__get_free_page(GFP_KERNEL);
	if (!buf)
		return -ENOMEM;

	while (true) {
		pr_devel("listening for configuration messages\n");

		err = csm_recvmsg(&hdr, sizeof(hdr));
		if (err < 0)
			break;

		msg_type = le32_to_cpu(hdr.msg_type);

		if (msg_type != CSM_MSG_CONFIG_REQUEST_PROTO) {
			pr_warn_ratelimited("unexpected message type: %d\n",
					    msg_type);
			break;
		}

		msg_length = le32_to_cpu(hdr.msg_length);

		if (msg_length <= sizeof(hdr) || msg_length > PAGE_SIZE) {
			pr_warn_ratelimited("unexpected message length: %d\n",
					    msg_length);
			break;
		}

		/* The message length include the size of the header. */
		msg_length -= sizeof(hdr);

		err = csm_recvmsg(buf, msg_length);
		if (err < 0)
			break;

		err = csm_update_config_from_buffer(buf, msg_length);
		if (err < 0) {
			/*
			 * Warn of the error but continue listening for
			 * configuration changes.
			 */
			pr_warn_ratelimited("config update failed: %d\n", err);
		} else {
			pr_devel("config received and applied\n");
		}

		err = config_send_response(err);
		if (err < 0) {
			/*
			 * Warn of the error but continue listening for
			 * configuration changes.
			 */
			pr_warn_ratelimited("config response failed: %d\n",
					    err);
		} else {
			pr_devel("config response sent\n");
		}
	}

	free_page((unsigned long)buf);

	/* kernel_recvmsg disconnected, reset the vsock connection. */
	csm_resetconnection();

	return err;
}

int __init vsock_initialize(void)
{
	/*
	 * Eventually should increase the mempool entities and reduce the
	 * expected size for all events. The current settings should work while
	 * the protobufs are still being defined.
	 */
	event_pool = mempool_create_kmalloc_pool(NR_CPUS, event_pool_size);
	if (!event_pool) {
		pr_err("failed to allocate event memory pool\n");
		return -ENOMEM;
	}

	return 0;
}

int __init vsock_late_initialize(void)
{
	int err;
	struct socket *sock;

	down_write(&csm_rwsem_vsocket);

	sock = csm_create_socket();
	if (IS_ERR(sock)) {
		err = PTR_ERR(sock);
		pr_devel("couldn't connect to host yet (tried port %u)\n",
			 csm_host_port);
	} else {
		err = setup_config_thread(sock);
		if (!err) {
			pr_info("enabled (connected to host port %u)\n",
				csm_host_port);
			csm_vsocket = sock;
		} else {
			pr_err("failed to create configuration thread: %d\n",
			       err);
			sock_release(sock);
		}
	}

	if (err)
		schedule_delayed_work(&csm_reconnect_work, CSM_RECONNECT_FREQ);

	schedule_delayed_work(&csm_heartbeat_work, 0);

	up_write(&csm_rwsem_vsocket);

	return 0;
}
