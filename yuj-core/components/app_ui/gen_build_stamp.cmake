string(TIMESTAMP YJC_BUILD_STAMP "%Y%m%d.%H%M%S")
file(WRITE "${OUT}" "#pragma once\n#define YJC_BUILD_STAMP \"${YJC_BUILD_STAMP}\"\n")
