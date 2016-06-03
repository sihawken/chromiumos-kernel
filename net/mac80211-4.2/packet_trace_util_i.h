/* Copyright */

#ifndef __MAC80211_PACKET_TRACE_UTIL_I_H
#define __MAC80211_PACKET_TRACE_UTIL_I_H

#include <linux/kernel.h>
#include <linux/skbuff.h>

#include "ieee80211_i.h"

#define PT_MAX_INPUT_SZ	128
#define PT_MAX_ARGC	5

/**
 * pt_parse_number - parse dec or hex string into number
 *
 * @str: string representation of a dec or hex number
 * @num: parsed number
 *
 * Return: 0 on success, -1 on error
 */
int pt_parse_number(char *str, u32 *num);

/**
 * pt_parse_mac - parse string into MAC address
 *
 * @str: MAC address string, in format of "aa:bb:cc:dd:ee:ff"
 * @addr: parsed MAC address
 *
 * Return: 0 on success, -1 on error
 */
int pt_parse_mac(char *str, u8 *addr);

/**
 * pt_parse_args - parse input string into argc count and argv array
 *
 * @str: input command string
 * @argv: parsed string segments
 * @max_argc: maximum number of argv
 *
 * Return: argc, number of argv parsed, 0 on error
 */
int pt_parse_args(char *str, char **argv, int max_argc);

#endif /* __MAC80211_PACKET_TRACE_UTIL_I_H */

