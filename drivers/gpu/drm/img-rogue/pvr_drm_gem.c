/* -*- mode: c; indent-tabs-mode: t; c-basic-offset: 8; tab-width: 8 -*- */
/* vi: set ts=8 sw=8 sts=8: */
/*************************************************************************/ /*!
@File
@Title          PowerVR DRM GEM interface
@Copyright      Copyright (c) Imagination Technologies Ltd. All Rights Reserved
@Description    Interface for managing GEM memory.
@License        Dual MIT/GPLv2

The contents of this file are subject to the MIT license as set out below.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

Alternatively, the contents of this file may be used under the terms of
the GNU General Public License Version 2 ("GPL") in which case the provisions
of GPL are applicable instead of those above.

If you wish to allow use of your version of this file only under the terms of
GPL, and not to allow others to use your version of this file under the terms
of the MIT license, indicate your decision by deleting the provisions above
and replace them with the notice and other provisions required by GPL as set
out in the file called "GPL-COPYING" included in this distribution. If you do
not delete the provisions above, a recipient may use your version of this file
under the terms of either the MIT license or GPL.

This License is also included in this distribution in the file called
"MIT-COPYING".

EXCEPT AS OTHERWISE STATED IN A NEGOTIATED AGREEMENT: (A) THE SOFTWARE IS
PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING
BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR
PURPOSE AND NONINFRINGEMENT; AND (B) IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
*/ /**************************************************************************/

#if defined(SUPPORT_DRM)

#include <drm/drmP.h>
#include <drm/drm.h>

#include "private_data.h"
#include "driverlock.h"
#include "pmr.h"
#include "physmem.h"
#include "pvr_drm.h"
#include "pvr_drm_display.h"
#include "pvr_drm_shared.h"
#include "allocmem.h"
#include "physmem_dmabuf.h"

#if defined(PVR_RI_DEBUG)
#include "ri_server.h"
#endif


/*************************************************************************/ /*!
* DRM GEM PMR factory
*/ /**************************************************************************/

typedef struct PMR_GEM_PRIV_TAG
{
	struct drm_gem_object	*psObj;
	PMR			*psBackingPMR;
} PMR_GEM_PRIV;


static PVRSRV_ERROR PMRGEMLockPhysAddress(PMR_IMPL_PRIVDATA pvPriv,
					  IMG_UINT32 uiLog2DevPageSize)
{
	PMR_GEM_PRIV *psGEMPriv = pvPriv;

	/* Call  PMRLockSysPhysAddresses using the proper lock class to avoid a Lockdep issue */
	return PMRLockSysPhysAddressesNested(psGEMPriv->psBackingPMR, uiLog2DevPageSize, 1);
}

static PVRSRV_ERROR PMRGEMUnlockPhysAddress(PMR_IMPL_PRIVDATA pvPriv)
{
	PMR_GEM_PRIV *psGEMPriv = pvPriv;

	return PMRUnlockSysPhysAddresses(psGEMPriv->psBackingPMR);
}

static PVRSRV_ERROR PMRGEMDevPhysAddr(PMR_IMPL_PRIVDATA pvPriv,
				      IMG_UINT32 ui32NumOfPages,
				      IMG_DEVMEM_OFFSET_T *uiOffset,
					  IMG_BOOL *pbValid,
				      IMG_DEV_PHYADDR *psDevAddrPtr)
{
	PMR_GEM_PRIV *psGEMPriv = pvPriv;
	
	/* This use-case requires special treatment; as it is not a core
	   PMR factory (i.e. it's a PMR adapter), only uiOffset[0] is valid.
	   This is the initial look-up offset specified by higher level code.
	   This inconsistency is due to function type-info sharing between
	   the two. Normally core PMR is responsible for re-expressing an
	   offset/uiNumOfPages pair into offset[array] for PMR factories
	   to translate, i.e. PMR adapter -> PMR core -> PMR factories */
	return PMR_DevPhysAddr(psGEMPriv->psBackingPMR,
						   PAGE_SHIFT, 
						   ui32NumOfPages,
						   uiOffset[0], 
						   psDevAddrPtr,
						   pbValid);
}

#if defined(PDUMP)
static PVRSRV_ERROR PMRGEMPDumpSymbolicAddr(PMR_IMPL_PRIVDATA pvPriv,
					      IMG_DEVMEM_OFFSET_T uiOffset,
					      IMG_CHAR *pszMemspaceName,
					      IMG_UINT32 ui32MemspaceNameLen,
					      IMG_CHAR *pszSymbolicAddr,
					      IMG_UINT32 ui32SymbolicAddrLen,
					      IMG_DEVMEM_OFFSET_T *puiNewOffset,
					      IMG_DEVMEM_OFFSET_T *puiNextSymName)
{
	PMR_GEM_PRIV *psGEMPriv = pvPriv;

	return PMR_PDumpSymbolicAddr(psGEMPriv->psBackingPMR,
				     uiOffset,
				     ui32MemspaceNameLen,
				     pszMemspaceName,
				     ui32SymbolicAddrLen,
				     pszSymbolicAddr,
				     puiNewOffset,
				     puiNextSymName);
}
#endif

static PVRSRV_ERROR PMRGEMAcquireKernelMappingData(PMR_IMPL_PRIVDATA pvPriv,
						   size_t uiOffset,
						   size_t uiSize,
						   void **ppvKernelAddressOut,
						   IMG_HANDLE *phHandleOut,
						   PMR_FLAGS_T unref__ ulFlags)
{
	PMR_GEM_PRIV *psGEMPriv = pvPriv;
	size_t uiLength;

	return PMRAcquireKernelMappingData(psGEMPriv->psBackingPMR,
					   uiOffset,
					   uiSize,
					   ppvKernelAddressOut,
					   &uiLength,
					   phHandleOut);
}

static void PMRGEMReleaseKernelMappingData(PMR_IMPL_PRIVDATA pvPriv,
					       IMG_HANDLE hHandle)
{
	PMR_GEM_PRIV *psGEMPriv = pvPriv;

	PMRReleaseKernelMappingData(psGEMPriv->psBackingPMR, hHandle);
}

static PVRSRV_ERROR PMRGEMReadBytes(PMR_IMPL_PRIVDATA pvPriv,
				    IMG_DEVMEM_OFFSET_T uiOffset,
				    IMG_UINT8 *pcBuffer,
				    size_t uiBufferSize,
				    size_t *puiNumBytes)
{
	PMR_GEM_PRIV *psGEMPriv = pvPriv;

	return PMR_ReadBytes(psGEMPriv->psBackingPMR,
			     uiOffset,
			     pcBuffer,
			     uiBufferSize,
			     puiNumBytes);
}

static PVRSRV_ERROR PMRGEMWriteBytes(PMR_IMPL_PRIVDATA pvPriv,
				     IMG_DEVMEM_OFFSET_T uiOffset,
				     IMG_UINT8 *pcBuffer,
				     size_t uiBufferSize,
				     size_t *puiNumBytes)
{
	PMR_GEM_PRIV *psGEMPriv = pvPriv;

	return PMR_WriteBytes(psGEMPriv->psBackingPMR,
			      uiOffset,
			      pcBuffer,
			      uiBufferSize,
			      puiNumBytes);
}

static PVRSRV_ERROR PMRGEMFinalize(PMR_IMPL_PRIVDATA pvPriv)
{
	PMR_GEM_PRIV *psGEMPriv = pvPriv;

	PMRUnrefPMR(psGEMPriv->psBackingPMR);

	OSFreeMem(psGEMPriv);

	return PVRSRV_OK;
}

static const PMR_IMPL_FUNCTAB gsPMRGEMFuncTab = 
{
	.pfnLockPhysAddresses		= PMRGEMLockPhysAddress,
	.pfnUnlockPhysAddresses		= PMRGEMUnlockPhysAddress,
	.pfnDevPhysAddr			= PMRGEMDevPhysAddr,
#if defined(PDUMP)
	.pfnPDumpSymbolicAddr		= PMRGEMPDumpSymbolicAddr,
#endif
	.pfnAcquireKernelMappingData	= PMRGEMAcquireKernelMappingData,
	.pfnReleaseKernelMappingData	= PMRGEMReleaseKernelMappingData,
	.pfnReadBytes			= PMRGEMReadBytes,
	.pfnWriteBytes			= PMRGEMWriteBytes,
	.pfnFinalize			= PMRGEMFinalize,
};

PVRSRV_ERROR PVRSRVGEMCreatePMR(PVRSRV_DEVICE_NODE *psDevNode,
				struct drm_gem_object *psObj,
				PVRSRV_MEMALLOCFLAGS_T uiFlags,
				PMR **ppsPMR)
{
	struct pvr_drm_gem_object *psPVRObj = to_pvr_drm_gem_object(psObj);
	IMG_UINT32 ui32MappingTable = 0;
	PMR_GEM_PRIV *psGEMPriv;
	PVRSRV_ERROR eError;

	/* Create the private data structure for the PMR */
	psGEMPriv = OSAllocZMem(sizeof *psGEMPriv);
	if (psGEMPriv == NULL)
	{
		return PVRSRV_ERROR_OUT_OF_MEMORY;
	}

	psGEMPriv->psObj = psObj;

	switch (psPVRObj->type)
	{
		case PVR_DRM_GEM_PMR:
			eError = PhysmemNewRamBackedPMR(NULL,
							psDevNode,
							psObj->size,
							psObj->size,
							1,
							1,
							&ui32MappingTable,
							PAGE_SHIFT,
							uiFlags,
							&psGEMPriv->psBackingPMR);
			break;
#if defined(SUPPORT_DRM_DC_MODULE)
		case PVR_DRM_GEM_DISPLAY_PMR:
			eError = PVRSRVDRMDisplayCreatePMR(psDevNode,
							   psObj->dev,
							   psObj->size,
							   uiFlags,
							   &psGEMPriv->psBackingPMR,
							   &psPVRObj->obj,
							   &psPVRObj->resv);
			break;
#endif
		case PVR_DRM_GEM_IMPORT_PMR:
			eError = PhysmemCreateNewDmaBufBackedPMR(psDevNode->apsPhysHeap[PVR_DRM_PHYS_HEAP],
								 psObj->import_attach,
								 NULL,
								 uiFlags,
								 &psGEMPriv->psBackingPMR);
			break;
		case PVR_DRM_GEM_UNDEFINED:
		default:
			eError = PVRSRV_ERROR_NOT_SUPPORTED;
			break;
	}

	if (eError != PVRSRV_OK)
	{
		goto ErrorFreePMRPriv;
	}

	eError = PMRCreatePMR(psDevNode->apsPhysHeap[PVR_DRM_PHYS_HEAP],
			      psObj->size,
			      psObj->size,
			      1,
			      1,
			      &ui32MappingTable,
			      PAGE_SHIFT,
			      uiFlags,
			      "PMRGEM",
			      &gsPMRGEMFuncTab,
			      psGEMPriv,
			      ppsPMR,
			      NULL,
			      IMG_FALSE);
	if (eError != PVRSRV_OK)
	{
		goto ErrorUnrefBackingPMR;
	}

#if defined(PVR_RI_DEBUG)
	eError = RIWritePMREntryKM(*ppsPMR,
				   sizeof("GEM"),
				   "GEM",
				   psObj->size);
	if (eError != PVRSRV_OK)
	{
		PVR_DPF((PVR_DBG_WARNING,
			 "%s: Failed to write PMR entry (%s)",
			 __FUNCTION__, PVRSRVGetErrorStringKM(eError)));
	}
#endif

	return PVRSRV_OK;

ErrorUnrefBackingPMR:
	PMRUnrefPMR(psGEMPriv->psBackingPMR);

ErrorFreePMRPriv:
	OSFreeMem(psGEMPriv);

	return eError;	
}


/*************************************************************************/ /*!
* PVR DRM IOCTL functions
*/ /**************************************************************************/

int PVRDRMGEMCreate(struct drm_device *dev, void *arg, struct drm_file *file)
{
	struct drm_pvr_gem_create *psGEMCreate = (struct drm_pvr_gem_create *)arg;
	struct drm_gem_object *psObj;
	enum pvr_drm_gem_object_type eType;
	int iRet;

	if ((psGEMCreate->usage_flags & PVR_GEM_USE_SCANOUT) &&
	    (psGEMCreate->usage_flags & PVR_GEM_USE_CURSOR))
	{
		return -EINVAL;
	}

	if ((psGEMCreate->usage_flags & PVR_GEM_USE_SCANOUT) ||
	    (psGEMCreate->usage_flags & PVR_GEM_USE_CURSOR))
	{
#if defined(SUPPORT_DRM_DC_MODULE)
		eType = PVR_DRM_GEM_DISPLAY_PMR;
#else
		return -EPERM;
#endif
	}
	else
	{
		eType = PVR_DRM_GEM_PMR;
	}

	psObj = PVRSRVGEMObjectCreate(dev,
				      eType,
				      psGEMCreate->size,
				      (PVRSRV_MEMALLOCFLAGS_T)psGEMCreate->alloc_flags);
	if (IS_ERR(psObj))
	{
		return PTR_ERR(psObj);
	}

	iRet = drm_gem_handle_create(file, psObj, &psGEMCreate->handle);

	drm_gem_object_unreference_unlocked(psObj);

	return iRet;
}

static PVRSRV_ERROR GEMDestroyPMRHandle(void *pvParam)
{
	struct drm_gem_object *psObj = PVRSRVGEMGetObject((PMR *)pvParam);

	drm_gem_object_unreference_unlocked(psObj);

	return PVRSRV_OK;
}

static int GEMCreatePMRHandle(CONNECTION_DATA *psConnection, PMR *psPMR, IMG_HANDLE *phPMR)
{
	struct drm_gem_object *psObj = PVRSRVGEMGetObject(psPMR);
	PVRSRV_ERROR eError;
	int iErr;

	/*
	 * Hold a reference to the GEM object so that it can't be destroyed
	 * until there are no more IMG handles for the PMR.
	 */
	drm_gem_object_reference(psObj);

	eError = PVRSRVAllocHandle(psConnection->psHandleBase,
				   phPMR,
				   (void *)psPMR,
				   PVRSRV_HANDLE_TYPE_PHYSMEM_PMR,
				   PVRSRV_HANDLE_ALLOC_FLAG_MULTI,
				   (PFN_HANDLE_RELEASE)GEMDestroyPMRHandle);
	if (eError != PVRSRV_OK)
	{
		switch (eError)
		{
			case PVRSRV_ERROR_UNABLE_TO_ADD_HANDLE:
			case PVRSRV_ERROR_OUT_OF_MEMORY:
				iErr = -ENOMEM;
				break;
			case PVRSRV_ERROR_INVALID_PARAMS:
			default:
				iErr = -EINVAL;
		}

		goto ErrorObjectUnreference;
	}

	return 0;

ErrorObjectUnreference:
	drm_gem_object_unreference_unlocked(psObj);

	return iErr;
}

int PVRDRMGEMToIMGHandle(struct drm_device *dev, void *arg, struct drm_file *file)
{
	struct drm_pvr_gem_to_img_handle *psGEMToIMGHandle = (struct drm_pvr_gem_to_img_handle *)arg;
	struct pvr_drm_gem_object *psPVRObj;
	struct drm_gem_object *psObj;
	int iRet;

	OSAcquireBridgeLock();

	psObj = drm_gem_object_lookup(dev, file, psGEMToIMGHandle->gem_handle);
	if (psObj == NULL)
	{
		iRet = -ENOENT;
		goto ExitUnlock;
	}
	psPVRObj = to_pvr_drm_gem_object(psObj);

	switch (psPVRObj->type)
	{
		case PVR_DRM_GEM_PMR:
#if defined(SUPPORT_DRM_DC_MODULE)
		case PVR_DRM_GEM_DISPLAY_PMR:
#endif
		case PVR_DRM_GEM_IMPORT_PMR:
		{
			IMG_HANDLE hPMR;

			iRet = GEMCreatePMRHandle(LinuxConnectionFromFile(PVR_FILE_FROM_DRM_FILE(file)),
						  psPVRObj->pmr,
						  &hPMR);
			if (iRet == 0)
			{
				psGEMToIMGHandle->img_handle = (uint64_t)(uintptr_t)hPMR;
			}
			break;
		}
		default:
			iRet = -EINVAL;
			break;
	}

	drm_gem_object_unreference_unlocked(psObj);

ExitUnlock:
	OSReleaseBridgeLock();

	return iRet;
}

int PVRDRMIMGToGEMHandle(struct drm_device *dev, void *arg, struct drm_file *file)
{
	struct drm_pvr_img_to_gem_handle *psIMGToGEMHandle = (struct drm_pvr_img_to_gem_handle *)arg;
	CONNECTION_DATA *psConnection = LinuxConnectionFromFile(PVR_FILE_FROM_DRM_FILE(file));
	struct drm_gem_object *psObj;
	PMR *psPMR;
	PVRSRV_ERROR eError;
	int iRet;

	if(psConnection == NULL)
	{
		PVR_DPF((PVR_DBG_ERROR, "Invalid connection data"));
		return -EINVAL;
	}

	OSAcquireBridgeLock();

	eError = PVRSRVLookupHandle(psConnection->psHandleBase,
				    (void **)&psPMR,
				    (IMG_HANDLE)(uintptr_t)psIMGToGEMHandle->img_handle,
				    PVRSRV_HANDLE_TYPE_PHYSMEM_PMR);
	if (eError != PVRSRV_OK)
	{
		iRet = -EINVAL;
		goto ExitUnlock;
	}

	psObj = PVRSRVGEMGetObject(psPMR);
	if (psObj == NULL)
	{
		iRet = -EINVAL;
		goto ExitUnlock;
	}

	iRet = drm_gem_handle_create(file, psObj, &psIMGToGEMHandle->gem_handle);

ExitUnlock:
	OSReleaseBridgeLock();

	return iRet;
}

int PVRDRMGEMMMap(struct drm_device *dev, void *arg, struct drm_file *file)
{
	struct drm_pvr_gem_mmap *psGEMMMap = (struct drm_pvr_gem_mmap *)arg;
	struct drm_gem_object *psObj;
	int iRet;

	mutex_lock(&dev->struct_mutex);

	psObj = drm_gem_object_lookup(dev, file, psGEMMMap->gem_handle);
	if (psObj == NULL)
	{
		iRet = -ENOENT;
		goto ExitUnlock;
	}

	iRet = drm_gem_create_mmap_offset(psObj);
	if (iRet)
	{
		goto ExitUnref;
	}

	psGEMMMap->offset = drm_vma_node_offset_addr(&psObj->vma_node);

ExitUnref:
	drm_gem_object_unreference_unlocked(psObj);

ExitUnlock:
	mutex_unlock(&dev->struct_mutex);

	return iRet;
}

int PVRDRMGEMCpuPrepare(struct drm_device *dev, void *arg, struct drm_file *file)
{
	struct drm_pvr_gem_cpu_prep *psGEMCpuPrep = (struct drm_pvr_gem_cpu_prep *)arg;
	struct pvr_drm_dev_priv *psDevPriv;
	struct pvr_drm_gem_object *psPVRObj;
	struct drm_gem_object *psObj;
	struct reservation_object_list *psResvList;
	struct fence *psFence;
	IMG_BOOL bExclusive;
	IMG_BOOL bWait;
	long lRet;
	int iRet;

	OSAcquireBridgeLock();

	if (!(psGEMCpuPrep->flags &
	      (PVR_GEM_CPU_PREP_READ | PVR_GEM_CPU_PREP_WRITE | PVR_GEM_CPU_PREP_NOWAIT)))
	{
		iRet = -EINVAL;
		goto ExitUnlock;
	}

	psObj = drm_gem_object_lookup(dev, file, psGEMCpuPrep->gem_handle);
	if (psObj == NULL)
	{
		iRet = -ENOENT;
		goto ExitUnlock;
	}

	psDevPriv = (struct pvr_drm_dev_priv *)psObj->dev->dev_private;
	psPVRObj = to_pvr_drm_gem_object(psObj);

	if (psPVRObj->cpu_fence)
	{
		iRet = -EBUSY;
		goto ExitUnref;
	}

	bExclusive = (psGEMCpuPrep->flags & PVR_GEM_CPU_PREP_WRITE) ? IMG_TRUE : IMG_FALSE;
	bWait = (psGEMCpuPrep->flags & PVR_GEM_CPU_PREP_NOWAIT) ? IMG_FALSE : IMG_TRUE;

	ww_mutex_lock(&psPVRObj->resv->lock, NULL);

	if (!bExclusive)
	{
		iRet = reservation_object_reserve_shared(psPVRObj->resv);
		if (iRet)
		{
			goto ExitReservationUnlock;
		}
	}

	psResvList = reservation_object_get_list(psPVRObj->resv);
	psFence = reservation_object_get_excl(psPVRObj->resv);

	if (psFence &&
	    (!bExclusive || !psResvList || !psResvList->shared_count))
	{
		if (bWait)
		{
			lRet = fence_wait_timeout(psFence, true, 30 * HZ);
			if (!lRet)
			{
				iRet = -EBUSY;
			}
			else if (lRet < 0)
			{
				iRet = (int)lRet;
			}
			else
			{
				iRet = 0;
			}
		}
		else
		{
			iRet = fence_is_signaled(psFence) ? 0 : -EBUSY;
		}
	}

	if (bExclusive && psResvList)
	{
		int i;

		for (i = 0; i < psResvList->shared_count; i++) {
			psFence = rcu_dereference_protected(psResvList->shared[i],
							    reservation_object_held(psPVRObj->resv));
			if (bWait)
			{
				lRet = fence_wait_timeout(psFence, true, 30 * HZ);
				if (!lRet)
				{
					iRet = -EBUSY;
				}
				else if (lRet < 0)
				{
					iRet = (int)lRet;
				}
				else
				{
					iRet = 0;
				}
			}
			else
			{
				iRet = fence_is_signaled(psFence) ? 0 : -EBUSY;
			}
		}
	}

	if (!iRet)
	{
		psPVRObj->cpu_fence = pvr_fence_create(psDevPriv->cpu_fctx,
						       "cpu fence");
		if (!psPVRObj->cpu_fence)
		{
			iRet = -ENOMEM;
			goto ExitReservationUnlock;
		}

		if (bExclusive)
		{
			reservation_object_add_excl_fence(psPVRObj->resv,
							  &psPVRObj->cpu_fence->base);
		}
		else
		{
			reservation_object_add_shared_fence(psPVRObj->resv,
							    &psPVRObj->cpu_fence->base);
		}
	}

ExitReservationUnlock:
	ww_mutex_unlock(&psPVRObj->resv->lock);

ExitUnref:
	drm_gem_object_unreference_unlocked(psObj);

ExitUnlock:
	OSReleaseBridgeLock();

	return iRet;
}

int PVRDRMGEMCpuFinish(struct drm_device *dev, void *arg, struct drm_file *file)
{
	struct drm_pvr_gem_cpu_fini *psGEMCpuFini = (struct drm_pvr_gem_cpu_fini *)arg;
	struct pvr_drm_gem_object *psPVRObj;
	struct drm_gem_object *psObj;
	int iRet;

	OSAcquireBridgeLock();

	psObj = drm_gem_object_lookup(dev, file, psGEMCpuFini->gem_handle);
	if (psObj == NULL)
	{
		iRet = -ENOENT;
		goto ExitUnlock;
	}
	psPVRObj = to_pvr_drm_gem_object(psObj);

	if (psPVRObj->cpu_fence)
	{
		pvr_fence_sync_sw_signal(psPVRObj->cpu_fence);
		pvr_fence_destroy(psPVRObj->cpu_fence);
		psPVRObj->cpu_fence = NULL;
	}
	else
	{
		iRet = -EINVAL;
	}

	drm_gem_object_unreference_unlocked(psObj);

ExitUnlock:
	OSReleaseBridgeLock();

	return iRet;
}


/*************************************************************************/ /*!
* DRM GEM helper callbacks
*/ /**************************************************************************/

#if defined(SUPPORT_DRM_DC_MODULE)
int PVRSRVGEMDumbCreate(struct drm_file *file,
			struct drm_device *dev,
			struct drm_mode_create_dumb *args)
{
	struct drm_gem_object *psObj;
	uint32_t uiPitch;
	size_t uiSize;
	int iRet;

	uiPitch = args->width * (ALIGN(args->bpp, 8) / 8);
	uiSize = uiPitch * args->height;

	psObj = PVRSRVGEMObjectCreate(dev,
				      PVR_DRM_GEM_DISPLAY_PMR,
				      uiSize,
				      PVRSRV_MEMALLOCFLAG_WRITE_COMBINE);
	if (IS_ERR(psObj))
	{
		return PTR_ERR(psObj);
	}

	iRet = drm_gem_handle_create(file, psObj, &args->handle);
	if (iRet == 0)
	{
		args->pitch = uiPitch;
		args->size = uiSize;
	}

	drm_gem_object_unreference_unlocked(psObj);

	return iRet;
}

int PVRSRVGEMDumbDestroy(struct drm_file *file,
			 struct drm_device unref__ *dev,
			 uint32_t handle)
{
	return drm_gem_handle_delete(file, handle);
}

int PVRSRVGEMDumbMapOffset(struct drm_file *file,
			   struct drm_device *dev,
			   uint32_t handle,
			   uint64_t *offset)
{
	struct drm_gem_object *psObj;
	int iRet = 0;

	mutex_lock(&dev->struct_mutex);

	psObj = drm_gem_object_lookup(dev, file, handle);
	if (!psObj)
	{
		iRet = -ENOENT;
		goto ExitUnlock;
	}

	iRet = drm_gem_create_mmap_offset(psObj);
	if (iRet)
	{
		goto ExitUnref;
	}

	*offset = drm_vma_node_offset_addr(&psObj->vma_node);

ExitUnref:
	drm_gem_object_unreference(psObj);

ExitUnlock:
	mutex_unlock(&dev->struct_mutex);

	return iRet;
}
#endif

void PVRSRVGEMFreeObject(struct drm_gem_object *obj)
{
	struct pvr_drm_gem_object *psPVRObj = to_pvr_drm_gem_object(obj);

	switch (psPVRObj->type)
	{
		case PVR_DRM_GEM_PMR:
#if defined(SUPPORT_DRM_DC_MODULE)
		case PVR_DRM_GEM_DISPLAY_PMR:
#endif
			if (psPVRObj->pmr != NULL)
			{
				PMRUnrefPMR(psPVRObj->pmr);
			}
			break;
		case PVR_DRM_GEM_IMPORT_PMR:
			if (psPVRObj->pmr != NULL)
			{
				PMRUnrefPMR(psPVRObj->pmr);

				drm_prime_gem_destroy(obj, NULL);
			}
			break;
		default:
			break;
	}

	drm_gem_free_mmap_offset(obj);
	drm_gem_object_release(obj);
	OSFreeMem(psPVRObj);
}


/*************************************************************************/ /*!
* GEM interface
*/ /**************************************************************************/

int PVRSRVGEMInitObject(struct drm_gem_object *obj,
			enum pvr_drm_gem_object_type type,
			PVRSRV_MEMALLOCFLAGS_T alloc_flags)
{
	struct pvr_drm_dev_priv *psDevPriv = (struct pvr_drm_dev_priv *)obj->dev->dev_private;
	struct pvr_drm_gem_object *psPVRObj = to_pvr_drm_gem_object(obj);
	PVRSRV_ERROR eError;

	psPVRObj->type = type;

	eError = PVRSRVGEMCreatePMR(psDevPriv->dev_node,
				    obj,
				    alloc_flags,
				    &psPVRObj->pmr);
	if (eError != PVRSRV_OK)
	{
		return -ENOSPC;
	}

	return 0;
}

struct drm_gem_object *PVRSRVGEMObjectCreate(struct drm_device *dev,
					     enum pvr_drm_gem_object_type type,
					     size_t size,
					     PVRSRV_MEMALLOCFLAGS_T flags)
{
	struct drm_gem_object *psObj;
	struct pvr_drm_gem_object *psPVRObj;
	int iRet;

	psPVRObj = OSAllocZMem(sizeof *psPVRObj);
	if (psPVRObj == NULL)
	{
		return ERR_PTR(-ENOMEM);
	}
	psObj = &psPVRObj->base;

	drm_gem_private_object_init(dev, psObj, ALIGN(size, PAGE_SIZE));

	iRet = PVRSRVGEMInitObject(psObj,
				   type,
				   flags);
	if (iRet)
	{
		drm_gem_object_unreference_unlocked(psObj);
		return ERR_PTR(iRet);
	}

	return psObj;
}

struct drm_gem_object *PVRSRVGEMGetObject(PMR *psPMR)
{
	PMR_GEM_PRIV *psGEMPriv;

	psGEMPriv = PMRGetPrivateDataHack(psPMR, &gsPMRGEMFuncTab);
	if (psGEMPriv != NULL)
	{
		return psGEMPriv->psObj;
	}

	return NULL;
}

PMR *PVRSRVGEMMMapLookupPMR(struct file *psFile, struct vm_area_struct *psVMA)
{
	struct drm_file *psDrmFile = PVR_DRM_FILE_FROM_FILE(psFile);
	struct drm_device *psDev = psDrmFile->minor->dev;
	struct drm_gem_object *psObj;
	struct pvr_drm_gem_object *psPVRObj;
	PMR *psPMR = NULL;
	struct drm_vma_offset_node *psNode;

	mutex_lock(&psDev->struct_mutex);

	psNode = drm_vma_offset_exact_lookup(psDev->vma_offset_manager, psVMA->vm_pgoff, vma_pages(psVMA));
	if (!psNode)
	{
		goto ExitUnlock;
	}

	psObj = container_of(psNode, struct drm_gem_object, vma_node);
	psPVRObj = to_pvr_drm_gem_object(psObj);
	psPMR = psPVRObj->pmr;

ExitUnlock:
	mutex_unlock(&psDev->struct_mutex);

	return psPMR;
}

#endif /* defined(SUPPORT_DRM) */
