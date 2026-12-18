#ifndef _LIBM_H
#define _LIBM_H

/* OpenHW: adapted from musl 1.2.5 so every platform compiles the same code.
   Long double support is removed and all symbols get an hwdm prefix. */
#include <stdint.h>
#include <float.h>
#include <math.h>
#ifndef hidden
#define hidden
#endif

#define sin hwdm_sin
#define cos hwdm_cos
#define tan hwdm_tan
#define asin hwdm_asin
#define acos hwdm_acos
#define atan hwdm_atan
#define atan2 hwdm_atan2
#define exp hwdm_exp
#define log hwdm_log
#define log10 hwdm_log10
#define pow hwdm_pow
#define sinh hwdm_sinh
#define cosh hwdm_cosh
#define tanh hwdm_tanh
#define expm1 hwdm_expm1
#define sinf hwdm_sinf
#define cosf hwdm_cosf
#define tanf hwdm_tanf
#define asinf hwdm_asinf
#define acosf hwdm_acosf
#define atanf hwdm_atanf
#define atan2f hwdm_atan2f
#define expf hwdm_expf
#define logf hwdm_logf
#define powf hwdm_powf
#define scalbn hwdm_scalbn
#define __cos hwdm__cos
#define __cosdf hwdm__cosdf
#define __expo2 hwdm__expo2
#define __expo2f hwdm__expo2f
#define __math_divzero hwdm__math_divzero
#define __math_divzerof hwdm__math_divzerof
#define __math_invalid hwdm__math_invalid
#define __math_invalidf hwdm__math_invalidf
#define __math_oflow hwdm__math_oflow
#define __math_oflowf hwdm__math_oflowf
#define __math_uflow hwdm__math_uflow
#define __math_uflowf hwdm__math_uflowf
#define __math_xflow hwdm__math_xflow
#define __math_xflowf hwdm__math_xflowf
#define __rem_pio2 hwdm__rem_pio2
#define __rem_pio2_large hwdm__rem_pio2_large
#define __rem_pio2f hwdm__rem_pio2f
#define __sin hwdm__sin
#define __sindf hwdm__sindf
#define __tan hwdm__tan
#define __tandf hwdm__tandf
#define __exp_data hwdm__exp_data
#define __log_data hwdm__log_data
#define __logf_data hwdm__logf_data
#define __pow_log_data hwdm__pow_log_data
#define __powf_log2_data hwdm__powf_log2_data
#define __exp2f_data hwdm__exp2f_data

double sin(double);
double cos(double);
double tan(double);
double asin(double);
double acos(double);
double atan(double);
double atan2(double, double);
double exp(double);
double log(double);
double log10(double);
double pow(double, double);
double sinh(double);
double cosh(double);
double tanh(double);
double expm1(double);
double scalbn(double, int);
float sinf(float);
float cosf(float);
float tanf(float);
float asinf(float);
float acosf(float);
float atanf(float);
float atan2f(float, float);
float expf(float);
float logf(float);
float powf(float, float);

/* Support non-nearest rounding mode.  */
#define WANT_ROUNDING 1
/* Support signaling NaNs.  */
#define WANT_SNAN 0

#if WANT_SNAN
#error SNaN is unsupported
#else
#define issignalingf_inline(x) 0
#define issignaling_inline(x) 0
#endif

#ifndef TOINT_INTRINSICS
#define TOINT_INTRINSICS 0
#endif

#if TOINT_INTRINSICS
/* Round x to nearest int in all rounding modes, ties have to be rounded
   consistently with converttoint so the results match.  If the result
   would be outside of [-2^31, 2^31-1] then the semantics is unspecified.  */
static double_t roundtoint(double_t);

/* Convert x to nearest int in all rounding modes, ties have to be rounded
   consistently with roundtoint.  If the result is not representible in an
   int32_t then the semantics is unspecified.  */
static int32_t converttoint(double_t);
#endif

/* Helps static branch prediction so hot path can be better optimized.  */
#ifdef __GNUC__
#define predict_true(x) __builtin_expect(!!(x), 1)
#define predict_false(x) __builtin_expect(x, 0)
#else
#define predict_true(x) (x)
#define predict_false(x) (x)
#endif

/* Evaluate an expression as the specified type. With standard excess
   precision handling a type cast or assignment is enough (with
   -ffloat-store an assignment is required, in old compilers argument
   passing and return statement may not drop excess precision).  */

static inline float eval_as_float(float x)
{
	float y = x;
	return y;
}

static inline double eval_as_double(double x)
{
	double y = x;
	return y;
}

/* fp_barrier returns its input, but limits code transformations
   as if it had a side-effect (e.g. observable io) and returned
   an arbitrary value.  */

#ifndef fp_barrierf
#define fp_barrierf fp_barrierf
static inline float fp_barrierf(float x)
{
	volatile float y = x;
	return y;
}
#endif

#ifndef fp_barrier
#define fp_barrier fp_barrier
static inline double fp_barrier(double x)
{
	volatile double y = x;
	return y;
}
#endif

/* fp_force_eval ensures that the input value is computed when that's
   otherwise unused.  To prevent the constant folding of the input
   expression, an additional fp_barrier may be needed or a compilation
   mode that does so (e.g. -frounding-math in gcc). Then it can be
   used to evaluate an expression for its fenv side-effects only.   */

#ifndef fp_force_evalf
#define fp_force_evalf fp_force_evalf
static inline void fp_force_evalf(float x)
{
	volatile float y;
	y = x;
}
#endif

#ifndef fp_force_eval
#define fp_force_eval fp_force_eval
static inline void fp_force_eval(double x)
{
	volatile double y;
	y = x;
}
#endif

#define FORCE_EVAL(x) do {                        \
	if (sizeof(x) == sizeof(float)) {         \
		fp_force_evalf(x);                \
	} else {                                  \
		fp_force_eval(x);                 \
	}                                         \
} while(0)

#define asuint(f) ((union{float _f; uint32_t _i;}){f})._i
#define asfloat(i) ((union{uint32_t _i; float _f;}){i})._f
#define asuint64(f) ((union{double _f; uint64_t _i;}){f})._i
#define asdouble(i) ((union{uint64_t _i; double _f;}){i})._f

#define EXTRACT_WORDS(hi,lo,d)                    \
do {                                              \
  uint64_t __u = asuint64(d);                     \
  (hi) = __u >> 32;                               \
  (lo) = (uint32_t)__u;                           \
} while (0)

#define GET_HIGH_WORD(hi,d)                       \
do {                                              \
  (hi) = asuint64(d) >> 32;                       \
} while (0)

#define GET_LOW_WORD(lo,d)                        \
do {                                              \
  (lo) = (uint32_t)asuint64(d);                   \
} while (0)

#define INSERT_WORDS(d,hi,lo)                     \
do {                                              \
  (d) = asdouble(((uint64_t)(hi)<<32) | (uint32_t)(lo)); \
} while (0)

#define SET_HIGH_WORD(d,hi)                       \
  INSERT_WORDS(d, hi, (uint32_t)asuint64(d))

#define SET_LOW_WORD(d,lo)                        \
  INSERT_WORDS(d, asuint64(d)>>32, lo)

#define GET_FLOAT_WORD(w,d)                       \
do {                                              \
  (w) = asuint(d);                                \
} while (0)

#define SET_FLOAT_WORD(d,w)                       \
do {                                              \
  (d) = asfloat(w);                               \
} while (0)

hidden int    __rem_pio2_large(double*,double*,int,int,int);

hidden int    __rem_pio2(double,double*);
hidden double __sin(double,double,int);
hidden double __cos(double,double);
hidden double __tan(double,double,int);
hidden double __expo2(double,double);

hidden int    __rem_pio2f(float,double*);
hidden float  __sindf(double);
hidden float  __cosdf(double);
hidden float  __tandf(double,int);
hidden float  __expo2f(float,float);

/* error handling functions */
hidden float __math_xflowf(uint32_t, float);
hidden float __math_uflowf(uint32_t);
hidden float __math_oflowf(uint32_t);
hidden float __math_divzerof(uint32_t);
hidden float __math_invalidf(float);
hidden double __math_xflow(uint32_t, double);
hidden double __math_uflow(uint32_t);
hidden double __math_oflow(uint32_t);
hidden double __math_divzero(uint32_t);
hidden double __math_invalid(double);

#endif
