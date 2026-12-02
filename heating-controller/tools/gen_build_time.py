# Запускается PlatformIO перед каждой сборкой: записывает время сборки в src/build_time.h,
# чтобы после прошивки контроллер сразу знал приблизительную дату и время.
import os, time
Import("env")
path = os.path.join(env.subst("$PROJECT_DIR"), "src", "build_time.h")
with open(path, "w") as f:
    f.write("#pragma once\n#define BUILD_EPOCH %dUL\n" % int(time.time()))
