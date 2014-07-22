#ifndef _POSTPROCESS_H_
#define _POSTPROCESS_H_

#include "vpu_global.h"
#include "reg.h"

#define PP_IN_FORMAT_YUV422INTERLAVE            0
#define PP_IN_FORMAT_YUV420SEMI                     1
#define PP_IN_FORMAT_YUV420PLANAR                  2
#define PP_IN_FORMAT_YUV400                             3
#define PP_IN_FORMAT_YUV422SEMI                     4
#define PP_IN_FORMAT_YUV420SEMITIELED           5
#define PP_IN_FORMAT_YUV440SEMI                     6
#define PP_IN_FORMAT_YUV444                                 7
#define PP_IN_FORMAT_YUV411                                 8

#define PP_OUT_FORMAT_RGB565                    0
#define PP_OUT_FORMAT_ARGB                       1
#define PP_OUT_FORMAT_YUV422INTERLAVE    3
#define PP_OUT_FORMAT_YUV420INTERLAVE    5

struct postprocess;

struct postprocess_ops {
	int (*setup_pp) (struct postprocess *inst, struct VPU_FRAME *src,
			 struct VPU_FRAME *dst);
	int (*setup_deint) (struct postprocess *inst, struct VPU_FRAME *src,
			    struct VPU_FRAME *dst);
	void (*start_pp) (struct postprocess *inst);
};

struct postprocess {
	struct rkregister *reg;
	RK_U32 pp_en : 1;
	RK_U32 pp_pipeline : 1;
	RK_U32 pp_rotate : 3;
	RK_U32 pp_deint : 1;
	RK_U32 pp_scale : 1;

	RK_U16 display_width;
	RK_S8 pp_light;
	RK_S8 pp_sat;
};

struct postprocess *create_postprocess_inst(void);
void release_postprocess_inst(struct postprocess *inst);

#endif
