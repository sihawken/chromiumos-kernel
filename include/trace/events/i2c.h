#undef TRACE_SYSTEM
#define TRACE_SYSTEM i2c

#if !defined(_TRACE_I2C_H) || defined(TRACE_HEADER_MULTI_READ)
#define _TRACE_I2C_H

#include <linux/tracepoint.h>

TRACE_EVENT(i2c_smbus_quick,

	TP_PROTO(u8 bus, u16 addr, char data, s32 result),

	TP_ARGS(bus, addr, data, result),

	TP_STRUCT__entry(
		__field(	u8,	bus	)
		__field(	u16,	addr	)
		__field(	char,	data	)
		__field(	s32,	result	)
	),

	TP_fast_assign(
		__entry->bus = bus;
		__entry->addr = addr;
		__entry->data = data;
		__entry->result = result;
	),

	TP_printk("bus %u addr 0x%02x quick %d: %d",
		  __entry->bus, __entry->addr, __entry->data, __entry->result)
);

TRACE_EVENT(i2c_smbus_byte,

	TP_PROTO(u8 bus, u16 addr, char rw, u8 data, s32 result),

	TP_ARGS(bus, addr, rw, data, result),

	TP_STRUCT__entry(
		__field(	u8,	bus	)
		__field(	u16,	addr	)
		__field(	char,	rw	)
		__field(	u8,	data	)
		__field(	s32,	result	)
	),

	TP_fast_assign(
		__entry->bus = bus;
		__entry->addr = addr;
		__entry->rw = rw;
		__entry->data = data;
		__entry->result = result;
	),

	TP_printk("bus %u addr 0x%02x %s byte 0x%02x: %d",
		  __entry->bus, __entry->addr,
		  __entry->rw ? "read" : "write",
		  __entry->data, __entry->result)
);

DECLARE_EVENT_CLASS(i2c_smbus_data,

	TP_PROTO(u8 bus, u16 addr, u8 command, char rw, u16 data, s32 result),

	TP_ARGS(bus, addr, command, rw, data, result),

	TP_STRUCT__entry(
		__field(	u8,	bus	)
		__field(	u16,	addr	)
		__field(	u8,	command	)
		__field(	char,	rw	)
		__field(	u16,	data	)
		__field(	s32,	result	)
	),

	TP_fast_assign(
		__entry->bus = bus;
		__entry->addr = addr;
		__entry->command = command;
		__entry->rw = rw;
		__entry->data = data;
		__entry->result = result;
	),

	TP_printk("bus %u addr 0x%02x command 0x%02x %s 0x%04x: %d",
		  __entry->bus, __entry->addr, __entry->command,
		  __entry->rw ? "read" : "write",
		  __entry->data, __entry->result)
);

DEFINE_EVENT(i2c_smbus_data, i2c_smbus_word_data,

	TP_PROTO(u8 bus, u16 addr, u8 command, char rw, u16 data, s32 result),

	TP_ARGS(bus, addr, command, rw, data, result)
);

DEFINE_EVENT_PRINT(i2c_smbus_data, i2c_smbus_byte_data,

	TP_PROTO(u8 bus, u16 addr, u8 command, char rw, u8 data, s32 result),

	TP_ARGS(bus, addr, command, rw, data, result),

	TP_printk("bus %u addr 0x%02x command 0x%02x %s 0x%02x: %d",
		  __entry->bus, __entry->addr, __entry->command,
		  __entry->rw ? "read" : "write",
		  (u8)__entry->data, __entry->result)
);

DECLARE_EVENT_CLASS(i2c_smbus_block,

	TP_PROTO(u8 bus, u16 addr, u8 command, char rw, u8 *data, s32 result),

	TP_ARGS(bus, addr, command, rw, data, result),

	TP_STRUCT__entry(
		__field(	u8,	bus	)
		__field(	u16,	addr	)
		__field(	u8,	command	)
		__field(	char,	rw	)
		__field(	u8,	len	)
		__field(	s32,	result	)
		/* data[0] is the transfer size in bytes.  This array needs
		 * enough room to fit the data in hex string format. */
		__dynamic_array( char, data, 2*data[0]+1 )
	),

	TP_fast_assign(
		__entry->bus = bus;
		__entry->addr = addr;
		__entry->command = command;
		__entry->rw = rw;
		__entry->len = data[0];
		__entry->result = result;
		{
			/* Fill string with hex bytes */
			u8 i, datalen = *data++;
			char *buf = __get_str(data);
			for (i = 1; i <= datalen; i++)
				buf = pack_hex_byte(buf, *data++);
			*buf = '\0';
		}
	),

	TP_printk("bus %u addr 0x%02x command 0x%02x %s %d bytes %s: %d",
		  __entry->bus, __entry->addr, __entry->command,
		  __entry->rw ? "read" : "write",
		  __entry->len, __get_str(data), __entry->result)
);

DEFINE_EVENT(i2c_smbus_block, i2c_smbus_block_data,

	TP_PROTO(u8 bus, u16 addr, u8 command, char rw, u8 *data, s32 result),

	TP_ARGS(bus, addr, command, rw, data, result)
);

DEFINE_EVENT(i2c_smbus_block, i2c_smbus_i2c_block_data,

	TP_PROTO(u8 bus, u16 addr, u8 command, char rw, u8 *data, s32 result),

	TP_ARGS(bus, addr, command, rw, data, result)
);

#endif /* _TRACE_I2C_H */

/* This part must be outside protection */
#include <trace/define_trace.h>
