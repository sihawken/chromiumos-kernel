/*
* Copyright (C) 2018 BayHub Tech Inc.
*
* This program is free software; you can redistribute it and/or
* modify it under the terms of the GNU General Public License as
* published by the Free Software Foundation; either version 2 of
* the License, or (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
*/

/*
* 
* 	File Name: FuncApi.h
* 
* 	Abstract: This Include file define interface for each function
* 
*/ 

void func_autotimer_init(bht_dev_ext_t * pdx);

void pm_init(bht_dev_ext_t * pdx);

void func_timer_thread(bht_dev_ext_t * pdx);

/*
	This fucntion is called by thread
	(1) If auotpowered off  wake up card
	(2) Thermal contorl if tagqueue is not running
*/
void tagio_event_handler(bht_dev_ext_t * pdx);
void genio_event_hanlder(bht_dev_ext_t * pdx);
void rtd3_event_hanlder(bht_dev_ext_t * pdx);

void testcase_main(bht_dev_ext_t * pdx, byte type);
void testcase_init(bht_dev_ext_t * pdx);
