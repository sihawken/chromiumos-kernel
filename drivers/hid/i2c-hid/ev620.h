#ifndef __EV620_I2C_H__
#define __EV620_I2C_H__

#define EV_STS_IN_MODULE_CODE       1
#define EV_STS_OK                   0
#define EV_STS_RESPONSE_NULL        -1
#define EV_STS_INVALID_PACKET_ID    -2
#define EV_STS_OUT_OF_BUFFER        -3
#define EV_STS_DEVICE_IO_CONTROL    -5
#define EV_STS_INVALID_PARAMETER    -6
#define EV_STS_IC_VERSION_NOMATCH   -7
#define EV_STS_MUTEX_TIMEOUT        -8
#define EV_STS_WRITE_REGISTER_FAIL  -9
#define EV_STS_I2C_CLK0_NOMATCH     -10
#define EV_STS_WRITE_DATA_FAIL      -11
#define EV_STS_FW_CRC_NOMATCH       -12
#define EV_STS_WGT_CRC_NOMATCH      -13
#define EV_STS_DEVINTERFACE_FAIL    -14
#define EV_STS_DEVICE_HANDLE_FAIL   -15
#define EV_POWER_ON_FAIL   			-16
#define EV_STS_EXCEPTION            -99

//Command ID
#define VCMD_DEV_DATARD             0x00 //read hid device data ram
#define VCMD_DEV_DATAWR             0x01 //write hid device data ram
#define VCMD_DEV_FLASHRD            0x02 //trigger hid device FLASH read 
#define VCMD_DEV_FLASHWR            0x03 //trigger hid device FLASH write
#define VCMD_DEV_I2CRD              0x04 //trigger hid device I2C read 
#define VCMD_DEV_FW_TRANSFER_START  0x19 //trigger I2C flashless mode transfer, auto finish when data length exceed 0x3800(FW)+ 0x16000(NN weight)
#define VCMD_DEV_GET_CRC            0x1B //Atfer FW tranfer job is done, get CRC value of FW & NN weight
#define VCMD_DEV_CALL_FW_INIT       0x1A //Atfer FW tranfer job is done & CRC is correct, using this command to call FW init function
#define VCMD_HID_BRI_RESET          0xFF //whole device reset
#define VCMD_MODE_DATA              0xFE //large data mode, virtul
//Snsor Define
#define EV_SENSOR_UNKNOWN           -1
#define EV_SENSOR_OV02C		    	1
#define EV_SENSOR_PAJ6100           2
#define EV_SENSOR_EV706             3
#define EV_SENSOR_GC6133            4
#endif /* __EV610_I2C_H__ */
