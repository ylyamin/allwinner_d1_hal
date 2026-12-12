/*
 * File: platform.h
 */
#ifndef PLATFORM_H_
#define PLATFORM_H_

#include <stdint.h>
#include <stddef.h>

#include "riscv_csr.h"
#include "device.h"
#include "config.h"

#ifndef VERSION_GIT
#define VERSION_GIT "NA"
#endif

#define ARRAY_SIZE(x)      ((sizeof(x)/sizeof(x[0])))
#define BV(x)              (1UL << (x))
#define ABS(x)             (((x)>0)?(x):(-(x)))
#define MAX(x,y)           ((x)>(y)?(x):(y))
#define MIN(x,y)           ((x)>(y)?(y):(x))

#endif
