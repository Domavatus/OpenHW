/* Force-included before every C game source, on all platforms.

   Online matches run the same simulation on every computer, so functions whose
   results the C standard leaves to the platform must not come from it. The
   function-like macros only affect calls, not variables of the same name. */
#ifndef HW_DETERMINISTIC_H
#define HW_DETERMINISTIC_H

#include <math.h>
#include <stdlib.h>

/* Stable, so elements that compare equal keep their order everywhere. */
void hwStableSort(void *base, size_t count, size_t size, int (*compare)(const void *, const void *));

double hwdm_sin(double);
double hwdm_cos(double);
double hwdm_tan(double);
double hwdm_asin(double);
double hwdm_acos(double);
double hwdm_atan(double);
double hwdm_atan2(double, double);
double hwdm_exp(double);
double hwdm_log(double);
double hwdm_log10(double);
double hwdm_pow(double, double);
double hwdm_sinh(double);
double hwdm_cosh(double);
double hwdm_tanh(double);
float hwdm_sinf(float);
float hwdm_cosf(float);
float hwdm_tanf(float);
float hwdm_asinf(float);
float hwdm_acosf(float);
float hwdm_atanf(float);
float hwdm_atan2f(float, float);
float hwdm_expf(float);
float hwdm_logf(float);
float hwdm_powf(float, float);

#undef qsort
#define qsort(base, count, size, compare) hwStableSort(base, count, size, compare)
#undef sin
#define sin(x) hwdm_sin(x)
#undef cos
#define cos(x) hwdm_cos(x)
#undef tan
#define tan(x) hwdm_tan(x)
#undef asin
#define asin(x) hwdm_asin(x)
#undef acos
#define acos(x) hwdm_acos(x)
#undef atan
#define atan(x) hwdm_atan(x)
#undef exp
#define exp(x) hwdm_exp(x)
#undef log
#define log(x) hwdm_log(x)
#undef log10
#define log10(x) hwdm_log10(x)
#undef sinh
#define sinh(x) hwdm_sinh(x)
#undef cosh
#define cosh(x) hwdm_cosh(x)
#undef tanh
#define tanh(x) hwdm_tanh(x)
#undef sinf
#define sinf(x) hwdm_sinf(x)
#undef cosf
#define cosf(x) hwdm_cosf(x)
#undef tanf
#define tanf(x) hwdm_tanf(x)
#undef asinf
#define asinf(x) hwdm_asinf(x)
#undef acosf
#define acosf(x) hwdm_acosf(x)
#undef atanf
#define atanf(x) hwdm_atanf(x)
#undef expf
#define expf(x) hwdm_expf(x)
#undef logf
#define logf(x) hwdm_logf(x)
#undef atan2
#define atan2(x, y) hwdm_atan2(x, y)
#undef pow
#define pow(x, y) hwdm_pow(x, y)
#undef atan2f
#define atan2f(x, y) hwdm_atan2f(x, y)
#undef powf
#define powf(x, y) hwdm_powf(x, y)

#endif
