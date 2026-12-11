#include "shader.h"
#include <cstdio>
#include <cstring>
#include <glm/gtc/type_ptr.hpp>

// Startup-only file read; heap use here is fine (not in game loop).
static bool readFile(const char* path, char* out, size_t outSize, int depth=0) {
    FILE* f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "shader: cannot open %s\n", path);
        return false;
    }
    size_t n = fread(out, 1, outSize - 1, f);
    fclose(f);
    out[n] = '\0';
    if (n == outSize - 1)
        fprintf(stderr, "shader: %s truncated at %zu bytes — grow the buffer\n", path, n);
    if (!n || depth > 3) return false;
    // Small relative includes keep terrain/grass colour math identical.
    while (char* at = strstr(out, "#include \"")) {
        char* start=at+10;
        char* end=strchr(start,'"');
        if(!end) return false;
        char includedPath[1024], included[16384];
        const char* slash=strrchr(path,'/');
        int dir=slash ? (int)(slash-path+1) : 0;
        if(snprintf(includedPath,sizeof(includedPath),"%.*s%.*s",dir,path,
                    (int)(end-start),start)>=(int)sizeof(includedPath)) return false;
        if(!readFile(includedPath,included,sizeof(included),depth+1)) return false;
        size_t prefix=(size_t)(at-out), tail=strlen(end+1), count=strlen(included);
        if(prefix+count+tail+1>outSize) {
            fprintf(stderr, "shader: %s + includes exceed %zu-byte buffer\n", path, outSize);
            return false;
        }
        memmove(at+count,end+1,tail+1);
        memcpy(at,included,count);
    }
    return true;
}

static GLuint compileStage(GLenum type, const char* src, const char* label) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(sh, sizeof(log), nullptr, log);
        fprintf(stderr, "shader compile error (%s):\n%s\n", label, log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

bool Shader::load(const char* vertPath, const char* fragPath) {
    // Static so the 32 KB sources never live on the stack; load() is startup-only
    // and single-threaded, so reusing one buffer pair across calls is safe.
    static char vsrc[65536], fsrc[65536];
    if (!readFile(vertPath, vsrc, sizeof(vsrc))) return false;
    if (!readFile(fragPath, fsrc, sizeof(fsrc))) return false;

    GLuint vs = compileStage(GL_VERTEX_SHADER, vsrc, vertPath);
    if (!vs) return false;
    GLuint fs = compileStage(GL_FRAGMENT_SHADER, fsrc, fragPath);
    if (!fs) { glDeleteShader(vs); return false; }

    program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        fprintf(stderr, "shader link error:\n%s\n", log);
        glDeleteProgram(program);
        program = 0;
        return false;
    }

    locClipWater = glGetUniformLocation(program, "clipWater");
    locModel = glGetUniformLocation(program, "model");
    locView  = glGetUniformLocation(program, "view");
    locProj  = glGetUniformLocation(program, "proj");
    locColor = glGetUniformLocation(program, "color");
    locAlpha = glGetUniformLocation(program, "alpha");
    locLit   = glGetUniformLocation(program, "lit");
    locEye   = glGetUniformLocation(program, "eyePos");
    locDiffuse = glGetUniformLocation(program, "diffuseMap");
    locUseTex  = glGetUniformLocation(program, "useTexture");
    locUseFacade = glGetUniformLocation(program, "useFacade");
    locTile    = glGetUniformLocation(program, "tileSize");
    locSpec    = glGetUniformLocation(program, "specular");
    locTint    = glGetUniformLocation(program, "tint");
    locTime    = glGetUniformLocation(program, "time");
    locGrass   = glGetUniformLocation(program, "grass");
    locSunDir     = glGetUniformLocation(program, "sunDir");
    locSkyZenith  = glGetUniformLocation(program, "skyZenith");
    locSkyHorizon = glGetUniformLocation(program, "skyHorizon");
    locGroundAmb  = glGetUniformLocation(program, "groundAmbient");
    locSunColor   = glGetUniformLocation(program, "sunColor");
    locFogDist    = glGetUniformLocation(program, "fogDist");
    locFogHeight  = glGetUniformLocation(program, "fogHeightAmt");
    locCloud      = glGetUniformLocation(program, "cloudAmount");
    locExposure   = glGetUniformLocation(program, "exposure");
    locSaturation = glGetUniformLocation(program, "saturation");
    locHazeCool   = glGetUniformLocation(program, "hazeCool");
    locInvVP      = glGetUniformLocation(program, "invViewProj");
    locLightSpace = glGetUniformLocation(program, "lightSpace");
    locShadowMap  = glGetUniformLocation(program, "shadowMap");
    locUseShadow  = glGetUniformLocation(program, "useShadow");
    locAuthoredMaterial = glGetUniformLocation(program, "authoredMaterial");
    locHasNormal  = glGetUniformLocation(program, "hasNormal");
    locDistantGrassMute = glGetUniformLocation(program, "distantGrassMute");
    locSplat      = glGetUniformLocation(program, "splat");
    locRockMap    = glGetUniformLocation(program, "rockMap");
    locDirtMap    = glGetUniformLocation(program, "dirtMap");
    locForestMap  = glGetUniformLocation(program, "forestMap");
    locRockTile   = glGetUniformLocation(program, "rockTile");
    locDirtTile   = glGetUniformLocation(program, "dirtTile");
    locForestTile = glGetUniformLocation(program, "forestTile");
    locUsePBR        = glGetUniformLocation(program, "usePBR");
    locNormalMap     = glGetUniformLocation(program, "normalMap");
    locOrmMap        = glGetUniformLocation(program, "ormMap");
    locWolfAlbedoArr = glGetUniformLocation(program, "wolfAlbedoArray");
    locWolfNrmArr    = glGetUniformLocation(program, "wolfNrmArray");
    locHasWolfPBR    = glGetUniformLocation(program, "hasWolfPBR");
    return true;
}

void Shader::use() const { glUseProgram(program); }

void Shader::setMat4(GLint loc, const glm::mat4& m) const {
    glUniformMatrix4fv(loc, 1, GL_FALSE, glm::value_ptr(m));
}

void Shader::setVec3(GLint loc, const glm::vec3& v) const {
    glUniform3f(loc, v.x, v.y, v.z);
}

void Shader::setFloat(GLint loc, float f) const {
    glUniform1f(loc, f);
}

void Shader::setInt(GLint loc, int v) const {
    glUniform1i(loc, v);
}

void Shader::destroy() {
    if (program) { glDeleteProgram(program); program = 0; }
}
