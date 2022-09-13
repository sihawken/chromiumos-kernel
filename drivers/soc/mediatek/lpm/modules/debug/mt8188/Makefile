LPM_BUILD_FOLDER=$(srctree)/drivers/soc/mediatek/lpm
LPM_MODULES_FOLDER=$(LPM_BUILD_FOLDER)/modules

MTK_LPM_DBG_VERSION = v1

ccflags-y += -I$(LPM_BUILD_FOLDER)/
ccflags-y += -I$(LPM_MODULES_FOLDER)/include/
ccflags-y += -I$(LPM_MODULES_FOLDER)/common/
ccflags-y += -I$(LPM_MODULES_FOLDER)/debug/$(MTK_LPM_DBG_VERSION)/
ccflags-y += -I$(LPM_MODULES_FOLDER)/debug/mt8188/
ccflags-y += -I$(LPM_MODULES_FOLDER)/include/mt8188/

# ifndef CONFIG_MTK_LPM_COMMON
# ccflags-y += -I$(LPM_BUILD_FOLDER)/mtk_lpm_fs/
# include $(LPM_BUILD_FOLDER)/mtk_lpm_fs/Makefile
# MTK_LPM_FS_MT8188 = $(mtk_lpm_fs_objs:%.o=../../../mtk_lpm_fs/%.o)
# endif

# Use local mtk_lpm_fs implementation instead
ccflags-y += -I$(LPM_BUILD_FOLDER)/mtk_lpm_fs/
MTK_LPM_FS_MT8188 := mtk_lp_sysfs_compat.o
MTK_LPM_FS_MT8188 += mtk_lp_sysfs_procfs_compat.o
MTK_LPM_FS_MT8188 += mtk_lpm_sysfs_compat.o
MTK_LPM_FS_MT8188 += mtk_spm_sysfs_compat.o
MTK_LPM_FS_MT8188 += mtk_suspend_sysfs_compat.o

BUILD_LPM_DBG_MODUDLE_NAME=mtk-lpm-dbg-mt8188
obj-$(CONFIG_MTK_LOW_POWER_MODULE) += ${BUILD_LPM_DBG_MODUDLE_NAME}.o

${BUILD_LPM_DBG_MODUDLE_NAME}-objs += $(MTK_LPM_FS_MT8188)

${BUILD_LPM_DBG_MODUDLE_NAME}-objs += mt8188_lpm_compat.o
${BUILD_LPM_DBG_MODUDLE_NAME}-objs += mt8188_dbg_init.o
${BUILD_LPM_DBG_MODUDLE_NAME}-objs += mt8188_dbg_spm_fs.o
${BUILD_LPM_DBG_MODUDLE_NAME}-objs += mt8188_lpm_logger.o
${BUILD_LPM_DBG_MODUDLE_NAME}-objs += lpm_dbg_rc_fs_mt8188.o
${BUILD_LPM_DBG_MODUDLE_NAME}-objs += lpm_dbg_fs_common_mt8188.o
