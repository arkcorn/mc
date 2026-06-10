#include "glcore.h"
#include <cstdio>

#define MC_GL_DEFINE(ret, name, args) PFNgl##name gl##name = nullptr;
MC_GL_FUNCS(MC_GL_DEFINE)
#undef MC_GL_DEFINE

bool loadGL(GLProcAddr (*getProc)(const char*)) {
    bool ok = true;
#define MC_GL_LOAD(ret, name, args)                                  \
    gl##name = (PFNgl##name)getProc("gl" #name);                     \
    if (!gl##name) {                                                 \
        std::fprintf(stderr, "GL: failed to load gl" #name "\n");    \
        ok = false;                                                  \
    }
    MC_GL_FUNCS(MC_GL_LOAD)
#undef MC_GL_LOAD
    return ok;
}
