#include <climits> // For INT_MAX

VAR(IDF_PERSIST, fullbrightmodels, 0, 0, 200);
VAR(0, testtags, 0, 0, 1);
VARF(0, dbgcolmesh, 0, 0, 1,
{
    extern void cleanupmodels();
    cleanupmodels();
});

VAR(IDF_PERSIST, windmodels, 0, 1, 1);

#define MDLLODREFPIXEL 0.0012414f // the world units a pixel covers one unit away at 1080p and 100 degrees across, which distances in mdllod were tuned for

struct animmodel : model
{
    struct animspec
    {
        int frame, range;
        float speed;
        int priority;
    };

    struct animpos
    {
        int anim, fr1, fr2;
        float t;

        void setframes(const animinfo &info)
        {
            anim = info.anim;
            if(info.range<=1)
            {
                fr1 = 0;
                fr2 = 0;
                t = 0;
            }
            else
            {
                int time = info.anim&ANIM_SETTIME ? info.basetime : lastmillis-info.basetime;
                fr1 = (int)(time/info.speed); // round to full frames
                t = (time-fr1*info.speed)/info.speed; // progress of the frame, value from 0.0f to 1.0f
            }
            if(info.anim&ANIM_LOOP)
            {
                fr1 = fr1%info.range+info.frame;
                fr2 = fr1+1;
                if(fr2>=info.frame+info.range) fr2 = info.frame;
            }
            else
            {
                fr1 = min(fr1, info.range-1)+info.frame;
                fr2 = min(fr1+1, info.frame+info.range-1);
            }
            if(info.anim&ANIM_REVERSE)
            {
                fr1 = (info.frame+info.range-1)-(fr1-info.frame);
                fr2 = (info.frame+info.range-1)-(fr2-info.frame);
            }
        }

        bool operator==(const animpos &a) const { return fr1==a.fr1 && fr2==a.fr2 && (fr1==fr2 || t==a.t); }
        bool operator!=(const animpos &a) const { return fr1!=a.fr1 || fr2!=a.fr2 || (fr1!=fr2 && t!=a.t); }
    };

    struct part;

    struct animstate
    {
        part *owner;
        animpos cur, prev;
        float interp;

        bool operator==(const animstate &a) const { return cur==a.cur && (interp<1 ? interp==a.interp && prev==a.prev : a.interp>=1); }
        bool operator!=(const animstate &a) const { return cur!=a.cur || (interp<1 ? interp!=a.interp || prev!=a.prev : a.interp<1); }
    };

    struct linkedpart;
    struct mesh;

    struct shaderparams
    {
        float spec, gloss, glow, glowdelta, glowpulse, fullbright, envmapmin, envmapmax, scrollu, scrollv, spinuv, alphatest, blend, matsplit, wind, windbend, windlean;
        vec color;
        int material1, material2, material3, blendmode;

        shaderparams() : spec(1.0f), gloss(1), glow(3.0f), glowdelta(0), glowpulse(0), fullbright(0), envmapmin(0), envmapmax(0), scrollu(0), scrollv(0), spinuv(0),
            alphatest(0.9f), blend(1.0f),
            matsplit(-1.0f), wind(-1.0f), windbend(1.0f), windlean(1.0f), color(1, 1, 1), material1(1), material2(0), material3(0), blendmode(MDL_BLEND_TEST) {}
    };

    struct shaderparamskey
    {
        static hashtable<shaderparams, shaderparamskey> keys;
        static int firstversion, lastversion;

        int version;

        shaderparamskey() : version(-1) {}

        bool checkversion()
        {
            if(version >= firstversion) return true;
            version = lastversion;
            if(++lastversion <= 0)
            {
                enumerate(keys, shaderparamskey, key, key.version = -1);
                firstversion = 0;
                lastversion = 1;
                version = 0;
            }
            return false;
        }

        static inline void invalidate()
        {
            firstversion = lastversion;
        }
    };

    struct skin : shaderparams
    {
        enum
        {
            ALLOW_MIXER     = 1<<1,
            ENABLE_MIXER    = 1<<2,
            INHERIT_MIXER   = 1<<3,
            DOUBLE_SIDED    = 1<<4,
            DITHER          = 1<<5,
            CULL_FACE       = 1<<6,
            CULL_AURA       = 1<<7
        };

        part *owner;
        Texture *tex, *decal, *masks, *envmap, *normalmap, *mixer;
        Shader *shader, *rsmshader;
        int flags;
        shaderparamskey *key;

        skin() : owner(0), tex(notexture), decal(NULL), masks(notexture), envmap(NULL), normalmap(NULL), mixer(NULL), shader(NULL),
            rsmshader(NULL), flags(CULL_FACE|CULL_AURA), key(NULL) {}

        inline bool firstmodel(const animstate *as) const
        {
            return owner->model->parts[0]->index >= 0 && owner->model->parts[0]->index < owner->numanimparts && owner->model == as->owner->model;
        }

        bool masked() const { return masks != notexture; }
        bool envmapped() const { return envmapmax>0; }
        bool bumpmapped() const { return normalmap != NULL; }
        bool alphatested() const
        {
            if(tex->loading && !tex->bpp) finishtexture(tex); // the choices made from this last, and most images say what they have in their header
            return alphatest > 0 && tex->type&Texture::ALPHA && blendmode == MDL_BLEND_TEST;
        }
        bool alphablended() const { return blendmode == MDL_BLEND_ALPHA || blend < 1.0f; }
        bool dithered() const { return (flags&DITHER) != 0; }
        bool decaled() const { return decal != NULL; }

        bool mixed() const { return (flags&ENABLE_MIXER) != 0; }

        // what's being drawn may override the skin's own mixer where the skin allows it
        inline Texture *mixertex(const modelstate *state, const animstate *as) const
        {
            if(!(flags&ALLOW_MIXER) || !state || !state->mixer || state->mixer == notexture) return mixer;
            if((state->flags&MDL_NOMIXER || !(flags&INHERIT_MIXER)) && !firstmodel(as)) return mixer;
            return state->mixer;
        }

        bool shouldcullface() const { return flags&CULL_FACE && (drawtex != DRAWTEX_AURA || flags&CULL_AURA); }
        bool doublesided() const { return (flags&DOUBLE_SIDED) != 0; }

        void setkey()
        {
            key = &shaderparamskey::keys[*this];
        }

        void setshaderparams(mesh &m, const animstate *as, bool skinned = true)
        {
            // before the key check, as skins with the same params can be on models with different wind
            if(owner->model->wind) LOCALPARAMF(windmesh, wind < 0 ? owner->model->wind : wind, windbend, windlean);

            if(Shader::lastshader && key)
            {
                if(key->checkversion() && 
                   Shader::lastshader->owner == key && 
                   as && as->owner && as->owner->model && 
                   as->owner->model->parts.length() > 0 && 
                   as->owner->model->parts[0] == owner) return;
                
                Shader::lastshader->owner = key;
            }

            LOCALPARAMF(texscroll, scrollu*lastmillis/1000.0f, scrollv*lastmillis/1000.0f, spinuv*lastmillis/1000.0f);
            if(alphatested()) LOCALPARAMF(alphatest, alphatest);

            // a negative colour takes the instance's own, its alpha always scales by the skin's blend
            LOCALPARAMF(mdlcolorparams, color.r, color.g, color.b, blend);

            // which of the instance's colours the grayscale mask's three take, where the mixer and aura masks take all four in order
            LOCALPARAMF(materialslots, min(material1, int(MAXMDLMATERIALS)), min(material2, int(MAXMDLMATERIALS)), min(material3, int(MAXMDLMATERIALS)));
            if(matsplit > 0.0f)
            {
                float splitv = clamp(matsplit, 0.0f, 0.5f), splitc = 1.0f - splitv;
                LOCALPARAMF(matsplit, splitv, splitc, 1.0f / splitv, 1.0f / ((splitc - splitv) * 0.5f));
            }
            else LOCALPARAMF(matsplit, 0, 0, 0, 0);

            if(!skinned) return;

            LOCALPARAMF(fullbright, fullbright ? 0.0f : 1.0f, fullbright); // 1 takes the instance's fullbright in place of the skin's

            float curglow = glow;
            if(glowpulse > 0)
            {
                float curpulse = lastmillis*glowpulse;
                curpulse -= floor(curpulse);
                curglow += glowdelta*2*fabs(curpulse - 0.5f);
            }

            LOCALPARAMF(maskscale, spec, gloss, curglow);
            if(envmapped()) LOCALPARAMF(envmapscale, envmapmin-envmapmax, envmapmax);
        }

        Shader *loadrsmshader()
        {
            if(rsmshader) return rsmshader;

            string opts;
            int optslen = 0;
            if(alphatested()) opts[optslen++] = 'a';
            if(doublesided()) opts[optslen++] = 'c';
            opts[optslen++] = '\0';

            defformatstring(name, "rsmmodel%s", opts);
            rsmshader = generateshader(name, "rsmmodelshader \"%s\"", opts);
            return rsmshader;
        }

        Shader *loadshader(bool force = false)
        {
            #define DOMODELSHADER(name, body) \
                do { \
                    static Shader *name##shader = NULL; \
                    if(!name##shader) name##shader = useshaderbyname(#name); \
                    body; \
                } while(0)
            #define LOADMODELSHADER(name) DOMODELSHADER(name, return name##shader)
            #define SETMODELSHADER(m, name) DOMODELSHADER(name, (m).setshader(name##shader))

            if(shadowmapping == SM_REFLECT) return loadrsmshader();

            if(!force && shader) return shader;
            checktextures();

            string opts;
            int optslen = 0;
            if(alphatested())
            {
                opts[optslen++] = 'a';
                if(dithered()) opts[optslen++] = 'u';
            }
            else if(alphablended()) opts[optslen++] = 'A';
            if(owner->model->wind) opts[optslen++] = 'w';
            if(decaled()) opts[optslen++] = decal->type&Texture::ALPHA ? 'D' : 'd';
            if(bumpmapped()) opts[optslen++] = 'n';
            if(masked() || envmapped()) opts[optslen++] = 'm';
            if(envmapped()) opts[optslen++] = 'e';
            if(mixed()) opts[optslen++] = 'x';
            if(doublesided()) opts[optslen++] = 'c';
            opts[optslen++] = '\0';

            defformatstring(name, "model%s", opts);
            shader = generateshader(name, "modelshader \"%s\"", opts);
            return shader;
        }

        void cleanup()
        {
            if(shader && shader->standard) shader = NULL;
        }

        // what could only be told once they had loaded
        void checktextures()
        {
            Texture **texs[] = { &tex, &decal, &masks, &normalmap, &mixer };
            loopi(int(sizeof(texs)/sizeof(texs[0])))
            {
                Texture *&t = *texs[i];
                if(!t) continue;
                if(!t->bpp) finishtexture(t);
                if(texturebroken(t)) t = notexture;
            }
            if(alphatested()) tex->maskused = true; // rays go through its holes, and making the mask during play holds up a frame
            if(!mixer || (mixer->freed && !mixer->bpp) || (mixer != notexture && mixer->bpp > 2)) return;
            if(mixer != notexture) conoutf(colourred, "Error: %s mixer needs an RGBA texture: %s", owner->model->name, mixer->name);
            mixer = NULL;
            flags &= ~ENABLE_MIXER;
        }

        void wanttextures()
        {
            Texture *texs[] = { tex, decal, masks, envmap, normalmap, mixer };
            loopi(int(sizeof(texs)/sizeof(texs[0]))) if(texs[i])
            {
                if(texs[i] == envmap) wanttexture(texs[i]);
                else texs[i]->wanted = assetworld; // brought back if it's drawn
            }
        }

        void askskins()
        {
            Texture *texs[] = { tex, masks, normalmap, decal, mixer };
            loopi(int(sizeof(texs)/sizeof(texs[0]))) if(texs[i]) texs[i]->asked = getclockticks();
        }

        void measureskins(float pixels, Texture *drawnmixer)
        {
            Texture *texs[] = { tex, masks, normalmap, decal, mixer, flags&ALLOW_MIXER ? drawnmixer : NULL };
            loopi(int(sizeof(texs)/sizeof(texs[0]))) if(texs[i]) needtexels(texs[i], pixels);
        }

        bool requestskins(int priority, bool map)
        {
            Texture *texs[] = { tex, masks, normalmap, decal, mixer };
            bool ready = true;
            loopi(int(sizeof(texs)/sizeof(texs[0]))) if(texs[i])
            {
                if(!requesttexture(texs[i], priority)) ready = false;
                if(map) requestmaptexture(texs[i]);
            }
            return ready;
        }

        void needskin()
        {
            if(alphatested()) tex->maskused = true;
        }

        // a part that only looks like it's spinning, which one that's stopped doesn't show
        bool stopped(const modelstate *state) const { return state && state->flags&MDL_STILL && alphablended() && (scrollu || scrollv || spinuv); }

        // scenery that can be seen through isn't drawn until its skin is there, as what stands in for it would hide what's behind
        bool hidden() const
        {
            if(!tex->loading && !tex->freed) return false;
            return alphatested() && owner->model->isscenery() && texturepending(tex);
        }

        void preloadBIH()
        {
            if(alphatested()) loadalphamask(tex);
        }

        // has what a mesh can be drawn with compiled, of which scenery that isn't see-through only needs some
        void askshaders(mesh &m)
        {
            #define ASKMODELSHADER(shader, row) do { if(Shader *s = shader) if(Shader *v = m.meshshader(s, row)) askshader(v); } while(0)
            #define ASKNOSKINSHADER(type) ASKMODELSHADER(useshaderbyname(alphatested() && owner->model->alphashadow ? \
                (owner->model->wind ? "wind" type : "alpha" type) : (owner->model->wind ? "windsolid" type : type)), 0)

            ASKMODELSHADER(loadshader(), 0);
            ASKNOSKINSHADER("shadowmodel");
            if(owner->model->scenery)
            {
                if(useradiancehints()) ASKMODELSHADER(loadrsmshader(), 0);
                if(!owner->model->faded && !owner->model->alphablended()) return;
            }
            ASKMODELSHADER(loadshader(), 1);
            ASKNOSKINSHADER("auramodel");
            ASKNOSKINSHADER("transdepthmodel");
        }

        void setshader(mesh &m, const animstate *as, bool force = false)
        {
            m.setshader(loadshader(force), transparentlayer ? 1 : 0);
        }

        void bind(mesh &b, const animstate *as, modelstate *state)
        {
            if(shouldcullface())
            {
                if(!enablecullface) { glEnable(GL_CULL_FACE); enablecullface = true; }
            }
            else if(enablecullface) { glDisable(GL_CULL_FACE); enablecullface = false; }
            setfrontface(mirrored);

            if(as->cur.anim&ANIM_NOSKIN)
            {
                if(transdepthmodels)
                {
                    if(alphatested() && owner->model->alphashadow)
                    {
                        if(tex != lasttex)
                        {
                            settexture(tex);
                            lasttex = tex;
                        }

                        if(owner->model->wind) SETMODELSHADER(b, windtransdepthmodel);
                        else SETMODELSHADER(b, alphatransdepthmodel);
                    }
                    else if(owner->model->wind) SETMODELSHADER(b, windsolidtransdepthmodel);
                    else SETMODELSHADER(b, transdepthmodel);

                    setshaderparams(b, as, false);
                }
                else if(drawtex == DRAWTEX_AURA)
                {
                    if(alphatested() && owner->model->alphashadow)
                    {
                        if(tex != lasttex)
                        {
                            settexture(tex);
                            lasttex = tex;
                        }

                        if(owner->model->wind) SETMODELSHADER(b, windauramodel);
                        else SETMODELSHADER(b, alphaauramodel);
                    }
                    else if(owner->model->wind) SETMODELSHADER(b, windsolidauramodel);
                    else SETMODELSHADER(b, auramodel);

                    setshaderparams(b, as, false);
                }
                else if(alphatested() && owner->model->alphashadow)
                {
                    if(tex != lasttex)
                    {
                        settexture(tex);
                        lasttex = tex;
                    }
                    
                    if(owner->model->wind) SETMODELSHADER(b, windshadowmodel);
                    else SETMODELSHADER(b, alphashadowmodel);
                    
                    setshaderparams(b, as, false);
                }
                else if(owner->model->wind)
                {
                    SETMODELSHADER(b, windsolidshadowmodel);

                    setshaderparams(b, as, false);
                }
                else
                {
                    SETMODELSHADER(b, shadowmodel);
                }
                
                return;
            }

            int activetmu = 0;
            if(tex!=lasttex)
            {
                settexture(tex);
                lasttex = tex;
            }

            if(bumpmapped() && normalmap != lastnormalmap)
            {
                glActiveTexture_(GL_TEXTURE3);
                activetmu = 3;
                settexture(normalmap);
                lastnormalmap = normalmap;
            }

            if(decaled() && decal != lastdecal)
            {
                glActiveTexture_(GL_TEXTURE4);
                activetmu = 4;
                settexture(decal);
                lastdecal = decal;
            }

            if(masked() && masks != lastmasks)
            {
                glActiveTexture_(GL_TEXTURE1);
                activetmu = 1;
                settexture(masks);
                lastmasks = masks;
            }

            int oldflags = flags;

            Texture *curmixer = mixertex(state, as);
            if(curmixer)
            {
                flags |= ENABLE_MIXER;
                if(curmixer != lastmixer)
                {
                    glActiveTexture_(GL_TEXTURE6);
                    activetmu = 6;
                    settexture(curmixer);
                    lastmixer = curmixer;
                }
            }
            else flags &= ~ENABLE_MIXER;

            if(envmapped())
            {
                if(envmap && envmap->freed) wanttexture(envmap);
                GLuint emtex = envmap && envmap->id ? envmap->id : closestenvmaptex; // which stands in for one still loading
                if(lastenvmaptex!=emtex)
                {
                    glActiveTexture_(GL_TEXTURE2);
                    activetmu = 2;
                    glBindTexture(GL_TEXTURE_CUBE_MAP, emtex);
                    lastenvmaptex = emtex;
                }
            }

            if(activetmu != 0) glActiveTexture_(GL_TEXTURE0);
            setshader(b, as, flags != oldflags);
            setshaderparams(b, as);
        }
    };

    struct meshgroup;

    struct mesh
    {
        meshgroup *group;
        char *name;
        bool cancollide, canrender, noclip;
        float skinsize; // how wide a skin is once it's on the mesh, or below 0 if that hasn't been worked out

        mesh() : group(NULL), name(NULL), cancollide(true), canrender(true), noclip(false), skinsize(-1)
        {
        }

        virtual ~mesh()
        {
            DELETEA(name);
        }

        virtual void calcbb(vec &bbmin, vec &bbmax, const matrix4x3 &m) {}
        virtual size_t memsize() const { return 0; }
        virtual float calcskinsize() { return 0; }

        float getskinsize()
        {
            if(skinsize < 0) skinsize = calcskinsize();
            return skinsize;
        }

        // from the area of the triangles and how much of the skin they show
        template<class V, class TC, class T> static float calcskinsize(const V *verts, const TC *tcverts, int numverts, const T *tris, int numtris)
        {
            float area = 0, tcarea = 0;
            loopi(numtris)
            {
                const T &t = tris[i];
                if(max(max(int(t.vert[0]), int(t.vert[1])), int(t.vert[2])) >= numverts) continue; // some files have triangles that aren't the mesh's own
                const vec &p = verts[t.vert[0]].pos;
                area += vec().cross(vec(verts[t.vert[1]].pos).sub(p), vec(verts[t.vert[2]].pos).sub(p)).magnitude();
                vec2 tc = tcverts[t.vert[0]].tc, e1 = vec2(tcverts[t.vert[1]].tc).sub(tc), e2 = vec2(tcverts[t.vert[2]].tc).sub(tc);
                tcarea += fabs(e1.x*e2.y - e1.y*e2.x);
            }
            return tcarea > 1e-6f ? sqrtf(area/tcarea) : 1e6f; // one that shows a single spot of it has no size to go by, so it keeps everything
        }

        virtual void genBIH(BIH::mesh &m) {}
        void genBIH(skin &s, vector<BIH::mesh> &bih, const matrix4x3 &t)
        {
            BIH::mesh &m = bih.add();
            m.xform = t;
            m.tex = s.tex;
            if(canrender) m.flags |= BIH::MESH_RENDER;
            if(cancollide) m.flags |= BIH::MESH_COLLIDE;
            if(s.alphatested()) m.flags |= BIH::MESH_ALPHA;
            if(noclip) m.flags |= BIH::MESH_NOCLIP;
            if(s.shouldcullface()) m.flags |= BIH::MESH_CULLFACE;
            genBIH(m);
            while(bih.last().numtris > BIH::mesh::MAXTRIS)
            {
                BIH::mesh &overflow = bih.dup();
                overflow.tris += BIH::mesh::MAXTRIS;
                overflow.numtris -= BIH::mesh::MAXTRIS;
                bih[bih.length()-2].numtris = BIH::mesh::MAXTRIS;
            }
        }

        virtual void genshadowmesh(vector<triangle> &tris, const matrix4x3 &m) {}

        // the one setshader draws it with
        virtual Shader *meshshader(Shader *s, int row = 0) { return row ? s->pickvariant(0, row) : s; }

        virtual void setshader(Shader *s, int row = 0)
        {
            if(row) s->setvariant(0, row);
            else s->set();
        }

        struct smoothdata
        {
            vec norm;
            int next;

            smoothdata() : norm(0, 0, 0), next(-1) {}
        };

        template<class V, class T> void smoothnorms(V *verts, int numverts, T *tris, int numtris, float limit, bool areaweight)
        {
            if(!numverts) return;
            smoothdata *smooth = new smoothdata[numverts];
            hashtable<vec, int> share(numverts > 32 ? 1<<12 : 1<<8);
            loopi(numverts)
            {
                V &v = verts[i];
                int &idx = share.access(v.pos, i);
                if(idx != i) { smooth[i].next = idx; idx = i; }
            }
            loopi(numtris)
            {
                T &t = tris[i];
                int v1 = t.vert[0], v2 = t.vert[1], v3 = t.vert[2];
                vec norm;
                norm.cross(verts[v1].pos, verts[v2].pos, verts[v3].pos);
                if(!areaweight) norm.safenormalize();
                smooth[v1].norm.add(norm);
                smooth[v2].norm.add(norm);
                smooth[v3].norm.add(norm);
            }
            loopi(numverts) verts[i].norm = vec(0, 0, 0);
            loopi(numverts)
            {
                const smoothdata &n = smooth[i];
                verts[i].norm.add(n.norm);
                if(n.next >= 0)
                {
                    float vlimit = limit*n.norm.magnitude();
                    for(int j = n.next; j >= 0;)
                    {
                        const smoothdata &o = smooth[j];
                        if(n.norm.dot(o.norm) >= vlimit*o.norm.magnitude())
                        {
                            verts[i].norm.add(o.norm);
                            verts[j].norm.add(n.norm);
                        }
                        j = o.next;
                    }
                }
            }
            loopi(numverts) verts[i].norm.safenormalize();
            delete[] smooth;
        }

        template<class V, class T> void buildnorms(V *verts, int numverts, T *tris, int numtris, bool areaweight)
        {
            if(!numverts) return;
            loopi(numverts) verts[i].norm = vec(0, 0, 0);
            loopi(numtris)
            {
                T &t = tris[i];
                V &v1 = verts[t.vert[0]], &v2 = verts[t.vert[1]], &v3 = verts[t.vert[2]];
                vec norm;
                norm.cross(v1.pos, v2.pos, v3.pos);
                if(!areaweight) norm.safenormalize();
                v1.norm.add(norm);
                v2.norm.add(norm);
                v3.norm.add(norm);
            }
            loopi(numverts) verts[i].norm.safenormalize();
        }

        template<class V, class T> void buildnorms(V *verts, int numverts, T *tris, int numtris, bool areaweight, int numframes)
        {
            if(!numverts) return;
            loopi(numframes) buildnorms(&verts[i*numverts], numverts, tris, numtris, areaweight);
        }

        static inline void fixqtangent(quat &q, float bt)
        {
            static const float bias = -1.5f/65535, biasscale = sqrtf(1 - bias*bias);
            if(bt < 0)
            {
                if(q.w >= 0) q.neg();
                if(q.w > bias) { q.mul3(biasscale); q.w = bias; }
            }
            else if(q.w < 0) q.neg();
        }

        template<class V> static inline void calctangent(V &v, const vec &n, const vec &t, float bt)
        {
            matrix3 m;
            m.c = n;
            m.a = t;
            m.b.cross(m.c, m.a);
            quat q(m);
            fixqtangent(q, bt);
            v.tangent = q;
        }

        template<class V, class TC, class T> void calctangents(V *verts, TC *tcverts, int numverts, T *tris, int numtris, bool areaweight)
        {
            if(!numverts || !numtris) return;
            
            vec *tangent = new vec[2*numverts], *bitangent = tangent+numverts;
            memclear(tangent, 2*numverts);
            loopi(numtris)
            {
                const T &t = tris[i];
                const vec &e0 = verts[t.vert[0]].pos;
                vec e1 = vec(verts[t.vert[1]].pos).sub(e0), e2 = vec(verts[t.vert[2]].pos).sub(e0);

                const vec2 &tc0 = tcverts[t.vert[0]].tc,
                           &tc1 = tcverts[t.vert[1]].tc,
                           &tc2 = tcverts[t.vert[2]].tc;
                float u1 = tc1.x - tc0.x, v1 = tc1.y - tc0.y,
                      u2 = tc2.x - tc0.x, v2 = tc2.y - tc0.y;
                vec u(e2), v(e2);
                u.mul(v1).sub(vec(e1).mul(v2));
                v.mul(u1).sub(vec(e1).mul(u2));

                if(vec().cross(e2, e1).dot(vec().cross(v, u)) >= 0)
                {
                    u.neg();
                    v.neg();
                }

                if(!areaweight)
                {
                    u.safenormalize();
                    v.safenormalize();
                }

                loopj(3)
                {
                    tangent[t.vert[j]].sub(u);
                    bitangent[t.vert[j]].add(v);
                }
            }
            loopi(numverts)
            {
                V &v = verts[i];
                const vec &t = tangent[i],
                          &bt = bitangent[i];
                matrix3 m;
                m.c = v.norm;
                (m.a = t).project(m.c).safenormalize();
                m.b.cross(m.c, m.a);
                quat q(m);
                fixqtangent(q, m.b.dot(bt));
                v.tangent = q;
            }
            delete[] tangent;
        }

        template<class V, class TC, class T> void calctangents(V *verts, TC *tcverts, int numverts, T *tris, int numtris, bool areaweight, int numframes)
        {
            loopi(numframes) calctangents(&verts[i*numverts], tcverts, numverts, tris, numtris, areaweight);
        }
    };

    struct meshgroup
    {
        meshgroup *next;
        int shared; // parts using it, the last of which takes it along
        int mempass; // the last count of memory it was in
        uint key; // see animkey
        char *name;
        vector<mesh *> meshes;
        meshreader *reader; // while a worker loads it

        meshgroup() : next(NULL), shared(0), mempass(0), key(nextanimkey()), name(NULL), reader(NULL)
        {
        }

        virtual ~meshgroup()
        {
            DELETEA(name);
            meshes.deletecontents();
            DELETEP(next);
        }

        virtual void countmem(modelmem &m)
        {
            loopv(meshes) m.meshes += meshes[i]->memsize();
        }

        stream *openmesh(const char *file, const char *mode) { return reader ? reader->open(file, mode) : openfile(file, mode); }

        void mesherror(const char *fmt, ...) PRINTFARGS(2, 3)
        {
            defvformatbigstring(msg, fmt, fmt);
            if(reader) reader->error(msg);
            else conoutf(colourred, "%s", msg);
        }

        virtual bool load(const char *name, float smooth) = 0;
        virtual bool parseanim(const char *name) { return true; }
        virtual void parseadjust(const char *name, const float *v) {} // changes the animations after it
        virtual void newskeleton(const char *name, meshgroup *prev) {} // before a worker loads it, sharing the skeleton of the group before
        virtual bool claimskeleton() { return true; } // once it has been, false if there's another of that name by now

        virtual int findtag(const char *name) { return -1; }
        virtual const char *tagname(int i) { return NULL; } // NULL past the last tag
        virtual void concattagtransform(part *p, int i, const matrix4x3 &m, matrix4x3 &n) {}

        #define looprendermeshes(type, name, body) do { \
            loopv(meshes) \
            { \
                type &name = *(type *)meshes[i]; \
                if(name.canrender || dbgcolmesh) { body; } \
            } \
        } while(0)

        void calcbb(vec &bbmin, vec &bbmax, const matrix4x3 &t)
        {
            looprendermeshes(mesh, m, m.calcbb(bbmin, bbmax, t));
        }

        virtual vec *poseverts(mesh &m, float pitch, const vec &axis, int &numverts) { return NULL; } // where the bones that pitch put them

        void genBIH(vector<skin> &skins, vector<BIH::mesh> &bih, const matrix4x3 &t, modelpose *pose = NULL)
        {
            vec axis = t.transposedtransformnormal(vec(1, 0, 0)).normalize();
            if(pose && pose->flipped()) axis.neg(); // turning is reversed upside down, but not what limits it
            loopv(meshes)
            {
                int first = bih.length(), numverts = 0;
                meshes[i]->genBIH(skins[i], bih, t);
                vec *verts = pose ? poseverts(*meshes[i], pose->angle(), axis, numverts) : NULL;
                if(!verts) continue;
                pose->verts.add(verts);
                pose->numverts += numverts;
                for(int j = first; j < bih.length(); j++)
                {
                    bih[j].pos = (const uchar *)verts;
                    bih[j].posstride = sizeof(vec);
                }
            }
        }

        void genshadowmesh(vector<triangle> &tris, const matrix4x3 &t)
        {
            looprendermeshes(mesh, m, m.genshadowmesh(tris, t));
        }

        void askshaders(vector<skin> &skins)
        {
            looprendermeshes(mesh, m, if(skins.inrange(i)) skins[i].askshaders(m));
        }

        virtual uint animkey() { return key; }
        virtual bool instanceable() const { return false; } // nothing it draws differs between instances but their records
        virtual int totalframes() const { return 1; }
        bool hasframe(int i) const { return i>=0 && i<totalframes(); }
        bool hasframes(int i, int n) const { return i>=0 && i+n<=totalframes(); }
        int clipframes(int i, int n) const { return min(n, totalframes() - i); }

        virtual void cleanup() {}
        virtual void preload(part *p) {}
        virtual void render(const animstate *as, float pitch, const vec &axis, const vec &forward, modelstate *state, dynent *d, part *p) {}
        virtual void intersect(const animstate *as, float pitch, const vec &axis, const vec &forward, modelstate *state, dynent *d, part *p, const vec &o, const vec &ray) {}

        void bindpos(GLuint ebuf, GLuint vbuf, void *v, int stride, int type, int size)
        {
            if(lastebuf!=ebuf)
            {
                gle::bindebo(ebuf);
                lastebuf = ebuf;
            }
            if(lastvbuf!=vbuf)
            {
                gle::bindvbo(vbuf);
                if(!lastvbuf) gle::enablevertex();
                gle::vertexpointer(stride, v, type, size);
                lastvbuf = vbuf;
            }
        }
        void bindpos(GLuint ebuf, GLuint vbuf, vec *v, int stride) { bindpos(ebuf, vbuf, v, stride, GL_FLOAT, 3); }
        void bindpos(GLuint ebuf, GLuint vbuf, hvec4 *v, int stride) { bindpos(ebuf, vbuf, v, stride, GL_HALF_FLOAT, 4); }

        void bindtc(void *v, int stride)
        {
            if(!enabletc)
            {
                gle::enabletexcoord0();
                enabletc = true;
            }
            if(lasttcbuf!=lastvbuf)
            {
                gle::texcoord0pointer(stride, v, GL_HALF_FLOAT);
                lasttcbuf = lastvbuf;
            }
        }

        void bindtangents(void *v, int stride)
        {
            if(!enabletangents)
            {
                gle::enabletangent();
                enabletangents = true;
            }
            if(lastxbuf!=lastvbuf)
            {
                gle::tangentpointer(stride, v, GL_SHORT);
                lastxbuf = lastvbuf;
            }
        }

        void bindbones(void *wv, void *bv, int stride)
        {
            if(!enablebones)
            {
                gle::enableboneweight();
                gle::enableboneindex();
                enablebones = true;
            }
            if(lastbbuf!=lastvbuf)
            {
                gle::boneweightpointer(stride, wv);
                gle::boneindexpointer(stride, bv);
                lastbbuf = lastvbuf;
            }
        }

        void bindcolor(void *v, int stride)
        {
            if(!enablecolor)
            {
                gle::enablecolor();
                enablecolor = true;
            }
            if(lastcolbuf!=lastvbuf)
            {
                gle::colorpointer(stride, v, GL_UNSIGNED_BYTE);
                lastcolbuf = lastvbuf;
            }
        }
    };

    static hashnameset<meshgroup *> meshgroups;

    static meshgroup *takeparsed(const char *name, const char *skel, float smooth);
    virtual meshgroup *newmeshgroup() { return NULL; }

    static void releasemeshes(meshgroup *group)
    {
        if(--group->shared > 0) return;
        meshgroups.remove(group->name);
        delete group;
    }

    struct linkedpart
    {
        part *p;
        int tag, anim, basetime;
        float size, speed;
        vec translate, rotate;
        vec *pos;
        matrix4x3 *pose;
        bool noflip; // turned back from the mirror image of what it's on, about its own middle
        matrix4 matrix;

        linkedpart() : p(NULL), tag(-1), anim(-1), basetime(0), size(1), speed(1), translate(0, 0, 0), rotate(0, 0, 0), pos(NULL), pose(NULL), noflip(false) {}
    };

    struct part
    {
        animmodel *model;
        int index;
        meshgroup *meshes;
        vector<linkedpart> links;
        vector<skin> skins;
        vector<animspec> *anims[MAXANIMPARTS];
        int numanimparts;
        float pitchscale, pitchoffset, pitchmin, pitchmax;

        part(animmodel *model, int index = 0) : model(model), index(index), meshes(NULL), numanimparts(1), pitchscale(1), pitchoffset(0), pitchmin(0), pitchmax(0)
        {
            loopk(MAXANIMPARTS) anims[k] = NULL;
        }
        virtual ~part()
        {
            loopk(MAXANIMPARTS) DELETEA(anims[k]);
            if(meshes) releasemeshes(meshes);
        }

        virtual void cleanup()
        {
            if(meshes) meshes->cleanup();
            loopv(skins) skins[i].cleanup();
        }

        void disablepitch()
        {
            pitchscale = pitchoffset = pitchmin = pitchmax = 0;
        }

        void calcbb(vec &bbmin, vec &bbmax, const matrix4x3 &m)
        {
            matrix4x3 t = m;
            t.scale(model->scale);
            meshes->calcbb(bbmin, bbmax, t);
            loopv(links)
            {
                matrix4x3 n;
                meshes->concattagtransform(this, links[i].tag, m, n);
                n.translate(links[i].translate, model->scale);
                links[i].p->calcbb(bbmin, bbmax, n);
            }
        }

        void genBIH(vector<BIH::mesh> &bih, const matrix4x3 &m, modelpose *pose = NULL) // which leaves what's linked to it as it was
        {
            matrix4x3 t = m;
            t.scale(model->scale);
            meshes->genBIH(skins, bih, t, pose);
            loopv(links)
            {
                matrix4x3 n;
                meshes->concattagtransform(this, links[i].tag, m, n);
                n.translate(links[i].translate, model->scale);
                links[i].p->genBIH(bih, n);
            }
        }

        void genshadowmesh(vector<triangle> &tris, const matrix4x3 &m)
        {
            matrix4x3 t = m;
            t.scale(model->scale);
            meshes->genshadowmesh(tris, t);
            loopv(links)
            {
                matrix4x3 n;
                meshes->concattagtransform(this, links[i].tag, m, n);
                n.translate(links[i].translate, model->scale);
                links[i].p->genshadowmesh(tris, n);
            }
        }

        bool link(part *p, const char *tag, const vec &translate = vec(0, 0, 0), const vec &rotate = vec(0, 0, 0), int anim = -1, int basetime = 0, float size = 1, float speed = 1, vec *pos = NULL, bool noflip = false, matrix4x3 *pose = NULL)
        {
            int i = meshes ? meshes->findtag(tag) : -1;
            if(i<0)
            {
                loopv(links) if(links[i].p && links[i].p->link(p, tag, translate, rotate, anim, basetime, size, speed, pos, noflip, pose)) return true;
                return false;
            }
            linkedpart &l = links.add();
            l.p = p;
            l.tag = i;
            l.anim = anim;
            l.basetime = basetime;
            l.speed = speed;
            l.size = size;
            l.translate = translate;
            l.rotate = rotate;
            l.pos = pos;
            l.noflip = noflip;
            l.pose = pose;
            return true;
        }

        bool unlink(part *p)
        {
            loopvrev(links) if(links[i].p==p) { links.remove(i, 1); return true; }
            loopv(links) if(links[i].p && links[i].p->unlink(p)) return true;
            return false;
        }

        void initskins(Texture *tex = notexture, Texture *masks = notexture, int limit = 0)
        {
            if(!limit)
            {
                if(!meshes) return;
                limit = meshes->meshes.length();
            }
            while(skins.length() < limit)
            {
                skin &s = skins.add();
                s.owner = this;
                s.tex = tex;
                s.masks = masks;
            }
        }

        bool alphatested() const
        {
            loopv(skins) if(skins[i].alphatested()) return true;
            return false;
        }

        bool alphablended() const
        {
            loopv(skins) if(skins[i].alphablended()) return true;
            return false;
        }

        void preloadBIH()
        {
            loopv(skins) skins[i].preloadBIH();
        }

        void preloadshaders()
        {
            if(meshes) meshes->askshaders(skins);
        }

        void preloadmeshes()
        {
            if(meshes) meshes->preload(this);
        }

        virtual void getdefaultanim(animinfo &info, int anim, uint varseed, dynent *d)
        {
            info.frame = 0;
            info.range = 1;
        }

        bool calcanim(int animpart, int anim, int basetime, int basetime2, float speed, float speed2, dynent *d, int interp, animinfo &info, int &aitime)
        {
            uint varseed = uint((size_t)d);
            info.anim = anim;
            info.basetime = basetime;
            info.varseed = varseed;
            info.speed = 100.f/(speed > 0 ? speed : 1.f);
            if((anim&ANIM_INDEX)==ANIM_ALL)
            {
                info.frame = 0;
                info.range = meshes->totalframes();
            }
            else
            {
                animspec *spec = NULL;
                float curspeed = speed;
                if(anims[animpart])
                {
                    vector<animspec> &primary = anims[animpart][anim&ANIM_INDEX];
                    if(primary.length()) spec = &primary[uint(varseed + basetime)%primary.length()];
                    if((anim>>ANIM_SECONDARY)&(ANIM_INDEX|ANIM_DIR))
                    {
                        vector<animspec> &secondary = anims[animpart][(anim>>ANIM_SECONDARY)&ANIM_INDEX];
                        if(secondary.length())
                        {
                            animspec &spec2 = secondary[uint(varseed + basetime2)%secondary.length()];
                            if(!spec || spec2.priority > spec->priority)
                            {
                                spec = &spec2;
                                info.anim >>= ANIM_SECONDARY;
                                info.basetime = basetime2;
                                curspeed = speed2;
                            }
                        }
                    }
                }
                if(spec)
                {
                    info.frame = spec->frame;
                    info.range = spec->range;
                    if(spec->speed>0) info.speed = 1000.0f/spec->speed/(curspeed > 0 ? curspeed : 1.f);
                }
                else getdefaultanim(info, anim, uint(varseed + info.basetime), d);
            }

            info.anim &= (1<<ANIM_SECONDARY)-1;
            info.anim |= anim&ANIM_FLAGS;
            if(info.anim&ANIM_LOOP)
            {
                info.anim &= ~ANIM_SETTIME;
                if(!info.basetime) info.basetime = -((int)(size_t)d&0xFFF);

                if(info.anim&ANIM_CLAMP)
                {
                    if(info.anim&ANIM_REVERSE) info.frame += info.range-1;
                    info.range = 1;
                }
            }

            if(!meshes->hasframes(info.frame, info.range))
            {
                if(!meshes->hasframe(info.frame)) return false;
                info.range = meshes->clipframes(info.frame, info.range);
            }

            if(d && interp>=0)
            {
                animinterpinfo &ai = d->animinterp[interp];
                if((info.anim&(ANIM_LOOP|ANIM_CLAMP))==ANIM_CLAMP) aitime = min(aitime, int(info.range*info.speed*0.5f));
                uint ak = meshes->animkey();
                if(hasragdollpose(d))
                {
                    ai.prev.range = ai.cur.range = 0;
                    ai.lastswitch = -1;
                }
                else if(ai.lastmodel!=ak || ai.lastswitch<0 || lastmillis-d->lastrendered>aitime)
                {
                    ai.prev = ai.cur = info;
                    ai.lastswitch = lastmillis-aitime*2;
                    ai.blendtime = aitime;
                    ai.setmillis = lastmillis;
                    ai.prevrate = ai.currate = 0;
                }
                else if(ai.cur!=info)
                {
                    if(lastmillis-ai.lastswitch>ai.blendtime/2)
                    {
                        ai.prev = ai.cur;
                        ai.prevrate = ai.currate;
                    }
                    else ai.prev = ai.blendprev(lastmillis-ai.lastswitch); // carry on from where it's got to
                    ai.cur = info;
                    ai.lastswitch = ai.setmillis = lastmillis;
                    ai.blendtime = aitime; // keep the blend time chosen when the switch happened
                    ai.currate = 0;
                }
                else if(info.anim&ANIM_SETTIME)
                {   // how fast the held time is moving, ignoring it going back round to the start
                    if(lastmillis > ai.setmillis)
                    {
                        if(info.basetime >= ai.cur.basetime) ai.currate = (info.basetime-ai.cur.basetime)/float(lastmillis-ai.setmillis);
                        ai.setmillis = lastmillis;
                    }
                    ai.cur.basetime = info.basetime;
                }
                ai.lastmodel = ak;
                if(ai.blendtime > 0) aitime = ai.blendtime;
            }
            return true;
        }

        void intersect(int anim, int basetime, int basetime2, float speed, float speed2, float pitch, const vec &axis, const vec &forward, modelstate *state, dynent *d, const vec &o, const vec &ray)
        {
            animstate as[MAXANIMPARTS];
            intersect(anim, basetime, basetime2, speed, speed2, pitch, axis, forward, state, d, o, ray, as);
        }

        void intersect(int anim, int basetime, int basetime2, float speed, float speed2, float pitch, const vec &axis, const vec &forward, modelstate *state, dynent *d, const vec &o, const vec &ray, animstate *as)
        {
            if((anim&ANIM_REUSE) != ANIM_REUSE) loopi(numanimparts)
            {
                animinfo info;
                int interp = d && index+numanimparts<=MAXANIMPARTS ? index+i : -1, aitime = state && state->blendtime > 0 ? state->blendtime : animationinterpolationtime;
                if(!calcanim(i, anim, basetime, basetime2, speed, speed2, d, interp, info, aitime)) return;
                animstate &p = as[i];
                p.owner = this;
                p.cur.setframes(info);
                p.interp = 1;
                if(interp>=0 && d->animinterp[interp].prev.range>0)
                {
                    int diff = lastmillis-d->animinterp[interp].lastswitch;
                    if(diff<aitime)
                    {
                        p.prev.setframes(d->animinterp[interp].blendprev(diff));
                        p.interp = diff/float(aitime);
                    }
                }
            }

            float resize = model->scale * sizescale;
            int oldpos = matrixpos;
            vec oaxis, oforward, oo, oray;
            matrixstack[matrixpos].transposedtransformnormal(axis, oaxis);
            if(mirrored) oaxis.neg(); // turning is reversed inside a mirror
            float pitchamount = pitchscale*pitch + pitchoffset;
            if((pitchmin || pitchmax) && pitchmin <= pitchmax) pitchamount = clamp(pitchamount, pitchmin, pitchmax);
            if(as->cur.anim&ANIM_NOPITCH || (as->interp < 1 && as->prev.anim&ANIM_NOPITCH))
                pitchamount *= (as->cur.anim&ANIM_NOPITCH ? 0 : as->interp) + (as->interp < 1 && as->prev.anim&ANIM_NOPITCH ? 0 : 1-as->interp);
            if(pitchamount)
            {
                ++matrixpos;
                matrixstack[matrixpos] = matrixstack[matrixpos-1];
                matrixstack[matrixpos].rotate(pitchamount*RAD, oaxis);
            }
            bool lifted = !oldpos && !fliplift.iszero(), shifted = this == model->parts[0] && !model->translate.iszero();
            if(lifted || shifted)
            {
                if(oldpos == matrixpos)
                {
                    ++matrixpos;
                    matrixstack[matrixpos] = matrixstack[matrixpos-1];
                }
                if(lifted) matrixstack[matrixpos].translate(fliplift);
                if(shifted) matrixstack[matrixpos].translate(model->translate, resize);
            }
            matrixstack[matrixpos].transposedtransformnormal(forward, oforward);
            matrixstack[matrixpos].transposedtransform(o, oo);
            oo.div(resize);
            matrixstack[matrixpos].transposedtransformnormal(ray, oray);

            intersectscale = resize;
            meshes->intersect(as, pitch, oaxis, oforward, state, d, this, oo, oray);

            if((anim&ANIM_REUSE) != ANIM_REUSE)
            {
                loopv(links)
                {
                    linkedpart &link = links[i];
                    if(!link.p) continue;
                    float oldsizescale = sizescale;
                    sizescale *= link.size;
                    link.matrix.translate(links[i].translate, model->scale * sizescale);

                    matrixpos++;
                    matrixstack[matrixpos].mul(matrixstack[matrixpos-1], link.matrix);

                    int nanim = anim, nbasetime = basetime, nbasetime2 = basetime2;
                    float nspeed = speed, nspeed2 = speed2;
                    if(link.anim>=0)
                    {
                        nanim = link.anim | (anim&ANIM_FLAGS);
                        nbasetime = link.basetime;
                        nbasetime2 = 0;
                        nspeed = link.speed*speed;
                        nspeed2 = 1;
                    }
                    bool oldmirrored = mirrored;
                    if(mirrored && link.noflip)
                    {
                        matrixstack[matrixpos].scale(-1, 1, 1);
                        mirrored = false;
                    }
                    link.p->intersect(nanim, nbasetime, nbasetime2, nspeed, nspeed2, pitch, axis, forward, state, d, o, ray);
                    mirrored = oldmirrored;
                    sizescale = oldsizescale;

                    matrixpos--;
                }
            }

            matrixpos = oldpos;
        }

        void render(int anim, int basetime, int basetime2, float speed, float speed2, float pitch, const vec &axis, const vec &forward, modelstate *state, dynent *d)
        {
            animstate as[MAXANIMPARTS];
            render(anim, basetime, basetime2, speed, speed2, pitch, axis, forward, state, d, as);
        }

        static_assert(sizeof(mdlrecord) <= sizeof(GlobalShaderParamState::buf), "a model draw's record must fit in the mdlrecordu uniform");

        // fills in what of a record changes with the wind and the camera, which held records have refreshed each frame
        static void fillwind(mdlrecord &r, float resize, dynent *d)
        {
            int animdist = getwindanimdist() + windanimfalloff;
            float dist = camera1->o.dist(r.pos), winddist = max(1.0f - dist/animdist, 0.0f);
            r.winddist = half(winddist);
            r.wind = vec(0, 0, 0);
            if(winddist <= 0) return;
            float falloff = 1.0f;
            if(windanimfalloff) falloff = 1.0f - clamp((dist-getwindanimdist())/windanimfalloff, 0.0f, 1.0f);
            if(falloff > 0) r.wind = getwind(r.pos, d).mul(resize * windscale * falloff);
        }

        // fills in the record this part draws with
        void fillrecord(mdlrecord &r, const animstate *as, const modelstate *state, dynent *d, const matrix4 &m, float resize)
        {
            r.pos = m.gettranslation();
            matrix3 rot(m);
            if(mirrored) { rot.a.neg(); rot.b.neg(); rot.c.neg(); } // a rotation can't mirror, so the size does it by being negative
            float scale = (rot.a.magnitude() + rot.b.magnitude() + rot.c.magnitude())/3; // tags blended between frames shrink a little
            if(scale > 0) { rot.a.div(scale); rot.b.div(scale); rot.c.div(scale); }
            r.size = mirrored ? -resize*scale : resize*scale;
            quat q(rot);
            q.normalize();
            if(q.w < 0) q.neg();
            r.rotation[0] = short(roundf(q.x*32767)); r.rotation[1] = short(roundf(q.y*32767));
            r.rotation[2] = short(roundf(q.z*32767)); r.rotation[3] = short(roundf(q.w*32767));
            r.fullbright = half(state->flags&MDL_FORCEFULLBRIGHT ? 1.0f : (as->cur.anim&ANIM_FULLBRIGHT || state->flags&MDL_FULLBRIGHT ? 0.5f*fullbrightmodels/100.0f : 0.0f)); // not only from the anim, which passes without skins leave it out of
            r.windphase = 0;
            r.winddist = half(0.0f);
            r.wind = vec(0, 0, 0);
            r.windback = 0;
            if(model->wind && windmodels)
            {
                fillwind(r, resize, d);
                r.windphase = d ? 0 : r.pos.magnitude();
                vec windback;
                m.transformnormal(model->windback, windback);
                windback.safenormalize();
                loopk(3) r.windback |= (uint(int(roundf(clamp(windback[k], -1.0f, 1.0f)*511))) & 0x3FFU) << (k*10);
                gle::colorf(0, 0, 0, 0);
            }
            r.color = hvec4(state->color);
            r.matbright = hvec4(state->matbright);
            loopk(3) r.material[k] = state->material[k].r | (state->material[k].g<<8) | (state->material[k].b<<16) | (uint(state->material[3][k])<<24);
            // each kind of model sets its own strength, sharpness and glow for the rim light and the streak
            r.streakcolour = 0;
            r.streakprogress = half(clamp(state->streakprogress, 0.0f, 1.0f));
            r.streakbright = r.streakglow = half(0.0f);
            r.streaksharp = half(1.0f);
            if(drawtex == DRAWTEX_NONE && state->streak.a > 0)
            {
                vec col = vec(state->streak).clamp(0.0f, 1.0f);
                r.streakcolour = uint(col.r*255) | (uint(col.g*255)<<8) | (uint(col.b*255)<<16);
                r.streakbright = half(state->streak.a);
                r.streaksharp = half(max(state->streakshape.x, 0.5f));
                r.streakglow = half(clamp(state->streakshape.y, 0.0f, 1.0f));
            }
            float shown = (1 - state->dissolve)*(1 - state->vanish);
            if(model->arrived) shown *= arrivefade(model->arrived);
            if(shown < 1 && (drawtex == DRAWTEX_NONE || drawtex == DRAWTEX_MODELPREVIEW)) r.setdissolve(1 - shown, state->materialise && materialise);
            r.rimlight = 0;
            r.rimglow = half(0.0f);
            r.rimsharp = half(1.0f);
            if(drawtex == DRAWTEX_NONE && rimlights && state->rimparams.x > 0 && state->rimlight.a > 0)
            {   // its strength is how much of it shows times its brightness, over the brightest it can be
                r.rimsharp = half(max(state->rimparams.y, 0.5f));
                r.rimglow = half(clamp(state->rimparams.z, 0.0f, 1.0f));
                vec rim = vec(state->rimlight).clamp(0.0f, 1.0f);
                r.rimlight = uint(rim.r*255) | (uint(rim.g*255)<<8) | (uint(rim.b*255)<<16) | (uint(clamp(state->rimlight.a*state->rimparams.x/mdlrimbrightmax, 0.0f, 1.0f)*255)<<24);
            }
        }

        void render(int anim, int basetime, int basetime2, float speed, float speed2, float pitch, const vec &axis, const vec &forward, modelstate *state, dynent *d, animstate *as)
        {
            if((anim&ANIM_REUSE) != ANIM_REUSE) loopi(numanimparts)
            {
                animinfo info;
                int interp = d && index+numanimparts<=MAXANIMPARTS ? index+i : -1, aitime = state && state->blendtime > 0 ? state->blendtime : animationinterpolationtime;
                if(!calcanim(i, anim, basetime, basetime2, speed, speed2, d, interp, info, aitime)) return;
                animstate &p = as[i];
                p.owner = this;
                p.cur.setframes(info);
                p.interp = 1;
                if(interp>=0 && d->animinterp[interp].prev.range>0)
                {
                    int diff = lastmillis-d->animinterp[interp].lastswitch;
                    if(diff<aitime)
                    {
                        p.prev.setframes(d->animinterp[interp].blendprev(diff));
                        p.interp = diff/float(aitime);
                    }
                }
            }

            float resize = model->scale * sizescale;
            int oldpos = matrixpos;
            vec oaxis, oforward;
            matrixstack[matrixpos].transposedtransformnormal(axis, oaxis);
            if(mirrored) oaxis.neg(); // turning is reversed inside a mirror
            float pitchamount = pitchscale*pitch + pitchoffset;
            if(pitchmin || pitchmax) pitchamount = clamp(pitchamount, pitchmin, pitchmax);
            if(as->cur.anim&ANIM_NOPITCH || (as->interp < 1 && as->prev.anim&ANIM_NOPITCH))
                pitchamount *= (as->cur.anim&ANIM_NOPITCH ? 0 : as->interp) + (as->interp < 1 && as->prev.anim&ANIM_NOPITCH ? 0 : 1-as->interp);
            if(pitchamount)
            {
                ++matrixpos;
                matrixstack[matrixpos] = matrixstack[matrixpos-1];
                matrixstack[matrixpos].rotate(pitchamount*RAD, oaxis);
            }
            bool lifted = !oldpos && !fliplift.iszero(), shifted = this == model->parts[0] && !model->translate.iszero();
            if(lifted || shifted)
            {
                if(oldpos == matrixpos)
                {
                    ++matrixpos;
                    matrixstack[matrixpos] = matrixstack[matrixpos-1];
                }
                if(lifted) matrixstack[matrixpos].translate(fliplift);
                if(shifted) matrixstack[matrixpos].translate(model->translate, resize);
            }
            matrixstack[matrixpos].transposedtransformnormal(forward, oforward);

            if(collecting)
            {   // drawinstances draws them all at once from the records
                if(!(anim&ANIM_NORENDER)) fillrecord(addmdlrecord(), as, state, d, matrixstack[matrixpos], resize);
                matrixpos = oldpos;
                return;
            }

            if(!(anim&ANIM_NORENDER))
            {   // drawn on its own, it takes its record as a uniform, as uploading it into the stream the GPU is reading from makes the GPU wait
                mdlrecord r;
                fillrecord(r, as, state, d, matrixstack[matrixpos], resize);
                GLOBALPARAMV(mdlrecordu, &r, 1);
                GLOBALPARAMI(mdlrecord, 0, -1);
            }

            meshes->render(as, pitch, oaxis, oforward, state, d, this);

            if((anim&ANIM_REUSE) != ANIM_REUSE)
            {
                loopv(links)
                {
                    linkedpart &link = links[i];
                    float oldsizescale = sizescale;
                    sizescale *= link.size;
                    link.matrix.translate(links[i].translate, model->scale * sizescale);
                    if(link.rotate.x) link.matrix.rotate_around_z(link.rotate.x*RAD);
                    if(link.rotate.z) link.matrix.rotate_around_x(-link.rotate.z*RAD);
                    if(link.rotate.y) link.matrix.rotate_around_y(link.rotate.y*RAD);

                    matrixpos++;
                    matrixstack[matrixpos].mul(matrixstack[matrixpos-1], link.matrix);

                    if(link.pos) *link.pos = matrixstack[matrixpos].gettranslation();
                    if(link.pose) *link.pose = matrix4x3(matrixstack[matrixpos]);

                    if(!link.p)
                    {
                        matrixpos--;
                        continue;
                    }

                    int nanim = anim, nbasetime = basetime, nbasetime2 = basetime2;
                    float nspeed = speed, nspeed2 = speed2;
                    if(link.anim>=0)
                    {
                        nanim = link.anim | (anim&ANIM_FLAGS);
                        nbasetime = link.basetime;
                        nbasetime2 = 0;
                        nspeed = link.speed*speed;
                        nspeed2 = 1;
                    }

                    bool oldmirrored = mirrored;
                    if(mirrored && link.noflip)
                    {
                        matrixstack[matrixpos].scale(-1, 1, 1);
                        mirrored = false;
                    }

                    shaderparamskey::invalidate();
                    link.p->render(nanim, nbasetime, nbasetime2, nspeed, nspeed2, pitch, axis, forward, state, d);
                    mirrored = oldmirrored;
                    sizescale = oldsizescale;
                    matrixpos--;
                }
            }

            matrixpos = oldpos;
        }

        void setanim(int animpart, int num, int frame, int range, float speed, int priority = 0)
        {
            if(animpart<0 || animpart>=MAXANIMPARTS || num<0 || num>=game::numanims()) return;
            if(frame<0 || range<=0 || !meshes || !meshes->hasframes(frame, range))
            {
                conoutf(colourred, "Invalid frame %d, range %d in model %s", frame, range, model->name);
                return;
            }
            if(!anims[animpart]) anims[animpart] = new vector<animspec>[game::numanims()];
            animspec &spec = anims[animpart][num].add();
            spec.frame = frame;
            spec.range = range;
            spec.speed = speed;
            spec.priority = priority;
        }

        bool animated() const
        {
            loopi(MAXANIMPARTS) if(anims[i]) return true;
            return false;
        }

        int animlength(int anim, dynent *d, int basetime, bool motion) const
        {
            int len = 0;
            loopi(numanimparts) if(anims[i])
            {
                vector<animspec> &specs = anims[i][anim&ANIM_INDEX];
                if(specs.empty()) continue;
                const animspec &spec = specs[uint(uint((size_t)d) + basetime)%specs.length()]; // same variant calcanim picks
                len = max(len, int((motion ? spec.range-1 : spec.range)*(spec.speed > 0 ? 1000.0f/spec.speed : 100.f)));
            }
            return len;
        }

        virtual void loaded()
        {
            loopv(skins) skins[i].setkey();
        }
    };

    enum
    {
        LINK_TAG = 0,
        LINK_COOP,
        LINK_REUSE
    };

    virtual int linktype(animmodel *m, part *p) const { return LINK_TAG; }

    void intersect(int anim, int basetime, int basetime2, float speed, float speed2, float pitch, const vec &axis, const vec &forward, modelstate *state, dynent *d, const vec &o, const vec &ray)
    {
        int numtags = 0;
        if(state->attached)
        {
            int index = parts.last()->index + parts.last()->numanimparts;
            for(int i = 0; state->attached[i].tag; i++)
            {
                numtags++;

                animmodel *m = (animmodel *)state->attached[i].m;
                if(!m) continue;
                part *p = m->parts[0];
                switch(linktype(m, p))
                {
                    case LINK_TAG:
                        p->index = link(p, state->attached[i].tag, vec(0, 0, 0), vec(0, 0, 0), state->attached[i].anim, state->attached[i].basetime, state->attached[i].sizescale, state->attached[i].speed, state->attached[i].pos, state->attached[i].noflip) ? index : -1;
                        break;

                    case LINK_COOP:
                        p->index = index;
                        break;

                    default:
                        continue;
                }
                index += p->numanimparts;
            }
        }

        animstate as[MAXANIMPARTS];
        parts[0]->intersect(anim, basetime, basetime2, speed, speed2, pitch, axis, forward, state, d, o, ray, as);

        for(int i = 1; i < parts.length(); i++)
        {
            part *p = parts[i];
            switch(linktype(this, p))
            {
                case LINK_COOP:
                    p->intersect(anim, basetime, basetime2, speed, speed2, pitch, axis, forward, state, d, o, ray);
                    break;

                case LINK_REUSE:
                    p->intersect(anim | ANIM_REUSE, basetime, basetime2, speed, speed2, pitch, axis, forward, state, d, o, ray, as);
                    break;
            }
        }

        if(state->attached) for(int i = numtags-1; i >= 0; i--)
        {
            animmodel *m = (animmodel *)state->attached[i].m;
            if(!m) continue;
            part *p = m->parts[0];
            switch(linktype(m, p))
            {
                case LINK_TAG:
                    if(p->index >= 0) unlink(p);
                    p->index = 0;
                    break;

                case LINK_COOP:
                    p->intersect(anim, basetime, basetime2, speed, speed2, pitch, axis, forward, state, d, o, ray);
                    p->index = 0;
                    break;

                case LINK_REUSE:
                    p->intersect(anim | ANIM_REUSE, basetime, basetime2, speed, speed2, pitch, axis, forward, state, d, o, ray, as);
                    break;
            }
        }
    }

    static int intersectresult, intersectmode;
    static float intersectdist, intersectscale;

    int intersect(int anim, modelstate *state, dynent *d, const vec &o, const vec &ray, float &dist, int mode)
    {
        vec axis(1, 0, 0), forward(0, 1, 0);

        matrixpos = 0;
        matrixstack[0].identity();
        if(!hasragdollpose(d))
        {
            if(!state->lastspin)
            {
                float secs = lastmillis/1000.0f;
                state->yaw += spinyaw*secs;
                if(spinpitch) state->pitch = fmodf(state->pitch + spinpitch*secs, 360.0f); // parts can limit how far they pitch to a full turn
                state->roll += spinroll*secs;
                state->lastspin = lastmillis;
            }

            matrixstack[0].settranslation(state->o);
            matrixstack[0].rotate_around_z(state->yaw*RAD);
            bool usepitch = pitches(); // whatever pitches as a whole does so after it rolls, as its collision does
            if(state->roll && !usepitch) matrixstack[0].rotate_around_y(-state->roll*RAD);
            matrixstack[0].transformnormal(vec(axis), axis);
            matrixstack[0].transformnormal(vec(forward), forward);
            if(state->roll && usepitch) matrixstack[0].rotate_around_y(-state->roll*RAD);
            vec lift(0, 0, 0);
            mirrored = mdlmirrored(state->flags);
            if(state->flags&MDL_FLIP)
            {
                if(state->flags&MDL_FLIPV)
                {
                    matrixstack[0].transformnormal(vec(0, 0, 2*state->flipz*state->size), lift);
                    if(state->pitch && usepitch && !pitched()) lift.rotate(state->pitch*RAD, axis); // the bones do the pitching, after this goes in
                }
                matrixstack[0].scale(state->flags&MDL_FLIPH ? -1 : 1, 1, state->flags&MDL_FLIPV ? -1 : 1);
            }
            if(offsetyaw) matrixstack[0].rotate_around_z(offsetyaw*RAD);
            if(offsetpitch) matrixstack[0].rotate_around_x(offsetpitch*RAD);
            if(offsetroll) matrixstack[0].rotate_around_y(-offsetroll*RAD);
            matrixstack[0].transposedtransformnormal(lift, fliplift);
        }
        else
        {
            matrixstack[0].settranslation(d->ragdoll->center);
            mirrored = d->ragdoll->mirrored;
            if(mirrored) matrixstack[0].scale(-1, 1, 1);
            state->pitch = 0;
            fliplift = vec(0, 0, 0);
        }

        sizescale = state->size;
        windscale = state->windscale;
        intersectresult = -1;
        intersectmode = mode;
        intersectdist = dist;

        intersect(anim, state->basetime, state->basetime2, state->speed, state->speed2, state->pitch, axis, forward, state, d, o, ray);

        if(intersectresult >= 0) dist = intersectdist;
        return intersectresult;
    }

    void render(int anim, int basetime, int basetime2, float speed, float speed2, float pitch, const vec &axis, const vec &forward, modelstate *state, dynent *d)
    {
        int numtags = 0;
        if(state->attached)
        {
            int index = parts.last()->index + parts.last()->numanimparts;
            for(int i = 0; state->attached[i].tag; i++)
            {
                numtags++;

                animmodel *m = (animmodel *)state->attached[i].m;
                if(!m)
                {
                    if(state->attached[i].pos) link(NULL, state->attached[i].tag, vec(0, 0, 0), vec(0, 0, 0), 0, 0, state->attached[i].sizescale, state->attached[i].speed, state->attached[i].pos, false, state->attached[i].pose);
                    continue;
                }
                part *p = m->parts[0];
                switch(linktype(m, p))
                {
                    case LINK_TAG:
                        p->index = link(p, state->attached[i].tag, vec(0, 0, 0),
                            vec(m->offsetyaw + m->spinyaw*lastmillis/1000.0f, m->offsetpitch + m->spinpitch*lastmillis/1000.0f, m->offsetroll + m->spinroll*lastmillis/1000.0f),
                                state->attached[i].anim, state->attached[i].basetime, state->attached[i].sizescale, state->attached[i].speed, state->attached[i].pos, state->attached[i].noflip) ? index : -1;
                        break;

                    case LINK_COOP:
                        p->index = index;
                        break;

                    default:
                        continue;
                }
                index += p->numanimparts;
            }
        }

        animstate as[MAXANIMPARTS];
        parts[0]->render(anim, basetime, basetime2, speed, speed2, pitch, axis, forward, state, d, as);

        for(int i = 1; i < parts.length(); i++)
        {
            part *p = parts[i];
            switch(linktype(this, p))
            {
                case LINK_COOP:
                    p->render(anim, basetime, basetime2, speed, speed2, pitch, axis, forward, state, d);
                    break;

                case LINK_REUSE:
                    p->render(anim | ANIM_REUSE, basetime, basetime2, speed, speed2, pitch, axis, forward, state, d, as);
                    break;
            }
        }

        if(state->attached) for(int i = numtags-1; i >= 0; i--)
        {
            animmodel *m = (animmodel *)state->attached[i].m;
            if(!m)
            {
                if(state->attached[i].pos) unlink(NULL);
                continue;
            }
            part *p = m->parts[0];
            switch(linktype(m, p))
            {
                case LINK_TAG:
                    if(p->index >= 0) unlink(p);
                    p->index = 0;
                    break;

                case LINK_COOP:
                    p->render(anim, basetime, basetime2, speed, speed2, pitch, axis, forward, state, d);
                    p->index = 0;
                    break;

                case LINK_REUSE:
                    p->render(anim | ANIM_REUSE, basetime, basetime2, speed, speed2, pitch, axis, forward, state, d, as);
                    break;
            }
        }
    }

    void render(int anim, modelstate *state, dynent *d)
    {
        vec axis(1, 0, 0), forward(0, 1, 0);

        matrixpos = 0;
        matrixstack[0].identity();
        if(!hasragdollpose(d))
        {
            if(!state->lastspin)
            {
                float secs = lastmillis/1000.0f;
                state->yaw += spinyaw*secs;
                if(spinpitch) state->pitch = fmodf(state->pitch + spinpitch*secs, 360.0f); // parts can limit how far they pitch to a full turn
                state->roll += spinroll*secs;
                state->lastspin = lastmillis;
            }

            if(d && d->ragdoll && d->ragdoll->rigid)
            {   // turned about its middle from how it was
                rigidshape &r = *d->ragdoll->rigid;
                matrixstack[0] = matrix4x3(matrix3(r.turn), d->ragdoll->center);
                matrixstack[0].translate(vec(r.middle).neg());
                matrixstack[0].translate(state->o);
            }
            else matrixstack[0].settranslation(state->o);
            matrixstack[0].rotate_around_z(state->yaw*RAD);
            bool usepitch = pitches(); // whatever pitches as a whole does so after it rolls, as its collision does
            if(!usepitch && state->pitch && state->flags&MDL_PITCH) matrixstack[0].rotate_around_x(state->pitch*RAD);
            if(state->roll && !usepitch) matrixstack[0].rotate_around_y(-state->roll*RAD);
            matrixstack[0].transformnormal(vec(axis), axis);
            matrixstack[0].transformnormal(vec(forward), forward);
            if(state->roll && usepitch) matrixstack[0].rotate_around_y(-state->roll*RAD);
            vec lift(0, 0, 0);
            mirrored = mdlmirrored(state->flags);
            if(state->flags&MDL_FLIP)
            {
                if(state->flags&MDL_FLIPV)
                {
                    matrixstack[0].transformnormal(vec(0, 0, 2*state->flipz*state->size), lift);
                    if(state->pitch && usepitch && !pitched()) lift.rotate(state->pitch*RAD, axis); // the bones do the pitching, after this goes in
                }
                matrixstack[0].scale(state->flags&MDL_FLIPH ? -1 : 1, 1, state->flags&MDL_FLIPV ? -1 : 1);
            }
            if(offsetyaw) matrixstack[0].rotate_around_z(offsetyaw*RAD);
            if(offsetpitch) matrixstack[0].rotate_around_x(offsetpitch*RAD);
            if(offsetroll) matrixstack[0].rotate_around_y(-offsetroll*RAD);
            matrixstack[0].transposedtransformnormal(lift, fliplift);
        }
        else
        {
            matrixstack[0].settranslation(d->ragdoll->center);
            mirrored = d->ragdoll->mirrored;
            if(mirrored) matrixstack[0].scale(-1, 1, 1);
            state->pitch = 0;
            fliplift = vec(0, 0, 0);
        }

        sizescale = state->size;
        windscale = state->windscale;

        if(anim&ANIM_NORENDER)
        {
            render(anim, state->basetime, state->basetime2, state->speed, state->speed2, state->pitch, axis, forward, state, d);
            if(d) d->lastrendered = lastmillis;
            return;
        }

        if(!(anim&ANIM_NOSKIN) && !collecting) // staging a record draws nothing, and its run is drawn with the envmap the instancer found
        {
            if(envmapped()) closestenvmaptex = lookupenvmap(closestenvmap(state->o));
            else if(state->attached) for(int i = 0; state->attached[i].tag; i++) if(state->attached[i].m && state->attached[i].m->envmapped())
            {
                closestenvmaptex = lookupenvmap(closestenvmap(state->o));
                break;
            }
        }

        render(anim, state->basetime, state->basetime2, state->speed, state->speed2, state->pitch, axis, forward, state, d);

        if(d) d->lastrendered = lastmillis;
    }

    bool instanceable() const
    {
        if(parts.length() != 1) return false;
        const part *p = parts[0];
        return p->meshes && p->meshes->instanceable() && p->links.empty() && !p->animated();
    }

    // stages an instance's record
    void collectinstance(int anim, modelstate *state, dynent *d)
    {
        collecting = true;
        render(anim, state, d);
        collecting = false;
    }

    // refreshes the wind of a held record, which is all of it that changes each frame
    void patchwind(mdlrecord &r, const entmodelstate *state, dynent *d)
    {
        if(!wind || !windmodels) return;
        windscale = state->windscale;
        part::fillwind(r, scale * state->size, d);
    }

    // draws n instances at once from the records mdlrecord gives, which must share the mixer, effect and envmap the state and envmap give,
    // with the animation state worked out here as instanceable models have no animations
    void drawinstances(int anim, modelstate *state, dynent *d, int n, GLuint envmap)
    {
        part *p = parts[0];
        animstate as[MAXANIMPARTS];
        loopi(p->numanimparts)
        {
            animinfo info;
            int aitime = animationinterpolationtime;
            if(!p->calcanim(i, anim, state->basetime, state->basetime2, state->speed, state->speed2, NULL, -1, info, aitime)) return;
            as[i].owner = p;
            as[i].cur.setframes(info);
            as[i].interp = 1;
        }
        if(!(anim&ANIM_NOSKIN) && envmapped()) closestenvmaptex = envmap;
        if(wind && windmodels) gle::colorf(0, 0, 0, 0); // what the wind reads of meshes without vertex colours, which records made in earlier passes or frames didn't set
        instancecount = n;
        mirrored = mdlmirrored(state->flags);
        p->meshes->render(as, 0, vec(1, 0, 0), vec(0, 1, 0), state, d, p);
        instancecount = 1;
        if(n <= 1) return;
        mdlinstdraws++;
        mdlinstances += n;
    }

    vector<part *> parts;

    animmodel(const char *name) : model(name)
    {
    }

    ~animmodel()
    {
        parts.deletecontents();
    }

    void cleanup()
    {
        loopv(parts) parts[i]->cleanup();
    }

    virtual void flushpart() {}

    part &addpart()
    {
        flushpart();
        part *p = new part(this, parts.length());
        parts.add(p);
        return *p;
    }

    void initmatrix(matrix4x3 &m)
    {
        m.identity();
        if(offsetyaw) m.rotate_around_z(offsetyaw*RAD);
        if(offsetpitch) m.rotate_around_x(offsetpitch*RAD);
        if(offsetroll) m.rotate_around_y(-offsetroll*RAD);
        m.translate(translate, scale);
    }

    void genBIH(vector<BIH::mesh> &bih, modelpose *pose = NULL)
    {
        if(parts.empty()) return;
        matrix4x3 m;
        initmatrix(m);
        parts[0]->genBIH(bih, m, pose);
        for(int i = 1; i < parts.length(); i++)
        {
            part *p = parts[i];
            switch(linktype(this, p))
            {
                case LINK_COOP:
                case LINK_REUSE:
                    p->genBIH(bih, m, pose);
                    break;
            }
        }
    }

    void genshadowmesh(vector<triangle> &tris, const matrix4x3 &orient)
    {
        if(parts.empty()) return;
        matrix4x3 m;
        initmatrix(m);
        m.mul(orient, matrix4x3(m));
        parts[0]->genshadowmesh(tris, m);
        for(int i = 1; i < parts.length(); i++)
        {
            part *p = parts[i];
            switch(linktype(this, p))
            {
                case LINK_COOP:
                case LINK_REUSE:
                    p->genshadowmesh(tris, m);
                    break;
            }
        }
    }

    void preloadBIH()
    {
        model::preloadBIH();
        if(bih) loopv(parts) parts[i]->preloadBIH();
    }

    BIH *setBIH()
    {
        if(bih) return bih;
        vector<BIH::mesh> meshes;
        genBIH(meshes);
        bih = new BIH(meshes);
        return bih;
    }

    void genpose(modelpose &p, bool tris)
    {
        vector<BIH::mesh> meshes;
        p.clear();
        genBIH(meshes, &p);
        if(tris)
        {
            p.bih = new BIH(meshes);
            return;
        }
        vec bbmin(1e16f, 1e16f, 1e16f), bbmax(-1e16f, -1e16f, -1e16f);
        loopv(meshes)
        {
            const BIH::mesh &m = meshes[i];
            if(m.flags&BIH::MESH_RENDER) loopj(m.numtris) loopk(3)
            {
                vec v = m.xform.transform(m.getpos(m.tris[j].vert[k]));
                bbmin.min(v);
                bbmax.max(v);
            }
        }
        p.radius = vec(bbmax).sub(bbmin).mul(0.5f);
        p.center = vec(bbmin).add(p.radius);
        p.clear();
    }

    bool link(part *p, const char *tag, const vec &translate = vec(0, 0, 0), const vec &rotate = vec(0, 0, 0), int anim = -1, int basetime = 0, float size = 1, float speed = 1, vec *pos = NULL, bool noflip = false, matrix4x3 *pose = NULL)
    {
        if(parts.empty()) return false;
        return parts[0]->link(p, tag, translate, rotate, anim, basetime, size, speed, pos, noflip, pose);
    }

    bool unlink(part *p)
    {
        if(parts.empty()) return false;
        return parts[0]->unlink(p);
    }

    bool envmapped() const
    {
        loopv(parts) loopvj(parts[i]->skins) if(parts[i]->skins[j].envmapped()) return true;
        return false;
    }

    bool animated() const { return model::animated() || hasanims(); }

    bool hasanims() const
    {
        loopv(parts) if(parts[i]->animated()) return true;
        return false;
    }

    uint animkey() { return parts.empty() || !parts[0]->meshes ? key : parts[0]->meshes->animkey(); }

    bool windonly() const
    {
        return model::windonly() && !hasanims();
    }

    int animlength(int anim, dynent *d, int basetime, bool motion) const
    {
        int len = 0;
        loopv(parts) len = max(len, parts[i]->animlength(anim, d, basetime, motion));
        return len;
    }

    bool pitched() const
    {
        return parts[0]->pitchscale != 0;
    }

    bool isscenery() const
    {
        for(const model *m = this; m; m = m->parentlod) if(m->scenery) return true;
        return false;
    }

    bool alphatested() const
    {
        loopv(parts) if(parts[i]->alphatested()) return true;
        return false;
    }

    bool alphablended() const
    {
        loopv(parts) if(parts[i]->alphablended()) return true;
        return false;
    }

    virtual bool flipy() const { return false; }
    virtual bool loadconfig() { return false; }
    virtual bool loaddefaultparts() { return false; }
    virtual void startload() {}
    virtual void endload() {}
    virtual void defaultfiles(modelnotes &notes) {} // those loaddefaultparts() would load, if they're there

    static bool notedefault(modelnotes &notes, const char *file)
    {
        string s;
        copystring(s, file);
        path(s);
        if(!findzipfile(s) && !findfile(s, "e")) return false;
        notes.addmesh(s);
        return true;
    }

    // whether there's a config, which needn't name any files
    bool note(modelnotes &notes)
    {
        startload();
        notedmodel = &notes;
        bool found = loadconfig();
        notedmodel = NULL;
        endload();
        return found;
    }

    bool load(model *parent)
    {
        parentlod = parent;
        startload();
        bool success = loadconfig() && parts.length(); // configured model, will call the model commands below
        if(!success)
            success = loaddefaultparts(); // model without configuration, try default tris and skin
        flushpart();
        endload();
        if(flipy()) translate.y = -translate.y;

        if(!success) return false;
        loopv(parts) if(!parts[i]->meshes) return false;

        loaded();
        return true;
    }

    void preloadshaders()
    {
        loopv(parts) parts[i]->preloadshaders();
        loopv(lod) if(lod[i].m) lod[i].m->preloadshaders();
    }

    void countmem(modelmem &m)
    {
        model::countmem(m);
        loopv(parts) for(meshgroup *group = parts[i]->meshes; group; group = group->next)
        {
            if(group->mempass == m.pass) continue;
            group->mempass = m.pass;
            group->countmem(m);
        }
    }

    void preloadmeshes()
    {
        loopv(parts) parts[i]->preloadmeshes();
        loopv(lod) if(lod[i].m) lod[i].m->preloadmeshes();
    }

    void wanttextures()
    {
        loopv(parts) loopvj(parts[i]->skins) parts[i]->skins[j].wanttextures();
        loopv(lod) if(lod[i].m) wantmodel(lod[i].m);
    }

    void askskins()
    {
        loopv(parts) loopvj(parts[i]->skins) parts[i]->skins[j].askskins();
    }

    void measureskins(float pixels, Texture *mixer = NULL)
    {
        loopv(parts)
        {
            part *p = parts[i];
            if(p->meshes) loopvj(p->skins) if(p->meshes->meshes.inrange(j) && p->meshes->meshes[j]->canrender)
                p->skins[j].measureskins(pixels*scale*p->meshes->meshes[j]->getskinsize(), mixer);
        }
    }

    bool requestskins(int priority, bool map = false)
    {
        if(skinned == assetworld && !map) return true;
        if(!texturequeue::allowed()) return false;
        bool ready = true;
        loopv(parts) loopvj(parts[i]->skins) if(!parts[i]->skins[j].requestskins(priority, map)) ready = false;
        if(ready) skinned = assetworld;
        return ready;
    }

    void needskins()
    {
        loopv(parts) loopvj(parts[i]->skins) parts[i]->skins[j].needskin();
        loopv(lod) if(lod[i].m) lod[i].m->needskins();
    }

    void forgetshaders()
    {
        loopv(parts) loopvj(parts[i]->skins)
        {
            parts[i]->skins[j].cleanup();
            parts[i]->skins[j].rsmshader = NULL;
        }
    }

    void setshader(Shader *shader)
    {
        if(parts.empty()) loaddefaultparts();
        loopv(parts) loopvj(parts[i]->skins) parts[i]->skins[j].shader = shader;
    }

    void setenvmap(float envmapmin, float envmapmax, Texture *envmap)
    {
        if(parts.empty()) loaddefaultparts();
        loopv(parts) loopvj(parts[i]->skins)
        {
            skin &s = parts[i]->skins[j];
            if(envmapmax)
            {
                s.envmapmin = envmapmin;
                s.envmapmax = envmapmax;
            }
            if(envmap) s.envmap = envmap;
        }
    }

    void setspec(float spec)
    {
        if(parts.empty()) loaddefaultparts();
        loopv(parts) loopvj(parts[i]->skins) parts[i]->skins[j].spec = spec;
    }

    void setgloss(int gloss)
    {
        if(parts.empty()) loaddefaultparts();
        loopv(parts) loopvj(parts[i]->skins) parts[i]->skins[j].gloss = gloss;
    }

    void setglow(float glow, float delta, float pulse)
    {
        if(parts.empty()) loaddefaultparts();
        loopv(parts) loopvj(parts[i]->skins)
        {
            skin &s = parts[i]->skins[j];
            s.glow = glow;
            s.glowdelta = delta;
            s.glowpulse = pulse;
        }
    }

    void setalphatest(float alphatest)
    {
        if(parts.empty()) loaddefaultparts();
        loopv(parts) loopvj(parts[i]->skins) parts[i]->skins[j].alphatest = alphatest;
    }

    void setdither(bool val)
    {
        if(parts.empty()) loaddefaultparts();
        loopv(parts) loopvj(parts[i]->skins)
        {
            skin &s = parts[i]->skins[j];
            if(val) s.flags |= skin::DITHER;
            else s.flags &= ~skin::DITHER;
        }
    }

    void setblend(float blend)
    {
        if(parts.empty()) loaddefaultparts();
        loopv(parts) loopvj(parts[i]->skins) parts[i]->skins[j].blend = blend;
    }

    void setblendmode(int blendmode)
    {
        if(parts.empty()) loaddefaultparts();
        loopv(parts) loopvj(parts[i]->skins) parts[i]->skins[j].blendmode = blendmode;
    }

    void setfullbright(float fullbright)
    {
        if(parts.empty()) loaddefaultparts();
        loopv(parts) loopvj(parts[i]->skins) parts[i]->skins[j].fullbright = fullbright;
    }

    void setcullface(int cullface)
    {
        if(parts.empty()) loaddefaultparts();
        loopv(parts) loopvj(parts[i]->skins)
        {
            skin &s = parts[i]->skins[j];
            if(cullface > 0) s.flags |= skin::CULL_FACE;
            else s.flags &= ~skin::CULL_FACE;
            if(!cullface) s.flags |= skin::DOUBLE_SIDED;
            else s.flags &= ~skin::DOUBLE_SIDED;
        }
    }

    void setcullaura(bool val)
    {
        if(parts.empty()) loaddefaultparts();
        loopv(parts) loopvj(parts[i]->skins)
        {
            skin &s = parts[i]->skins[j];
            if(val) s.flags |= skin::CULL_AURA;
            else s.flags &= ~skin::CULL_AURA;
        }
    }

    void setcolor(const vec &color)
    {
        if(parts.empty()) loaddefaultparts();
        loopv(parts) loopvj(parts[i]->skins) parts[i]->skins[j].color = color;
    }

    void setmaterial(int material1, int material2, int material3, float split)
    {
        if(parts.empty()) loaddefaultparts();
        loopv(parts) loopvj(parts[i]->skins)
        {
            skin &s = parts[i]->skins[j];
            s.material1 = material1;
            s.material2 = material2;
            s.material3 = material3;
            s.matsplit = split;
        }
    }

    void setmixer(int val)
    {
        if(parts.empty()) loaddefaultparts();
        loopv(parts) loopvj(parts[i]->skins)
        {
            skin &s = parts[i]->skins[j];
            s.flags &= ~(skin::ALLOW_MIXER|skin::INHERIT_MIXER);
            if(val) s.flags |= skin::ALLOW_MIXER|(val > 1 ? skin::INHERIT_MIXER : 0);
        }
    }

    void calcbb(vec &center, vec &radius)
    {
        if(parts.empty()) return;
        vec bbmin(1e16f, 1e16f, 1e16f), bbmax(-1e16f, -1e16f, -1e16f);
        matrix4x3 m;
        initmatrix(m);
        parts[0]->calcbb(bbmin, bbmax, m);
        for(int i = 1; i < parts.length(); i++)
        {
            part *p = parts[i];
            switch(linktype(this, p))
            {
                case LINK_COOP:
                case LINK_REUSE:
                    p->calcbb(bbmin, bbmax, m);
                    break;
            }
        }
        radius = bbmax;
        radius.sub(bbmin);
        radius.mul(0.5f);
        center = bbmin;
        center.add(radius);
    }

    void calctransform(matrix4x3 &m)
    {
        initmatrix(m);
        m.scale(scale);
    }

    virtual void loaded()
    {
        loopv(parts) parts[i]->loaded();
    }

    static bool enabletc, enablecullface, enabletangents, enablebones, enablecolor;
    static float sizescale, windscale;
    static GLuint lastvbuf, lasttcbuf, lastxbuf, lastbbuf, lastebuf, lastcolbuf, lastenvmaptex, closestenvmaptex;
    static Texture *lasttex, *lastdecal, *lastmasks, *lastmixer, *lastnormalmap;
    static int matrixpos, instancecount;
    static bool collecting;
    static bool mirrored, frontflipped; // whether the model being drawn is a mirror image, and whether the front face is reversed for one
    static vec fliplift; // what puts a model turned over by a vertical flip back at its height, in its own space, which goes in once it has been pitched
    static matrix4 matrixstack[64];

    // a mirror image's triangles wind the other way, and swapping the culled side instead would leave gl_FrontFacing wrong for two-sided skins
    static void setfrontface(bool flip)
    {
        if(flip == frontflipped) return;
        glFrontFace(flip ? GL_CCW : GL_CW);
        frontflipped = flip;
    }

    void startrender()
    {
        enabletc = enabletangents = enablebones = enablecolor = false;
        enablecullface = true;
        lastvbuf = lasttcbuf = lastxbuf = lastbbuf = lastebuf = lastcolbuf = lastenvmaptex = closestenvmaptex = 0;
        lasttex = lastdecal = lastmasks = lastmixer = lastnormalmap = NULL;
        shaderparamskey::invalidate();
        // set only when they change, as setting a global makes every shader that uses it upload it again
        extern GlobalShaderParamState *getglobalparam(const char *name);
        static GlobalShaderParamState *camparam = getglobalparam("camera"), *streakparam = getglobalparam("streakright"), *materialiseparam = getglobalparam("materialiseparams");
        if(memcmp(camparam->fval, camera1->o.v, sizeof(camera1->o.v))) GLOBALPARAM(camera, camera1->o); // model shaders find the camera from it in each instance's own space
        if(memcmp(streakparam->fval, camright.v, sizeof(camright.v))) GLOBALPARAM(streakright, camright); // the streak sweeps across from the camera's left
        vec4 params(1/materialisesize, materialiseedge, materialiseglow, materialisesize*viewh/(2*tanf(fovy/2*RAD))); // the last is how many pixels a patch covers at a distance of 1
        if(memcmp(materialiseparam->fval, params.v, sizeof(params.v))) GLOBALPARAM(materialiseparams, params);
    }

    static void disablebones()
    {
        gle::disableboneweight();
        gle::disableboneindex();
        enablebones = false;
    }

    static void disabletangents()
    {
        gle::disabletangent();
        enabletangents = false;
    }

    static void disabletc()
    {
        gle::disabletexcoord0();
        enabletc = false;
    }

    static void disablecolor()
    {
        gle::disablecolor();
        enablecolor = false;
    }

    static void disablevbo()
    {
        if(lastebuf) gle::clearebo();
        if(lastvbuf)
        {
            gle::clearvbo();
            gle::disablevertex();
        }
        if(enabletc) disabletc();
        if(enabletangents) disabletangents();
        if(enablebones) disablebones();
        if(enablecolor) disablecolor();
        lastvbuf = lasttcbuf = lastxbuf = lastbbuf = lastebuf = lastcolbuf = 0;
    }

    void endrender()
    {
        if(lastvbuf || lastebuf) disablevbo();
        if(!enablecullface) glEnable(GL_CULL_FACE);
        setfrontface(false);
    }

    vector<lodmdl> lod;

    lodmdl &findlod(const char *str)
    {
        defformatstring(s, "%s/%s", name, str);
        loopv(lod) if(!strcmp(lod[i].name, s)) return lod[i];
        lodmdl &lm = lod.add();
        lm.name = newstring(s);
        return lm;
    }

    void addlod(const char *str, float pixels, float dist)
    {
        if(!str || !*str || (pixels <= 0 && dist <= 0)) return;

        float sqpixels = pixels * pixels;
        loopv(lod) if(pixels > 0 && lod[i].written && lod[i].sqpixels == sqpixels) return;

        lodmdl &lm = findlod(str);
        if(lm.written) return;
        lm.written = true;
        lm.sqpixels = sqpixels;
        lm.dist = dist;
    }

    void addloderror(const char *str, float error, uint checksum)
    {
        if(!str || !*str) return;

        lodmdl &lm = findlod(str);
        lm.measured = true;
        lm.error = max(error, 0.0f);
        lm.checksum = checksum;
    }

    vector<lodmdl> *getlods() { return &lod; }

    // works out the sizes that come from how far each LOD's shape is from the model's, where nobody wrote one
    void sizelods()
    {
        float last = 1e16f;
        loopv(lod) if(!lod[i].written)
        {
            float pixels = lod[i].error > 0 ? lodmodelerror/lod[i].error : 0;
            lod[i].sqpixels = min(pixels*pixels, last); // each is simpler than the one before, so it can't be used sooner even where it measures better
            if(pixels > 0) last = lod[i].sqpixels;
        }
    }

    void measuremeshes(vector<BIH::mesh> &meshes) { genBIH(meshes); }

    void meshfiles(vector<const char *> &files)
    {
        loopv(parts) if(parts[i]->meshes && parts[i]->meshes->name) files.add(parts[i]->meshes->name);
    }

    model *lodmodel(int id)
    {
        if(!lod.inrange(id)) return NULL;
        if(!lod[id].m) lod[id].m = loadmodel(lod[id].name, -1, false, this); // cleared since this model loaded
        return lod[id].m;
    }

    // what's held is 0 when it isn't known what it was last drawn with, 1 for the model itself, then its LODs
    model *getheldlod(uchar held) { return lodmodel(held - 2); }

    // what's held stays until the size is under keep of the one that switches to a simpler LOD, and goes back to more detail at that size itself
    model *bestlod(float sqpixels, int shift, uchar *held, float keep)
    {
        int curid = -1; // of those with the same size, the last is the simplest
        float curpixels = 0,
              heldpixels = !held || !*held ? 0 : (lod.inrange(*held - 2) ? lod[*held - 2].sqpixels : 1e16f); // LODs for this size or larger have been switched to

        loopv(lod)
        {
            float switchpixels = lod[i].sqpixels;
            if(switchpixels < heldpixels) switchpixels *= keep;
            if(sqpixels < switchpixels && (curid < 0 || lod[i].sqpixels <= curpixels))
            {
                curid = i;
                curpixels = lod[i].sqpixels;
            }
        }
        if(held) *held = min(curid + 2, 255);

        loopj(shift) // that many levels simpler again, if it has them
        {
            int nextid = -1;
            loopv(lod) if(lod[i].sqpixels > 0 && (curid < 0 || lod[i].sqpixels < curpixels) && (nextid < 0 || lod[i].sqpixels >= lod[nextid].sqpixels)) nextid = i;
            if(nextid < 0) break;
            curid = nextid;
            curpixels = lod[curid].sqpixels;
        }

        return lodmodel(curid);
    }

    void loadlods(bool msg)
    {
        vec center, radius;
        boundbox(center, radius);
        sizelods();
        loopv(lod)
        {
            if(lod[i].unmeasured())
            {
                conoutf(colouryellow, "Not using %s until modellodwrite has measured it", lod[i].name);
                continue;
            }
            if(lod[i].dist > 0) // a distance from mdllod is the width the model has there at the reference view
            {
                float pixels = 2*radius.magnitude()/(lod[i].dist*MDLLODREFPIXEL);
                lod[i].sqpixels = pixels*pixels;
            }
            lod[i].m = loadmodel(lod[i].name, -1, msg, this);
        }
    }

    void forgetlod(model *m)
    {
        loopv(lod) if(lod[i].m == m) lod[i].m = NULL;
    }

   bool haslod() const { return !lod.empty(); }
};

hashnameset<animmodel::meshgroup *> animmodel::meshgroups;
int animmodel::intersectresult = -1, animmodel::intersectmode = 0;
float animmodel::intersectdist = 0, animmodel::intersectscale = 1;
bool animmodel::enabletc = false, animmodel::enabletangents = false, animmodel::enablebones = false,
     animmodel::enablecullface = true, animmodel::enablecolor = false;
float animmodel::sizescale = 1;
float animmodel::windscale = 1;
GLuint animmodel::lastvbuf = 0, animmodel::lasttcbuf = 0, animmodel::lastxbuf = 0, animmodel::lastbbuf = 0, animmodel::lastebuf = 0,
       animmodel::lastcolbuf = 0, animmodel::lastenvmaptex = 0, animmodel::closestenvmaptex = 0;
Texture *animmodel::lasttex = NULL, *animmodel::lastdecal = NULL, *animmodel::lastmasks = NULL, *animmodel::lastmixer = NULL, *animmodel::lastnormalmap = NULL;
int animmodel::matrixpos = 0, animmodel::instancecount = 1;
bool animmodel::collecting = false, animmodel::mirrored = false, animmodel::frontflipped = false;
vec animmodel::fliplift(0, 0, 0);
matrix4 animmodel::matrixstack[64];

static inline uint hthash(const animmodel::shaderparams &k)
{
    return memhash(&k, sizeof(k));
}

static inline bool htcmp(const animmodel::shaderparams &x, const animmodel::shaderparams &y)
{
    return !memcmp(&x, &y, sizeof(animmodel::shaderparams));
}

hashtable<animmodel::shaderparams, animmodel::shaderparamskey> animmodel::shaderparamskey::keys;
int animmodel::shaderparamskey::firstversion = 0, animmodel::shaderparamskey::lastversion = 1;

template<class MDL, class BASE> struct modelloader : BASE
{
    static MDL *loading;
    static string dir;

    modelloader(const char *name) : BASE(name) {}

    static bool cananimate() { return true; }
    static bool multiparted() { return true; }
    static bool multimeshed() { return true; }

    void startload()
    {
        loading = (MDL *)this;
    }

    void endload()
    {
        loading = NULL;
    }

    bool loadconfig()
    {
        formatstring(dir, "%s", BASE::name);
        defformatstring(cfgname, "%s/%s.cfg", BASE::name, MDL::formatname());
        return execfile(cfgname, false);
    }
};

template<class MDL, class BASE> MDL *modelloader<MDL, BASE>::loading = NULL;
template<class MDL, class BASE> string modelloader<MDL, BASE>::dir = {'\0'}; // crashes clang if "" is used here

template<class MDL, class MESH> struct modelcommands
{
    typedef struct MDL::part part;
    typedef struct MDL::skin skin;

    static void setdir(char *name)
    {
        if(!MDL::loading) { conoutf(colourred, "Not loading an %s", MDL::formatname()); return; }
        formatstring(MDL::dir, "%s", name);
    }

    #define loopmeshes(meshname, m, body) do { \
        checknoted; \
        if(!MDL::loading || MDL::loading->parts.empty()) { conoutf(colourred, "Not loading an %s", MDL::formatname()); return; } \
        part &mdl = *MDL::loading->parts.last(); \
        if(!mdl.meshes) return; \
        loopv(mdl.meshes->meshes) \
        { \
            MESH &m = *(MESH *)mdl.meshes->meshes[i]; \
            if(cubepattern(m.name, meshname) >= 0) \
            { \
                body; \
            } \
        } \
    } while(0)

    #define loopskins(meshname, s, body) loopmeshes(meshname, m, { skin &s = mdl.skins[i]; body; })

    static void setskin(char *meshname, char *tex, char *masks, float *envmapmax, float *envmapmin)
    {
        if(notedmodel) { notedmodel->addimage(MDL::dir, tex); notedmodel->addimage(MDL::dir, masks); return; }
        loopskins(meshname, s,
            s.tex = textureload(makerelpath(MDL::dir, tex), 0, true, false, false, TEXKIND_COLOUR);
            if(*masks)
            {
                s.masks = textureload(makerelpath(MDL::dir, masks), 0, true, false, false, TEXKIND_DATA);
                s.envmapmax = *envmapmax;
                s.envmapmin = *envmapmin;
            }
        );
    }

    static void setspec(char *meshname, float *percent)
    {
        float spec = *percent > 0 ? *percent/100.0f : 0.0f;
        loopskins(meshname, s, s.spec = spec);
    }

    static void setgloss(char *meshname, int *gloss)
    {
        loopskins(meshname, s, s.gloss = clamp(*gloss, 0, 2));
    }

    static void setglow(char *meshname, float *percent, float *delta, float *pulse)
    {
        float glow = *percent > 0 ? *percent/100.0f : 0.0f, glowdelta = *delta/100.0f, glowpulse = *pulse > 0 ? *pulse/1000.0f : 0;
        glowdelta -= glow;
        loopskins(meshname, s, { s.glow = glow; s.glowdelta = glowdelta; s.glowpulse = glowpulse; });
    }

    static void setalphatest(char *meshname, float *cutoff)
    {
        loopskins(meshname, s, s.alphatest = max(0.0f, min(1.0f, *cutoff)));
    }

    static void setdither(char *meshname, int *dither)
    {
        loopskins(meshname, s, { if(*dither) s.flags |= skin::DITHER; else s.flags &= ~skin::DITHER; });
    }

    static void setblend(char *meshname, float *blend)
    {
        loopskins(meshname, s, s.blend = max(0.0f, min(1.0f, *blend)));
    }

    static void setblendmode(char *meshname, int *blendmode)
    {
        loopskins(meshname, s, s.blendmode = max((int)MDL_BLEND_TEST, min((int)MDL_BLEND_ALPHA, *blendmode)));
    }

    static void setcullface(char *meshname, int *cullface)
    {
        loopskins(meshname, s,
        {
            if(*cullface > 0) s.flags |= skin::CULL_FACE; else s.flags &= ~skin::CULL_FACE;
            if(!*cullface) s.flags |= skin::DOUBLE_SIDED; else s.flags &= ~skin::DOUBLE_SIDED;
        });
    }

    static void setcullaura(char *meshname, int *cullaura)
    {
        loopskins(meshname, s, { if(*cullaura) s.flags |= skin::CULL_AURA; else s.flags &= ~skin::CULL_AURA; });
    }

    static void setwind(char *meshname, float *wind, float *bend, float *lean, int *numargs)
    {
        loopskins(meshname, s,
        {
            s.wind = max(*wind, 0.0f);
            if(*numargs >= 3) s.windbend = max(*bend, 0.0f);
            if(*numargs >= 4) s.windlean = max(*lean, 0.0f);
        });
    }

    static void setcolor(char *meshname, float *r, float *g, float *b)
    {
        loopskins(meshname, s, s.color = vec(*r, *g, *b));
    }

    static void setenvmap(char *meshname, char *envmap, float *envmapmin, float *envmapmax)
    {
        checknoted;
        Texture *tex = cubemapload(envmap);
        loopskins(meshname, s,
        {
            s.envmap = tex;
            if(*envmapmin >= 0) s.envmapmin = *envmapmin;
            if(*envmapmax >= 0) s.envmapmax = *envmapmax;
        });
    }

    static void setbumpmap(char *meshname, char *normalmapfile)
    {
        if(notedmodel) { notedmodel->addimage(MDL::dir, normalmapfile); return; }
        Texture *normalmaptex = textureload(makerelpath(MDL::dir, normalmapfile), 0, true, false, false, TEXKIND_NORMAL);
        loopskins(meshname, s, s.normalmap = normalmaptex);
    }

    // each channel of a mixer is a colour, so a single channel texture can't be one
    static void setmixertex(char *meshname, char *mixerfile)
    {
        if(notedmodel) { notedmodel->addimage(MDL::dir, mixerfile); return; }
        Texture *mixertex = textureload(makerelpath(MDL::dir, mixerfile), 0, true, false, false, TEXKIND_DATA);
        if(mixertex == notexture) return;
        if((!mixertex->loading || mixertex->bpp) && mixertex->bpp <= 2) // otherwise checktextures looks once it has
        {
            conoutf(colourred, "Error: %s mixer needs an RGBA texture: %s", MDL::formatname(), mixerfile);
            return;
        }
        loopskins(meshname, s, { s.mixer = mixertex; s.flags |= skin::ENABLE_MIXER; });
    }

    static void setdecal(char *meshname, char *decal)
    {
        if(notedmodel) { notedmodel->addimage(MDL::dir, decal); return; }
        loopskins(meshname, s,
            s.decal = textureload(makerelpath(MDL::dir, decal), 0, true, false, false, TEXKIND_COLOUR);
        );
    }

    static void setfullbright(char *meshname, float *fullbright)
    {
        loopskins(meshname, s, s.fullbright = *fullbright);
    }

    static void setshader(char *meshname, char *shader)
    {
        loopskins(meshname, s, s.shader = lookupshaderbyname(shader));
    }

    static void setscroll(char *meshname, float *scrollu, float *scrollv, float *spinuv)
    {
        loopskins(meshname, s, { s.scrollu = *scrollu; s.scrollv = *scrollv; s.spinuv = *spinuv; });
    }

    static void setnoclip(char *meshname, int *noclip)
    {
        loopmeshes(meshname, m, m.noclip = *noclip!=0);
    }

    static void settricollide(char *meshname)
    {
        bool init = true;
        loopmeshes("*", m, { if(!m.cancollide) init = false; });
        if(init) loopmeshes("*", m, m.cancollide = false);
        loopmeshes(meshname, m, { m.cancollide = true; m.canrender = false; });
        MDL::loading->collide = COLLIDE_TRI;
    }

    static void setmaterial(char *meshname, int *material1, int *material2, int *material3, float *split)
    {
        loopskins(meshname, s,
        {
            s.material1 = clamp(*material1, 0, int(MAXMDLMATERIALS));
            s.material2 = clamp(*material2, 0, int(MAXMDLMATERIALS));
            s.material3 = clamp(*material3, 0, int(MAXMDLMATERIALS));
            s.matsplit = clamp(*split, 0.0f, 0.5f);
        });
    }

    static void setmixer(char *meshname, int *mixer)
    {
        loopskins(meshname, s,
        {
            s.flags &= ~(skin::ALLOW_MIXER|skin::INHERIT_MIXER);
            if(*mixer) s.flags |= skin::ALLOW_MIXER|(*mixer > 1 ? skin::INHERIT_MIXER : 0);
        });
    }

    static void setlink(int *parent, int *child, char *tagname, float *x, float *y, float *z, float *yaw, float *pitch, float *roll)
    {
        checknoted;
        if(!MDL::loading) { conoutf(colourred, "Not loading an %s", MDL::formatname()); return; }
        if(!MDL::loading->parts.inrange(*parent) || !MDL::loading->parts.inrange(*child)) { conoutf(colourred, "No models loaded to link in %s", MDL::loading->name); return; }
        if(!MDL::loading->parts[*parent]->link(MDL::loading->parts[*child], tagname, vec(*x, *y, *z), vec(*yaw, *pitch, *roll))) conoutf(colourred, "Could not link model %s", MDL::loading->name);
    }

    template<class F> void modelcommand(F *fun, const char *suffix, const char *args)
    {
        defformatstring(name, "%s%s", MDL::formatname(), suffix);
        addcommand(newstring(name), fun, args);
    }

    modelcommands()
    {
        modelcommand(setdir, "dir", "s");
        if(MDL::multimeshed())
        {
            modelcommand(setskin, "skin", "sssff");
            modelcommand(setspec, "spec", "sf");
            modelcommand(setgloss, "gloss", "si");
            modelcommand(setglow, "glow", "sfff");
            modelcommand(setalphatest, "alphatest", "sf");
            modelcommand(setdither, "dither", "si");
            modelcommand(setblend, "blend", "sf");
            modelcommand(setblendmode, "blendmode", "si");
            modelcommand(setcullface, "cullface", "si");
            modelcommand(setcullaura, "cullaura", "si");
            modelcommand(setcolor, "color", "sfff");
            modelcommand(setwind, "wind", "sfffN");
            modelcommand(setenvmap, "envmap", "ssgg");
            modelcommand(setbumpmap, "bumpmap", "ss");
            modelcommand(setdecal, "decal", "ss");
            modelcommand(setfullbright, "fullbright", "sf");
            modelcommand(setshader, "shader", "ss");
            modelcommand(setscroll, "scroll", "sfff");
            modelcommand(setnoclip, "noclip", "si");
            modelcommand(settricollide, "tricollide", "s");
            modelcommand(setmaterial, "material", "siiif");
            modelcommand(setmixer, "mixer", "si");
            modelcommand(setmixertex, "mixertex", "ss");
        }
        if(MDL::multiparted()) modelcommand(setlink, "link", "iisffffff");
    }
};

