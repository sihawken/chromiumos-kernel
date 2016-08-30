/**
 * Copyright (c) 2016 Fingerprint Cards AB <tech@fingerprints.com>
 *
 * All rights are reserved.
 * Proprietary and confidential.
 * Unauthorized copying of this file, via any medium is strictly prohibited.
 * Any use is subject to an appropriate license granted by Fingerprint Cards AB.
 *
 */

#ifndef FPC_IOCTL_H
#define FPC_IOCTL_H

#define MAJOR_NUM 100 //?
#define DEVICE_NAME "fpc1000"
#define DEVICE_CLASS "sensor"
#define DEVICE_FILE "/dev/fpc1000"

typedef enum fpc_ioctl_cmd {
    FPC_WRITEREAD,
    FPC_SLEEP,
    FPC_SET_IRQ_HANDLER,
    FPC_REMOVE_IRQ_HANDLER
}fpc_ioctl_cmd_t;

typedef struct fpc_ioctrl_buffer {
    size_t len;
    uint8_t* data;
} fpc_ioctl_buffer_t;

typedef struct fpc_user_info {
    int32_t pid;
    int32_t eventfd;
} fpc_user_info_t;

typedef enum fpc_result {
    FPC_OK,
    FPC_ERROR,
    FPC_OUT_OF_MEM,
    FPC_COPY_FROM_USER_FAILED,
    FPC_COPY_TO_USER_FAILED,
    FPC_UNKOWN_IOCTL_NBR,
    FPC_SPI_ERROR,
    FPC_SET_EVENT_HANDLER_FAILED
} fpc_result_t;

#define IOCTL_FPC_SPI_WRITEREAD _IOR(MAJOR_NUM, FPC_WRITEREAD, char *)
#define IOCTL_FPC_SLEEP _IOR(MAJOR_NUM, FPC_SLEEP, char *)
#define IOCTL_FPC_SET_IRQ_HANDLER _IOR(MAJOR_NUM, FPC_SET_IRQ_HANDLER, char *)
#define IOCTL_FPC_REMOVE_IRQ_HANDLER _IOR(MAJOR_NUM, FPC_REMOVE_IRQ_HANDLER, char *)

#endif
