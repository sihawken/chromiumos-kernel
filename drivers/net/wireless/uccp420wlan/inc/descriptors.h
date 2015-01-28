/*HEADER**********************************************************************
******************************************************************************
***
*** Copyright (c) 2011, 2012, 2013, 2014 Imagination Technologies Ltd.
*** All rights reserved
***
*** This program is free software; you can redistribute it and/or
*** modify it under the terms of the GNU General Public License
*** as published by the Free Software Foundation; either version 2
*** of the License, or (at your option) any later version.
***
*** This program is distributed in the hope that it will be useful,
*** but WITHOUT ANY WARRANTY; without even the implied warranty of
*** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
*** GNU General Public License for more details.
***
*** You should have received a copy of the GNU General Public License
*** along with this program; if not, write to the Free Software
*** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301,
*** USA.
***
*** File Name  : descriptor.h
***
*** File Description: This file contains information about TX and RX descriptors
*** This file contains Intermodule communication APIs
***
******************************************************************************
*END**************************************************************************/

#ifndef _UCCP420WLAN_DESCRIPTOR_H_
#define _UCCP420WLAN_DESCRIPTOR_H_

#define NUM_ACS			5

#define NUM_TX_DESCS_PER_AC	2	/* reserved TX descriptors per AC
					 * (must be multiple of 2, minimum of 2
					 * and maximum of 4)
					 */
#ifdef CONFIG_OFFLINE_HAL
#define NUM_SPARE_TX_DESCS	1	/* Descriptors shared between ACs
					 * (at least 1 and maximum of 2)
					 */
#else
#define NUM_SPARE_TX_DESCS	2
#endif

#ifdef OFFLINE_HAL
#define MAX_SIMUL_AMPDU_DESCS	3	/* max no of A-MPDU descriptors in
					 * use at any given time
					 */
#endif

#define NUM_TX_DESCS    ((NUM_ACS *  NUM_TX_DESCS_PER_AC) + NUM_SPARE_TX_DESCS)
#define MAX_AMPDU_SUBFRAME_SIZE	1500	/*max size of a sub-frame in an AMPDU*/
#define MAX_SUBFRAMES_IN_AMPDU	24	/*max no of sub frames in an AMPDU*/

#define NUM_CTRL_DESCS		2

#ifdef CONFIG_OFFLINE_HAL
#define NUM_RX_BUFS_2K		32
#else
#define NUM_RX_BUFS_2K		64
#endif
#define NUM_RX_BUFS_12K		16

#endif /* _UCCP420WLAN_DESCRIPTOR_H_ */
/* EOF */
