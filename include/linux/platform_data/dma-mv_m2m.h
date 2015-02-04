/*
 **************************************************************************************
 *
 * (c) Copyright 2015 Marvell International Ltd.
 *
 *               Marvell Confidential
 **************************************************************************************
 *
 * Marvell Commercial License Option
 *
 * If you received this File from Marvell as part of a proprietary software release,
 * the File is considered Marvell Proprietary and Confidential Information, and is
 * licensed to you under the terms of the applicable Commercial License.
 *
 **************************************************************************************
 *
 * Marvell GPL License Option
 *
 * If you received this File from Marvell as part of a Linux distribution, this File
 * is licensed to you in accordance with the terms and conditions of the General Public
 * License Version 2, June 1991 (the "GPL License").  You can redistribute it and/or
 * modify it under the terms of the GPL License; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
 * PARTICULAR PURPOSE.  See the GPL License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this
 * program.  If not, see http://www.gnu.org/licenses/.
 *
 **************************************************************************************
 */
#ifndef DMA_MV_M2M_H
#define DMA_MV_M2M_H

enum m2m_dma_ctrl_flags {
	DMA_M2M_LOCAL_TO_LOCAL = (1 << 31),
	DMA_M2M_LOCAL_TO_REMOTE = (1 << 30),
	DMA_M2M_REMOTE_TO_LOCAL = (1 << 29),
	DMA_M2M_REMOTE_TO_REMOTE = (1 << 28),
};

#endif
