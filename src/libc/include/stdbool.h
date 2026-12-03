#pragma once

#if __STDC_VERSION__ < 202311L  /* C23 has these as keywords */
#define bool  _Bool
#define true  1
#define false 0
#endif
