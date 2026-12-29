// shader.cpp: OpenGL GLSL shader management

#include "engine.h"

Shader *Shader::lastshader = NULL;

Shader *nullshader = NULL, *hudshader = NULL, *hudrectshader = NULL, *hudoutlineshader = NULL, *hudtextshader = NULL, *hudnotextureshader = NULL, *hudbackgroundshader = NULL, *nocolorshader = NULL, *foggedshader = NULL, *foggednotextureshader = NULL, *ldrshader = NULL, *ldrnotextureshader = NULL, *stdworldshader = NULL;

static hashnameset<GlobalShaderParamState> globalparams(256);
static hashtable<const char *, int> localparams(256);
static hashnameset<Shader> shaders(256);
static Shader *slotshader = NULL;
static vector<SlotShaderParam> slotparams;
static bool standardshaders = false, initshaders = false, forceshaders = true;
bool loadedshaders = false;

VAR(0, maxvsuniforms, 1, 0, 0);
VAR(0, maxfsuniforms, 1, 0, 0);
VAR(0, mintexoffset, 1, 0, 0);
VAR(0, maxtexoffset, 1, 0, 0);
VAR(0, mintexrectoffset, 1, 0, 0);
VAR(0, maxtexrectoffset, 1, 0, 0);
VAR(0, dbgshader, 0, 1, 2);

void loadshaders()
{
    GLOBALPARAMF(shadowcube, 0, 0, 0, 0); // a w of 0 projects by shadowmatrix until a point light's shadow sets it, rather than the NaN globals start as

    standardshaders = true;
    execfile("config/glsl.cfg");
    standardshaders = false;

    stdworldshader = lookupshaderbyname("stdworld");
    if(!stdworldshader) fatal("Cannot find shader definitions");

    dummyslot.shader = stdworldshader;
    dummydecalslot.shader = nullshader;

    nocolorshader = lookupshaderbyname("nocolor");
    foggedshader = lookupshaderbyname("fogged");
    foggednotextureshader = lookupshaderbyname("foggednotexture");
    ldrshader = lookupshaderbyname("ldr");
    ldrnotextureshader = lookupshaderbyname("ldrnotexture");

    nullshader->set();

    loadedshaders = true;
}

Shader *lookupshaderbyname(const char *name)
{
    Shader *s = shaders.access(name);
    return s && s->loaded() ? s : NULL;
}
ICOMMAND(IDF_SAFE, hasshader, "s", (char *name), intret(lookupshaderbyname(name) ? 1 : 0));

Shader *findshaderbyname(const char *name) { return shaders.access(name); } // defined, whether or not it's loaded yet, as setshader finds it

static bool resettingshaders = false;

// what needs a shader during play can't bring up the loading screen
static bool showshaders() { return !initshaders && (assetsloading.scopes || resettingshaders); }

Shader *generateshader(const char *name, const char *fmt, ...)
{
    if(!loadedshaders) return NULL;
    Shader *s = name ? lookupshaderbyname(name) : NULL;
    if(!s)
    {
        defvformatstring(cmd, fmt, fmt);
        bool wasstandard = standardshaders;
        standardshaders = true;
        execute(cmd, true);
        standardshaders = wasstandard;
        s = name ? lookupshaderbyname(name) : NULL;
        if(!s) s = nullshader;
    }
    return s;
}

// shaders are mostly compiled long after the config that defined them ran, so their errors name where that was
static void shaderdefinedat(const char *name, string &buf)
{
    buf[0] = '\0';
    Shader *s = shaders.access(name);
    if(s && s->defline <= 0 && s->variantshader) s = s->variantshader;
    const char *file = s && s->defline > 0 ? scriptsourcename(s->defsrc) : NULL;
    if(!file) return;
    formatstring(buf, ", defined at %s:%d", file, s->defline);
    const char *from = s->fromline > 0 ? scriptsourcename(s->fromsrc) : NULL;
    if(from && (s->fromsrc != s->defsrc || s->fromline != s->defline)) concformatstring(buf, ", from %s:%d", from, s->fromline);
}

static void showglslinfo(GLenum type, GLuint obj, const char *name, const char **parts = NULL, int numparts = 0)
{
    GLint length = 0;
    if(type) glGetShaderiv_(obj, GL_INFO_LOG_LENGTH, &length);
    else glGetProgramiv_(obj, GL_INFO_LOG_LENGTH, &length);
    if(length > 1)
    {
        string defined;
        shaderdefinedat(name, defined);
        conoutf(colourred, "GLSL ERROR (%s:%s)%s", type == GL_VERTEX_SHADER ? "VS" : (type == GL_FRAGMENT_SHADER ? "FS" : "PROG"), name, defined);
        FILE *l = getlogfile();
        if(l)
        {
            GLchar *log = new GLchar[length];
            if(type) glGetShaderInfoLog_(obj, length, &length, log);
            else glGetProgramInfoLog_(obj, length, &length, log);
            fprintf(l, "%s\n", log);
            bool partlines = log[0] != '0';
            int line = 0;
            loopi(numparts)
            {
                const char *part = parts[i];
                int startline = line;
                while(*part)
                {
                    const char *next = strchr(part, '\n');
                    if(++line > 1000) goto done;
                    if(partlines) fprintf(l, "%d(%d): ", i, line - startline); else fprintf(l, "%d: ", line);
                    fwrite(part, 1, next ? next - part + 1 : strlen(part), l);
                    if(!next) { fputc('\n', l); break; }
                    part = next + 1;
                }
            }
        done:
            delete[] log;
        }
    }
}

extern int amd_eal_bug;

#define MAXGLSLPARTS 16

// what a shader is compiled from, returning how many parts that is
static int glslparts(GLenum type, const char *def, const char **parts)
{
    const char *source = def + strspn(def, " \t\r\n");
    int numparts = 0;
    parts[numparts++] = glslversion >= 400 ? "#version 400\n" : "#version 330\n";
    if(glslversion < 400)
    {
        if(hasTG) parts[numparts++] = "#extension GL_ARB_texture_gather : enable\n";
        if(hasGPU5) parts[numparts++] = "#extension GL_ARB_gpu_shader5 : enable\n";
    }
    if(type == GL_VERTEX_SHADER && glvertexviewport) parts[numparts++] = glvertexviewport == 1 ? "#extension GL_ARB_shader_viewport_layer_array : enable\n" : "#extension GL_AMD_vertex_shader_viewport_index : enable\n";
    if(type == GL_VERTEX_SHADER) parts[numparts++] =
        "#define attribute in\n"
        "#define varying out\n";
    else if(type == GL_FRAGMENT_SHADER)
    {
        parts[numparts++] = "#define varying in\n";
        parts[numparts++] = !amd_eal_bug ?
            "#define fragdata(loc) layout(location = loc) out\n"
            "#define fragblend(loc) layout(location = loc, index = 1) out\n" :
            "#define fragdata(loc) out\n"
            "#define fragblend(loc) out\n";
    }
    parts[numparts++] =
        "#define texture2D(sampler, coords) texture(sampler, coords)\n"
        "#define texture2DLod(sampler, coords, level) textureLod(sampler, coords, level)\n"
        "#define texture2DOffset(sampler, coords, offset) textureOffset(sampler, coords, offset)\n"
        "#define texture2DProj(sampler, coords) textureProj(sampler, coords)\n"
        "#define shadow2D(sampler, coords) texture(sampler, coords)\n"
        "#define shadow2DOffset(sampler, coords, offset) textureOffset(sampler, coords, offset)\n"
        "#define texture3D(sampler, coords) texture(sampler, coords)\n"
        "#define textureCube(sampler, coords) texture(sampler, coords)\n";
    parts[numparts++] =
        "#define texture2DRect(sampler, coords) texture(sampler, coords)\n"
        "#define texture2DRectLod(sampler, coords, level) textureLod(sampler, coords, level)\n"
        "#define texture2DRectProj(sampler, coords) textureProj(sampler, coords)\n"
        "#define shadow2DRect(sampler, coords) texture(sampler, coords)\n";
    extern int mesa_texrectoffset_bug;
    parts[numparts++] = mesa_texrectoffset_bug ?
        "#define texture2DRectOffset(sampler, coords, offset) texture(sampler, coords + vec2(offset))\n"
        "#define shadow2DRectOffset(sampler, coords, offset) texture(sampler, coords + vec2(offset))\n" :
        "#define texture2DRectOffset(sampler, coords, offset) textureOffset(sampler, coords, offset)\n"
        "#define shadow2DRectOffset(sampler, coords, offset) textureOffset(sampler, coords, offset)\n";
    // a normal map's colour, whose blue is 0 all over if it was compressed without it
    if(type == GL_FRAGMENT_SHADER) parts[numparts++] =
        "vec3 unpackbump(vec3 bump) { vec2 xy = bump.xy*2.0 - 1.0; return bump.z > 0.0 ? bump : vec3(bump.xy, sqrt(max(1.0 - dot(xy, xy), 0.0))*0.5 + 0.5); }\n";
    parts[numparts++] = source;
    return numparts;
}

// has the driver compile a shader, without asking how it went as that waits for it
static GLuint compileglslshader(GLenum type, const char *def)
{
    const char *parts[MAXGLSLPARTS];
    int numparts = glslparts(type, def, parts);
    GLuint obj = glCreateShader_(type);
    glShaderSource_(obj, numparts, (const GLchar **)parts, NULL);
    glCompileShader_(obj);
    return obj;
}

// says what was wrong with a shader, if it was at fault
static bool checkglslshader(GLenum type, GLuint obj, const char *def, const char *name)
{
    if(!obj) return false;
    GLint success;
    glGetShaderiv_(obj, GL_COMPILE_STATUS, &success);
    if(success && dbgshader <= 1) return true;
    const char *parts[MAXGLSLPARTS];
    int numparts = glslparts(type, def, parts);
    showglslinfo(type, obj, name, parts, numparts);
    return success != 0;
}

VAR(0, dbgubo, 0, 0, 1);

static void bindglsluniform(Shader &s, UniformLoc &u)
{
    u.loc = glGetUniformLocation_(s.program, u.name);
    if(!u.blockname) return;
    GLuint bidx = glGetUniformBlockIndex_(s.program, u.blockname);
    GLuint uidx = GL_INVALID_INDEX;
    glGetUniformIndices_(s.program, 1, &u.name, &uidx);
    if(bidx != GL_INVALID_INDEX && uidx != GL_INVALID_INDEX)
    {
        GLint sizeval = 0, offsetval = 0, strideval = 0;
        glGetActiveUniformBlockiv_(s.program, bidx, GL_UNIFORM_BLOCK_DATA_SIZE, &sizeval);
        if(sizeval <= 0) return;
        glGetActiveUniformsiv_(s.program, 1, &uidx, GL_UNIFORM_OFFSET, &offsetval);
        if(u.stride > 0)
        {
            glGetActiveUniformsiv_(s.program, 1, &uidx, GL_UNIFORM_ARRAY_STRIDE, &strideval);
            if(strideval > u.stride) return;
        }
        u.offset = offsetval;
        u.size = sizeval;
        glUniformBlockBinding_(s.program, bidx, u.binding);
        if(dbgubo) conoutf(colourwhite, "UBO: %s:%s:%d, offset: %d, size: %d, stride: %d", u.name, u.blockname, u.binding, offsetval, sizeval, strideval);
    }
}

static void bindtexlocs(Shader &s)
{
#define UNIFORMTEX(name, tmu) \
    do { \
        int loc = glGetUniformLocation_(s.program, name); \
        if(loc != -1) { glUniform1i_(loc, tmu); } \
    } while(0)

    static const char * const texnames[16] = { "tex0", "tex1", "tex2", "tex3", "tex4", "tex5", "tex6", "tex7", "tex8", "tex9", "tex10", "tex11", "tex12", "tex13", "tex14", "tex15" };

    loopi(16) UNIFORMTEX(texnames[i], i);
    UNIFORMTEX("mdlrecords", TEX_MDLRECORDS);

    if(s.type&SHADER_WORLD)
    {
        UNIFORMTEX("diffusemap", TEX_DIFFUSE);
        UNIFORMTEX("normalmap", TEX_NORMAL);
        UNIFORMTEX("glowmap", TEX_GLOW);
        UNIFORMTEX("envmap", TEX_ENVMAP);
        UNIFORMTEX("dispmap", TEX_DISPMAP);
        UNIFORMTEX("diffusedetail", TEX_DETAIL_DIFFUSE);
        UNIFORMTEX("normaldetail", TEX_DETAIL_NORMAL);
        UNIFORMTEX("dispdetail", TEX_DETAIL_DISPMAP);
        UNIFORMTEX("blendmap", TEX_BLENDMAP);
        UNIFORMTEX("touchtexmap", TEX_TOUCHTEX);
    }

    UNIFORMTEX("earlydepth", TEX_EARLY_DEPTH);
    UNIFORMTEX("currentlight", TEX_CURRENT_LIGHT);
    UNIFORMTEX("transdepth", TEX_CURRENT_LIGHT); // borrows the unit while particles are drawn under the transparent layers
    UNIFORMTEX("currentdepth", TEX_CURRENT_DEPTH);
    UNIFORMTEX("blendindex", TEX_BLENDINDEX);
}

static void linkglslprogram(Shader &s)
{
    s.program = s.vsobj && s.psobj ? glCreateProgram_() : 0;
    if(s.program)
    {
        glAttachShader_(s.program, s.vsobj);
        glAttachShader_(s.program, s.psobj);
        uint attribs = 0;
        loopv(s.attriblocs)
        {
            AttribLoc &a = s.attriblocs[i];
            glBindAttribLocation_(s.program, a.loc, a.name);
            attribs |= 1<<a.loc;
        }
        loopi(gle::MAXATTRIBS) if(!(attribs&(1<<i))) glBindAttribLocation_(s.program, i, gle::attribnames[i]);
        if(amd_eal_bug) loopv(s.fragdatalocs)
        {
            FragDataLoc &d = s.fragdatalocs[i];
            if(d.index)
            {
                if(maxdualdrawbufs) glBindFragDataLocationIndexed_(s.program, d.loc, d.index, d.name);
            }
            else glBindFragDataLocation_(s.program, d.loc, d.name);
        }
        glLinkProgram_(s.program);
    }
}

// finds what a linked program takes, once the driver is done with it
static void setupglslprogram(Shader &s)
{
    GLint success = 0;
    if(s.program) glGetProgramiv_(s.program, GL_LINK_STATUS, &success);
    if(success)
    {
        glUseProgram_(s.program);
        bindtexlocs(s);
        loopv(s.defaultparams)
        {
            SlotShaderParamState &param = s.defaultparams[i];
            param.loc = glGetUniformLocation_(s.program, param.name);
        }
        loopv(s.uniformlocs) bindglsluniform(s, s.uniformlocs[i]);
        glUseProgram_(0);
        Shader::lastshader = NULL; // or whatever was in use before wouldn't be bound again
    }
    else if(s.program)
    {
        showglslinfo(GL_FALSE, s.program, s.name);
        glDeleteProgram_(s.program);
        s.program = 0;
    }
}

static void findfragdatalocs(Shader &s, char *ps, const char *macroname, int index)
{
    int macrolen = strlen(macroname);
    while((ps = strstr(ps, macroname)))
    {
        int loc = strtol(ps + macrolen, (char **)&ps, 0);
        if(loc < 0 || loc > 3) continue;

        ps += strspn(ps, ") \t\r\n");
        const char *type = ps;
        ps += strcspn(ps, "; \t\r\n");
        GLenum format = GL_FLOAT_VEC4;
        switch(type[0])
        {
            case 'v':
                if(matchstring(type, ps-type, "vec3")) format = GL_FLOAT_VEC3;
                else if(matchstring(type, ps-type, "vec2")) format = GL_FLOAT_VEC2;
                break;
            case 'f':
                if(matchstring(type, ps-type, "float")) format = GL_FLOAT;
                break;
            case 'i':
                if(matchstring(type, ps-type, "ivec4")) format = GL_INT_VEC4;
                else if(matchstring(type, ps-type, "ivec3")) format = GL_INT_VEC3;
                else if(matchstring(type, ps-type, "ivec2")) format = GL_INT_VEC2;
                else if(matchstring(type, ps-type, "int")) format = GL_INT;
                break;
            case 'u':
                if(matchstring(type, ps-type, "uvec4")) format = GL_UNSIGNED_INT_VEC4;
                else if(matchstring(type, ps-type, "uvec3")) format = GL_UNSIGNED_INT_VEC3;
                else if(matchstring(type, ps-type, "uvec2")) format = GL_UNSIGNED_INT_VEC2;
                else if(matchstring(type, ps-type, "uint")) format = GL_UNSIGNED_INT;
                break;
        }

        ps += strspn(ps, " \t\r\n");
        const char *name = ps;
        ps += strcspn(ps, "; \t\r\n");

        if(ps > name)
        {
            char end = *ps;
            *ps = '\0';
            s.fragdatalocs.add(FragDataLoc(getshaderparamname(name), loc, format, index));
            *ps = end;
        }
    }
}

void findfragdatalocs(Shader &s, char *psstr)
{
    if(!psstr || !amd_eal_bug) return;

    findfragdatalocs(s, psstr, "fragdata(", 0);
    if(maxdualdrawbufs) findfragdatalocs(s, psstr, "fragblend(", 1);
}

int getlocalparam(const char *name)
{
    int *idx = localparams.access(name);
    if(idx) return *idx;
    int n = localparams.numelems;
    localparams[newstring(name)] = n; // callers may pass transient names, the table keeps its own copy
    return n;
}

static int addlocalparam(Shader &s, const char *name, int loc, int size, GLenum format)
{
    int idx = getlocalparam(name);
    if(idx >= s.localparamremap.length())
    {
        int n = idx + 1 - s.localparamremap.length();
        memset(s.localparamremap.pad(n), 0xFF, n);
    }
    s.localparamremap[idx] = s.localparams.length();

    LocalShaderParamState &l = s.localparams.add();
    l.name = name;
    l.loc = loc;
    l.size = size;
    l.format = format;
    return idx;
}

static GlobalShaderParamUse *addglobalparam(Shader &s, GlobalShaderParamState *param, int loc, int size, GLenum format)
{
    GlobalShaderParamUse &g = s.globalparams.add();
    g.param = param;
    g.version = -2;
    g.loc = loc;
    g.size = size;
    g.format = format;
    return &g;
}

// shaders linked before this global existed took a uniform of its name as a local, so they follow the global from now on,
// as a shader linked later would, rather than which map drew what first deciding whether they ever get its value
static void bindnewglobalparam(GlobalShaderParamState *param)
{
    int *idx = localparams.access(param->name);
    if(!idx) return;
    enumerate(shaders, Shader, s,
    {
        if(!s.localparamremap.inrange(*idx)) continue;
        uchar remap = s.localparamremap[*idx];
        if(!s.localparams.inrange(remap)) continue;
        const LocalShaderParamState &l = s.localparams[remap];
        addglobalparam(s, param, l.loc, l.size, l.format);
        s.localparamremap[*idx] = 0xFF; // its local setters find nothing, as for any uniform named after a global
    });
}

GlobalShaderParamState *getglobalparam(const char *name)
{
    GlobalShaderParamState *param = globalparams.access(name);
    if(!param)
    {
        param = &globalparams[name];
        param->name = name;
        memset(param->buf, 0, sizeof(param->buf)); // zero until first set, as shaders that flush it before then would draw with NaN floats and -1 indices
        param->version = -1;
        bindnewglobalparam(param);
    }
    return param;
}

static void setglsluniformformat(Shader &s, const char *name, GLenum format, int size)
{
    switch(format)
    {
        case GL_FLOAT:
        case GL_FLOAT_VEC2:
        case GL_FLOAT_VEC3:
        case GL_FLOAT_VEC4:
        case GL_INT:
        case GL_INT_VEC2:
        case GL_INT_VEC3:
        case GL_INT_VEC4:
        case GL_UNSIGNED_INT:
        case GL_UNSIGNED_INT_VEC2:
        case GL_UNSIGNED_INT_VEC3:
        case GL_UNSIGNED_INT_VEC4:
        case GL_BOOL:
        case GL_BOOL_VEC2:
        case GL_BOOL_VEC3:
        case GL_BOOL_VEC4:
        case GL_FLOAT_MAT2:
        case GL_FLOAT_MAT3:
        case GL_FLOAT_MAT4:
            break;
        default:
            return;
    }
    if(!strncmp(name, "gl_", 3)) return;

    int loc = glGetUniformLocation_(s.program, name);
    if(loc < 0) return;
    loopvj(s.defaultparams) if(s.defaultparams[j].loc == loc)
    {
        s.defaultparams[j].format = format;
        return;
    }
    loopvj(s.uniformlocs) if(s.uniformlocs[j].loc == loc) return;
    loopvj(s.globalparams) if(s.globalparams[j].loc == loc) return;
    loopvj(s.localparams) if(s.localparams[j].loc == loc) return;

    name = getshaderparamname(name);
    GlobalShaderParamState *param = globalparams.access(name);
    if(param) addglobalparam(s, param, loc, size, format);
    else addlocalparam(s, name, loc, size, format);
}

static void allocglslactiveuniforms(Shader &s)
{
    GLint numactive = 0;
    glGetProgramiv_(s.program, GL_ACTIVE_UNIFORMS, &numactive);
    string name;
    loopi(numactive)
    {
        GLsizei namelen = 0;
        GLint size = 0;
        GLenum format = GL_FLOAT_VEC4;
        name[0] = '\0';
        glGetActiveUniform_(s.program, i, sizeof(name)-1, &namelen, &size, &format, name);
        if(namelen <= 0 || size <= 0) continue;
        name[clamp(int(namelen), 0, (int)sizeof(name)-2)] = '\0';
        char *brak = strchr(name, '[');
        if(brak) *brak = '\0';
        setglsluniformformat(s, name, format, size);
    }
}

void Shader::allocparams(Slot *slot)
{
    allocglslactiveuniforms(*this);
}

int GlobalShaderParamState::nextversion = 0;

void GlobalShaderParamState::resetversions()
{
    enumerate(shaders, Shader, s,
    {
        loopv(s.globalparams)
        {
            GlobalShaderParamUse &u = s.globalparams[i];
            if(u.version != u.param->version) u.version = -2;
        }
    });
    nextversion = 0;
    enumerate(globalparams, GlobalShaderParamState, g, { g.version = ++nextversion; });
    enumerate(shaders, Shader, s,
    {
        loopv(s.globalparams)
        {
            GlobalShaderParamUse &u = s.globalparams[i];
            if(u.version >= 0) u.version = u.param->version;
        }
    });
}

float *findslotparam(Slot &s, const char *name, float &pal, float &palidx, float *noval)
{
    loopv(s.params)
    {
        SlotShaderParam &param = s.params[i];
        if(!strcmp(name, param.name))
        {
            pal = param.palette;
            palidx = param.palindex;
            return param.val;
        }
    }
    if(s.shader) loopv(s.shader->defaultparams)
    {
        SlotShaderParamState &param = s.shader->defaultparams[i];
        if(!strcmp(name, param.name))
        {
            pal = param.palette;
            palidx = param.palindex;
            return param.val;
        }
    }
    return noval;
}

float *findslotparam(VSlot &s, const char *name, float &pal, float &palidx, float *noval)
{
    loopv(s.params)
    {
        SlotShaderParam &param = s.params[i];
        if(!strcmp(name, param.name))
        {
            pal = param.palette;
            palidx = param.palindex;
            return param.val;
        }
    }
    return findslotparam(*s.slot, name, pal, palidx, noval);
}

static inline void setslotparam(SlotShaderParamState &l, const float *val)
{
    switch(l.format)
    {
        case GL_BOOL:
        case GL_FLOAT:      glUniform1fv_(l.loc, 1, val); break;
        case GL_BOOL_VEC2:
        case GL_FLOAT_VEC2: glUniform2fv_(l.loc, 1, val); break;
        case GL_BOOL_VEC3:
        case GL_FLOAT_VEC3: glUniform3fv_(l.loc, 1, val); break;
        case GL_BOOL_VEC4:
        case GL_FLOAT_VEC4: glUniform4fv_(l.loc, 1, val); break;
        case GL_INT:      glUniform1i_(l.loc, int(val[0])); break;
        case GL_INT_VEC2: glUniform2i_(l.loc, int(val[0]), int(val[1])); break;
        case GL_INT_VEC3: glUniform3i_(l.loc, int(val[0]), int(val[1]), int(val[2])); break;
        case GL_INT_VEC4: glUniform4i_(l.loc, int(val[0]), int(val[1]), int(val[2]), int(val[3])); break;
        case GL_UNSIGNED_INT:      glUniform1ui_(l.loc, uint(val[0])); break;
        case GL_UNSIGNED_INT_VEC2: glUniform2ui_(l.loc, uint(val[0]), uint(val[1])); break;
        case GL_UNSIGNED_INT_VEC3: glUniform3ui_(l.loc, uint(val[0]), uint(val[1]), uint(val[2])); break;
        case GL_UNSIGNED_INT_VEC4: glUniform4ui_(l.loc, uint(val[0]), uint(val[1]), uint(val[2]), uint(val[3])); break;
    }
}

#define SETSLOTPARAM(l, mask, i, val) do { \
    if(!(mask&(1<<i))) { \
        mask |= 1<<i; \
        setslotparam(l, val); \
    } \
} while(0)

#define SETSLOTPARAMS(slotparams) \
    loopv(slotparams) \
    { \
        SlotShaderParam &p = slotparams[i]; \
        if(!defaultparams.inrange(p.loc)) continue; \
        SlotShaderParamState &l = defaultparams[p.loc]; \
        SETSLOTPARAM(l, unimask, p.loc, p.val); \
    }
#define SETDEFAULTPARAMS \
    loopv(defaultparams) \
    { \
        SlotShaderParamState &l = defaultparams[i]; \
        SETSLOTPARAM(l, unimask, i, l.val); \
    }

void Shader::setslotparams(Slot &slot)
{
    uint unimask = 0;
    SETSLOTPARAMS(slot.params)
    SETDEFAULTPARAMS
}

void Shader::setslotparams(Slot &slot, VSlot &vslot)
{
    uint unimask = 0;
    if(vslot.slot == &slot)
    {
        SETSLOTPARAMS(vslot.params)
        SETSLOTPARAMS(slot.params)
        SETDEFAULTPARAMS
    }
    else
    {
        SETSLOTPARAMS(slot.params)
        loopv(defaultparams)
        {
            SlotShaderParamState &l = defaultparams[i];
            float pal = 0, palidx = 0;
            SETSLOTPARAM(l, unimask, i, l.flags&SlotShaderParam::REUSE ? findslotparam(vslot, l.name, pal, palidx, l.val) : l.val);
        }
    }
}

static vector<Shader *> shaderqueue; // those asked for and not finished yet
extern bool hasparallelshaders;
VAR(0, parallelshaders, 0, 1, 1); // 0 has them compiled one by one as if the driver couldn't do it by itself

static inline bool compilesparallel() { return hasparallelshaders && parallelshaders; }

#ifndef GL_COMPLETION_STATUS_KHR
#define GL_COMPLETION_STATUS_KHR 0x91B1
#endif

void Shader::bindprograms()
{
    if(this == lastshader || !loaded()) return;
    if(build != SHADER_BUILT && !finish())
    { // so there's always one in use
        if(nullshader && nullshader != this) nullshader->bindprograms();
        return;
    }
    glUseProgram_(program);
    lastshader = this;
}

// has it compiled before it's drawn with, which would otherwise wait for it
void Shader::ask()
{
    if(build != SHADER_UNBUILT || !loaded()) return;
    build = SHADER_ASKED;
    shaderqueue.add(this);
    if(assetsloading.scopes && compilesparallel()) start(); // so the driver gets on with it during the rest of the load
}

vector<Shader *> *askedshaders = NULL; // takes note of what's asked for and isn't there yet

void askshader(Shader *s)
{
    if(!s || !s->loaded()) return;
    s->ask();
    if(askedshaders && s->build != SHADER_BUILT && askedshaders->find(s) < 0) askedshaders->add(s);
}

// its own shader object, or that of the variant it shares one with
GLuint Shader::getobj(bool vs)
{
    GLuint &obj = vs ? vsobj : psobj;
    if(obj) return obj;
    const char *str = vs ? vsstr : psstr;
    Shader *reuse = vs ? reusevs : reuseps;
    if(str) obj = compileglslshader(vs ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER, str);
    else if(reuse && !reuse->invalid()) obj = reuse->getobj(vs);
    return obj;
}

void Shader::start()
{
    if(build >= SHADER_STARTED || !loaded()) return;
    loadtimer timer(LOADTIME_SHADER, name);
    build = SHADER_STARTED;
    getobj(true);
    getobj(false);
    linkglslprogram(*this);
}

// whether finishing it wouldn't wait for the driver
bool Shader::compiled() const
{
    if(build != SHADER_STARTED || !program || !compilesparallel()) return build >= SHADER_STARTED;
    GLint done = GL_TRUE;
    glGetProgramiv_(program, GL_COMPLETION_STATUS_KHR, &done);
    return done != GL_FALSE;
}

bool Shader::finish()
{
    if(build == SHADER_BUILT) return program != 0;
    if(!loaded()) return false;
    loadtimer timer(LOADTIME_SHADER, name);
    start();
    bool vsgood = !vsstr || checkglslshader(GL_VERTEX_SHADER, vsobj, vsstr, name),
         psgood = !psstr || checkglslshader(GL_FRAGMENT_SHADER, psobj, psstr, name);
    if(vsgood && psgood) setupglslprogram(*this);
    else if(program)
    {
        glDeleteProgram_(program);
        program = 0;
    }
    build = SHADER_BUILT;
    if(!program) type |= SHADER_INVALID;
    return program != 0;
}

VAR(IDF_PERSIST, shadersahead, 1, 32, 1024); // the most shaders the driver is given to compile at a time during play

// moves on what's been asked for during play, for about this long
void updateshaders(int millis)
{
    if(shaderqueue.empty()) return;
    int start = getclockticks(), started = 0, kept = 0;
    bool parallel = compilesparallel(), stop = false;
    loopv(shaderqueue)
    {
        Shader *s = shaderqueue[i];
        if(s->build != SHADER_ASKED && s->build != SHADER_STARTED) continue; // drawn with or gone since
        if(!stop)
        {
            if(!parallel)
            { // each takes as long as it takes, so there's only one a frame
                s->finish();
                stop = true;
                continue;
            }
            if(s->build == SHADER_STARTED)
            {
                if(s->compiled())
                {
                    s->finish();
                    stop = int(getclockticks()) - start >= millis;
                    continue;
                }
                started++;
            }
            else if(started < shadersahead)
            {
                s->start();
                started++;
                stop = int(getclockticks()) - start >= millis;
            }
        }
        shaderqueue[kept++] = s;
    }
    shaderqueue.setsize(kept);
}

// waits for all that's been asked for, for the end of a load
void finishshaders()
{
    if(shaderqueue.empty()) return;
    loadstep step("Waiting for shaders");
    int total = shaderqueue.length();
    loopv(shaderqueue) if(shaderqueue[i]->build == SHADER_ASKED)
    {
        shaderqueue[i]->start();
        progress(0.01f, "Loading shader: %s", shaderqueue[i]->name);
    }
    loopv(shaderqueue)
    {
        if(shaderqueue[i]->build != SHADER_ASKED && shaderqueue[i]->build != SHADER_STARTED) continue; // some can be asked for by what the loading screen draws
        progress(min(i/float(total), 1.f), "Loading shader: %s", shaderqueue[i]->name);
        shaderqueue[i]->finish();
    }
    shaderqueue.setsize(0);
}

void Shader::cleanup(bool full)
{
    used = false;
    build = SHADER_UNBUILT;
    if(vsobj) { if(!reusevs) glDeleteShader_(vsobj); vsobj = 0; }
    if(psobj) { if(!reuseps) glDeleteShader_(psobj); psobj = 0; }
    if(program) { glDeleteProgram_(program); program = 0; }
    localparams.setsize(0);
    localparamremap.setsize(0);
    globalparams.setsize(0);
    if(standard || full)
    {
        type = SHADER_INVALID;
        DELETEA(vsstr);
        DELETEA(psstr);
        DELETEA(defer);
        variants.setsize(0);
        DELETEA(variantrows);
        defaultparams.setsize(0);
        attriblocs.setsize(0);
        fragdatalocs.setsize(0);
        uniformlocs.setsize(0);
        reusevs = reuseps = NULL;
    }
    else loopv(defaultparams) defaultparams[i].loc = -1;
    owner = NULL;
}

bool Shader::isnull(const Shader *s) { return !s; }

static void genattriblocs(Shader &s, const char *vs, const char *ps, Shader *reusevs, Shader *reuseps)
{
    static int len = strlen("//:attrib");
    string name;
    int loc;
    if(reusevs) s.attriblocs = reusevs->attriblocs;
    else while((vs = strstr(vs, "//:attrib")))
    {
        if(sscanf(vs, "//:attrib %100s %d", name, &loc) == 2)
            s.attriblocs.add(AttribLoc(getshaderparamname(name), loc));
        vs += len;
    }
}

static void genuniformlocs(Shader &s, const char *vs, const char *ps, Shader *reusevs, Shader *reuseps)
{
    static int len = strlen("//:uniform");
    string name, blockname;
    int binding, stride;
    if(reusevs) s.uniformlocs = reusevs->uniformlocs;
    else while((vs = strstr(vs, "//:uniform")))
    {
        int numargs = sscanf(vs, "//:uniform %100s %100s %d %d", name, blockname, &binding, &stride);
        if(numargs >= 3) s.uniformlocs.add(UniformLoc(getshaderparamname(name), getshaderparamname(blockname), binding, numargs >= 4 ? stride : 0));
        else if(numargs >= 1) s.uniformlocs.add(UniformLoc(getshaderparamname(name)));
        vs += len;
    }
}

Shader *newshader(int type, const char *name, const char *vs, const char *ps, bool mapdef = false, Shader *variant = NULL, int row = 0)
{
    if(Shader::lastshader)
    {
        glUseProgram_(0);
        Shader::lastshader = NULL;
    }

    Shader *exists = shaders.access(name);
    char *rname = exists ? exists->name : newstring(name);
    Shader &s = shaders[rname];
    s.name = rname;
    if(exists) s.cleanup(true); // what's left of the last one, whose objects would be taken for this one's
    s.vsstr = newstring(vs);
    s.psstr = newstring(ps);
    DELETEA(s.defer);
    s.type = type & ~(SHADER_INVALID | SHADER_DEFERRED);
    s.build = SHADER_UNBUILT;
    s.ondemand = variant ? variant->ondemand : (type&SHADER_ONDEMAND) != 0;
    s.variantshader = variant;
    s.standard = standardshaders;
    if(forceshaders) s.forced = true;
    s.mapdef = mapdef;
    s.reusevs = s.reuseps = NULL;
    if(variant)
    {
        int row = 0, col = 0;
        if(!vs[0] || sscanf(vs, "%d , %d", &row, &col) >= 1)
        {
            DELETEA(s.vsstr);
            s.reusevs = !vs[0] ? variant : variant->getvariant(col, row);
        }
        row = col = 0;
        if(!ps[0] || sscanf(ps, "%d , %d", &row, &col) >= 1)
        {
            DELETEA(s.psstr);
            s.reuseps = !ps[0] ? variant : variant->getvariant(col, row);
        }
    }
    if(variant) loopv(variant->defaultparams) s.defaultparams.add(variant->defaultparams[i]);
    else loopv(slotparams) s.defaultparams.add(slotparams[i]);
    s.attriblocs.setsize(0);
    s.uniformlocs.setsize(0);
    genattriblocs(s, vs, ps, s.reusevs, s.reuseps);
    genuniformlocs(s, vs, ps, s.reusevs, s.reuseps);
    s.fragdatalocs.setsize(0);
    if(s.reuseps) s.fragdatalocs = s.reuseps->fragdatalocs;
    else findfragdatalocs(s, s.psstr);
    // only a map's own can be expected to be wrong, and has to be known to be
    if((initshaders || mapdef) && !s.finish())
    {
        s.cleanup(true);
        if(variant) shaders.remove(rname);
        return NULL;
    }
    if(variant) variant->addvariant(row, &s);
    if(!s.ondemand) s.ask();
    return &s;
}

static const char *findglslmain(const char *s)
{
    const char *main = strstr(s, "main");
    if(!main) return NULL;
    for(; main >= s; main--) switch(*main) { case '\r': case '\n': case ';': return main + 1; }
    return s;
}

static void gengenericvariant(Shader &s, const char *sname, const char *vs, const char *ps, int row = 0)
{
    int rowoffset = 0;
    bool vschanged = false, pschanged = false;
    vector<char> vsv, psv;
    vsv.put(vs, strlen(vs)+1);
    psv.put(ps, strlen(ps)+1);

    static const int len = strlen("//:variant"), olen = strlen("override");
    for(char *vspragma = vsv.getbuf();; vschanged = true)
    {
        vspragma = strstr(vspragma, "//:variant");
        if(!vspragma) break;
        if(sscanf(vspragma + len, "row %d", &rowoffset) == 1) continue;
        memset(vspragma, ' ', len);
        vspragma += len;
        if(!strncmp(vspragma, "override", olen))
        {
            memset(vspragma, ' ', olen);
            vspragma += olen;
            char *end = vspragma + strcspn(vspragma, "\n\r");
            end += strspn(end, "\n\r");
            int endlen = strcspn(end, "\n\r");
            memset(end, ' ', endlen);
        }
    }
    for(char *pspragma = psv.getbuf();; pschanged = true)
    {
        pspragma = strstr(pspragma, "//:variant");
        if(!pspragma) break;
        if(sscanf(pspragma + len, "row %d", &rowoffset) == 1) continue;
        memset(pspragma, ' ', len);
        pspragma += len;
        if(!strncmp(pspragma, "override", olen))
        {
            memset(pspragma, ' ', olen);
            pspragma += olen;
            char *end = pspragma + strcspn(pspragma, "\n\r");
            end += strspn(end, "\n\r");
            int endlen = strcspn(end, "\n\r");
            memset(end, ' ', endlen);
        }
    }
    row += rowoffset;
    if(row < 0 || row >= MAXVARIANTROWS) return;
    int col = s.numvariants(row);
    defformatstring(varname, "<variant:%d,%d>%s", col, row, sname);
    string reuse;
    if(col) formatstring(reuse, "%d", row);
    else copystring(reuse, "");
    newshader(s.type, varname, vschanged ? vsv.getbuf() : reuse, pschanged ? psv.getbuf() : reuse, s.mapdef, &s, row);
}

static void genfogshader(vector<char> &vsbuf, vector<char> &psbuf, const char *vs, const char *ps)
{
    const char *vspragma = strstr(vs, "//:fog"), *pspragma = strstr(ps, "//:fog");
    if(!vspragma && !pspragma) return;
    static const int pragmalen = strlen("//:fog");
    const char *vsmain = findglslmain(vs), *vsend = strrchr(vs, '}');
    if(vsmain && vsend)
    {
        if(!strstr(vs, "lineardepth"))
        {
            vsbuf.put(vs, vsmain - vs);
            const char *fogparams = "\nuniform vec2 lineardepthscale;\nvarying float lineardepth;\n";
            vsbuf.put(fogparams, strlen(fogparams));
            vsbuf.put(vsmain, vsend - vsmain);
            const char *vsfog = "\nlineardepth = dot(lineardepthscale, gl_Position.zw);\n";
            vsbuf.put(vsfog, strlen(vsfog));
            vsbuf.put(vsend, strlen(vsend)+1);
        }
    }
    const char *psmain = findglslmain(ps), *psend = strrchr(ps, '}');
    if(psmain && psend)
    {
        psbuf.put(ps, psmain - ps);
        if(!strstr(ps, "lineardepth"))
        {
            const char *foginterp = "\nvarying float lineardepth;\n";
            psbuf.put(foginterp, strlen(foginterp));
        }
        const char *fogparams =
            "\nuniform vec3 fogcolor;\n"
            "uniform vec2 fogdensity;\n"
            "uniform vec4 radialfogscale;\n"
            "#define fogcoord lineardepth*length(vec3(gl_FragCoord.xy*radialfogscale.xy + radialfogscale.zw, 1.0))\n"
            "uniform vec4 hazetint;\n"
            "uniform vec3 hazetintparams;\n"
            "float hazeamount(float dist)\n"
            "{\n"
            "    float offset = dist - hazetintparams.x;\n"
            "    return clamp(offset*hazetintparams.y, 0.0, 1.0) * clamp(offset*hazetintparams.z, 0.0, 1.0) * hazetint.a;\n"
            "}\n";
        psbuf.put(fogparams, strlen(fogparams));
        psbuf.put(psmain, psend - psmain);
        const char *psdef = "\n#define FOG_COLOR ";
        // the world haze tint follows the fog, fading toward the haze colour, or out with it where the fog colour is zeroed;
        // a shader that defines HAZE_NEAR as the distance of a transparent surface in front leaves out the haze before it,
        // which that surface adds when it is lit
        const char *psfog =
            pspragma && !strncmp(pspragma+pragmalen, "rgba", 4) ?
                "\nfragcolor = mix((FOG_COLOR), fragcolor, clamp(exp2(fogcoord*-fogdensity.x)*fogdensity.y, 0.0, 1.0));\n" :
                "\nfragcolor.rgb = mix((FOG_COLOR).rgb, fragcolor.rgb, clamp(exp2(fogcoord*-fogdensity.x)*fogdensity.y, 0.0, 1.0));\n";
        const char *pshaze =
            "#ifndef HAZE_NEAR\n"
            "#define HAZE_NEAR 0.0\n"
            "#endif\n"
            "fragcolor.rgb = mix(hazetint.rgb, fragcolor.rgb, clamp((1.0 - hazeamount(-fogcoord)) / max(1.0 - hazeamount(HAZE_NEAR), 1e-3), 0.0, 1.0));\n";
        int clen = 0;
        if(pspragma)
        {
            pspragma += pragmalen;
            while(iscubealpha(*pspragma)) pspragma++;
            while(*pspragma && !iscubespace(*pspragma)) pspragma++;
            pspragma += strspn(pspragma, " \t\v\f");
            clen = strcspn(pspragma, "\r\n");
        }
        if(clen <= 0) { pspragma = "fogcolor"; clen = strlen(pspragma); }
        psbuf.put(psdef, strlen(psdef));
        psbuf.put(pspragma, clen);
        psbuf.put(psfog, strlen(psfog));
        psbuf.put(pshaze, strlen(pshaze));
        psbuf.put(psend, strlen(psend)+1);
    }
}

static void genuniformdefs(vector<char> &vsbuf, vector<char> &psbuf, const char *vs, const char *ps, Shader *variant = NULL)
{
    if(variant ? variant->defaultparams.empty() : slotparams.empty()) return;
    const char *vsmain = findglslmain(vs), *psmain = findglslmain(ps);
    if(!vsmain || !psmain) return;
    vsbuf.put(vs, vsmain - vs);
    psbuf.put(ps, psmain - ps);
    if(variant) loopv(variant->defaultparams)
    {
        defformatstring(uni, "\nuniform vec4 %s;\n", variant->defaultparams[i].name);
        vsbuf.put(uni, strlen(uni));
        psbuf.put(uni, strlen(uni));
    }
    else loopv(slotparams)
    {
        defformatstring(uni, "\nuniform vec4 %s;\n", slotparams[i].name);
        vsbuf.put(uni, strlen(uni));
        psbuf.put(uni, strlen(uni));
    }
    vsbuf.put(vsmain, strlen(vsmain)+1);
    psbuf.put(psmain, strlen(psmain)+1);
}

void setupshaders()
{
    GLint val;
    glGetIntegerv(GL_MAX_VERTEX_UNIFORM_COMPONENTS, &val);
    maxvsuniforms = val/4;
    glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_COMPONENTS, &val);
    maxfsuniforms = val/4;
    glGetIntegerv(GL_MIN_PROGRAM_TEXEL_OFFSET, &val);
    mintexoffset = val;
    glGetIntegerv(GL_MAX_PROGRAM_TEXEL_OFFSET, &val);
    maxtexoffset = val;
    mintexrectoffset = mintexoffset;
    maxtexrectoffset = maxtexoffset;

    initshaders = standardshaders = true;
    execfile("config/glsl/init.cfg");
    initshaders = standardshaders = false;

    nullshader = lookupshaderbyname("null");
    hudshader = lookupshaderbyname("hud");
    hudrectshader = lookupshaderbyname("hudrect");
    hudoutlineshader = lookupshaderbyname("hudoutline");
    hudtextshader = lookupshaderbyname("hudtext");
    hudnotextureshader = lookupshaderbyname("hudnotexture");
    hudbackgroundshader = lookupshaderbyname("hudbackground");
    if(!nullshader || !hudshader || !hudrectshader || !hudoutlineshader || !hudtextshader || !hudnotextureshader) fatal("Failed to setup shaders");

    dummyslot.shader = nullshader;
}

VAR(0, defershaders, 0, 1, 1);

void defershader(int *type, const char *name, const char *contents)
{
    Shader *exists = shaders.access(name);
    if(exists && !exists->invalid()) return;
    if(!defershaders) { execute(contents); return; }
    char *rname = exists ? exists->name : newstring(name);
    Shader &s = shaders[rname];
    s.name = rname;
    DELETEA(s.defer);
    s.defer = newstring(contents);
    s.type = SHADER_DEFERRED | (*type & ~SHADER_INVALID);
    s.standard = standardshaders;
    s.defermap = (identflags&IDF_MAP) != 0;
    int src, line, fromsrc, fromline;
    if(scriptdefinedat(contents, src, line, &fromsrc, &fromline)) { s.defsrc = src; s.defline = line; s.fromsrc = fromsrc; s.fromline = fromline; }
}
COMMAND(0, defershader, "iss");

void Shader::force()
{
    if(!deferred() || !defer) return;

    loadtimer timer(LOADTIME_SHADER, name);
    char *cmd = defer;
    defer = NULL;
    bool wasstandard = standardshaders, wasforcing = forceshaders;
    standardshaders = standard;
    forceshaders = false;
    slotparams.shrink(0);
    DOMAP(defermap, execute(cmd));
    forceshaders = wasforcing;
    standardshaders = wasstandard;
    delete[] cmd;

    if(deferred())
    {
        DELETEA(defer);
        type = SHADER_INVALID;
    }
}

int Shader::uniformlocversion()
{
    static int version = 0;
    if(++version >= 0) return version;
    version = 0;
    enumerate(shaders, Shader, s, { loopvj(s.uniformlocs) s.uniformlocs[j].version = -1; });
    return version;
}

Shader *useshaderbyname(const char *name)
{
    Shader *s = shaders.access(name);
    if(!s) return NULL;
    if(s->deferred()) s->force();
    s->forced = true;
    return s;
}
ICOMMAND(0, forceshader, "s", (const char *name), useshaderbyname(name));

Shader *shader(int type, char *name, char *vs, char *ps, bool mapdef, bool overwrite)
{
    int defsrc, defline, fromsrc, fromline; // before vs is regenerated below; a deferred shader keeps where defershader was
    bool defined = scriptdefinedat(vs, defsrc, defline, &fromsrc, &fromline);
    Shader *o = lookupshaderbyname(name);
    if(o)
    {
        if(!overwrite) return o;
        else if(o->mapdef)
        {
            if(!(identflags&IDF_MAP) && !editmode)
            {
                conoutf(colourred, "Map shader %s is only directly modifiable in editmode", o->name);
                return o;
            }
        }
        else if(mapdef)
        {
            conoutf(colourred, "Cannot override builtin shader %s with a one from the map", o->name);
            return o;
        }
        o->cleanup(true);
    }
    if(showshaders()) progress(loadprogress, "Loading shader: %s", name);
    vector<char> vsbuf, psbuf, vsbak, psbak;
#define GENSHADER(cond, body) \
    if(cond) \
    { \
        if(vsbuf.length()) { vsbak.setsize(0); vsbak.put(vs, strlen(vs)+1); vs = vsbak.getbuf(); vsbuf.setsize(0); } \
        if(psbuf.length()) { psbak.setsize(0); psbak.put(ps, strlen(ps)+1); ps = psbak.getbuf(); psbuf.setsize(0); } \
        body; \
        if(vsbuf.length()) vs = vsbuf.getbuf(); \
        if(psbuf.length()) ps = psbuf.getbuf(); \
    }
    GENSHADER(slotparams.length(), genuniformdefs(vsbuf, psbuf, vs, ps));
    GENSHADER(strstr(vs, "//:fog") || strstr(ps, "//:fog"), genfogshader(vsbuf, psbuf, vs, ps));
    Shader *s = newshader(type, name, vs, ps, mapdef);
    if(s)
    {
        if(defined) { s->defsrc = defsrc; s->defline = defline; s->fromsrc = fromsrc; s->fromline = fromline; }
        if(strstr(ps, "//:variant") || strstr(vs, "//:variant")) gengenericvariant(*s, name, vs, ps);
        s->mapdef = mapdef;
    }
    slotparams.shrink(0);
    return s;
}
ICOMMAND(0, shader, "isssi", (int *type, char *name, char *vs, char *ps, int *overwrite), shader(*type, name, vs, ps, false, *overwrite != 0));
ICOMMAND(IDF_SAFE, mapshader, "isssi", (int *type, char *name, char *vs, char *ps, int *overwrite), shader(*type, name, vs, ps, true, *overwrite != 0));

void resetmapshaders()
{
    enumerate(shaders, Shader, s, if(s.mapdef) s.cleanup(true));
}

int savemapshaders(stream *h)
{
    int mapshaders = 0;
    enumerate(shaders, Shader, s, if(s.mapdef && !(s.type&SHADER_INVALID))
    {
        h->printf("mapshader %d %s [%s] [%s]\n\n", s.type, s.name, s.vsstr, s.psstr);
        mapshaders++;
    });
    return mapshaders;
}

Shader *variantshader(int type, char *name, int row, char *vs, char *ps, int maxvariants)
{
    if(row < 0)
    {
        Shader *o = shader(type, name, vs, ps);
        return o;
    }
    else if(row >= MAXVARIANTROWS) return NULL;

    Shader *s = lookupshaderbyname(name);
    if(!s) return NULL;

    int defsrc, defline, fromsrc, fromline;
    bool defined = scriptdefinedat(vs, defsrc, defline, &fromsrc, &fromline);
    defformatstring(varname, "<variant:%d,%d>%s", s->numvariants(row), row, name);
    if(maxvariants > 0 && showshaders()) progress(min(s->variants.length() / float(maxvariants), 1.0f), "Generating shader: %s", name);
    vector<char> vsbuf, psbuf, vsbak, psbak;
    GENSHADER(s->defaultparams.length(), genuniformdefs(vsbuf, psbuf, vs, ps, s));
    GENSHADER(strstr(vs, "//:fog") || strstr(ps, "//:fog"), genfogshader(vsbuf, psbuf, vs, ps));
    Shader *v = newshader(type, varname, vs, ps, s->mapdef, s, row);
    if(v)
    {
        if(defined) { v->defsrc = defsrc; v->defline = defline; v->fromsrc = fromsrc; v->fromline = fromline; }
        if(strstr(ps, "//:variant") || strstr(vs, "//:variant")) gengenericvariant(*s, varname, vs, ps, row);
        return v;
    }
    return NULL;
}
ICOMMAND(0, variantshader, "isissi", (int *type, char *name, int *row, char *vs, char *ps, int *maxvariants), variantshader(*type, name, *row, vs, ps, *maxvariants));

void setshader(char *name)
{
    slotparams.shrink(0);
    Shader *s = shaders.access(name);
    if(!s)
    {
        conoutf(colourred, "No such shader: %s", name);
    }
    else slotshader = s;
}
COMMAND(IDF_SAFE, setshader, "s");

void resetslotshader()
{
    slotshader = NULL;
    slotparams.shrink(0);
}

void setslotshader(Slot &s)
{
    s.shader = slotshader;
    if(!s.shader)
    {
        s.shader = stdworldshader;
        return;
    }
    loopv(slotparams) s.params.add(slotparams[i]);
}

void changeslotshader(const char *name)
{
    extern Slot *defslot;
    extern bool slotedit;

    if(!slotedit || !defslot) return;

    Shader *shader = shaders.access(name);
    if(!shader)
    {
        conoutf(colourred, "No such shader: %s", name);
        return;
    }

    defslot->shader = shader;
}
COMMAND(0, changeslotshader, "s");

static void linkslotshaderparams(vector<SlotShaderParam> &params, Shader *sh, bool load)
{
    if(sh->loaded()) loopv(params)
    {
        int loc = -1;
        SlotShaderParam &param = params[i];
        loopv(sh->defaultparams)
        {
            SlotShaderParamState &dparam = sh->defaultparams[i];
            if(dparam.name==param.name)
            {
                if(param.palette != dparam.palette || param.palindex != dparam.palindex ||
                   memcmp(param.val, dparam.val, sizeof(param.val))) loc = i;
                break;
            }
        }
        param.loc = loc;
    }
    else if(load) loopv(params) params[i].loc = -1;
}

void linkslotshader(Slot &s, bool load)
{
    if(!s.shader) return;

    if(load && s.shader->deferred()) s.shader->force();

    linkslotshaderparams(s.params, s.shader, load);
}

void linkvslotshader(VSlot &s, bool load)
{
    if(!s.slot->shader) return;

    linkslotshaderparams(s.params, s.slot->shader, load);

    if(!s.slot->shader->loaded()) return;

    if(s.slot->texmask&(1<<TEX_GLOW))
    {
        static const char *paramname = getshaderparamname("glowcolor");
        float pal = 0, palidx = 0;
        const float *param = findslotparam(s, paramname, pal, palidx);
        if(param) s.glowcolor = vec(param).clamp(0, 1);
    }
}

bool shouldreuseparams(Slot &s, VSlot &p)
{
    if(!s.shader) return false;

    Shader &sh = *s.shader;
    loopv(sh.defaultparams)
    {
        SlotShaderParamState &param = sh.defaultparams[i];
        if(param.flags & SlotShaderParam::REUSE)
        {
            float pal = 0, palidx = 0;
            const float *val = findslotparam(p, param.name, pal, palidx);
            if(val && memcmp(param.val, val, sizeof(param.val)))
            {
                loopvj(s.params) if(s.params[j].name == param.name) goto notreused;
                return true;
            notreused:;
            }
        }
    }
    return false;
}

ICOMMAND(0, dumpshader, "sbi", (const char *name, int *col, int *row),
{
    Shader *s = lookupshaderbyname(name);
    FILE *l = getlogfile();
    if(!s || !l) return;
    if(*col >= 0)
    {
        s = s->getvariant(*col, *row);
        if(!s) return;
    }
    if(s->vsstr) fprintf(l, "%s:%s\n%s\n", s->name, "VS", s->vsstr);
    if(s->psstr) fprintf(l, "%s:%s\n%s\n", s->name, "FS", s->psstr);
});

ICOMMAND(IDF_SAFE, isshaderdefined, "s", (char *name), intret(lookupshaderbyname(name) ? 1 : 0));

static hashset<const char *> shaderparamnames(256);

const char *getshaderparamname(const char *name, bool insert)
{
    const char *exists = shaderparamnames.find(name, NULL);
    if(exists || !insert) return exists;
    return shaderparamnames.add(newstring(name));
}

void addslotparam(const char *name, float x, float y, float z, float w, int flags = 0, int palette = 0, int palindex = 0)
{
    if(name) name = getshaderparamname(name);
    loopv(slotparams)
    {
        SlotShaderParam &param = slotparams[i];
        if(param.name==name)
        {
            param.palette = palette;
            param.palindex = palindex;
            param.val[0] = x;
            param.val[1] = y;
            param.val[2] = z;
            param.val[3] = w;
            param.flags |= flags;
            return;
        }
    }
    SlotShaderParam param = {name, -1, flags, palette, palindex, {x, y, z, w}};
    slotparams.add(param);
}

ICOMMAND(IDF_SAFE, setuniformparam, "sfFFfii", (char *name, float *x, float *y, float *z, float *w, int *p, int *pidx), addslotparam(name, *x, *y, *z, *w, 0, *p, *pidx));
ICOMMAND(IDF_SAFE, setshaderparam, "sfFFfii", (char *name, float *x, float *y, float *z, float *w, int *p, int *pidx), addslotparam(name, *x, *y, *z, *w, 0, *p, *pidx));
ICOMMAND(0, defuniformparam, "sfFFfii", (char *name, float *x, float *y, float *z, float *w, int *p, int *pidx), addslotparam(name, *x, *y, *z, *w, 0, *p, *pidx));
ICOMMAND(0, reuseuniformparam, "sfFFfii", (char *name, float *x, float *y, float *z, float *w, int *p, int *pidx), addslotparam(name, *x, *y, *z, *w, SlotShaderParam::REUSE, *p, *pidx));

#define NUMPOSTFXBINDS 10

struct postfxtex
{
    GLuint id;
    int scale, used;

    postfxtex() : id(0), scale(0), used(-1) {}
};
vector<postfxtex> postfxtexs;
int postfxbinds[NUMPOSTFXBINDS];
GLuint postfxfb = 0;
int postfxw = 0, postfxh = 0;

struct postfxpass
{
    Shader *shader;
    vec4 params;
    uint inputs, freeinputs;
    int outputbind, outputscale;

    postfxpass() : shader(NULL), inputs(1), freeinputs(1), outputbind(0), outputscale(0) {}
};
vector<postfxpass> postfxpasses;

static int allocatepostfxtex(int scale)
{
    loopv(postfxtexs)
    {
        postfxtex &t = postfxtexs[i];
        if(t.scale==scale && t.used < 0) return i;
    }
    postfxtex &t = postfxtexs.add();
    t.scale = scale;
    glGenTextures(1, &t.id);
    createtexture(t.id, max(postfxw>>scale, 1), max(postfxh>>scale, 1), NULL, 3, 1, GL_RGB, GL_TEXTURE_RECTANGLE);
    return postfxtexs.length()-1;
}

void cleanuppostfx(bool fullclean)
{
    if(fullclean && postfxfb)
    {
        glDeleteFramebuffers_(1, &postfxfb);
        postfxfb = 0;
    }

    loopv(postfxtexs) glDeleteTextures(1, &postfxtexs[i].id);
    postfxtexs.shrink(0);

    postfxw = 0;
    postfxh = 0;
}

GLuint setuppostfx(int w, int h, GLuint outfbo)
{
    if(postfxpasses.empty()) return outfbo;

    if(postfxw != w || postfxh != h)
    {
        cleanuppostfx(false);
        postfxw = w;
        postfxh = h;
    }

    loopi(NUMPOSTFXBINDS) postfxbinds[i] = -1;
    loopv(postfxtexs) postfxtexs[i].used = -1;

    if(!postfxfb) glGenFramebuffers_(1, &postfxfb);
    glBindFramebuffer_(GL_FRAMEBUFFER, postfxfb);
    int tex = allocatepostfxtex(0);
    glFramebufferTexture2D_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_RECTANGLE, postfxtexs[tex].id, 0);
    bindgdepth();

    postfxbinds[0] = tex;
    postfxtexs[tex].used = 0;

    return postfxfb;
}

void renderpostfx(GLuint outfbo)
{
    if(postfxpasses.empty()) return;

    timer *postfxtimer = begintimer("Post FX");
    loopv(postfxpasses)
    {
        postfxpass &p = postfxpasses[i];

        int tex = -1;
        if(!postfxpasses.inrange(i+1))
        {
            glBindFramebuffer_(GL_FRAMEBUFFER, outfbo);
        }
        else
        {
            tex = allocatepostfxtex(p.outputscale);
            glFramebufferTexture2D_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_RECTANGLE, postfxtexs[tex].id, 0);
        }

        int w = tex >= 0 ? max(postfxw>>postfxtexs[tex].scale, 1) : postfxw,
            h = tex >= 0 ? max(postfxh>>postfxtexs[tex].scale, 1) : postfxh;
        glViewport(0, 0, w, h);
        p.shader->set();
        LOCALPARAM(params, p.params);
        int tw = w, th = h, tmu = 0;
        loopj(NUMPOSTFXBINDS) if(p.inputs&(1<<j) && postfxbinds[j] >= 0)
        {
            if(!tmu)
            {
                tw = max(postfxw>>postfxtexs[postfxbinds[j]].scale, 1);
                th = max(postfxh>>postfxtexs[postfxbinds[j]].scale, 1);
            }
            else glActiveTexture_(GL_TEXTURE0 + tmu);
            glBindTexture(GL_TEXTURE_RECTANGLE, postfxtexs[postfxbinds[j]].id);
            ++tmu;
        }
        if(tmu) glActiveTexture_(GL_TEXTURE0);
        screenquad(tw, th);

        loopj(NUMPOSTFXBINDS) if(p.freeinputs&(1<<j) && postfxbinds[j] >= 0)
        {
            postfxtexs[postfxbinds[j]].used = -1;
            postfxbinds[j] = -1;
        }
        if(tex >= 0)
        {
            if(postfxbinds[p.outputbind] >= 0) postfxtexs[postfxbinds[p.outputbind]].used = -1;
            postfxbinds[p.outputbind] = tex;
            postfxtexs[tex].used = p.outputbind;
        }
    }
    endtimer(postfxtimer);
}

static bool addpostfx(const char *name, int outputbind, int outputscale, uint inputs, uint freeinputs, const vec4 &params)
{
    if(!*name) return false;
    Shader *s = useshaderbyname(name);
    if(!s)
    {
        conoutf(colourred, "No such postfx shader: %s", name);
        return false;
    }
    postfxpass &p = postfxpasses.add();
    p.shader = s;
    p.outputbind = outputbind;
    p.outputscale = outputscale;
    p.inputs = inputs;
    p.freeinputs = freeinputs;
    p.params = params;
    return true;
}

void clearpostfx()
{
    postfxpasses.shrink(0);
    cleanuppostfx(false);
}
COMMAND(0, clearpostfx, "");

ICOMMAND(0, addpostfx, "siisffff", (char *name, int *bind, int *scale, char *inputs, float *x, float *y, float *z, float *w),
{
    int inputmask = inputs[0] ? 0 : 1;
    int freemask = inputs[0] ? 0 : 1;
    bool freeinputs = true;
    for(; *inputs; inputs++)
    {
        if(isdigit(*inputs))
        {
            inputmask |= 1<<(*inputs-'0');
            if(freeinputs) freemask |= 1<<(*inputs-'0');
        }
        else if(*inputs=='+') freeinputs = false;
        else if(*inputs=='-') freeinputs = true;
    }
    inputmask &= (1<<NUMPOSTFXBINDS)-1;
    freemask &= (1<<NUMPOSTFXBINDS)-1;
    addpostfx(name, clamp(*bind, 0, NUMPOSTFXBINDS-1), max(*scale, 0), inputmask, freemask, vec4(*x, *y, *z, *w));
});

ICOMMAND(0, setpostfx, "sffff", (char *name, float *x, float *y, float *z, float *w),
{
    clearpostfx();
    if(name[0]) addpostfx(name, 0, 0, 1, 1, vec4(*x, *y, *z, *w));
});

// a program is only used once something has been drawn with it
void countshaders(int &programs, int &used)
{
    enumerate(shaders, Shader, s,
    {
        if(!s.program) continue;
        programs++;
        if(s.used) used++;
    });
}

void cleanupshaders()
{
    cleanuppostfx(true);
    forgetwornshaders();

    loadedshaders = false;
    nullshader = hudshader = hudrectshader = hudoutlineshader = hudnotextureshader = NULL;
    enumerate(shaders, Shader, s, s.cleanup());
    Shader::lastshader = NULL;
    glUseProgram_(0);
}

void reloadshaders()
{
    loadshaders();
    linkslotshaders();
    enumerate(shaders, Shader, s,
    {
        if(!s.standard && s.loaded() && !s.variantshader)
        {
            progress(0, "Loading shader: %s", s.name);
            if(!s.finish()) s.cleanup(true);
            loopv(s.variants)
            {
                Shader *v = s.variants[i];
                if((v->reusevs && v->reusevs->invalid()) ||
                   (v->reuseps && v->reuseps->invalid()) ||
                   !v->finish())
                    v->cleanup(true);
            }
        }
        if(s.forced && s.deferred()) s.force();
    });
}

void resetshaders()
{
    clearchanges(CHANGE_SHADERS);
    resettingshaders = true;

    cleanuplights();
    aurasurf.destroy();
    hazesurf.destroy();
    cleanupmodels();
    cleanupshaders();
    setupshaders();
    initgbuffer();
    reloadshaders();
    resettingshaders = false;
    allchanged(true);
    finishscene();
    GLERROR;
}
COMMAND(0, resetshaders, "");

FVAR(0, blursigma, 0.005f, 0.5f, 2.0f);

void setupblurkernel(int radius, float *weights, float *offsets, int stride)
{
    if(radius<1 || radius>MAXBLURRADIUS) return;
    float sigma = blursigma*2*radius, total = 1.0f/sigma;
    weights[0] = total;
    offsets[0] = 0;
    // rely on bilinear filtering to sample 2 pixels at once
    // transforms a*X + b*Y into (u+v)*[X*u/(u+v) + Y*(1 - u/(u+v))]
    loopi(radius)
    {
        float weight1 = exp(-((2*i)*(2*i)) / (2*sigma*sigma)) / sigma,
              weight2 = exp(-((2*i+1)*(2*i+1)) / (2*sigma*sigma)) / sigma,
              scale = weight1 + weight2,
              offset = 2*i*stride+1 + weight2 / scale;
        weights[i+1] = scale;
        offsets[i+1] = offset;
        total += 2*scale;
    }
    loopi(radius+1) weights[i] /= total;
    for(int i = radius+1; i <= MAXBLURRADIUS; i++) weights[i] = offsets[i] = 0;
}

void setblurshader(int pass, int size, int radius, float *weights, float *offsets, GLenum target, bool alpha)
{
    if(radius<1 || radius>MAXBLURRADIUS) return;
    static Shader *blurshader[MAXBLURRADIUS][2], *blurrectshader[MAXBLURRADIUS][2];
    static bool blurinit = false;
    if(!blurinit)
    {
        loopk(MAXBLURRADIUS) 
        {
            blurshader[k][0] = blurshader[k][1] = NULL;
            blurrectshader[k][0] = blurrectshader[k][1] = NULL;
        }
        blurinit = true;
    }
    Shader *&s = (target == GL_TEXTURE_RECTANGLE ? blurrectshader : blurshader)[radius-1][pass];
    if(!s)
    {
        defformatstring(name, "blur%s%c%d%s", alpha ? "alpha" : "", 'x'+pass, radius, target == GL_TEXTURE_RECTANGLE ? "rect" : "");
        s = lookupshaderbyname(name);
    }
    if(!s) return;
    s->set();
    LOCALPARAMV(weights, weights, radius+1);
    float scaledoffsets[MAXBLURRADIUS+1];
    loopk(radius+1) scaledoffsets[k] = offsets[k]/size;
    LOCALPARAMV(offsets, scaledoffsets, radius+1);
}

// has the ones that blur by this much compiled for a load
void askblurshaders(int radius)
{
    if(radius < 1 || radius > MAXBLURRADIUS) return;
    loopi(2)
    {
        defformatstring(name, "blur%c%drect", 'x' + i, radius);
        if(Shader *s = useshaderbyname(name)) s->ask();
    }
}
