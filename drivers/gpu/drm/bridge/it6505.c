
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/i2c.h>
#include <linux/gpio.h>
#include <linux/delay.h>
#include <linux/regulator/consumer.h>

#include <drm/drmP.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_crtc.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_panel.h>


#define DP_I2C_ADDR 0x5C
#define MIPI_I2C_ADDR 0x6C

 struct i2c_client *it6505_dptx;

static u8 dptxrd(u8 reg_addr)
{

            int ret = 0;

            struct i2c_adapter *adap = it6505_dptx->adapter;

            struct i2c_msg msg[2];
			u8 value = 0x8c;
            u8 *w_buf = NULL;

            u8 *r_buf = NULL;

  

            memset(msg, 0, 2 * sizeof(struct i2c_msg));

  

            w_buf = kzalloc(1, GFP_KERNEL);

            if (w_buf == NULL)

                        return -1;

            r_buf = kzalloc(1, GFP_KERNEL);

            if (r_buf == NULL)
				return -1; 

            *w_buf = reg_addr; 

 

            msg[0].addr = it6505_dptx->addr;

            msg[0].flags = 0;  //write

            msg[0].len = 1;

            msg[0].buf = w_buf;  //register addr 

 

            msg[1].addr = it6505_dptx->addr;

            msg[1].flags = 1;  //read

            msg[1].len = 1;

            msg[1].buf = r_buf; 

 

            ret = i2c_transfer(adap, msg, 2); 

            memcpy(&value, r_buf, 1); 

            kfree(w_buf);

            kfree(r_buf);
			
			printk("dptxrd: addr=0x%x, value=0x%x", reg_addr, value);

	return value;
}
void dptxwr(u8 reg_address, u8 reg_val)
{
	u8 *write_data = NULL; 

	write_data = kzalloc(2, GFP_KERNEL);


	write_data[0] = reg_address;
	write_data[1] = reg_val;
	i2c_master_send(it6505_dptx, write_data, 2);
	
	kfree(write_data);
}

void it6505_dump(void)
{
	u8 addr;

	for(addr = 0; addr < 250; addr = addr + 4)
	{
		printk("dptx 0x%02x:  0x%02x",addr, dptxrd(addr));
		printk(" 0x%02x", dptxrd(addr+1));
		printk(" 0x%02x", dptxrd(addr+2));
		printk(" 0x%02x", dptxrd(addr+3));
		
		printk(" \n");
		
	}
}

u8 dptxset(u8 reg,u8 mask,u8 setvalue)
{
    u8 value;

    value = (u8) dptxrd(reg);
    value &= ~mask;
    value |= setvalue & mask;
    dptxwr(reg,value);
    return value;
}

void dptx_auxwait(void)
{
    u8 auxwaitcnt;

    auxwaitcnt=0;
    do{
        auxwaitcnt++;
        usleep_range(5000, 8000);
    
    }while(((dptxrd(0x2B)&0x20)==0x20)&&(auxwaitcnt<20));
    
    if(auxwaitcnt==20){
        printk("AUX Channel Hang => ");
    
        switch((dptxrd(0x9F)&0x03)>>0){
        case 0 :printk("No Error !!!\n"); break;
        case 1 :printk("Defer > 7 Times)!!!\n"); break;
        case 2 :printk("Receive NAck Response !!!\n"); break;
        default:printk("TimeOut !!!\n"); break;
        }
    }
}

u8 dptx_dpcdwr(u32 offset,u8 datain )
{
    u8 startadr0,startadr1,startadr2;

    startadr0 =(u8)(offset>>0)&0xFF;
    startadr1 =(u8)(offset>>8)&0xFF;
    startadr2 =(u8)(offset>>16)&0x0F;

    dptxwr(0x23,(1<<6)+0x02);// Enable PC Aux Access

    dptxwr(0x24,startadr0);//Start Address[7:0]
    dptxwr(0x25,startadr1);//Start Address[15:8]
    dptxwr(0x26,startadr2);//WriteNum[3:0]+StartAdr[19:16]
    dptxwr(0x27,datain);//WriteData u8 1
    dptxwr(0x2B,0x05);//Aux Write Fire
    dptx_auxwait();

    dptxwr(0x2B,0x00);//Aux Read Fire
    dptx_auxwait();

    dptxwr(0x23,(1<<6)+0x00);//Disable PC Aux Access

    if(dptxrd(0x2C)!=datain)
    {
        return 0;
    }
    
    return 1;
}

#if 0
u8 it6505_cmd(void) {
	dptxwr(0x05,0x3B);
	msleep(20);
	dptxrd(0x05);

	msleep(20);
	dptxwr(0x05,0x1F);
	msleep(20);
	dptxrd(0x05);
	return 0;
}
#else
u8 it6505_cmd(void) {
	// dptx init
	dptxwr(0x05,0x3B);
	usleep_range(2000, 4000);
	dptxwr(0x05,0x1F);
	//  dptx_output()
	dptxwr(0x05,0x13);
	dptxset(0x0F,0x01,0x01); // change bank 0
	dptxset(0x61,0x02,0x02); // RegTxFFRst
	dptxwr(0x64,0x10);
	dptxwr(0x65,0x80);
	dptxwr(0x66,0x10);
	dptxwr(0x67,0x4F);
	dptxwr(0x68,0x09);
	dptxwr(0x69,0xBA);
	dptxwr(0x6A,0x3B);
	dptxwr(0x6B,0x4B);
	dptxwr(0x6C,0x3E);
	dptxwr(0x6D,0x4F);
	dptxwr(0x6E,0x09);
	dptxwr(0x6F,0x56);
	dptxwr(0x70,0x0E);
	dptxwr(0x71,0x00);
	dptxwr(0x72,0x00);
	dptxwr(0x73,0x4F);
	dptxwr(0x74,0x09);
	dptxwr(0x75,0x00);
	dptxwr(0x76,0x00);
	dptxwr(0x77,0xE7);
	dptxwr(0x78,0x10);
	dptxwr(0xE8,0x00);
	dptxset(0xCE,0x70,0x60);
	dptxset(0xD0,0xC0,0x80);
	dptxwr(0xCA,0x4D);
	dptxwr(0xC9,0xF5);
	dptxwr(0x5C,0x02);
	// set sink D0
	dptx_dpcdwr(0x600, 0x01);
	dptxset(0x59,0x01,0x01);
	dptxset(0x5A,0x05,0x01);
	dptxwr(0x12,0x01);
	dptxset(0x12,0x10,0x10);
	dptxwr(0xCB,0x17);
	dptxwr(0x11,0x09);
	dptxwr(0x20,0x28);
	dptxset(0x23,0x30,00);
	dptxset(0x3A,0x04,0x04);
	dptxset(0x15,0x01,0x01);
	dptxwr(0x0C,0x08);
	dptxwr(0x09,0xFF);
	dptxset(0x5F,0x20,0x00);
	dptxwr(0x16,0);
	dptxset(0x5C,0x02,0x02);
	dptxset(0x16,0x08,0);
	dptxset(0x16,0x10,0x10);
	dptxset(0x16,6,6);
	dptxset(0x5C,0xF1,0xF1);
	dptxset(0x0F, 0x01, 0x01) ;
	dptxwr(0x88,0xd2);
	dptxwr(0x89,0x21);
	dptxwr(0x8A,0x4e);
	dptxset(0x0F, 0x01, 0x00) ;
	dptxwr(0x58,0x07);
	dptxwr(0x59,0x28);
	dptxwr(0x5A,0x06);
	dptxset(0xD4,0x30,0x10);
	// Stamp Interrupt Step
	dptx_dpcdwr(0x107,0x10);
	dptxwr(0xD3,0x33);
	dptxset(0x15,0x02,0x02);
	dptxset(0x15,0x02,0x00);
	dptxset(0x05,0x03,0x02);
	dptxset(0x05,0x03,0x00);
	dptxwr(0x60,0x04) ; // reg60[2] = InDDR
	dptxwr(0x62,1); // M444B24 foramt
	dptxwr(0x63,0); // select RGB Bypass CSC
	dptxset(0x12,0x10,0x10); 
	// Video negitive sampling
	dptxset(0x10,0x03, 1); 
	// Video PCLK Delay // value: 0//1//2//3
	dptxwr(0x61,0x00);
	dptxwr(0x0A,0x07);
	dptxwr(0x0B,0x00);
	dptxwr(0x06,0xFF);
	dptxwr(0x07,0xFF);
	dptxwr(0x08,0xFF);
	dptxset(0xd3,0x30,0x00);
	dptxset(0xd4,0x41,0x41);
	dptxset(0xe8,0x11,0x11);
	dptxwr(0x17,0x04);
	dptxwr(0x17,0x01);

	it6505_dump();
	return 0;
}
#endif

void it6505_pre_enable_temp(void)
{
	int ret;

//	if (ite_bridge->enabled)
//		return;

	printk("DBG_jitao it6505_pre_enable_temp 1xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx \n");


/*

	if (gpio_is_valid(ite_bridge->gpio_pd_n))
		gpio_set_value(ite_bridge->gpio_pd_n, 1);

	if (gpio_is_valid(ite_bridge->gpio_rst_n)) {
		gpio_set_value(ite_bridge->gpio_rst_n, 0);
		udelay(10);
		gpio_set_value(ite_bridge->gpio_rst_n, 1);
	}
*/
	ret = it6505_cmd();

	printk("DBG_jitao it6505_pre_enable_temp end \n");

}

static int it6505dptx_i2c_probe(struct i2c_client *client,
			const struct i2c_device_id *id)
{
	//struct device *dev = &client->adapter->dev;
	 int ret = 0;
	 int err=0; 
	 struct regulator *vio;
	struct gpio_desc *p1800;
	//struct gpio_desc *p3300;
	struct gpio_desc *reset;
	
	printk("[it6505dptx_i2c_probe] entre \n");

	if (!(it6505_dptx = kmalloc(sizeof(struct i2c_client), GFP_KERNEL))) {
        	err = -ENOMEM;
        	goto exit;
    	}

	memset(it6505_dptx, 0, sizeof(struct i2c_client));
	it6505_dptx = client;
	dev_info(&client->adapter->dev, "attached it6505_dptx"
		"into i2c adapter successfully \n");

	reset = devm_gpiod_get_optional(&client->adapter->dev, "reset", GPIOD_OUT_HIGH);
	msleep(20);

	p1800 = devm_gpiod_get_optional(&client->adapter->dev, "p1800", GPIOD_OUT_HIGH);
	gpiod_set_value_cansleep(p1800, 1);

	vio = devm_regulator_get(&client->adapter->dev, "vio");
	if (IS_ERR(vio)) {
		dev_info(&client->adapter->dev, "vio regulator found for it6505\n");
		vio = NULL;
	}
	ret = regulator_enable(vio);
	if (ret)
		dev_err(&client->adapter->dev, "fails to enable vio");

	msleep(20);
	gpiod_set_value_cansleep(reset, 0);
	usleep_range(2000, 3000);

	it6505_pre_enable_temp();
	
	printk("[it6505dptx_i2c_probe] Suss \n");
	return ret;

exit:
    return err;

}

static int it6505dptx_remove(struct i2c_client *client)
{
	printk("it6505dptx_remove\n");
	return 0;
}

static const struct i2c_device_id it6505_dptx_id[] = {
	{ "ite,it6505dptxxx", 0 }
};

MODULE_DEVICE_TABLE(i2c, it6505_dptx_id);

static const struct of_device_id it6505dptx_of_match[] = {
	{ .compatible = "ite,it6505dptx"},
	{ },
};

struct i2c_driver it6505dptx_i2c_driver = {
	.driver = {
		.name = "it6505_dptx",
		.owner = THIS_MODULE,
		.of_match_table = it6505dptx_of_match,
	},
	.probe = it6505dptx_i2c_probe,
	.remove = it6505dptx_remove,
	.id_table = it6505_dptx_id,
};
module_i2c_driver(it6505dptx_i2c_driver);

MODULE_AUTHOR("Sean Paul <xx@xx.org>");
MODULE_DESCRIPTION("xxx converter driver");
MODULE_LICENSE("GPL v2");